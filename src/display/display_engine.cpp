#include "display_engine.h"
#include "../i18n/i18n.h"
#include "panel.h"
#include "gauge_renderer.h"
#include "text_renderer.h"
#include "icons.h"
#include "../config/config.h"
#include "../utils/debug.h"
#include "../utils/sprite_alloc.h"
#include "../state/app_state.h"
#include "usage_view.h"
#include "view_model.h"
#include "hero_layout.h"
#include "round_layout.h"
#include "header_strip.h"

// The layout module of this Board, named by BOARD_LAYOUT in its board_layout.h. Every layout
// has the same interface, so nothing below knows which Board it is compiled for.
namespace Layout = BOARD_LAYOUT;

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
static void update_gauge(float percentage);
static void update_notification(const char *text);
static void set_focus_mode(bool enable, const char *status_text);
static void set_gauge_mode(uint8_t mode);

static float    _gauge_pct = 0.0f;
// What the layout draws, as numbers and flags (view_model.h); layouts format them, nothing
// parses text back. Before the first reading it is Unknown usage (known == false), drawn as "--".
static display_view_t _view = display_view_initial();
// The level the gauge arc is drawn in: always _view.session.level after _apply_usage().
static usage_level_t _gauge_level = USAGE_OK;
static uint8_t  _wifi_status = 0;
static uint8_t  _seen_gauge_seq = 0;                // the snapshot's gauge mode requests already applied

// Backlight control
static uint8_t _target_brightness = 255;
static uint8_t _current_brightness = 255;

// Focus Mode state
static bool _focus_mode = false;
static char _focus_text[32] = {0};

// Usage (percentage/"Used") block visibility — independent of focus mode.
static bool _usage_visible = true;

// Vertical shift of mascot/gauges/texts while the header strip shows. Stays 0
// for layouts without a strip.
static int16_t _content_dy = 0;

// --- Private helpers ---

static void _render_background() {
    // Fill screen with black — only done once at boot
    Panel::fill_screen(COLOR_BLACK);
    LOG_DISP("Background rendered");
}

// Everything the layout needs besides the view model (Focus mode, usage visibility, gauge fill).
static layout_frame_t _frame() {
    return { &_view, _focus_mode, _focus_text, _usage_visible, _gauge_pct, _gauge_level };
}

static void _render_gauge() { Layout::draw(LAYER_GAUGE, _frame()); }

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

static void _render_percentage()   { Layout::draw(LAYER_PERCENTAGE, _frame()); }
static void _render_timer()        { Layout::draw(LAYER_TIMER, _frame()); }
static void _render_weekly_badge() { Layout::draw(LAYER_WEEKLY_BADGE, _frame()); }
static void _render_header()       { Layout::draw(LAYER_HEADER, _frame()); }

// Follow the account model from the snapshot: a change in count or displayed account re-lays
// out and clears the whole screen (no leftovers from the other account); label and pulse changes
// only repaint the strip. Does nothing for a layout without a strip. The snapshot was filled by
// the state machine (under the Accounts lock, in the logic task): the display task takes no lock.
static bool _attention = false;   // the other Account needs attention: the dot pulses while it does

static void _sync_header_from(const header_view_t &sv) {
    if (!Layout::has_header_strip()) return;
    header_view_t &hv = _view.header;
    _attention = sv.hidden_attention;
    if (sv.account_count != hv.account_count || sv.displayed != hv.displayed) {
        hv.account_count = sv.account_count;
        hv.displayed = sv.displayed;
        _content_dy = Layout::content_dy(sv.account_count);
        DisplayEngine::mark_dirty(LAYER_BACKGROUND);
    }

    if (strcmp(sv.label, hv.label) != 0) {
        memcpy(hv.label, sv.label, sizeof(hv.label));
        DisplayEngine::mark_dirty(LAYER_HEADER);
    }
}

