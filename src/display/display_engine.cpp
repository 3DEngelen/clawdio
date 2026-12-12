#include "display_engine.h"
#include "panel.h"
#include "gauge_renderer.h"
#include "text_renderer.h"
#include "icons.h"
#include "../config/config.h"
#include "../utils/debug.h"
#include "../utils/sprite_alloc.h"
#include "../sprites/logo_anthrive.h"
#include "../state/app_state.h"

#include <string.h>
#include <stdlib.h>

// =============================================================
// Display Engine Implementation — Dirty-Region Compositor
// =============================================================

// --- Layer dirty flags ---
static bool _dirty[LAYER_COUNT];

// --- Double-buffered sprite data ---
// Allocated in DisplayEngine::init() via SpriteAlloc.
static uint16_t *_sprite_front = nullptr;
static uint16_t *_sprite_back  = nullptr;
static volatile bool _sprite_ready = false;

// --- Cached UI state ---
static float    _gauge_pct = 0.0f;
static char     _pct_text[16] = "0%";
static char     _timer_text[32] = "";
static char     _notification_text[32] = "";
static uint8_t  _wifi_status = 0;

// 7-day weekly usage badge — always-on secondary readout, never toggled.
static char     _weekly_badge_text[16] = "7D 0%";
static uint8_t  _weekly_pct_cached = 0;

// Backlight control
static uint8_t _target_brightness = 255;
static uint8_t _current_brightness = 255;

// Focus Mode state
static bool _focus_mode = false;
static char _focus_text[32] = {0};

// Usage (percentage/"Used") block visibility — independent of focus mode.
static bool _usage_visible = true;

// --- Private helpers ---

static void _render_background() {
    // Fill screen with black — only done once at boot
    Panel::fill_screen(COLOR_BLACK);
    LOG_DISP("Background rendered");
}

static const GaugeRenderer::GaugeSpec SESSION_GAUGE_SPEC = {
    GAUGE_SESSION_CENTER_X, GAUGE_SESSION_CENTER_Y,
    GAUGE_SESSION_RADIUS_OUTER, GAUGE_SESSION_RADIUS_INNER,
    GAUGE_SESSION_START_DEG, GAUGE_SESSION_SWEEP_DEG,
    true
};

#if HAS_WEEKLY_ARC
static const GaugeRenderer::GaugeSpec WEEKLY_GAUGE_SPEC = {
    GAUGE_WEEKLY_CENTER_X, GAUGE_WEEKLY_CENTER_Y,
    GAUGE_WEEKLY_RADIUS_OUTER, GAUGE_WEEKLY_RADIUS_INNER,
    GAUGE_WEEKLY_START_DEG, GAUGE_WEEKLY_SWEEP_DEG,
    false
};
#endif

static void _render_gauge() {
    if (_focus_mode) return;
    GaugeRenderer::render(SESSION_GAUGE_SPEC, _gauge_pct);
}

static void _render_mascot() {
    if (!_sprite_ready || !_sprite_front) return;
    
    // Focus mode centers the mascot vertically (FOCUS_SPRITE_Y)
    int16_t y_pos = _focus_mode ? FOCUS_SPRITE_Y : SPRITE_Y;
    
    // Blit front buffer to display
    Panel::begin_write();
    Panel::set_window(SPRITE_X, y_pos, 
                       SPRITE_X + SPRITE_WIDTH - 1, 
                       y_pos + SPRITE_HEIGHT - 1);
    Panel::push_pixels_dma(_sprite_front, SPRITE_WIDTH * SPRITE_HEIGHT);
    Panel::end_write();
}

static void _render_percentage() {
    if (_focus_mode) return;
    // Clear previous text areas. Height (PCT_CLEAR_H) comes from the board layout so this never
    // paints over the mascot's top edge on frames where only this layer
    // (not the mascot) is dirty.
    TextRenderer::clear_region(TEXT_CENTER_X - 60, USAGE_TEXT_Y, 120, PCT_CLEAR_H);
    if (!_usage_visible) return;

    TextRenderer::draw_string(TEXT_CENTER_X, USAGE_TEXT_Y, "5H USAGE", COLOR_TEXT_DIM, true, 1);

    // Choose color based on percentage string (very basic parsing)
    // Same thresholds as GaugeRenderer::get_color() and the SAD/LOW_TOKENS
    // state transitions, so the number, the arc, and the mascot's mood agree.
    uint16_t color = COLOR_GAUGE_GREEN;
    int val = atoi(_pct_text[0] == '~' ? _pct_text + 1 : _pct_text);
    if (val >= g_app_data.tokens.low_pct) color = COLOR_GAUGE_RED;
    else if (val >= g_app_data.tokens.warning_pct) color = COLOR_GAUGE_YELLOW;
    
    // Draw text
    TextRenderer::draw_string(TEXT_CENTER_X, PCT_TEXT_Y, _pct_text, color, true, 4);
    
    // Draw Used
    TextRenderer::draw_string(TEXT_CENTER_X, USED_TEXT_Y, "Used", COLOR_TEXT_PRIMARY, true, 1);
}

