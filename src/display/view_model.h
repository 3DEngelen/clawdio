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
// The compositor (display_engine.cpp) keeps one of these and hands it to the Board layout
// (Core2: hero_layout.cpp). Zero-initialised (`display_view_t v = {};`) means Unknown usage,
// never 0%; the engine's own pre-reading placeholder is the documented exception recorded by
// the baseline renders.
// =============================================================

#include <stdint.h>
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
    header_dot_t hidden_dot;                    // the other Account's Activity dot
} header_view_t;

typedef struct {
    usage_window_view_t session;     // 5h window: primary gauge, number and countdown
    usage_window_view_t weekly;      // 7d window: secondary badge or bar
    bool                stale;       // readings are old but reused (drawn dimmed / "~")
    char                notification[32];   // Notification line text ("" = none)
    char                detail[32];         // Detail text ("" = none)
    header_view_t       header;      // Core2 two-Account builds; ignored where HAS_HEADER_STRIP is 0
} display_view_t;
