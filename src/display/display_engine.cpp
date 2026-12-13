#include "display_engine.h"
#include "../i18n/i18n.h"
#include "panel.h"
#include "gauge_renderer.h"
#include "text_renderer.h"
#include "icons.h"
#include "../config/config.h"
#include "../utils/debug.h"
#include "../utils/sprite_alloc.h"
#if HAS_CLAWDIO_BOOT_LOGO
#include "logo_clawdio.h"   // generated per board into assets/generated/core2/
#else
#include "../sprites/logo_anthrive.h"
#endif
#include "../state/app_state.h"
#include "usage_view.h"
#if HAS_HEADER_STRIP
#include "header_strip.h"
#include "../state/accounts.h"
#endif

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
#if !HAS_HERO_LAYOUT
static char     _weekly_badge_text[16] = "7D 0%";
#endif
static uint8_t  _weekly_pct_cached = 0;
#if HAS_HERO_LAYOUT
static uint32_t _weekly_reset_min = 0;
static bool     _weekly_stale = false;
#endif

// Backlight control
static uint8_t _target_brightness = 255;
static uint8_t _current_brightness = 255;

// Focus Mode state
static bool _focus_mode = false;
static char _focus_text[32] = {0};

// Usage (percentage/"Used") block visibility — independent of focus mode.
static bool _usage_visible = true;

// Vertical shift of mascot/gauges/texts while the header strip shows. Stays 0
// on boards without a strip, so the compiler drops it there.
#if HAS_HEADER_STRIP
static int16_t _content_dy = 0;
static uint8_t     _hdr_count = 1;
static uint8_t      _hdr_disp = 0;
static char         _hdr_label[ACCOUNT_LABEL_LEN + 1] = "";
static header_dot_t _hdr_dot = HDOT_OFF;
#else
static const int16_t _content_dy = 0;
#endif

// --- Private helpers ---

static void _render_background() {
    // Fill screen with black — only done once at boot
    Panel::fill_screen(COLOR_BLACK);
    LOG_DISP("Background rendered");
}

#if HAS_HERO_LAYOUT
// Vertical positions of the hero layout for the current case, taken from board_layout.h.
struct hero_layout_t {
    int16_t arc_cy, pct_y, left_y, label_y, reset_y, timer_clear_y, timer_clear_h;
    int16_t week_label_x, week_label_y, week_reset_x, week_reset_y;
    uint8_t week_label_scale;
    bool    week_reset_right;
    int16_t bar_x, bar_y, bar_w, bar_h;
    int16_t week_clear_x, week_clear_y, week_clear_w, week_clear_h;
    int16_t msg_y, msg_clear_y, msg_clear_h, divider_y;
    int16_t msg_x, msg_clear_x, msg_clear_w;
    int16_t msg_wrap_w;   // 0 = one centred line, else word-wrap to this width
};

static const hero_layout_t HERO_ONE = {
    HERO_ARC_CY, HERO_PCT_Y, HERO_LEFT_Y, HERO_LABEL_Y, HERO_RESET_Y, HERO_TIMER_CLEAR_Y, HERO_TIMER_CLEAR_H,
    HERO_WEEK_LABEL_X, HERO_WEEK_LABEL_Y, HERO_WEEK_RESET_X, HERO_WEEK_RESET_Y,
    HERO_WEEK_LABEL_SCALE, HERO_WEEK_RESET_RIGHT != 0,
    HERO_BAR_X, HERO_BAR_Y, HERO_BAR_W, HERO_BAR_H,
    HERO_WEEK_CLEAR_X, HERO_WEEK_CLEAR_Y, HERO_WEEK_CLEAR_W, HERO_WEEK_CLEAR_H,
    HERO_MSG_Y, HERO_MSG_CLEAR_Y, HERO_MSG_CLEAR_H, HERO_DIVIDER_Y,
    HERO_MSG_CENTER_X, 0, SCREEN_WIDTH, 0,
};