static void _render_timer() {
    if (_focus_mode || _timer_text[0] == '\0') return;
    
    TextRenderer::clear_region(TEXT_CENTER_X - TIMER_CLEAR_W / 2, TIMER_TEXT_Y, TIMER_CLEAR_W, 10);
    
    char full_text[64];
    snprintf(full_text, sizeof(full_text), "Reset: %s", _timer_text);
    TextRenderer::draw_string(TEXT_CENTER_X, TIMER_TEXT_Y, full_text, COLOR_TEXT_PRIMARY, true, 1);
}

static void _render_weekly_badge() {
    if (_focus_mode) return;
#if HAS_WEEKLY_ARC
    GaugeRenderer::render(WEEKLY_GAUGE_SPEC, _weekly_pct_cached / 100.0f);
    return;
#endif

    TextRenderer::clear_region(WEEKLY_BADGE_X - 45, WEEKLY_BADGE_Y, 90, 9);

    // Same thresholds as _render_percentage()/GaugeRenderer::get_color(), kept
    // at scale 1 with a dim base color so it never competes with the primary number.
    uint16_t color = COLOR_TEXT_DIM;
    if (_weekly_pct_cached >= g_app_data.tokens.low_pct) color = COLOR_GAUGE_RED;
    else if (_weekly_pct_cached >= g_app_data.tokens.warning_pct) color = COLOR_GAUGE_YELLOW;

    TextRenderer::draw_string(WEEKLY_BADGE_X, WEEKLY_BADGE_Y, _weekly_badge_text, color, true, 1);
}

static void _render_wifi_icon() {
    // Shown in focus mode too (e.g. WIFI_SETUP) so there's always a visual
    // cue of connectivity state, not just the status text. WIFI_ICON_X/Y
    // (20,16) sits in the panel's square corner, which a round display
    // crops away entirely — invisible there in every mode. Focus mode uses
    // a centered spot near the top instead, which the round bezel doesn't
    // clip and which stays clear of the mascot (starts at y=56 there).
    if (_focus_mode) {
        Icons::draw_wifi(FOCUS_WIFI_X, FOCUS_WIFI_Y, _wifi_status);
    } else {
        Icons::draw_wifi(WIFI_ICON_X, WIFI_ICON_Y, _wifi_status);
    }
}

static void _render_notification() {
    // In focus mode, the text is larger and the mascot is moved to Y=56.
    // The mascot ends at Y=184 (56 + 128). So we put the text safely at Y=188
    // to avoid overlapping the mascot, while still being high enough
    // to fit the round screen edges.
    int16_t y_pos = _focus_mode ? FOCUS_NOTIF_Y : NOTIF_TEXT_Y;
    // Clear rect must track y_pos — it used to be pinned to NOTIF_TEXT_Y
    // regardless of focus mode, so rotating focus-mode messages (drawn at
    // y=188) never got cleared and stacked on top of each other.
    uint16_t clear_h = _focus_mode ? 20 : 30;

    TextRenderer::clear_region(TEXT_CENTER_X - 100, y_pos, 200, clear_h);
    const char* text = _focus_mode ? _focus_text : _notification_text;
    if (text[0] == '\0') return;

    TextRenderer::draw_string(TEXT_CENTER_X, y_pos, text, _focus_mode ? COLOR_WHITE : COLOR_TEXT_PRIMARY, true, _focus_mode ? 2 : 1);
}

// --- Public API ---

