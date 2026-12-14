#pragma once

// =============================================================
// Display view model — what the compositor hands a Board layout (spec #64,
// ADR 0001). Plain numbers and flags: it never carries a display string for
// a number, so a layout formats "42%" or "4h 05m" itself (through the shared
// usage view code) and nothing parses text back into a number.
//
// Also the output of the state machine / single-inbox spec (#66): that side
// fills it, the compositor consumes it. Pure, no hardware, no lock: the
// Header strip reads Accounts through the snapshot below, never directly.
//
// THE SNAPSHOT (ticket #82). The state machine (logic task) owns the one working copy and
// publishes it; the display task copies the published one under a short critical section
// (StateMachine::read_snapshot) and hands it to DisplayEngine::apply(). The display task reads
// nothing else of the state machine: this struct is everything the screen needs. Besides the
// usage numbers it carries the display-affecting results of a state change (Focus mode and its
// text, whether the usage block shows, the gauge mode, the backlight target, the WiFi icon),
// so no other task calls the engine.
//
// The compositor (display_engine.cpp) keeps one of these and hands it to the Board layout
// (Core2: hero_layout.cpp). Zero-initialised (`display_view_t v = {};`) means Unknown usage,
// never 0%; the engine's own pre-reading placeholder is the documented exception recorded by
// the baseline renders.
// =============================================================

#include <stdint.h>
#include <string.h>
#include "usage_view.h"      // usage_level_t
#include "header_strip.h"    // header_dot_t, ACCOUNT_LABEL_LEN

// One usage window (Session window or Weekly window).
typedef struct {
    bool          known;        // false = Unknown usage: used_pct is meaningless, draw "unknown", never 0%
    uint8_t       used_pct;     // 0..100, share USED (layouts that show what is left derive 100 - used)
    uint32_t      reset_sec;    // Reset countdown in seconds; 0 = no countdown known
    usage_level_t level;        // Threshold level, computed once from used_pct by the shared usage view code
} usage_window_view_t;

// Header strip contents, a copy taken under the Accounts lock by the producer.
typedef struct {
    uint8_t      account_count;                 // strip shows only with 2 or more (header_strip_active)
    uint8_t      displayed;                     // index of the Displayed account
    char         label[ACCOUNT_LABEL_LEN + 1];  // Displayed account's Label as shown (header_label applied)
    header_dot_t hidden_dot;                    // the other Account's Activity dot, as drawn (the compositor
                                                // derives it from hidden_attention and the clock: it pulses)
    bool         hidden_attention;              // the other Account is working or at a limit (snapshot input)
} header_view_t;

typedef struct {
    usage_window_view_t session;     // 5h window: primary gauge, number and countdown
    usage_window_view_t weekly;      // 7d window: secondary badge or bar
    bool                stale;       // readings are old but reused (drawn dimmed / "~")
    char                notification[32];   // Notification line text ("" = none)
    char                detail[32];         // Detail text ("" = none)
    header_view_t       header;      // Core2 two-Account builds; ignored where HAS_HEADER_STRIP is 0

    // --- State machine outputs the compositor applies (ticket #82) ---
    bool                has_reading;    // a Status reading arrived; false = the engine's pre-reading placeholder stays
    bool                focus;          // Focus mode: centred mascot with a large status text
    char                focus_text[32]; // the Focus mode text (meaningful when focus)
    bool                usage_visible;  // the percentage/"Used" block shows
    uint8_t             gauge_mode;     // gauge_renderer.h's gauge_mode_t
    uint8_t             gauge_seq;      // bumped on every gauge mode request: setting a mode restarts its animation
    uint8_t             brightness;     // backlight target; the compositor fades towards it
    uint8_t             wifi;           // WiFi icon: 0 off, 1 connecting, 2 connected
} display_view_t;

// The view before any reading, and the initial published snapshot: the placeholder the baseline
// renders record (used 0 drawn as a number, see docs/architecture.md), Focus mode off.
static inline display_view_t display_view_initial() {
    display_view_t v;
    memset(&v, 0, sizeof(v));
    v.session.known = true; v.session.level = USAGE_OK;
    v.weekly.known = true;  v.weekly.level = USAGE_OK;
    v.header.account_count = 1;
    v.header.hidden_dot = HDOT_OFF;
    v.usage_visible = true;
    v.brightness = 255;     // BL_BRIGHTNESS_FULL
    return v;
}

// True when two snapshots show the same picture. Field by field, strings up to their NUL: the
// struct's padding and the bytes after a string's terminator are not a change, so the state
// machine never publishes (and the display never redraws) for them. A new field of
// display_view_t must be added here; tests/state_machine_test.cpp checks the existing ones.
static inline bool display_view_equal(const display_view_t &a, const display_view_t &b) {
    return a.session.known == b.session.known && a.session.used_pct == b.session.used_pct &&
           a.session.reset_sec == b.session.reset_sec && a.session.level == b.session.level &&
           a.weekly.known == b.weekly.known && a.weekly.used_pct == b.weekly.used_pct &&
           a.weekly.reset_sec == b.weekly.reset_sec && a.weekly.level == b.weekly.level &&
           a.stale == b.stale &&
           strncmp(a.notification, b.notification, sizeof(a.notification)) == 0 &&
           strncmp(a.detail, b.detail, sizeof(a.detail)) == 0 &&
           a.header.account_count == b.header.account_count && a.header.displayed == b.header.displayed &&
           strncmp(a.header.label, b.header.label, sizeof(a.header.label)) == 0 &&
           a.header.hidden_dot == b.header.hidden_dot && a.header.hidden_attention == b.header.hidden_attention &&
           a.has_reading == b.has_reading && a.focus == b.focus &&
           strncmp(a.focus_text, b.focus_text, sizeof(a.focus_text)) == 0 &&
           a.usage_visible == b.usage_visible && a.gauge_mode == b.gauge_mode && a.gauge_seq == b.gauge_seq &&
           a.brightness == b.brightness && a.wifi == b.wifi;
}
