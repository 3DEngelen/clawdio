#include "hero_layout.h"

#if HAS_HERO_LAYOUT

#include "../config/config.h"
#include "../i18n/i18n.h"
#include "panel.h"
#include "gauge_renderer.h"
#include "text_renderer.h"
#include "usage_view.h"
#include "header_strip.h"
#include "text_wrap.h"
#include "logo_clawdio.h"   // generated per board into assets/generated/core2/
#include <stdio.h>
#include <string.h>

// Hero layout: percentages and bars show what is LEFT; colours follow what is
// USED (see usage_view.h). Texts are positioned per case: one account (full
// screen) or with the header strip (weekly limit moves into the right column).

static const hero_layout_t &_geometry(const display_view_t &v) {
    return header_strip_active(v.header.account_count) ? HERO_STRIP : HERO_ONE;
}

// Draw text with its right edge at x (the font renderer only left-aligns or centres).
static void _draw_right(int16_t x, int16_t y, const char *s, uint16_t color, uint8_t scale) {
    TextRenderer::draw_string(x - (int16_t)TextRenderer::string_width(s, scale), y, s, color, false, scale);
}

static void _gauge(const layout_frame_t &f) {
    if (f.focus) return;
    const hero_layout_t &h = _geometry(*f.view);
    // The arc shows what is left, coloured by what is used.
    const GaugeRenderer::GaugeSpec spec = { GAUGE_SESSION_CENTER_X, h.arc_cy,
                                            GAUGE_SESSION_RADIUS_OUTER, GAUGE_SESSION_RADIUS_INNER,
                                            GAUGE_SESSION_START_DEG, GAUGE_SESSION_SWEEP_DEG,
                                            true, true };
    // Unknown usage: the empty track, no fill (ADR 0004).
    GaugeRenderer::render(spec, f.view->session.known ? f.gauge_fill : GaugeRenderer::GAUGE_FILL_NONE, f.gauge_level);
}

static void _percentage(const layout_frame_t &f) {
    if (f.focus) return;
    const hero_layout_t &h = _geometry(*f.view);
    // Clear rect sits inside the ring (HERO_PCT_CLEAR_W), above the mascot's right edge.
    TextRenderer::clear_region(GAUGE_SESSION_CENTER_X - HERO_PCT_CLEAR_W / 2, h.pct_y - 4,
                               HERO_PCT_CLEAR_W, HERO_PCT_CLEAR_H);
    if (!f.usage_visible) return;

    char buf[16];
    const bool known = f.view->session.known;   // Unknown: "--" in the dim colour, never a number
    usage_format_pct_known(buf, sizeof(buf), known, usage_remaining_pct(f.view->session.used_pct), f.view->stale);
    uint8_t scale = 4;
    while (scale > 1 && TextRenderer::string_width(buf, scale) > HERO_PCT_MAX_W) scale--;
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.pct_y, buf, known ? GaugeRenderer::level_color(f.view->session.level) : COLOR_TEXT_DIM, true, scale);
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.left_y, I18n::tr(S_LEFT), COLOR_TEXT_PRIMARY, true, 2);
}

static void _timer(const layout_frame_t &f) {
    if (f.focus) return;
    const hero_layout_t &h = _geometry(*f.view);
    TextRenderer::clear_region(HERO_TIMER_CLEAR_X, h.timer_clear_y, HERO_TIMER_CLEAR_W, h.timer_clear_h);
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.label_y, I18n::tr(S_SESSION_5H), COLOR_TEXT_SECONDARY, true, 2);
    if (!f.view->session.known) return;   // no reading, no countdown
    char when[24];
    usage_format_reset(when, sizeof(when), f.view->session.reset_sec / 60);
    char full_text[64];
    snprintf(full_text, sizeof(full_text), "%s %s", I18n::tr(S_RESET_IN), when);
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.reset_y, full_text, COLOR_TEXT_PRIMARY, true, 2);
}