#if HAS_HEADER_STRIP
static const hero_layout_t HERO_STRIP = {
    HERO_STRIP_ARC_CY, HERO_STRIP_PCT_Y, HERO_STRIP_LEFT_Y, HERO_STRIP_LABEL_Y, HERO_STRIP_RESET_Y,
    HERO_STRIP_TIMER_CLEAR_Y, HERO_STRIP_TIMER_CLEAR_H,
    HERO_STRIP_WEEK_LABEL_X, HERO_STRIP_WEEK_LABEL_Y, HERO_STRIP_WEEK_RESET_X, HERO_STRIP_WEEK_RESET_Y,
    HERO_STRIP_WEEK_LABEL_SCALE, HERO_STRIP_WEEK_RESET_RIGHT != 0,
    HERO_STRIP_BAR_X, HERO_STRIP_BAR_Y, HERO_STRIP_BAR_W, HERO_STRIP_BAR_H,
    HERO_STRIP_WEEK_CLEAR_X, HERO_STRIP_WEEK_CLEAR_Y, HERO_STRIP_WEEK_CLEAR_W, HERO_STRIP_WEEK_CLEAR_H,
    HERO_STRIP_MSG_Y, HERO_STRIP_MSG_CLEAR_Y, HERO_STRIP_MSG_CLEAR_H, HERO_STRIP_DIVIDER_Y,
    HERO_STRIP_MSG_X, HERO_STRIP_MSG_CLEAR_X, HERO_STRIP_MSG_CLEAR_W, HERO_STRIP_MSG_W,
};
static const hero_layout_t &_hero() { return _content_dy != 0 ? HERO_STRIP : HERO_ONE; }
#else
static const hero_layout_t &_hero() { return HERO_ONE; }
#endif
#endif

static GaugeRenderer::GaugeSpec _session_spec() {
#if HAS_HERO_LAYOUT
    // The arc shows what is left, coloured by what is used.
    return { GAUGE_SESSION_CENTER_X, _hero().arc_cy,
             GAUGE_SESSION_RADIUS_OUTER, GAUGE_SESSION_RADIUS_INNER,
             GAUGE_SESSION_START_DEG, GAUGE_SESSION_SWEEP_DEG,
             true, true };
#else
    return { GAUGE_SESSION_CENTER_X, (int16_t)(GAUGE_SESSION_CENTER_Y + _content_dy),
             GAUGE_SESSION_RADIUS_OUTER, GAUGE_SESSION_RADIUS_INNER,
             GAUGE_SESSION_START_DEG, GAUGE_SESSION_SWEEP_DEG,
             true, false };
#endif
}

static void _render_gauge() {
    if (_focus_mode) return;
    GaugeRenderer::render(_session_spec(), _gauge_pct);
}

static void _render_mascot() {
    if (!_sprite_ready || !_sprite_front) return;

    // Focus mode centres the mascot (FOCUS_SPRITE_X/Y); otherwise it sits
    // below the header strip when that shows.
    int16_t x_pos = _focus_mode ? FOCUS_SPRITE_X : SPRITE_X;
    int16_t y_pos = _focus_mode ? FOCUS_SPRITE_Y : SPRITE_Y + _content_dy;

    // Blit front buffer to display
    Panel::begin_write();
    Panel::set_window(x_pos, y_pos,
                       x_pos + SPRITE_WIDTH - 1,
                       y_pos + SPRITE_HEIGHT - 1);
    Panel::push_pixels_dma(_sprite_front, SPRITE_WIDTH * SPRITE_HEIGHT);
    Panel::end_write();
}

#if HAS_HERO_LAYOUT
// Hero layout: percentages and bars show what is LEFT; colours follow what is
// USED (see usage_view.h). Texts are positioned per case: one account (full
// screen) or with the header strip (weekly limit moves into the right column).
static uint16_t _usage_color(int used_pct) {
    switch (usage_level(used_pct, g_app_data.tokens.warning_pct, g_app_data.tokens.low_pct)) {
        case USAGE_LOW:  return COLOR_GAUGE_RED;
        case USAGE_WARN: return COLOR_GAUGE_YELLOW;
        default:         return COLOR_GAUGE_GREEN;
    }
}

// Draw text with its right edge at x (the font renderer only left-aligns or centres).
static void _draw_right(int16_t x, int16_t y, const char *s, uint16_t color, uint8_t scale) {
    TextRenderer::draw_string(x - (int16_t)TextRenderer::string_width(s, scale), y, s, color, false, scale);
}

