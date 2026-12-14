#pragma once

// =============================================================
// Core2 hero layout (spec #64, ADR 0001): draws one layer of the screen from the
// display view model through the Panel interface. Geometry is the hero_layout_t
// struct in the Core2 board_layout.h. The compositor (display_engine.cpp) owns dirty
// layers, the sprite and Focus mode; it calls draw() for the layers below.
// Only the Core2 build has a hero layout: the body of hero_layout.cpp compiles to
// nothing where HAS_HERO_LAYOUT is 0.
// =============================================================

#include <stdint.h>
#include "display_engine.h"   // display_layer_t
#include "view_model.h"

// What the compositor passes besides the view model.
typedef struct {
    const display_view_t *view;   // numbers, flags, texts and the Header strip snapshot
    bool          focus;          // Focus mode: only the notification layer draws (the focus text)
    const char   *focus_text;     // Focus mode status line ("" = none)
    bool          usage_visible;  // false hides the percentage block while an activity animates
    bool          reset_known;    // false until the first reading: no countdown drawn
    float         gauge_fill;     // 0..1 fill of the session arc (what is LEFT)
    usage_level_t gauge_level;    // colour level of the arc
} hero_frame_t;

namespace HeroLayout {
    // Layers handled here: GAUGE, PERCENTAGE, TIMER, WEEKLY_BADGE, HEADER, NOTIFICATION.
    // Background, mascot and WiFi icon stay with the compositor. Never takes a lock:
    // the Header strip reads view->header, a snapshot the compositor took.
    void draw(display_layer_t layer, const hero_frame_t &f);
}