// The pulse follows the clock, so it is recomputed every frame (display task, from update()).
static void _sync_header_dot() {
    if (!Layout::has_header_strip()) return;
    header_view_t &hv = _view.header;
    const header_dot_t dot = header_hidden_dot(_attention, millis());
    if (dot != hv.hidden_dot) {
        hv.hidden_dot = dot;
        DisplayEngine::mark_dirty(LAYER_HEADER);
    }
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

static void _render_notification() { Layout::draw(LAYER_NOTIFICATION, _frame()); }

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
    
    // The layout draws its Board's logo; the fade and hold are ours.
    Layout::draw_boot_logo(_sprite_front);
    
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
        // The ring repaints its black gap too, and the gap reaches into the timer rows (Core2
        // "SESSION 5H" label), the C3 weekly badge and the ends of a long C3 notification:
        // draw those again after every gauge redraw or the ring cuts them.
        if (Layout::ring_cuts_text()) _dirty[LAYER_TIMER] = _dirty[LAYER_WEEKLY_BADGE] = _dirty[LAYER_NOTIFICATION] = true;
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

    if (_dirty[LAYER_HEADER]) {
        _render_header();
        _dirty[LAYER_HEADER] = false;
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
    _sync_header_dot();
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

static void set_gauge_mode(uint8_t mode) {
    GaugeRenderer::set_mode((GaugeRenderer::gauge_mode_t)mode);
    DisplayEngine::mark_dirty(LAYER_GAUGE);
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

// The usage numbers of a snapshot (levels already computed by the state machine from the same
// thresholds the engine used to apply itself).
static void _apply_usage(const display_view_t &v) {
    // Unknown usage (ADR 0004) is its own state, not a number: the layouts read known.
    const bool session_known_changed = v.session.known != _view.session.known;
    const bool weekly_known_changed  = v.weekly.known != _view.weekly.known;
    _view.session.known = v.session.known;
    _view.weekly.known  = v.weekly.known;
    if (session_known_changed) {
        DisplayEngine::mark_dirty(LAYER_GAUGE);
        DisplayEngine::mark_dirty(LAYER_TIMER);
    }

    update_gauge(Layout::gauge_fill(v.session.used_pct));

    const usage_level_t session_level = v.session.level;
    const usage_level_t weekly_level  = v.weekly.level;
    _view.session.level = session_level;
    if (session_level != _gauge_level) {
        _gauge_level = session_level;
        DisplayEngine::mark_dirty(LAYER_GAUGE);
    }

    if (session_known_changed || v.session.used_pct != _view.session.used_pct || v.stale != _view.stale) {
        _view.session.used_pct = v.session.used_pct;
        DisplayEngine::mark_dirty(LAYER_PERCENTAGE);
    }

    if (v.session.reset_sec != _view.session.reset_sec) {
        _view.session.reset_sec = v.session.reset_sec;
        DisplayEngine::mark_dirty(LAYER_TIMER);
    }

    // Some layouts' weekly readout also shows the stale mark and the reset time.
    if (weekly_known_changed || v.weekly.used_pct != _view.weekly.used_pct || weekly_level != _view.weekly.level ||
        (Layout::weekly_shows_reset() &&
         (v.stale != _view.stale || v.weekly.reset_sec != _view.weekly.reset_sec))) {
        _view.weekly.used_pct = v.weekly.used_pct;
        _view.weekly.reset_sec = v.weekly.reset_sec;
        _view.weekly.level = weekly_level;
        DisplayEngine::mark_dirty(LAYER_WEEKLY_BADGE);
    }
    _view.stale = v.stale;
}

static void update_gauge(float percentage) {
    if (percentage != _gauge_pct) {
        _gauge_pct = percentage;
        DisplayEngine::mark_dirty(LAYER_GAUGE);
    }
}

static void update_wifi_icon(uint8_t status) {
    if (status != _wifi_status) {
        _wifi_status = status;
        DisplayEngine::mark_dirty(LAYER_WIFI_ICON);
    }
}

static void update_notification(const char *text) {
    if (strcmp(_view.notification, text) != 0) {
        strncpy(_view.notification, text, sizeof(_view.notification) - 1);
        _view.notification[sizeof(_view.notification) - 1] = '\0';
        DisplayEngine::mark_dirty(LAYER_NOTIFICATION);
    }
}

static void set_focus_mode(bool enable, const char *status_text) {
    if (_focus_mode != enable) {
        _focus_mode = enable;
        // Force redraw of everything since layout changes
        DisplayEngine::redraw_all();
        // The mascot moves horizontally (and the strip appears/disappears) on
        // boards whose focus layout differs: clear so nothing is left behind.
        if (Layout::focus_clears_background()) DisplayEngine::mark_dirty(LAYER_BACKGROUND);
    }
    
    if (enable && status_text != nullptr) {
        if (strcmp(_focus_text, status_text) != 0) {
            strncpy(_focus_text, status_text, sizeof(_focus_text) - 1);
            _focus_text[sizeof(_focus_text) - 1] = '\0';
            DisplayEngine::mark_dirty(LAYER_NOTIFICATION);
        }
    }
}

static void set_usage_visible(bool visible) {
    if (_usage_visible != visible) {
        _usage_visible = visible;
        DisplayEngine::mark_dirty(LAYER_PERCENTAGE);
    }
}

// Only sets the target: update() (display task) fades towards it. The panel is only ever
// called from the display task.
static void set_brightness(uint8_t brightness) {
    _target_brightness = brightness;
}

void DisplayEngine::apply(const display_view_t &v) {
    _sync_header_from(v.header);
    if (v.has_reading) _apply_usage(v);
    update_wifi_icon(v.wifi);
    update_notification(v.notification);
    set_focus_mode(v.focus, v.focus_text);
    set_usage_visible(v.usage_visible);
    // A gauge mode request restarts that mode's animation even when the mode is the same.
    if (v.gauge_seq != _seen_gauge_seq) {
        _seen_gauge_seq = v.gauge_seq;
        set_gauge_mode(v.gauge_mode);
    }
    set_brightness(v.brightness);
}

bool DisplayEngine::is_focus_mode() {
    return _focus_mode;
}

uint8_t DisplayEngine::account_count() {
    return _view.header.account_count;
}
