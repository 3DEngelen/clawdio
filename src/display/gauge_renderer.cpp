#include "gauge_renderer.h"
#include "panel.h"
#include "../config/config.h"
#include "../utils/math_utils.h"
#include "../utils/debug.h"
#include "../state/app_state.h"
#include "usage_view.h"

#include <math.h>

// =============================================================
// Gauge Renderer Implementation
// =============================================================


// Line buffer for rendering arc segments
static uint16_t _line_buf[SCREEN_WIDTH];

// Dynamic state
static GaugeRenderer::gauge_mode_t _current_mode = GaugeRenderer::GAUGE_MODE_NORMAL;
static uint32_t _anim_ticks = 0;
static uint32_t _last_tick_ms = 0;

void GaugeRenderer::init() {
    LOG_DISP("Gauge renderer initialized");
}

uint16_t GaugeRenderer::level_color(usage_level_t level) {
    switch (level) {
        case USAGE_LOW:  return COLOR_GAUGE_RED;
        case USAGE_WARN: return COLOR_GAUGE_YELLOW;
        default:         return COLOR_GAUGE_GREEN;
    }
}

void GaugeRenderer::set_mode(GaugeRenderer::gauge_mode_t mode) {
    _current_mode = mode;
    _anim_ticks = 0;
}

bool GaugeRenderer::tick() {
    if (_current_mode == GAUGE_MODE_NORMAL || _current_mode == GAUGE_MODE_OFF) return false;
    
    uint32_t now = millis();
    if (now - _last_tick_ms > 30) { // ~33fps animation tick
        _anim_ticks++;
        _last_tick_ms = now;
        return true;
    }
    return false;
}