// Weekly limit: "WEEK NN% left" + reset time + a bar filled with what is left.
static void _weekly(const layout_frame_t &f) {
    if (f.focus) return;
    const hero_layout_t &h = _geometry(*f.view);
    TextRenderer::clear_region(h.week_clear_x, h.week_clear_y, h.week_clear_w, h.week_clear_h);

    const bool known = f.view->weekly.known;   // Unknown: "--", dim, no countdown, empty bar
    const uint16_t color = known ? GaugeRenderer::level_color(f.view->weekly.level) : COLOR_TEXT_DIM;
    const int remaining = known ? usage_remaining_pct(f.view->weekly.used_pct) : 0;
    char pct[16], text[48];
    usage_format_pct_known(pct, sizeof(pct), known, remaining, f.view->stale);
    snprintf(text, sizeof(text), "%s %s %s", I18n::tr(S_WEEK), pct, I18n::tr(S_LEFT));
    TextRenderer::draw_string(h.week_label_x, h.week_label_y, text, color, false, h.week_label_scale);

    if (known) {
        char when[24];
        usage_format_reset(when, sizeof(when), f.view->weekly.reset_sec / 60);
        snprintf(text, sizeof(text), "%s %s", I18n::tr(S_RESET_IN), when);
        if (h.week_reset_right) _draw_right(h.week_reset_x, h.week_reset_y, text, COLOR_TEXT_PRIMARY, h.week_label_scale);
        else TextRenderer::draw_string(h.week_reset_x, h.week_reset_y, text, COLOR_TEXT_PRIMARY, false, h.week_label_scale);
    }

    const int fill = usage_bar_fill_px(h.bar_w, remaining);
    if (fill > 0) Panel::fill_rect(h.bar_x, h.bar_y, fill, h.bar_h, color);
    if (fill < h.bar_w) Panel::fill_rect(h.bar_x + fill, h.bar_y, h.bar_w - fill, h.bar_h, COLOR_GAUGE_BG);
}

#if HAS_HEADER_STRIP
static void _fill_dot(int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    for (int16_t row = -r; row <= r; row++) {
        int16_t half = 0;
        while ((half + 1) * (half + 1) + row * row <= r * r) half++;
        Panel::fill_rect(cx - half, cy + row, 2 * half + 1, 1, color);
    }
}

// Header strip: account label, two page dots (active filled), and a pulsing
// dot while the other account is working or at a limit. Its own band only;
// the WiFi icon at the left edge is a separate layer and is not cleared.
// Reads the snapshot in the view model; no Accounts access.
static void _header(const layout_frame_t &f) {
    const header_view_t &hv = f.view->header;
    if (f.focus || !header_strip_active(hv.account_count)) return;

    Panel::fill_rect(HEADER_CLEAR_X, 0, SCREEN_WIDTH - HEADER_CLEAR_X, HEADER_STRIP_H, COLOR_BLACK);
    TextRenderer::draw_string(HEADER_LABEL_X, HEADER_LABEL_Y, hv.label, COLOR_WHITE, true, HEADER_LABEL_SCALE);

    for (uint8_t i = 0; i < ACCOUNT_MAX; i++) {
        int16_t cx = HEADER_DOTS_X + i * HEADER_DOT_GAP - HEADER_DOT_GAP / 2;
        if (header_page_dot_filled(i, hv.displayed)) {
            _fill_dot(cx, HEADER_DOTS_Y, HEADER_DOT_R, COLOR_WHITE);
        } else {
            _fill_dot(cx, HEADER_DOTS_Y, HEADER_DOT_R, COLOR_TEXT_DIM);
            _fill_dot(cx, HEADER_DOTS_Y, HEADER_DOT_R - 2, COLOR_BLACK);
        }
    }

    if (hv.hidden_dot != HDOT_OFF) {
        _fill_dot(HEADER_ALERT_X, HEADER_ALERT_Y, HEADER_ALERT_R,
                  hv.hidden_dot == HDOT_BRIGHT ? COLOR_GAUGE_YELLOW : COLOR_TEXT_DIM);
    }
}

#endif

static void _draw_lines(int16_t cx, int16_t y, uint8_t scale, char (*lines)[WRAP_LINE_CAP], int n) {
    const int line_h = 8 * scale + 2;
    for (int row = 0; row < n; row++)
        TextRenderer::draw_string(cx, y + row * line_h, lines[row], COLOR_TEXT_PRIMARY, true, scale);
}

// Column message: scale 2 over 2 lines when it fits, else scale 1 over 3 (cut after that).
static void _draw_wrapped(int16_t cx, int16_t y, int16_t max_w, const char *text) {
    char lines[WRAP_MAX_LINES][WRAP_LINE_CAP];
    int n = 0;
    if (wrap_text(text, 2, max_w, 2, TextRenderer::string_width, lines, &n)) { _draw_lines(cx, y, 2, lines, n); return; }
    wrap_text(text, 1, max_w, 3, TextRenderer::string_width, lines, &n);
    _draw_lines(cx, y, 1, lines, n);
}