void DisplayEngine::init() {
    // Initialize subsystems
    Panel::init();
    GaugeRenderer::init();
    TextRenderer::init();
    
    // Clear all buffers
    // (alloc zero-fills)
    _sprite_front = SpriteAlloc::alloc_display_buffer();
    _sprite_back  = SpriteAlloc::alloc_display_buffer();
    if (!_sprite_front || !_sprite_back) {
        LOG_DISP("Sprite buffers unavailable; mascot disabled");
        free(_sprite_front);
        free(_sprite_back);
        _sprite_front = _sprite_back = nullptr;
    }
    
    // Mark all layers as dirty for initial render
    for (int i = 0; i < LAYER_COUNT; i++) {
        _dirty[i] = true;
    }
    
    LOG_DISP("Display Engine initialized");
}

void DisplayEngine::play_boot_animation() {
    // Turn off backlight
    Panel::set_backlight(0);
    
    // Clear screen to black
    Panel::fill_screen(COLOR_BLACK);
    
    // Draw "by:" above the logo
    int16_t logo_x = (SCREEN_WIDTH - LOGO_WIDTH) / 2;
    int16_t logo_y = (SCREEN_HEIGHT - LOGO_HEIGHT) / 2;
    
    TextRenderer::draw_string(SCREEN_WIDTH / 2, logo_y - 20, "by:", COLOR_TEXT_SECONDARY, true, 2);
    
    // Push logo to screen
    Panel::begin_write();
    Panel::set_window(logo_x, logo_y, logo_x + LOGO_WIDTH - 1, logo_y + LOGO_HEIGHT - 1);
    
    // Flash-resident data: never DMA (not DMA-capable on ESP32), use the plain push.
    Panel::push_pixels(logo_anthrive_data, LOGO_WIDTH * LOGO_HEIGHT);
    Panel::end_write();
    
    // Fade in
    for (int i = 0; i <= 255; i += 5) {
        Panel::set_backlight(i);
        delay(20);
    }
    Panel::set_backlight(255);
    
    // Hold
    delay(2000);
    
    // Fade out
    for (int i = 255; i >= 0; i -= 5) {
        Panel::set_backlight(i);
        delay(15);
    }
    Panel::set_backlight(0);
    _current_brightness = 0;  // update() fades up to the state's target
    
    // Clear screen again for normal UI
    Panel::fill_screen(COLOR_BLACK);
}

void DisplayEngine::mark_dirty(display_layer_t layer) {
    if (layer < LAYER_COUNT) {
        _dirty[layer] = true;
    }
}

void DisplayEngine::render() {
    // Render each dirty layer in order (back to front)
    
    if (_dirty[LAYER_BACKGROUND]) {
        _render_background();
        _dirty[LAYER_BACKGROUND] = false;
        // Background clears everything — force redraw of all other layers
        for (int i = 1; i < LAYER_COUNT; i++) _dirty[i] = true;
    }
    
    if (_dirty[LAYER_GAUGE]) {
        _render_gauge();
        _dirty[LAYER_GAUGE] = false;
    }
    
    if (_dirty[LAYER_MASCOT]) {
        _render_mascot();
        _dirty[LAYER_MASCOT] = false;
    }
    
    if (_dirty[LAYER_PERCENTAGE]) {
        _render_percentage();
        _dirty[LAYER_PERCENTAGE] = false;
    }
    
    if (_dirty[LAYER_TIMER]) {
        _render_timer();
        _dirty[LAYER_TIMER] = false;
    }

    if (_dirty[LAYER_WEEKLY_BADGE]) {
        _render_weekly_badge();
        _dirty[LAYER_WEEKLY_BADGE] = false;
    }

    if (_dirty[LAYER_WIFI_ICON]) {
        _render_wifi_icon();
        _dirty[LAYER_WIFI_ICON] = false;
    }
    
    if (_dirty[LAYER_NOTIFICATION]) {
        _render_notification();
        _dirty[LAYER_NOTIFICATION] = false;
    }
}

void DisplayEngine::redraw_all() {
    for (int i = 0; i < LAYER_COUNT; i++) {
        _dirty[i] = true;
    }
}

void DisplayEngine::update() {
    if (GaugeRenderer::tick()) {
        mark_dirty(LAYER_GAUGE);
    }
    
    // Smooth brightness transition
    if (_current_brightness != _target_brightness) {
        if (_current_brightness < _target_brightness) {
            _current_brightness = min((int)_current_brightness + 5, (int)_target_brightness);
        } else {
            _current_brightness = max((int)_current_brightness - 3, (int)_target_brightness);  // slower fade down
        }
        Panel::set_backlight(_current_brightness);
    }
}

void DisplayEngine::set_gauge_mode(uint8_t mode) {
    GaugeRenderer::set_mode((GaugeRenderer::gauge_mode_t)mode);
    mark_dirty(LAYER_GAUGE);
}

