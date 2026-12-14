#pragma once

// =============================================================
// What the compositor hands a Board layout besides the view model (spec #64, ADR 0001).
// Both layouts (hero_layout.h, round_layout.h) take the same frame, so the compositor
// calls whichever one the Board's BOARD_LAYOUT names without a branch of its own.
// =============================================================

#include "view_model.h"

typedef struct {
    const display_view_t *view;   // numbers, flags, texts and the Header strip snapshot
    bool          focus;          // Focus mode: only the notification layer draws (the focus text)
    const char   *focus_text;     // Focus mode status line ("" = none)
    bool          usage_visible;  // false hides the percentage block while an activity animates
    bool          reset_known;    // false until the first reading: no countdown drawn
    float         gauge_fill;     // 0..1 fill of the session arc (Layout::gauge_fill of the used share)
    usage_level_t gauge_level;    // colour level of the arc
} layout_frame_t;
