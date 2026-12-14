// Baseline renders of the CURRENT display engine, per Board (spec #64, ticket #75).
//
// The real DisplayEngine, GaugeRenderer, TextRenderer, Icons and I18n are compiled
// for the host and drawn into an in-memory Panel (tests/host/mem_panel.cpp). Each
// scenario runs in its own process (the engine keeps static state) and is compared
// pixel for pixel with a committed golden file in tests/golden/display/<board>/.
// The refactor that follows must leave these files unchanged; a change on purpose
// is regenerated and reviewed (see tests/run_host_tests.sh, UPDATE_GOLDEN=1).
//
// Besides the golden compare, the Threshold scenarios assert independently of it
// that the gauge ring and the percentage text carry the level's colour.
//
// Also here, independent of the goldens: Unknown/Stale/Header strip assertions per scenario,
// and `--dirty`: the compositor redraws a layer only when its inputs change (and never
// silently stops), plus the set of layers a layout paints.
//
// Usage: display_baseline_test --list | --dirty
//        display_baseline_test <scenario> --golden <dir> [--update] [--ppm <dir>]
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cmath>

#include "Arduino.h"
#include "host/mem_panel.h"
#include "host/host_stubs.h"
#include "../src/display/display_engine.h"
#include "../src/display/view_model.h"
#include "../src/display/usage_view.h"
#include "../src/display/header_strip.h"
#include "../src/config/config.h"
#include "../src/i18n/i18n.h"
#include "../src/display/hero_layout.h"
#include "../src/display/round_layout.h"
#include "../src/display/text_renderer.h"
#include "../src/display/gauge_renderer.h"

#if HAS_HERO_LAYOUT
#define BOARD_DIR "core2"
#else
#define BOARD_DIR "c3"
#endif

// Same alias the compositor uses; the signature check fails to compile if this Board's layout drifts.
namespace Layout = BOARD_LAYOUT;
LAYOUT_INTERFACE_CHECK(BOARD_LAYOUT);

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

// ---------------------------------------------------------------- scenario setup

struct Usage { int s, w; uint32_t sr, wr; bool stale; };

// The snapshot the state machine would publish (view_model.h); every input to the screen goes
// through DisplayEngine::apply(), the one entry point the display task uses (#82).
static display_view_t V = display_view_initial();
static void show() { DisplayEngine::apply(V); }

static void feed(const Usage &u) {
    V.has_reading = true;
    V.session = { true, (uint8_t)u.s, u.sr * 60u, usage_level(u.s, TOKEN_WARNING_PCT, TOKEN_LOW_PCT) };
    V.weekly  = { true, (uint8_t)u.w, u.wr * 60u, usage_level(u.w, TOKEN_WARNING_PCT, TOKEN_LOW_PCT) };
    V.stale = u.stale;
    show();
}
static void notify(const char *text) { strncpy(V.notification, text, sizeof(V.notification) - 1); show(); }
static void focus(bool on, const char *text) { V.focus = on; strncpy(V.focus_text, text, sizeof(V.focus_text) - 1); show(); }
static void usage_block(bool visible) { V.usage_visible = visible; show(); }
static void wifi(uint8_t icon) { V.wifi = icon; show(); }
// Header strip as the state machine fills it from Accounts (label formatted, "ACCT n" when empty).
static void accounts(uint8_t count, uint8_t displayed, const char *label, bool attention) {
    V.header.account_count = count; V.header.displayed = displayed; V.header.hidden_attention = attention;
    header_label(V.header.label, sizeof(V.header.label), label, displayed);
    show();
}

// A synthetic two-colour checkerboard mascot: no sprite asset needed, and none of
// its colours equals a gauge or text colour, so colour checks stay unambiguous.
static void synthetic_mascot() {
    static uint16_t frame[SPRITE_WIDTH * SPRITE_HEIGHT];
    for (int y = 0; y < SPRITE_HEIGHT; y++)
        for (int x = 0; x < SPRITE_WIDTH; x++)
            frame[y * SPRITE_WIDTH + x] = (((x / 8) + (y / 8)) & 1) ? 0x2965 : 0x5AEB;
    DisplayEngine::update_sprite(frame);
}

static const Usage OK_USAGE = {42, 10, 125, 6000, false};