static void _render_percentage() {
    if (_focus_mode) return;
    const hero_layout_t &h = _hero();
    // Clear rect sits inside the ring (HERO_PCT_CLEAR_W), above the mascot's right edge.
    TextRenderer::clear_region(GAUGE_SESSION_CENTER_X - HERO_PCT_CLEAR_W / 2, h.pct_y - 4,
                               HERO_PCT_CLEAR_W, HERO_PCT_CLEAR_H);
    if (!_usage_visible) return;

    // _pct_text holds the USED share ("~" prefix when stale).
    const bool stale = _pct_text[0] == '~';
    const int used = atoi(stale ? _pct_text + 1 : _pct_text);
    char buf[16];
    snprintf(buf, sizeof(buf), "%s%d%%", stale ? "~" : "", usage_remaining_pct(used));
    uint8_t scale = 4;
    while (scale > 1 && TextRenderer::string_width(buf, scale) > HERO_PCT_MAX_W) scale--;
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.pct_y, buf, _usage_color(used), true, scale);
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.left_y, I18n::tr(S_LEFT), COLOR_TEXT_PRIMARY, true, 2);
}

static void _render_timer() {
    if (_focus_mode) return;
    const hero_layout_t &h = _hero();
    TextRenderer::clear_region(HERO_TIMER_CLEAR_X, h.timer_clear_y, HERO_TIMER_CLEAR_W, h.timer_clear_h);
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.label_y, I18n::tr(S_SESSION_5H), COLOR_TEXT_SECONDARY, true, 1);
    if (_timer_text[0] == '\0') return;
    char full_text[64];
    snprintf(full_text, sizeof(full_text), "%s %s", I18n::tr(S_RESET_IN), _timer_text);
    TextRenderer::draw_string(GAUGE_SESSION_CENTER_X, h.reset_y, full_text, COLOR_TEXT_PRIMARY, true, 2);
}

// Weekly limit: "WEEK NN% left" + reset time + a bar filled with what is left.
static void _render_weekly_badge() {
    if (_focus_mode) return;
    const hero_layout_t &h = _hero();
    TextRenderer::clear_region(h.week_clear_x, h.week_clear_y, h.week_clear_w, h.week_clear_h);

    const uint16_t color = _usage_color(_weekly_pct_cached);
    const int remaining = usage_remaining_pct(_weekly_pct_cached);
    char text[48];
    snprintf(text, sizeof(text), "%s %s%d%% %s", I18n::tr(S_WEEK), _weekly_stale ? "~" : "", remaining, I18n::tr(S_LEFT));
    TextRenderer::draw_string(h.week_label_x, h.week_label_y, text, color, false, h.week_label_scale);

    char when[24];
    usage_format_reset(when, sizeof(when), _weekly_reset_min);
    snprintf(text, sizeof(text), "%s %s", I18n::tr(S_RESET_IN), when);
    if (h.week_reset_right) _draw_right(h.week_reset_x, h.week_reset_y, text, COLOR_TEXT_PRIMARY, h.week_label_scale);
    else TextRenderer::draw_string(h.week_reset_x, h.week_reset_y, text, COLOR_TEXT_PRIMARY, false, h.week_label_scale);

    const int fill = usage_bar_fill_px(h.bar_w, remaining);
    if (fill > 0) Panel::fill_rect(h.bar_x, h.bar_y, fill, h.bar_h, color);
    if (fill < h.bar_w) Panel::fill_rect(h.bar_x + fill, h.bar_y, h.bar_w - fill, h.bar_h, COLOR_GAUGE_BG);
}
#else
static void _render_percentage() {
    if (_focus_mode) return;
    // Clear previous text areas. Height (PCT_CLEAR_H) comes from the board layout so this never
    // paints over the mascot's top edge on frames where only this layer
    // (not the mascot) is dirty.
    TextRenderer::clear_region(TEXT_CENTER_X - 60, USAGE_TEXT_Y + _content_dy, 120, PCT_CLEAR_H);
    if (!_usage_visible) return;

    TextRenderer::draw_string(TEXT_CENTER_X, USAGE_TEXT_Y + _content_dy, "5H USAGE", COLOR_TEXT_DIM, true, 1);

    // Choose color based on percentage string (very basic parsing)
    // Same thresholds as GaugeRenderer::get_color() and the SAD/LOW_TOKENS
    // state transitions, so the number, the arc, and the mascot's mood agree.
    uint16_t color = COLOR_GAUGE_GREEN;
    int val = atoi(_pct_text[0] == '~' ? _pct_text + 1 : _pct_text);
    if (val >= g_app_data.tokens.low_pct) color = COLOR_GAUGE_RED;
    else if (val >= g_app_data.tokens.warning_pct) color = COLOR_GAUGE_YELLOW;
    
    // Draw text
    TextRenderer::draw_string(TEXT_CENTER_X, PCT_TEXT_Y + _content_dy, _pct_text, color, true, 4);

    // Draw Used
    TextRenderer::draw_string(TEXT_CENTER_X, USED_TEXT_Y + _content_dy, I18n::tr(S_USED), COLOR_TEXT_PRIMARY, true, 1);
}