void GaugeRenderer::render(const GaugeSpec &spec, float percentage, usage_level_t level) {
    if (_current_mode == GAUGE_MODE_OFF) return;
    const gauge_mode_t mode = spec.animated ? _current_mode : GAUGE_MODE_NORMAL;
    const float arc_start = spec.start_deg;
    const float arc_sweep = spec.sweep_deg;
    const float arc_end   = arc_start + arc_sweep;
    const uint32_t r_outer_sq = (uint32_t)spec.radius_outer * spec.radius_outer;
    const uint32_t r_inner_sq = (uint32_t)spec.radius_inner * spec.radius_inner;

    // Default normal values
    float fill_start = arc_start;
    float fill_end = arc_start + (arc_sweep * percentage);
    uint16_t fill_color = level_color(level);
#if HAS_HERO_LAYOUT
    const bool level_only = spec.fill_is_remaining;   // a fill showing what is left is coloured by what is used
#else
    const bool level_only = false;
#endif
    // Solid cyan for the cool state in the cyberpunk look.
    if (level == USAGE_OK && !level_only && _current_mode == GaugeRenderer::GAUGE_MODE_CYBERPUNK) fill_color = 0x07FF;

    // Unknown usage (GAUGE_FILL_NONE) draws no usage fill. The activity modes below still draw: they
    // show what Claude is doing (boot spinner, thinking pulse), not usage, so they are meant to run
    // over an empty ring too.
    bool draw_fill = (percentage != GAUGE_FILL_NONE);

    // Override for dynamic modes
    if (mode == GAUGE_MODE_LOADING) {
        draw_fill = true;
        float offset = fmod(_anim_ticks * 4.0f, arc_sweep);
        fill_start = arc_start + offset;
        fill_end = fill_start + 45.0f; // 45 degree spinner
        fill_color = COLOR_GAUGE_YELLOW;
    } else if (mode == GAUGE_MODE_RADAR) {
        draw_fill = true;
        float offset = fmod(_anim_ticks * 8.0f, arc_sweep);
        fill_start = arc_start;
        fill_end = arc_start + offset;
        fill_color = COLOR_GAUGE_ORANGE;
    } else if (mode == GAUGE_MODE_PULSE_BLUE) {
        draw_fill = true;
        fill_end = arc_end; // Full arc
        // Pulse brightness (simple toggling or wave)
        float wave = (sin(_anim_ticks * 0.1f) + 1.0f) * 0.5f;
        uint8_t b = 15 + (uint8_t)(wave * 16.0f); // 15 to 31 in 5-bit blue
        fill_color = b; // Pure blue
    } else if (mode == GAUGE_MODE_PULSE_GREEN) {
        draw_fill = true;
        fill_end = arc_end; // Full arc
        // Flash and fade
        if (_anim_ticks > 20) fill_end = arc_start; // disappear after 600ms
        fill_color = COLOR_GAUGE_GREEN;
    } else if (mode == GAUGE_MODE_BREATHING) {
        float wave = (sin(_anim_ticks * 0.05f) + 1.0f) * 0.5f; // 0.0 to 1.0 slowly
        // Dim the fill_color slightly (scale 50% to 100%)
        uint16_t c = fill_color;
        uint8_t r = (c >> 11) & 0x1F;
        uint8_t g = (c >> 5) & 0x3F;
        uint8_t b = c & 0x1F;
        
        float scale = 0.5f + (wave * 0.5f);
        r = (uint8_t)(r * scale);
        g = (uint8_t)(g * scale);
        b = (uint8_t)(b * scale);
        
        fill_color = (r << 11) | (g << 5) | b;
    }
    
    // Bounding box for the gauge arc (outer ring area)
    // We only need to render the ring area, not the full screen
    int16_t bbox_x0 = spec.center_x - spec.radius_outer;
    int16_t bbox_y0 = spec.center_y - spec.radius_outer;
    int16_t bbox_x1 = spec.center_x + spec.radius_outer;
    int16_t bbox_y1 = spec.center_y + spec.radius_outer;
    
    // Clamp to screen
    if (bbox_x0 < 0) bbox_x0 = 0;
    if (bbox_y0 < 0) bbox_y0 = 0;
    if (bbox_x1 >= SCREEN_WIDTH)  bbox_x1 = SCREEN_WIDTH - 1;
    if (bbox_y1 >= SCREEN_HEIGHT) bbox_y1 = SCREEN_HEIGHT - 1;
    
    Panel::begin_write();

    // Render line by line
    bool pixel_valid[SCREEN_WIDTH];
    
    for (int16_t y = bbox_y0; y <= bbox_y1; y++) {
        uint16_t line_width = bbox_x1 - bbox_x0 + 1;
        bool has_arc_pixel = false;
        
        for (int16_t x = bbox_x0; x <= bbox_x1; x++) {
            int32_t dx = x - spec.center_x;
            int32_t dy = y - spec.center_y;
            uint32_t d2 = dx * dx + dy * dy;
            
            uint16_t idx = x - bbox_x0;
            pixel_valid[idx] = false;
            
            // Check if pixel is in the arc ring
            if (d2 >= r_inner_sq && d2 <= r_outer_sq) {
                // Calculate angle (0° = top, clockwise)
                float angle = MathUtils::fast_atan2_deg((float)dx, (float)(-dy));
                
                // Normalize angle for the arc range (225° to 495°)
                while (angle < arc_start) angle += 360.0f;
                
                if (angle >= arc_start && angle <= arc_end) {
                    pixel_valid[idx] = true;
                    has_arc_pixel = true;
                    
                    // Segment logic
                    float rel_angle = angle - arc_start;
                    float seg_size = 9.0f; // 8 degree segment, 1 degree gap
                    float gap_size = 2.0f;
                    
                    float mod_angle = fmod(rel_angle, seg_size);
                    
                    if (mod_angle < (seg_size - gap_size)) {
                        // Handle wrap-around for loading spinner
                        bool in_fill = false;
                        if (fill_end > arc_end) {
                            float wrapped_end = arc_start + (fill_end - arc_end);
                            in_fill = (angle >= fill_start && angle <= arc_end) || 
                                      (angle >= arc_start && angle <= wrapped_end);
                        } else {
                            in_fill = (angle >= fill_start && angle <= fill_end);
                        }
                        
                        if (in_fill && draw_fill) {
                            _line_buf[idx] = fill_color;  // Filled portion
                        } else {
                            _line_buf[idx] = COLOR_GAUGE_BG;  // Background portion
                        }
                    } else {
                        // Gap between segments
                        _line_buf[idx] = COLOR_BLACK;
                    }
                } else {
                    // Outside the sweep but inside the ring. Black-fill it, except on the hero layout: the
                    // opening sits over its "SESSION 5H" and timer rows, and nothing ever draws a colour
                    // there, so painting it black each frame only makes that text flicker.
#if !HAS_HERO_LAYOUT
                    pixel_valid[idx] = true;
                    _line_buf[idx] = COLOR_BLACK;  // Outside arc sweep
                    has_arc_pixel = true;
#endif
                }
            }
        }
        
        // Push contiguous blocks of valid pixels
        if (has_arc_pixel) {
            int16_t start_idx = -1;
            for (uint16_t i = 0; i <= line_width; i++) {
                bool is_valid = (i < line_width) && pixel_valid[i];
                
                if (is_valid && start_idx == -1) {
                    start_idx = i;
                } else if (!is_valid && start_idx != -1) {
                    // Push the segment
                    uint16_t seg_len = i - start_idx;
                    Panel::set_window(bbox_x0 + start_idx, y, bbox_x0 + i - 1, y);
                    Panel::push_pixels(&_line_buf[start_idx], seg_len);
                    start_idx = -1;
                }
            }
        }
    }

    Panel::end_write();
}