static void base() {
    Host::set_millis(0);
    V = display_view_initial();
    I18n::set_lang("en");
    DisplayEngine::init();
    synthetic_mascot();
    wifi(2);
}

struct Scenario { const char *name; void (*setup)(); };

static void sc_ok()              { base(); feed(OK_USAGE); }
// Before the first reading: Unknown usage, drawn as "--" (ADR 0004, ticket #94).
static void sc_unknown()         { base(); }
static void sc_stale()           { base(); feed({42, 10, 125, 6000, true}); notify("Data is old"); }
static void sc_level_ok()        { base(); feed({20, 20, 60, 600, false}); }
static void sc_level_warn()      { base(); feed({60, 55, 60, 600, false}); }
static void sc_level_low()       { base(); feed({85, 82, 60, 600, false}); }
static void sc_level_critical()  { base(); feed({97, 100, 5, 60, false}); }
static void sc_weekly_days()     { base(); feed({42, 10, 125, 10000, false}); }   // "6d 22h"
static void sc_notif_long()      { base(); feed(OK_USAGE); notify("Editing display_engine.cpp now"); }
static void sc_focus()           { base(); feed(OK_USAGE); focus(true, "CONNECTING..."); }
static void sc_usage_hidden()    { base(); feed(OK_USAGE); usage_block(false); }
static void sc_wifi_off()        { base(); feed(OK_USAGE); wifi(0); }
#if HAS_HEADER_STRIP
static void sc_two_accounts()    { base(); accounts(2, 0, "WORK", true);  feed(OK_USAGE); notify("Reading main.py"); }
static void sc_two_accounts_b()  { base(); Host::set_millis(700); accounts(2, 1, "PERSONAL", true); feed({85, 30, 90, 3000, false});
                                   notify("Editing display_engine.cpp now"); }
static void sc_two_accounts_idle() { base(); accounts(2, 0, "", false); feed(OK_USAGE); }   // empty Label -> "ACCT 1", no pulse dot
#endif

static const Scenario SCENARIOS[] = {
    {"ok", sc_ok}, {"unknown", sc_unknown}, {"stale", sc_stale},
    {"level_ok", sc_level_ok}, {"level_warn", sc_level_warn}, {"level_low", sc_level_low}, {"level_critical", sc_level_critical},
    {"weekly_days", sc_weekly_days}, {"notif_long", sc_notif_long}, {"focus", sc_focus},
    {"usage_hidden", sc_usage_hidden}, {"wifi_off", sc_wifi_off},
#if HAS_HEADER_STRIP
    {"two_accounts", sc_two_accounts}, {"two_accounts_b", sc_two_accounts_b}, {"two_accounts_idle", sc_two_accounts_idle},
#endif
};

// ---------------------------------------------------------------- colour checks

// Pixels of `color` on the session gauge ring (annulus just inside the outer edge).
#if HAS_HERO_LAYOUT
static const int RING_CY = HERO_ARC_CY;
static const int UNKNOWN_PCT_SCALE = 4;
static const int PCT_X = GAUGE_SESSION_CENTER_X - HERO_PCT_CLEAR_W / 2, PCT_Y = HERO_PCT_Y, PCT_W = HERO_PCT_CLEAR_W, PCT_H = 34;
#else
static const int RING_CY = GAUGE_SESSION_CENTER_Y;
static const int UNKNOWN_PCT_SCALE = PCT_SCALE;
static const int PCT_X = TEXT_CENTER_X - 60, PCT_Y = PCT_TEXT_Y, PCT_W = 120, PCT_H = 28;
#endif

static int ring_pixels(uint16_t color) {
    int n = 0;
    const int ri = GAUGE_SESSION_RADIUS_INNER + 1, ro = GAUGE_SESSION_RADIUS_OUTER - 1;
    for (int y = 0; y < SCREEN_HEIGHT; y++)
        for (int x = 0; x < SCREEN_WIDTH; x++) {
            int dx = x - GAUGE_SESSION_CENTER_X, dy = y - RING_CY, d2 = dx * dx + dy * dy;
            if (d2 >= ri * ri && d2 <= ro * ro && MemPanel::pixel(x, y) == color) n++;
        }
    return n;
}
static int text_pixels(uint16_t color) {
    int n = 0;
    for (int y = PCT_Y; y < PCT_Y + PCT_H; y++)
        for (int x = PCT_X; x < PCT_X + PCT_W; x++) if (MemPanel::pixel(x, y) == color) n++;
    return n;
}