static void _render_timer() {
    if (_focus_mode || _timer_text[0] == '\0') return;
    
    TextRenderer::clear_region(TEXT_CENTER_X - TIMER_CLEAR_W / 2, TIMER_TEXT_Y + _content_dy, TIMER_CLEAR_W, 10);

    char full_text[64];
    snprintf(full_text, sizeof(full_text), "Reset: %s", _timer_text);
    TextRenderer::draw_string(TEXT_CENTER_X, TIMER_TEXT_Y + _content_dy, full_text, COLOR_TEXT_PRIMARY, true, 1);
}

static void _render_weekly_badge() {
    if (_focus_mode) return;

    TextRenderer::clear_region(WEEKLY_BADGE_X - 45, WEEKLY_BADGE_Y, 90, 9);

    // Same thresholds as _render_percentage()/GaugeRenderer::get_color(), kept
    // at scale 1 with a dim base color so it never competes with the primary number.
    uint16_t color = COLOR_TEXT_DIM;
    if (_weekly_pct_cached >= g_app_data.tokens.low_pct) color = COLOR_GAUGE_RED;
    else if (_weekly_pct_cached >= g_app_data.tokens.warning_pct) color = COLOR_GAUGE_YELLOW;

    TextRenderer::draw_string(WEEKLY_BADGE_X, WEEKLY_BADGE_Y, _weekly_badge_text, color, true, 1);
}

#endif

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
static void _render_header() {
    if (_focus_mode || !header_strip_active(_hdr_count)) return;

    Panel::fill_rect(HEADER_CLEAR_X, 0, SCREEN_WIDTH - HEADER_CLEAR_X, HEADER_STRIP_H, COLOR_BLACK);
    TextRenderer::draw_string(HEADER_LABEL_X, HEADER_LABEL_Y, _hdr_label, COLOR_WHITE, true, HEADER_LABEL_SCALE);

    for (uint8_t i = 0; i < ACCOUNT_MAX; i++) {
        int16_t cx = HEADER_DOTS_X + i * HEADER_DOT_GAP - HEADER_DOT_GAP / 2;
        if (header_page_dot_filled(i, _hdr_disp)) {
            _fill_dot(cx, HEADER_DOTS_Y, HEADER_DOT_R, COLOR_WHITE);
        } else {
            _fill_dot(cx, HEADER_DOTS_Y, HEADER_DOT_R, COLOR_TEXT_DIM);
            _fill_dot(cx, HEADER_DOTS_Y, HEADER_DOT_R - 2, COLOR_BLACK);
        }
    }

    if (_hdr_dot != HDOT_OFF) {
        _fill_dot(HEADER_ALERT_X, HEADER_ALERT_Y, HEADER_ALERT_R,
                  _hdr_dot == HDOT_BRIGHT ? COLOR_GAUGE_YELLOW : COLOR_TEXT_DIM);
    }
}

