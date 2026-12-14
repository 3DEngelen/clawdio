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
#include "view_model.h"
#include "hero_layout.h"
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
// What the layout draws, as numbers and flags (view_model.h); layouts format them, nothing
// parses text back. Before the first reading it holds the placeholder the baseline renders
// record: used 0 drawn as a number (a deliberate later change, see docs/architecture.md).
static display_view_t _view = {
    { true, 0, 0, USAGE_OK },   // session
    { true, 0, 0, USAGE_OK },   // weekly
    false,                      // stale
    "", "",                     // notification, detail
    { 1, 0, "", HDOT_OFF },     // header snapshot
};
// The level the gauge arc is drawn in: always _view.session.level after update_tokens(). Before the
// first reading the hero gauge is empty (0% left), which has always drawn as 100% used = red
// while the number placeholder reads green; kept as is, the baseline renders must not change.
static usage_level_t _gauge_level = HAS_HERO_LAYOUT ? USAGE_LOW : USAGE_OK;
static bool     _reset_known = false;               // false until the first reading: no countdown drawn
static uint8_t  _wifi_status = 0;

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
#else
static const int16_t _content_dy = 0;
#endif

// --- Private helpers ---

static void _render_background() {
    // Fill screen with black — only done once at boot
    Panel::fill_screen(COLOR_BLACK);
    LOG_DISP("Background rendered");
}

// Everything the Core2 hero layout needs besides the view model (Focus mode, usage visibility,
// gauge fill); the C3 round layout below still reads the same engine state directly.
#if HAS_HERO_LAYOUT
static hero_frame_t _hero_frame() {
    return { &_view, _focus_mode, _focus_text, _usage_visible, _reset_known, _gauge_pct, _gauge_level };
}
#endif

#if !HAS_HERO_LAYOUT
static GaugeRenderer::GaugeSpec _session_spec() {
    return { GAUGE_SESSION_CENTER_X, (int16_t)(GAUGE_SESSION_CENTER_Y + _content_dy),
             GAUGE_SESSION_RADIUS_OUTER, GAUGE_SESSION_RADIUS_INNER,
             GAUGE_SESSION_START_DEG, GAUGE_SESSION_SWEEP_DEG,
             true, false };
}
#endif