// Focus mode keeps the stock larger centred line; otherwise the message sits
// under the weekly bar (or under the divider with the header strip), at scale 2
// when it fits and scale 1 when not.
static void _notification(const layout_frame_t &f) {
    if (f.focus) {
        const hero_layout_t &h = _geometry(*f.view);
        TextRenderer::clear_region(FOCUS_TEXT_CENTER_X - h.focus_clear_half_w, FOCUS_NOTIF_Y,
                                   2 * h.focus_clear_half_w, h.focus_clear_h);
        if (f.focus_text[0] == '\0') return;
        TextRenderer::draw_string(FOCUS_TEXT_CENTER_X, FOCUS_NOTIF_Y, f.focus_text, COLOR_WHITE, true, 2);
        return;
    }
    const hero_layout_t &h = _geometry(*f.view);
    const char *msg = f.view->notification;
    if (h.divider_y != 0) Panel::fill_rect(0, h.divider_y, SCREEN_WIDTH, 1, COLOR_TEXT_DIM);
    TextRenderer::clear_region(h.msg_clear_x, h.msg_clear_y, h.msg_clear_w, h.msg_clear_h);
    if (msg[0] == '\0') return;
    if (h.msg_wrap_w > 0) { _draw_wrapped(h.msg_x, h.msg_y, h.msg_wrap_w, msg); return; }
    const uint8_t scale = TextRenderer::string_width(msg, 2) <= HERO_MSG_MAX_W ? 2 : 1;
    TextRenderer::draw_string(h.msg_x, h.msg_y, msg, COLOR_TEXT_PRIMARY, true, scale);
}

float HeroLayout::gauge_fill(uint8_t used_pct) { return usage_remaining_pct(used_pct) / 100.0f; }
bool HeroLayout::weekly_shows_reset() { return true; }
bool HeroLayout::ring_cuts_text() { return false; }   // the ring never paints the opening below it
bool HeroLayout::focus_clears_background() { return true; }   // the strip appears and goes

#if HAS_HEADER_STRIP
bool HeroLayout::has_header_strip() { return true; }
int16_t HeroLayout::content_dy(uint8_t account_count) { return header_content_dy(account_count, HEADER_CONTENT_DY); }
#else
bool HeroLayout::has_header_strip() { return false; }
int16_t HeroLayout::content_dy(uint8_t) { return 0; }
#endif

// Full-screen Clawdio logo (320x240, mascot + wordmark on orange).
void HeroLayout::draw_boot_logo(uint16_t *stage) {
    static_assert(CLAWDIO_LOGO_W == SCREEN_WIDTH && CLAWDIO_LOGO_H == SCREEN_HEIGHT,
                  "boot logo must cover the whole screen");
    Panel::begin_write();
    Panel::set_window(0, 0, CLAWDIO_LOGO_W - 1, CLAWDIO_LOGO_H - 1);
    if (stage) {
        // Stage flash rows through the DMA sprite buffer, the same path the
        // mascot takes (colours are known good there; the plain push from flash
        // showed the orange as purple on the Core2 panel).
        const uint32_t rows = (SPRITE_WIDTH * SPRITE_HEIGHT) / CLAWDIO_LOGO_W;
        for (uint32_t y = 0; y < CLAWDIO_LOGO_H; y += rows) {
            uint32_t n = (CLAWDIO_LOGO_H - y < rows) ? (CLAWDIO_LOGO_H - y) : rows;
            memcpy(stage, logo_clawdio_data + y * CLAWDIO_LOGO_W,
                   n * CLAWDIO_LOGO_W * sizeof(uint16_t));
            Panel::push_pixels_dma(stage, n * CLAWDIO_LOGO_W);
            Panel::wait_dma();
        }
    } else {
        Panel::push_pixels(logo_clawdio_data, CLAWDIO_LOGO_W * CLAWDIO_LOGO_H);
    }
    Panel::end_write();
}

void HeroLayout::draw(display_layer_t layer, const layout_frame_t &f) {
    switch (layer) {
        case LAYER_GAUGE:        _gauge(f); break;
        case LAYER_PERCENTAGE:   _percentage(f); break;
        case LAYER_TIMER:        _timer(f); break;
        case LAYER_WEEKLY_BADGE: _weekly(f); break;
#if HAS_HEADER_STRIP
        case LAYER_HEADER:       _header(f); break;
#endif
        case LAYER_NOTIFICATION: _notification(f); break;
        default: break;
    }
}

#endif // HAS_HERO_LAYOUT