// Follow the account model: a change in count or displayed account re-lays
// out and clears the whole screen (no leftovers from the other account);
// label and pulse changes only repaint the strip. Display task only.
static void _sync_header() {
    Accounts::Guard guard;  // slot labels are rewritten by the poll task
    const uint8_t count = Accounts::count();
    const uint8_t disp  = Accounts::displayed();
    if (count != _hdr_count || disp != _hdr_disp) {
        _hdr_count = count;
        _hdr_disp = disp;
        _content_dy = header_content_dy(count, HEADER_CONTENT_DY);
        DisplayEngine::mark_dirty(LAYER_BACKGROUND);
    }

    char label[ACCOUNT_LABEL_LEN + 1];
    header_label(label, sizeof(label), Accounts::slot(disp).label, disp);
    if (strcmp(label, _hdr_label) != 0) {
        memcpy(_hdr_label, label, sizeof(_hdr_label));
        DisplayEngine::mark_dirty(LAYER_HEADER);
    }

    const header_dot_t dot = header_hidden_dot(Accounts::hidden_needs_attention(), millis());
    if (dot != _hdr_dot) {
        _hdr_dot = dot;
        DisplayEngine::mark_dirty(LAYER_HEADER);
    }
}
#endif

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

#if HAS_HERO_LAYOUT
// Word-wrap `text` into centred lines of at most max_w px. Returns true when
// all of it fitted in max_lines; draws only when `draw` is set.
static bool _wrap_text(int16_t cx, int16_t y, int16_t max_w, const char *text,
                       uint8_t scale, int max_lines, bool draw) {
    const int line_h = 8 * scale + 2;
    char line[48];
    const char *p = text;
    for (int row = 0; row < max_lines && *p; row++) {
        size_t len = 0;
        line[0] = '\0';
        while (*p) {
            const char *end = p;
            while (*end && *end != ' ') end++;
            size_t wlen = (size_t)(end - p);
            if (len + (len ? 1 : 0) + wlen >= sizeof(line)) { if (len) break; wlen = sizeof(line) - 1; }
            char cand[48];
            memcpy(cand, line, len);
            size_t n = len;
            if (len) cand[n++] = ' ';
            memcpy(cand + n, p, wlen);
            cand[n + wlen] = '\0';
            if (len && TextRenderer::string_width(cand, scale) > (uint16_t)max_w) break;
            memcpy(line, cand, n + wlen + 1);
            len = n + wlen;
            p = end;
            while (*p == ' ') p++;
        }
        if (draw) TextRenderer::draw_string(cx, y + row * line_h, line, COLOR_TEXT_PRIMARY, true, scale);
    }
    return *p == '\0';
}

// Column message: scale 2 over 2 lines when it fits, else scale 1 over 3 (cut after that).
static void _draw_wrapped(int16_t cx, int16_t y, int16_t max_w, const char *text) {
    if (_wrap_text(cx, y, max_w, text, 2, 2, false)) _wrap_text(cx, y, max_w, text, 2, 2, true);
    else _wrap_text(cx, y, max_w, text, 1, 3, true);
}

// Focus mode keeps the stock larger centred line; otherwise the message sits
// under the weekly bar (or under the divider with the header strip), at scale 2
// when it fits and scale 1 when not.
static void _render_notification() {
    if (_focus_mode) {
        TextRenderer::clear_region(FOCUS_TEXT_CENTER_X - 100, FOCUS_NOTIF_Y, 200, 20);
        if (_focus_text[0] == '\0') return;
        TextRenderer::draw_string(FOCUS_TEXT_CENTER_X, FOCUS_NOTIF_Y, _focus_text, COLOR_WHITE, true, 2);
        return;
    }
    const hero_layout_t &h = _hero();
    if (h.divider_y != 0) Panel::fill_rect(0, h.divider_y, SCREEN_WIDTH, 1, COLOR_TEXT_DIM);
    TextRenderer::clear_region(h.msg_clear_x, h.msg_clear_y, h.msg_clear_w, h.msg_clear_h);
    if (_notification_text[0] == '\0') return;
    if (h.msg_wrap_w > 0) { _draw_wrapped(h.msg_x, h.msg_y, h.msg_wrap_w, _notification_text); return; }
    const uint8_t scale = TextRenderer::string_width(_notification_text, 2) <= HERO_MSG_MAX_W ? 2 : 1;
    TextRenderer::draw_string(h.msg_x, h.msg_y, _notification_text, COLOR_TEXT_PRIMARY, true, scale);
}
#else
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

    const int16_t cx = _focus_mode ? FOCUS_TEXT_CENTER_X : TEXT_CENTER_X;
    int16_t clear_x = cx - 100;
    int16_t clear_w = 200;
    TextRenderer::clear_region(clear_x, y_pos, clear_w, clear_h);
    const char* text = _focus_mode ? _focus_text : _notification_text;
    if (text[0] == '\0') return;

    TextRenderer::draw_string(cx, y_pos, text, _focus_mode ? COLOR_WHITE : COLOR_TEXT_PRIMARY, true, _focus_mode ? 2 : 1);
}
#endif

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
    