static void check_level(uint16_t want) {
    const uint16_t all[3] = {COLOR_GAUGE_GREEN, COLOR_GAUGE_YELLOW, COLOR_GAUGE_RED};
    for (uint16_t c : all) {
        if (c == want) { CHECK(ring_pixels(c) > 0); CHECK(text_pixels(c) > 0); }
        else           { CHECK(ring_pixels(c) == 0); CHECK(text_pixels(c) == 0); }
    }
}

// ---------------------------------------------------------------- independent assertions

struct Rect { int x0, y0, x1, y1; };   // x1/y1 exclusive

// Regions each layer paints on this Board, kept inside the layer's own clear rect and clear of
// the other layers' pixels (the ring gets its own colour test).
#if HAS_HERO_LAYOUT
static const Rect R_PCT    = {GAUGE_SESSION_CENTER_X - 42, HERO_PCT_Y - 4, GAUGE_SESSION_CENTER_X + 42, HERO_PCT_Y + 52};
// The reset row only: the "SESSION 5H" label row above it shares pixels with the bottom of the arc's black gap.
static const Rect R_TIMER  = {HERO_TIMER_CLEAR_X, HERO_RESET_Y, HERO_TIMER_CLEAR_X + HERO_TIMER_CLEAR_W, HERO_RESET_Y + 16};
static const Rect R_WEEKTEXT = {0, HERO_WEEK_LABEL_Y, SCREEN_WIDTH, HERO_WEEK_LABEL_Y + 14};   // label row, no bar
static const Rect R_WEEKLY = {0, HERO_WEEK_CLEAR_Y, SCREEN_WIDTH, HERO_WEEK_CLEAR_Y + HERO_WEEK_CLEAR_H};
static const Rect R_NOTIF  = {0, HERO_MSG_CLEAR_Y, SCREEN_WIDTH, SCREEN_HEIGHT};
#else
static const Rect R_PCT    = {TEXT_CENTER_X - 50, USAGE_TEXT_Y, TEXT_CENTER_X + 50, USAGE_TEXT_Y + PCT_CLEAR_H};
static const Rect R_TIMER  = {TEXT_CENTER_X - 50, TIMER_TEXT_Y, TEXT_CENTER_X + 50, TIMER_TEXT_Y + TIMER_CLEAR_H};
static const Rect R_WEEKLY = {WEEKLY_BADGE_X - 18, WEEKLY_BADGE_Y, WEEKLY_BADGE_X + 18, WEEKLY_BADGE_Y + WEEKLY_CLEAR_H};
static const Rect R_WEEKTEXT = R_WEEKLY;
static const Rect R_NOTIF  = {TEXT_CENTER_X - 70, NOTIF_TEXT_Y, TEXT_CENTER_X + 70, SCREEN_HEIGHT};
#endif

static const uint16_t MARK = 0x1234;   // no layer paints this colour

static bool touched(const Rect &r) {
    for (int y = r.y0; y < r.y1; y++)
        for (int x = r.x0; x < r.x1; x++) if (MemPanel::pixel(x, y) != MARK) return true;
    return false;
}
// Did the gauge draw? Ring pixels in a gauge colour (the clear rects paint black, text is not a gauge colour).
static bool ring_touched() {
    const uint16_t gauge[4] = {COLOR_GAUGE_GREEN, COLOR_GAUGE_YELLOW, COLOR_GAUGE_RED, COLOR_GAUGE_BG};
    for (uint16_t c : gauge) if (ring_pixels(c) > 0) return true;
    return false;
}

static bool touched_non_black(const Rect &r) {
    for (int y = r.y0; y < r.y1; y++)
        for (int x = r.x0; x < r.x1; x++) if (MemPanel::pixel(x, y) != COLOR_BLACK) return true;
    return false;
}