void DisplayEngine::update_sprite(const uint16_t *frame_data) {
    if (!_sprite_back) return;
    // Copy frame data into back buffer
    memcpy(_sprite_back, frame_data, SpriteAlloc::frame_bytes());
    
    // Swap buffers (atomic pointer swap)
    uint16_t *tmp = _sprite_front;
    _sprite_front = _sprite_back;
    _sprite_back = tmp;
    _sprite_ready = true;
    
    mark_dirty(LAYER_MASCOT);
}

void DisplayEngine::update_tokens(const token_data_t &tokens) {
    update_gauge(tokens.session_pct / 100.0f);

    char pct_buf[16];
    if (tokens.stale) {
        snprintf(pct_buf, sizeof(pct_buf), "~%d%%", tokens.session_pct);
    } else {
        snprintf(pct_buf, sizeof(pct_buf), "%d%%", tokens.session_pct);
    }
    update_percentage_text(pct_buf);

    char timer_buf[32];
    if (tokens.session_reset_min == 0) {
        snprintf(timer_buf, sizeof(timer_buf), "--");
    } else {
        // Session reset is always <=5h, so no multi-day formatting is needed here.
        snprintf(timer_buf, sizeof(timer_buf), "%luh %02lum", tokens.session_reset_min / 60, tokens.session_reset_min % 60);
    }
    update_timer_text(timer_buf);

    char weekly_buf[16];
    snprintf(weekly_buf, sizeof(weekly_buf), "7D %u%%", (unsigned)tokens.weekly_pct);
    if (strcmp(_weekly_badge_text, weekly_buf) != 0) {
        strncpy(_weekly_badge_text, weekly_buf, sizeof(_weekly_badge_text) - 1);
        _weekly_badge_text[sizeof(_weekly_badge_text) - 1] = '\0';
        _weekly_pct_cached = tokens.weekly_pct;
        mark_dirty(LAYER_WEEKLY_BADGE);
    }
}

void DisplayEngine::update_gauge(float percentage) {
    if (percentage != _gauge_pct) {
        _gauge_pct = percentage;
        mark_dirty(LAYER_GAUGE);
    }
}

void DisplayEngine::update_percentage_text(const char* text) {
    if (strcmp(_pct_text, text) != 0) {
        strncpy(_pct_text, text, sizeof(_pct_text) - 1);
        _pct_text[sizeof(_pct_text) - 1] = '\0';
        mark_dirty(LAYER_PERCENTAGE);
    }
}

void DisplayEngine::update_timer_text(const char *text) {
    if (strcmp(_timer_text, text) != 0) {
        strncpy(_timer_text, text, sizeof(_timer_text) - 1);
        _timer_text[sizeof(_timer_text) - 1] = '\0';
        mark_dirty(LAYER_TIMER);
    }
}

void DisplayEngine::update_wifi_icon(uint8_t status) {
    if (status != _wifi_status) {
        _wifi_status = status;
        mark_dirty(LAYER_WIFI_ICON);
    }
}

void DisplayEngine::update_notification(const char *text) {
    if (strcmp(_notification_text, text) != 0) {
        strncpy(_notification_text, text, sizeof(_notification_text) - 1);
        _notification_text[sizeof(_notification_text) - 1] = '\0';
        mark_dirty(LAYER_NOTIFICATION);
    }
}

void DisplayEngine::set_focus_mode(bool enable, const char* status_text) {
    if (_focus_mode != enable) {
        _focus_mode = enable;
        // Force redraw of everything since layout changes
        redraw_all();
    }
    
    if (enable && status_text != nullptr) {
        if (strcmp(_focus_text, status_text) != 0) {
            strncpy(_focus_text, status_text, sizeof(_focus_text) - 1);
            _focus_text[sizeof(_focus_text) - 1] = '\0';
            mark_dirty(LAYER_NOTIFICATION);
        }
    }
}

void DisplayEngine::set_usage_visible(bool visible) {
    if (_usage_visible != visible) {
        _usage_visible = visible;
        mark_dirty(LAYER_PERCENTAGE);
    }
}

// Only sets the target: update() (display task) fades towards it. Writing the
// backlight here too made it jump to the target and then back to the old level
// before the fade, and called the panel from the logic task.
void DisplayEngine::set_brightness(uint8_t brightness) {
    _target_brightness = brightness;
}

bool DisplayEngine::is_focus_mode() {
    return _focus_mode;
}