#if HAS_CLAWDIO_BOOT_LOGO
    // Full-screen Clawdio logo (320x240, mascot + wordmark on orange).
    static_assert(CLAWDIO_LOGO_W == SCREEN_WIDTH && CLAWDIO_LOGO_H == SCREEN_HEIGHT,
                  "boot logo must cover the whole screen");
    Panel::begin_write();
    Panel::set_window(0, 0, CLAWDIO_LOGO_W - 1, CLAWDIO_LOGO_H - 1);
    if (_sprite_front) {
        // Stage flash rows through the DMA sprite buffer, the same path the
        // mascot takes (colours are known good there; the plain push from flash
        // showed the orange as purple on the Core2 panel).
        const uint32_t rows = (SPRITE_WIDTH * SPRITE_HEIGHT) / CLAWDIO_LOGO_W;
        for (uint32_t y = 0; y < CLAWDIO_LOGO_H; y += rows) {
            uint32_t n = (CLAWDIO_LOGO_H - y < rows) ? (CLAWDIO_LOGO_H - y) : rows;
            memcpy(_sprite_front, logo_clawdio_data + y * CLAWDIO_LOGO_W,
                   n * CLAWDIO_LOGO_W * sizeof(uint16_t));
            Panel::push_pixels_dma(_sprite_front, n * CLAWDIO_LOGO_W);
            Panel::wait_dma();
        }
    } else {
        Panel::push_pixels(logo_clawdio_data, CLAWDIO_LOGO_W * CLAWDIO_LOGO_H);
    }
    Panel::end_write();
#else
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
#endif
    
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

#if HAS_HEADER_STRIP
    if (_dirty[LAYER_HEADER]) {
        _render_header();
        _dirty[LAYER_HEADER] = false;
    }
#endif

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
#if HAS_HEADER_STRIP
    _sync_header();
#endif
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
#if HAS_HERO_LAYOUT
    update_gauge(usage_remaining_pct(tokens.session_pct) / 100.0f);   // the arc shows what is left
#else
    update_gauge(tokens.session_pct / 100.0f);
#endif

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

#if HAS_HERO_LAYOUT
    // The weekly bar shows the percentage, the stale mark and the reset time.
    if (tokens.weekly_pct != _weekly_pct_cached || tokens.stale != _weekly_stale ||
        tokens.weekly_reset_min != _weekly_reset_min) {
        _weekly_pct_cached = tokens.weekly_pct;
        _weekly_stale = tokens.stale;
        _weekly_reset_min = tokens.weekly_reset_min;
        mark_dirty(LAYER_WEEKLY_BADGE);
    }
#else
    char weekly_buf[16];
    snprintf(weekly_buf, sizeof(weekly_buf), "7D %u%%", (unsigned)tokens.weekly_pct);
    if (strcmp(_weekly_badge_text, weekly_buf) != 0) {
        strncpy(_weekly_badge_text, weekly_buf, sizeof(_weekly_badge_text) - 1);
        _weekly_badge_text[sizeof(_weekly_badge_text) - 1] = '\0';
        _weekly_pct_cached = tokens.weekly_pct;
        mark_dirty(LAYER_WEEKLY_BADGE);
    }
#endif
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
        // The mascot moves horizontally (and the strip appears/disappears) on
        // boards whose focus layout differs: clear so nothing is left behind.
#if HAS_HEADER_STRIP
        mark_dirty(LAYER_BACKGROUND);
#else
        if (FOCUS_SPRITE_X != SPRITE_X) mark_dirty(LAYER_BACKGROUND);
#endif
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