// Horizontal extent of `color` pixels in a rect; width -1 when there are none.
struct Extent { int n, min_x, max_x; int width() const { return n ? max_x - min_x + 1 : -1; } };
static Extent extent(uint16_t color, const Rect &r) {
    Extent e = {0, 1 << 20, -1};
    for (int y = r.y0; y < r.y1; y++)
        for (int x = r.x0; x < r.x1; x++)
            if (MemPanel::pixel(x, y) == color) { e.n++; if (x < e.min_x) e.min_x = x; if (x > e.max_x) e.max_x = x; }
    return e;
}

static void render_now() { DisplayEngine::update(); DisplayEngine::render(); }


// Stale usage keeps the old numbers but marks them with a "~" prefix, which makes the
// percentage text one glyph wider. Measured against the same readings drawn fresh, on every
// layout. (There is no separate dimmed colour today.) The weekly readout shows the mark only
// where weekly_shows_reset() (hero layout); the round badge never does.
static void check_stale() {
    const Extent stale_pct = extent(COLOR_GAUGE_GREEN, R_PCT);
    const Extent stale_week = extent(Layout::weekly_shows_reset() ? COLOR_GAUGE_GREEN : COLOR_TEXT_DIM, R_WEEKTEXT);
    CHECK(stale_pct.n > 0 && stale_week.n > 0);
    feed({42, 10, 125, 6000, false});
    render_now();
    const Extent fresh_pct = extent(COLOR_GAUGE_GREEN, R_PCT);
    const Extent fresh_week = extent(Layout::weekly_shows_reset() ? COLOR_GAUGE_GREEN : COLOR_TEXT_DIM, R_WEEKTEXT);
    CHECK(fresh_pct.n > 0);
    CHECK(stale_pct.width() > fresh_pct.width());          // the "~"
    if (Layout::weekly_shows_reset()) CHECK(stale_week.width() > fresh_week.width());
    else CHECK(stale_week.width() == fresh_week.width());   // round badge: no stale mark
}

// Unknown usage (ADR 0004): before any reading (and after the offline screen hides one) the
// layouts draw "--" in the dim colour, an empty ring with no fill at all (not even a sliver), no
// reset countdown and an empty weekly readout. Nothing is green, yellow or red, and no digit is
// drawn. Asserted on the drawn pixels, independent of the golden compare.
static void check_unknown_drawn() {
    const uint16_t gauge[3] = {COLOR_GAUGE_GREEN, COLOR_GAUGE_YELLOW, COLOR_GAUGE_RED};
    const Rect pct_area = {PCT_X, PCT_Y, PCT_X + PCT_W, PCT_Y + PCT_H};
    for (uint16_t c : gauge) {
        CHECK(ring_pixels(c) == 0);                      // no fill, no sliver, in any level colour
        CHECK(extent(c, pct_area).n == 0);               // the number is not in a level colour
        CHECK(extent(c, R_WEEKLY).n == 0);               // nor the weekly readout or its bar
    }
    CHECK(ring_pixels(COLOR_GAUGE_BG) > 1000);           // the empty track stays
    // The number is "--" in the dim colour (a real number would be in a level colour, asserted above).
    const Extent dash = extent(COLOR_TEXT_DIM, pct_area);
    CHECK(dash.n > 0);
    CHECK(dash.width() <= TextRenderer::string_width("--", UNKNOWN_PCT_SCALE));
    CHECK(extent(COLOR_TEXT_DIM, R_WEEKTEXT).n > 0);     // the weekly readout shows "--" too
    CHECK(!touched_non_black(R_TIMER));                  // no reset countdown
}

