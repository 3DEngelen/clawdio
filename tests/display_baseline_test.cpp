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
// Usage: display_baseline_test --list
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
#include "../src/i18n/i18n.h"

#if HAS_HERO_LAYOUT
#define BOARD_DIR "core2"
#else
#define BOARD_DIR "c3"
#endif

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

// ---------------------------------------------------------------- scenario setup

struct Usage { int s, w; uint32_t sr, wr; bool stale; };

static void feed(const Usage &u) {
    token_data_t t = g_app_data.tokens;
    t.session_pct = u.s;  t.weekly_pct = u.w;
    t.session_reset_min = u.sr;  t.weekly_reset_min = u.wr;
    t.valid = true;  t.stale = u.stale;
    DisplayEngine::update_tokens(t);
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
    g_app_data.tokens.warning_pct = TOKEN_WARNING_PCT;
    g_app_data.tokens.low_pct = TOKEN_LOW_PCT;
    g_app_data.tokens.critical_pct = TOKEN_CRITICAL_PCT;
    strcpy(g_app_data.lang, "en");
    DisplayEngine::init();
    synthetic_mascot();
    DisplayEngine::update_wifi_icon(2);
}

struct Scenario { const char *name; void (*setup)(); };

static void sc_ok()              { base(); feed(OK_USAGE); }
// Before the first reading the engine shows its placeholder. Today that is "0%"
// (and a full gauge on the hero layout): Unknown usage drawn as a number. This
// baseline records the current behaviour; fixing it is a deliberate golden change.
static void sc_unknown()         { base(); }
static void sc_stale()           { base(); feed({42, 10, 125, 6000, true}); DisplayEngine::update_notification("Data is old"); }
static void sc_level_ok()        { base(); feed({20, 20, 60, 600, false}); }
static void sc_level_warn()      { base(); feed({60, 55, 60, 600, false}); }
static void sc_level_low()       { base(); feed({85, 82, 60, 600, false}); }
static void sc_level_critical()  { base(); feed({97, 100, 5, 60, false}); }
static void sc_weekly_days()     { base(); feed({42, 10, 125, 10000, false}); }   // "6d 22h"
static void sc_notif_long()      { base(); feed(OK_USAGE); DisplayEngine::update_notification("Editing display_engine.cpp now"); }
static void sc_focus()           { base(); feed(OK_USAGE); DisplayEngine::set_focus_mode(true, "CONNECTING..."); }
static void sc_usage_hidden()    { base(); feed(OK_USAGE); DisplayEngine::set_usage_visible(false); }
static void sc_wifi_off()        { base(); feed(OK_USAGE); DisplayEngine::update_wifi_icon(0); }
#if HAS_HEADER_STRIP
static void sc_two_accounts()    { base(); Host::set_accounts(2, 0, "WORK", true);  feed(OK_USAGE); DisplayEngine::update_notification("Reading main.py"); }
static void sc_two_accounts_b()  { base(); Host::set_millis(700); Host::set_accounts(2, 1, "PERSONAL", true); feed({85, 30, 90, 3000, false});
                                   DisplayEngine::update_notification("Editing display_engine.cpp now"); }
static void sc_two_accounts_idle() { base(); Host::set_accounts(2, 0, "", false); feed(OK_USAGE); }   // empty Label -> "ACCT 1", no pulse dot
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
static const int PCT_X = GAUGE_SESSION_CENTER_X - HERO_PCT_CLEAR_W / 2, PCT_Y = HERO_PCT_Y, PCT_W = HERO_PCT_CLEAR_W, PCT_H = 34;
#else
static const int RING_CY = GAUGE_SESSION_CENTER_Y;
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

static void independent_checks(const std::string &name) {
    if (name == "level_ok")       check_level(COLOR_GAUGE_GREEN);
    if (name == "level_warn")     check_level(COLOR_GAUGE_YELLOW);
    if (name == "level_low")      check_level(COLOR_GAUGE_RED);
    if (name == "level_critical") check_level(COLOR_GAUGE_RED);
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
    independent_checks(name);

    const std::string actual = MemPanel::to_rle();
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