static void _render_gauge() {
    if (_focus_mode) return;
#if HAS_HERO_LAYOUT
    HeroLayout::draw(LAYER_GAUGE, _hero_frame());
#else
    GaugeRenderer::render(_session_spec(), _gauge_pct, _gauge_level);
#endif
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
// Core2: the hero layout module draws these layers from the view model.
static void _render_percentage()   { HeroLayout::draw(LAYER_PERCENTAGE, _hero_frame()); }
static void _render_timer()        { HeroLayout::draw(LAYER_TIMER, _hero_frame()); }
static void _render_weekly_badge() { HeroLayout::draw(LAYER_WEEKLY_BADGE, _hero_frame()); }
#else
static void _render_percentage() {
    if (_focus_mode) return;
    // Clear previous text areas. Height (PCT_CLEAR_H) comes from the board layout so this never
    // paints over the mascot's top edge on frames where only this layer
    // (not the mascot) is dirty.
    TextRenderer::clear_region(TEXT_CENTER_X - 60, USAGE_TEXT_Y + _content_dy, 120, PCT_CLEAR_H);
    if (!_usage_visible) return;

    TextRenderer::draw_string(TEXT_CENTER_X, USAGE_TEXT_Y + _content_dy, "5H USAGE", COLOR_TEXT_DIM, true, 1);

    // The level is the same one the arc uses (computed once in update_tokens()), so the
    // number, the arc and the mascot's mood agree.
    const uint16_t color = GaugeRenderer::level_color(_view.session.level);

    // Draw text
    char pct[16];
    usage_format_pct(pct, sizeof(pct), _view.session.used_pct, _view.stale);
    TextRenderer::draw_string(TEXT_CENTER_X, PCT_TEXT_Y + _content_dy, pct, color, true, 4);

    // Draw Used
    TextRenderer::draw_string(TEXT_CENTER_X, USED_TEXT_Y + _content_dy, I18n::tr(S_USED), COLOR_TEXT_PRIMARY, true, 1);
}

static void _render_timer() {
    if (_focus_mode || !_reset_known) return;
    
    TextRenderer::clear_region(TEXT_CENTER_X - TIMER_CLEAR_W / 2, TIMER_TEXT_Y + _content_dy, TIMER_CLEAR_W, 10);

    char full_text[64];
    char when[24];
    usage_format_reset(when, sizeof(when), _view.session.reset_sec / 60);
    snprintf(full_text, sizeof(full_text), "Reset: %s", when);
    TextRenderer::draw_string(TEXT_CENTER_X, TIMER_TEXT_Y + _content_dy, full_text, COLOR_TEXT_PRIMARY, true, 1);
}

static void _render_weekly_badge() {
    if (_focus_mode) return;

    TextRenderer::clear_region(WEEKLY_BADGE_X - 45, WEEKLY_BADGE_Y, 90, 9);

    // Same level as the primary number, kept at scale 1 with a dim base color so it
    // never competes with it.
    const uint16_t color = _view.weekly.level == USAGE_OK ? COLOR_TEXT_DIM : GaugeRenderer::level_color(_view.weekly.level);

    char pct[16], text[24];
    usage_format_pct(pct, sizeof(pct), _view.weekly.used_pct, false);
    snprintf(text, sizeof(text), "7D %s", pct);
    TextRenderer::draw_string(WEEKLY_BADGE_X, WEEKLY_BADGE_Y, text, color, true, 1);
}

#endif

#if HAS_HEADER_STRIP
static void _render_header() { HeroLayout::draw(LAYER_HEADER, _hero_frame()); }

// Follow the account model: a change in count or displayed account re-lays
// out and clears the whole screen (no leftovers from the other account);
// label and pulse changes only repaint the strip. Display task only.
static void _sync_header() {
    // The one place the Accounts lock is taken for the strip: copy into the view model
    // here (display task, from update()); the layout only reads the snapshot.
    header_view_t &hv = _view.header;
    uint8_t count, disp;
    char label[ACCOUNT_LABEL_LEN + 1];
    bool attention;
    {
        Accounts::Guard guard;  // slot labels are rewritten by the poll task
        count = Accounts::count();
        disp  = Accounts::displayed();
        header_label(label, sizeof(label), Accounts::slot(disp).label, disp);
        attention = Accounts::hidden_needs_attention();
    }
    if (count != hv.account_count || disp != hv.displayed) {
        hv.account_count = count;
        hv.displayed = disp;
        _content_dy = header_content_dy(count, HEADER_CONTENT_DY);
        DisplayEngine::mark_dirty(LAYER_BACKGROUND);
    }

    if (strcmp(label, hv.label) != 0) {
        memcpy(hv.label, label, sizeof(hv.label));
        DisplayEngine::mark_dirty(LAYER_HEADER);
    }

    const header_dot_t dot = header_hidden_dot(attention, millis());
    if (dot != hv.hidden_dot) {
        hv.hidden_dot = dot;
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
static void _render_notification() { HeroLayout::draw(LAYER_NOTIFICATION, _hero_frame()); }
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
    const char* text = _focus_mode ? _focus_text : _view.notification;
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

    const usage_level_t session_level = usage_level(tokens.session_pct, tokens.warning_pct, tokens.low_pct);
    const usage_level_t weekly_level  = usage_level(tokens.weekly_pct,  tokens.warning_pct, tokens.low_pct);
    _view.session.level = session_level;
    if (session_level != _gauge_level) {
        _gauge_level = session_level;
        mark_dirty(LAYER_GAUGE);
    }

    if (tokens.session_pct != _view.session.used_pct || tokens.stale != _view.stale) {
        _view.session.used_pct = tokens.session_pct;
        mark_dirty(LAYER_PERCENTAGE);
    }

    if (!_reset_known || tokens.session_reset_min * 60u != _view.session.reset_sec) {
        _reset_known = true;
        _view.session.reset_sec = tokens.session_reset_min * 60u;
        mark_dirty(LAYER_TIMER);
    }

#if HAS_HERO_LAYOUT
    // The weekly bar shows the percentage, the stale mark and the reset time.
    if (tokens.weekly_pct != _view.weekly.used_pct || tokens.stale != _view.stale ||
        tokens.weekly_reset_min * 60u != _view.weekly.reset_sec || weekly_level != _view.weekly.level) {
        _view.weekly.used_pct = tokens.weekly_pct;
        _view.weekly.reset_sec = tokens.weekly_reset_min * 60u;
        _view.weekly.level = weekly_level;
        mark_dirty(LAYER_WEEKLY_BADGE);
    }
#else
    if (tokens.weekly_pct != _view.weekly.used_pct || weekly_level != _view.weekly.level) {
        _view.weekly.used_pct = tokens.weekly_pct;
        _view.weekly.level = weekly_level;
        mark_dirty(LAYER_WEEKLY_BADGE);
    }
#endif
    _view.stale = tokens.stale;
}

void DisplayEngine::update_gauge(float percentage) {
    if (percentage != _gauge_pct) {
        _gauge_pct = percentage;
        mark_dirty(LAYER_GAUGE);
    }
}

void DisplayEngine::update_wifi_icon(uint8_t status) {
    if (status != _wifi_status) {
        _wifi_status = status;
        mark_dirty(LAYER_WIFI_ICON);
    }
}

void DisplayEngine::update_notification(const char *text) {
    if (strcmp(_view.notification, text) != 0) {
        strncpy(_view.notification, text, sizeof(_view.notification) - 1);
        _view.notification[sizeof(_view.notification) - 1] = '\0';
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