// GAUGE_FILL_NONE is an explicit "draw no fill" sentinel, checked by name in the renderer, not a
// side effect of the arc-angle comparison: in every static mode the ring has no fill pixel in any
// level colour, even at the arc's first degree. The animated modes are chrome for the Activity
// (boot spinner, thinking pulse), not usage, so they still draw over an Unknown ring on purpose.
static void check_gauge_fill_none() {
    const GaugeRenderer::GaugeSpec spec = { GAUGE_SESSION_CENTER_X, RING_CY, GAUGE_SESSION_RADIUS_OUTER,
                                            GAUGE_SESSION_RADIUS_INNER, GAUGE_SESSION_START_DEG,
                                            GAUGE_SESSION_SWEEP_DEG, true, false };
    const GaugeRenderer::gauge_mode_t quiet[] = { GaugeRenderer::GAUGE_MODE_NORMAL, GaugeRenderer::GAUGE_MODE_BREATHING,
                                                  GaugeRenderer::GAUGE_MODE_CYBERPUNK };
    const uint16_t colors[] = {COLOR_GAUGE_GREEN, COLOR_GAUGE_YELLOW, COLOR_GAUGE_RED, 0x07FF};
    for (GaugeRenderer::gauge_mode_t m : quiet) {
        GaugeRenderer::set_mode(m);
        MemPanel::clear(0);
        GaugeRenderer::render(spec, GaugeRenderer::GAUGE_FILL_NONE, USAGE_OK);
        for (uint16_t c : colors) CHECK(ring_pixels(c) == 0);
        CHECK(ring_pixels(COLOR_GAUGE_BG) > 1000);
    }
    GaugeRenderer::set_mode(GaugeRenderer::GAUGE_MODE_PULSE_GREEN);   // activity chrome over an Unknown ring
    MemPanel::clear(0);
    GaugeRenderer::render(spec, GaugeRenderer::GAUGE_FILL_NONE, USAGE_OK);
    CHECK(ring_pixels(COLOR_GAUGE_GREEN) > 1000);
    GaugeRenderer::set_mode(GaugeRenderer::GAUGE_MODE_NORMAL);
}

static void check_unknown() {
    check_unknown_drawn();
    check_gauge_fill_none();   // clears the panel: after the checks that read the scenario's render
}

#if HAS_HEADER_STRIP
// Header strip (Core2, two Accounts): label text centred on HEADER_LABEL_X, the page dot of the
// Displayed account filled, the other Account's Activity dot yellow when bright, dim when
// dim, absent when it needs no attention.
static void check_header(const std::string &name) {
    const bool b = name == "two_accounts_b", idle = name == "two_accounts_idle";
    const char *label = b ? "PERSONAL" : (idle ? "ACCT 1" : "WORK");
    const Rect strip_label = {HEADER_CLEAR_X, 0, HEADER_DOTS_X - HEADER_DOT_GAP - HEADER_DOT_R, HEADER_STRIP_H};
    const Extent e = extent(COLOR_WHITE, strip_label);
    const int sw = TextRenderer::string_width(label, HEADER_LABEL_SCALE);
    CHECK(e.n > 0);
    CHECK(e.width() <= sw && e.width() >= sw - 2 * HEADER_LABEL_SCALE);       // the label's own width (glyph gap aside)
    const int mid = (e.min_x + e.max_x) / 2;
    CHECK(mid >= HEADER_LABEL_X - 2 * HEADER_LABEL_SCALE && mid <= HEADER_LABEL_X + 2 * HEADER_LABEL_SCALE);
    // Different labels have different widths: the text really is this account's label.
    if (name == "two_accounts_b") CHECK(sw > TextRenderer::string_width("WORK", HEADER_LABEL_SCALE));

    const int dot0 = HEADER_DOTS_X - HEADER_DOT_GAP / 2, dot1 = dot0 + HEADER_DOT_GAP;
    const uint8_t displayed = b ? 1 : 0;
    CHECK(MemPanel::pixel(dot0, HEADER_DOTS_Y) == (displayed == 0 ? COLOR_WHITE : COLOR_BLACK));
    CHECK(MemPanel::pixel(dot1, HEADER_DOTS_Y) == (displayed == 1 ? COLOR_WHITE : COLOR_BLACK));

    const uint16_t want_dot = idle ? COLOR_BLACK : (b ? COLOR_TEXT_DIM : COLOR_GAUGE_YELLOW);   // t=0 bright, t=700 dim
    CHECK(MemPanel::pixel(HEADER_ALERT_X, HEADER_ALERT_Y) == want_dot);
}
#endif

// ---------------------------------------------------------------- dirty layers (--dirty)

static std::vector<uint16_t> snapshot() {
    std::vector<uint16_t> v(SCREEN_WIDTH * SCREEN_HEIGHT);
    for (int y = 0; y < SCREEN_HEIGHT; y++) for (int x = 0; x < SCREEN_WIDTH; x++) v[y * SCREEN_WIDTH + x] = MemPanel::pixel(x, y);
    return v;
}

// Which layers painted; -1 = do not care (Focus mode moves text around, only the ring is pinned).
struct Touch { int ring, pct, timer, weekly, notif; };

