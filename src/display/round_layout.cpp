#include "round_layout.h"

#if !HAS_HERO_LAYOUT

#include "../config/config.h"
#include "../i18n/i18n.h"
#include "panel.h"
#include "gauge_renderer.h"
#include "text_renderer.h"
#include "usage_view.h"
#include "../sprites/logo_anthrive.h"
#include <stdio.h>
#include <string.h>

// Round layout: percentages and the arc show what is USED; colours follow the same level
// (view.session.level, computed once), so the arc, the number and the mascot's mood agree.

static const round_layout_t &L = ROUND_LAYOUT;

static void _gauge(const layout_frame_t &f) {
    if (f.focus) return;
    const GaugeRenderer::GaugeSpec spec = { L.arc_cx, L.arc_cy, L.arc_r_outer, L.arc_r_inner,
                                            L.arc_start_deg, L.arc_sweep_deg,
                                            true, false };
    // Unknown usage: the empty track, no fill (ADR 0004).
    GaugeRenderer::render(spec, f.view->session.known ? f.gauge_fill : GaugeRenderer::GAUGE_FILL_NONE, f.gauge_level);
}

static void _percentage(const layout_frame_t &f) {
    if (f.focus) return;
    // Clear previous text areas. Height (pct_clear_h) comes from the board layout so this never
    // paints over the mascot's top edge on frames where only this layer
    // (not the mascot) is dirty.
    TextRenderer::clear_region(L.text_cx - L.pct_clear_half_w, L.usage_y, 2 * L.pct_clear_half_w, L.pct_clear_h);
    if (!f.usage_visible) return;

    TextRenderer::draw_string(L.text_cx, L.usage_y, "5H USAGE", COLOR_TEXT_DIM, true, 1);

    const bool known = f.view->session.known;   // Unknown: "--" in the dim colour, never a number
    const uint16_t color = known ? GaugeRenderer::level_color(f.view->session.level) : COLOR_TEXT_DIM;

    char pct[16];
    usage_format_pct_known(pct, sizeof(pct), known, f.view->session.used_pct, f.view->stale);
    TextRenderer::draw_string(L.text_cx, L.pct_y, pct, color, true, L.pct_scale);

    TextRenderer::draw_string(L.text_cx, L.used_y, I18n::tr(S_USED), COLOR_TEXT_PRIMARY, true, 1);
}

static void _timer(const layout_frame_t &f) {
    if (f.focus) return;

    TextRenderer::clear_region(L.text_cx - L.timer_clear_w / 2, L.timer_y, L.timer_clear_w, L.timer_clear_h);
    if (!f.view->session.known) return;   // no reading, no countdown

    char full_text[64];
    char when[24];
    usage_format_reset(when, sizeof(when), f.view->session.reset_sec / 60);
    snprintf(full_text, sizeof(full_text), "Reset: %s", when);
    TextRenderer::draw_string(L.text_cx, L.timer_y, full_text, COLOR_TEXT_PRIMARY, true, 1);
}

static void _weekly(const layout_frame_t &f) {
    if (f.focus) return;

    TextRenderer::clear_region(L.weekly_x - L.weekly_clear_half_w, L.weekly_y, 2 * L.weekly_clear_half_w, L.weekly_clear_h);

    // Same level as the primary number, kept at scale 1 with a dim base color so it
    // never competes with it.
    const bool known = f.view->weekly.known;
    const usage_level_t level = f.view->weekly.level;
    const uint16_t color = (!known || level == USAGE_OK) ? COLOR_TEXT_DIM : GaugeRenderer::level_color(level);

    char pct[16], text[24];
    usage_format_pct_known(pct, sizeof(pct), known, f.view->weekly.used_pct, false);
    snprintf(text, sizeof(text), "7D %s", pct);
    TextRenderer::draw_string(L.weekly_x, L.weekly_y, text, color, true, 1);
}

static void _notification(const layout_frame_t &f) {
    // In focus mode the text is larger and sits below the moved mascot; the clear rect tracks
    // its y, or rotating focus-mode messages never get cleared and stack on top of each other.
    const int16_t y_pos = f.focus ? L.focus_notif_y : L.notif_y;
    const int16_t clear_h = f.focus ? L.focus_notif_clear_h : L.notif_clear_h;
    const int16_t cx = f.focus ? L.focus_cx : L.text_cx;
    TextRenderer::clear_region(cx - L.notif_clear_half_w, y_pos, 2 * L.notif_clear_half_w, clear_h);
    const char *text = f.focus ? f.focus_text : f.view->notification;
    if (text[0] == '\0') return;

    TextRenderer::draw_string(cx, y_pos, text, f.focus ? COLOR_WHITE : COLOR_TEXT_PRIMARY, true,
                              f.focus ? L.focus_notif_scale : 1);
}

float RoundLayout::gauge_fill(uint8_t used_pct) { return used_pct / 100.0f; }
bool RoundLayout::has_header_strip() { return false; }
int16_t RoundLayout::content_dy(uint8_t) { return 0; }
bool RoundLayout::weekly_shows_reset() { return false; }
bool RoundLayout::ring_cuts_text() { return true; }
bool RoundLayout::focus_clears_background() { return FOCUS_SPRITE_X != SPRITE_X; }

void RoundLayout::draw_boot_logo(uint16_t *) {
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
}

void RoundLayout::draw(display_layer_t layer, const layout_frame_t &f) {
    switch (layer) {
        case LAYER_GAUGE:        _gauge(f); break;
        case LAYER_PERCENTAGE:   _percentage(f); break;
        case LAYER_TIMER:        _timer(f); break;
        case LAYER_WEEKLY_BADGE: _weekly(f); break;
        case LAYER_NOTIFICATION: _notification(f); break;
        default: break;
    }
}

#endif // !HAS_HERO_LAYOUT