// Apply one input change through the public engine API, render only what became dirty, and check
//  (1) exactly the expected layers painted (a layer redraws only when its inputs change), and
//  (2) the incremental result equals a full redraw (no layer silently stopped redrawing).
static void step(const char *what, void (*action)(), const Touch &want) {
    const std::vector<uint16_t> before = snapshot();
    MemPanel::clear(MARK);
    action();
    render_now();
    const Touch got = {ring_touched(), touched(R_PCT), touched(R_TIMER), touched(R_WEEKLY), touched(R_NOTIF)};
    auto differs = [](int got, int want) { return want >= 0 && got != want; };
    if (differs(got.ring, want.ring) || differs(got.pct, want.pct) || differs(got.timer, want.timer) ||
        differs(got.weekly, want.weekly) || differs(got.notif, want.notif)) {
        std::printf("FAIL dirty '%s': painted ring=%d pct=%d timer=%d weekly=%d notif=%d, want %d %d %d %d %d\n", what,
                    got.ring, got.pct, got.timer, got.weekly, got.notif, want.ring, want.pct, want.timer, want.weekly, want.notif);
        failures++;
    }
    std::vector<uint16_t> composite = snapshot();
    for (size_t i = 0; i < composite.size(); i++) if (composite[i] == MARK) composite[i] = before[i];
    DisplayEngine::redraw_all();
    render_now();
    { const std::vector<uint16_t> full = snapshot(); int nd = 0, fx = -1, fy = -1;
      for (size_t i = 0; i < full.size(); i++) if (composite[i] != full[i]) { if (!nd) { fx = i % SCREEN_WIDTH; fy = i / SCREEN_WIDTH; } nd++; }
      if (nd) { std::printf("FAIL dirty '%s': incremental render differs from a full redraw (%d px, first at %d,%d)\n", what, nd, fx, fy); failures++; } }
}

static void a_noop()          { feed({42, 10, 125, 6000, false}); notify(""); }
static void a_session_pct()   { feed({43, 10, 125, 6000, false}); }
static void a_session_level() { feed({60, 10, 125, 6000, false}); }
static void a_weekly()        { feed({60, 30, 125, 6000, false}); }
static void a_reset()         { feed({60, 30, 126, 6000, false}); }
static void a_weekly_reset()  { feed({60, 30, 126, 6100, false}); }
static void a_stale()         { feed({60, 30, 126, 6100, true}); }
static void a_notif()         { notify("Reading main.py"); }
static void a_notif_same()    { notify("Reading main.py"); }
static void a_hide_usage()    { usage_block(false); }
static void a_show_usage()    { usage_block(true); }
static void a_wifi()          { wifi(1); }
static void a_focus_on()      { focus(true, "SLEEPING"); }
static void a_focus_text()    { focus(true, "WAKING"); }
static void a_focus_off()     { focus(false, ""); }
#if HAS_HEADER_STRIP
static void a_two()           { accounts(2, 0, "WORK", false); }
static void a_label()         { accounts(2, 0, "HOME", false); }
static void a_dot_on()        { accounts(2, 0, "HOME", true); }
static void a_dot_dim()       { Host::set_millis(700); }
static void a_dot_off()       { accounts(2, 0, "HOME", false); }
static void a_one()           { accounts(1, 0, "HOME", false); }
#endif

// Draw every layer through the Board's layout alone and report which paint anything.
static void check_layer_set() {
    display_view_t v = {};
    v.session = {true, 42, 3600, USAGE_OK};
    v.weekly = {true, 10, 7200, USAGE_OK};
    strcpy(v.notification, "hello");
    v.header.account_count = 2;
    strcpy(v.header.label, "WORK");
    v.header.hidden_dot = HDOT_BRIGHT;
    const layout_frame_t frame = {&v, false, "", true, 0.5f, USAGE_OK};
    const Rect all = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
    for (int l = 0; l < LAYER_COUNT; l++) {
        MemPanel::clear(MARK);
        Layout::draw((display_layer_t)l, frame);
        const bool painted = touched(all);
        // Background, mascot and WiFi icon belong to the compositor; the Header layer only exists
        // where the layout has a strip; every other layer is drawn by every layout.
        const bool expect = !(l == LAYER_BACKGROUND || l == LAYER_MASCOT || l == LAYER_WIFI_ICON) &&
                            (l != LAYER_HEADER || Layout::has_header_strip());
        if (painted != expect) { std::printf("FAIL layer %d: layout paints=%d, expected %d\n", l, painted, expect); failures++; }
    }
}


// Unknown is its own state: a valid reading of 0% used is known and draws its number in the level
// colour; dropping to Unknown (the USB offline path does this after a reading) wipes the number,
// ring fill, countdown and weekly readout through the incremental render; a reading brings them back.
static void check_unknown_transitions() {
    base(); feed({0, 0, 60, 600, false}); DisplayEngine::redraw_all(); render_now();
    CHECK(text_pixels(COLOR_GAUGE_GREEN) > 0);                 // a real 0% used is a number, not "--"
    CHECK(extent(COLOR_TEXT_DIM, {PCT_X, PCT_Y, PCT_X + PCT_W, PCT_Y + PCT_H}).n == 0);
    CHECK(touched_non_black(R_TIMER));                         // its countdown shows

    V.session.known = false; V.weekly.known = false; show(); render_now();
    check_unknown_drawn();

    // Stale with no value behind it is Unknown, not "~0%": the stale flag must not bring a number back.
    V.stale = true; show(); render_now();
    check_unknown_drawn();
    V.stale = false;

    feed({42, 10, 125, 6000, true}); render_now();             // stale is not unknown: "~42"-style number again
    CHECK(text_pixels(COLOR_GAUGE_GREEN) > 0 && ring_pixels(COLOR_GAUGE_GREEN) > 0 && touched_non_black(R_TIMER));
}

static int run_dirty_tests() {
    base(); feed(OK_USAGE); synthetic_mascot();
    DisplayEngine::redraw_all(); render_now();

    check_layer_set();
    base(); feed(OK_USAGE); DisplayEngine::redraw_all(); render_now();

    const Touch none = {false, false, false, false, false};
    const bool wr = Layout::weekly_shows_reset();
    step("same input again", a_noop, none);
    // A gauge redraw repaints the ring's black gap, which overlaps the timer rows, the C3 weekly
    // badge and the C3 notification ends: where the ring cuts text (Layout::ring_cuts_text) the
    // compositor draws those again after it. The hero layout's ring never paints that gap, so a
    // ring redraw there touches nothing else (redrawing the text every animation frame flickered).
    const bool rc = Layout::ring_cuts_text();
    step("session percent, same level", a_session_pct, {true, true, rc, rc, rc});
    step("session level change", a_session_level, {true, true, rc, rc, rc});
    step("weekly percent", a_weekly, {false, false, false, true, false});
    step("session reset time", a_reset, {false, false, true, false, false});
    step("weekly reset time", a_weekly_reset, {false, false, false, wr, false});
    step("stale", a_stale, {false, true, false, wr, false});
    step("notification", a_notif, {false, false, false, false, true});
    step("same notification", a_notif_same, none);
    step("hide usage", a_hide_usage, {false, true, false, false, false});
    step("show usage", a_show_usage, {false, true, false, false, false});
    step("wifi icon", a_wifi, none);
    step("focus on", a_focus_on, {0, -1, -1, -1, -1});
    step("focus text", a_focus_text, {0, -1, -1, -1, -1});
    step("focus off", a_focus_off, {true, true, true, true, true});
#if HAS_HEADER_STRIP
    step("second account", a_two, {true, true, true, true, true});
    // Strip-only changes repaint the strip (y < HEADER_STRIP_H) and nothing below it.
    const Rect below = {0, HEADER_STRIP_H, SCREEN_WIDTH, SCREEN_HEIGHT};
    struct S { const char *what; void (*act)(); } strip[] = {
        {"label change", a_label}, {"other account needs attention", a_dot_on},
        {"pulse dims", a_dot_dim}, {"other account idle", a_dot_off}};
    for (const S &s : strip) {
        const std::vector<uint16_t> before = snapshot();
        MemPanel::clear(MARK);
        s.act();
        render_now();
        if (!touched({HEADER_CLEAR_X, 0, SCREEN_WIDTH, HEADER_STRIP_H})) { std::printf("FAIL dirty '%s': strip not redrawn\n", s.what); failures++; }
        if (touched(below)) { std::printf("FAIL dirty '%s': painted below the strip\n", s.what); failures++; }
        std::vector<uint16_t> composite = snapshot();
        for (size_t i = 0; i < composite.size(); i++) if (composite[i] == MARK) composite[i] = before[i];
        DisplayEngine::redraw_all(); render_now();
        if (composite != snapshot()) { std::printf("FAIL dirty '%s': incremental render differs from a full redraw\n", s.what); failures++; }
    }
    step("back to one account", a_one, {true, true, true, true, true});
#endif
    check_unknown_transitions();
    if (failures) { std::printf("%d failure(s) in %s/dirty\n", failures, BOARD_DIR); return 1; }
    std::printf("ok %s/dirty\n", BOARD_DIR);
    return 0;
}

static void independent_checks(const std::string &name) {
    if (name == "level_ok")       check_level(COLOR_GAUGE_GREEN);
    if (name == "level_warn")     check_level(COLOR_GAUGE_YELLOW);
    if (name == "level_low")      check_level(COLOR_GAUGE_RED);
    if (name == "level_critical") check_level(COLOR_GAUGE_RED);
    if (name == "unknown") check_unknown();
    if (name == "stale") check_stale();
#if HAS_HEADER_STRIP
    if (name == "two_accounts" || name == "two_accounts_b" || name == "two_accounts_idle") check_header(name);
#endif
    if (name == "focus") {   // Focus mode hides the gauge ring
        CHECK(ring_pixels(COLOR_GAUGE_GREEN) == 0 && ring_pixels(COLOR_GAUGE_BG) == 0);
    }
}

// ---------------------------------------------------------------- golden compare

static bool read_file(const std::string &path, std::string &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf(); out = ss.str();
    return true;
}
static void write_file(const std::string &path, const std::string &data) {
    std::ofstream f(path, std::ios::binary);
    f << data;
}

int main(int argc, char **argv) {
    if (argc >= 2 && !std::strcmp(argv[1], "--dirty")) return run_dirty_tests();
    if (argc >= 2 && !std::strcmp(argv[1], "--list")) {
        for (const Scenario &s : SCENARIOS) std::printf("%s\n", s.name);
        return 0;
    }
    std::string name, golden_dir, ppm_dir;
    bool update = false;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--golden") && i + 1 < argc) golden_dir = argv[++i];
        else if (!std::strcmp(argv[i], "--ppm") && i + 1 < argc) ppm_dir = argv[++i];
        else if (!std::strcmp(argv[i], "--update")) update = true;
        else name = argv[i];
    }
    const Scenario *sc = nullptr;
    for (const Scenario &s : SCENARIOS) if (name == s.name) sc = &s;
    if (!sc || golden_dir.empty()) {
        std::printf("usage: %s --list | <scenario> --golden <dir> [--update] [--ppm <dir>]\n", argv[0]);
        return 2;
    }

    display_view_t view = {};   // the view model compiles and zero-initialises to Unknown usage
    CHECK(!view.session.known && !view.weekly.known);

    sc->setup();
    DisplayEngine::update();   // header sync, as the display task does before render
    DisplayEngine::redraw_all();
    DisplayEngine::render();
    const std::string actual = MemPanel::to_rle();   // before the checks below draw more
    independent_checks(name);
    const std::string path = golden_dir + "/" + name + ".rle";
    if (!ppm_dir.empty()) write_file(ppm_dir + "/" + BOARD_DIR "_" + name + ".ppm", MemPanel::to_ppm());
    if (update) {
        write_file(path, actual);
        std::printf("updated %s\n", path.c_str());
    } else {
        std::string want;
        if (!read_file(path, want)) { std::printf("FAIL: missing golden %s (run with UPDATE_GOLDEN=1)\n", path.c_str()); failures++; }
        else if (want != actual) {
            write_file(path + ".actual", actual);
            std::printf("FAIL: %s differs from %s (actual written to %s.actual)\n", name.c_str(), path.c_str(), path.c_str());
            failures++;
        }
    }
    if (failures) { std::printf("%d failure(s) in %s/%s\n", failures, BOARD_DIR, name.c_str()); return 1; }
    std::printf("ok %s/%s\n", BOARD_DIR, name.c_str());
    return 0;
}
