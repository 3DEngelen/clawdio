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
#include "layout_frame.h"
#include "layout_interface.h"

// The layout interface the compositor calls through `namespace Layout = BOARD_LAYOUT;`
// (round_layout.h has the same set for the C3).
namespace HeroLayout {
    // Layers handled here: GAUGE, PERCENTAGE, TIMER, WEEKLY_BADGE, HEADER, NOTIFICATION.
    // Background, mascot and WiFi icon stay with the compositor. Never takes a lock:
    // the Header strip reads view->header, a snapshot the compositor took.
    void draw(display_layer_t layer, const layout_frame_t &f);

    // The arc shows what is LEFT.
    float gauge_fill(uint8_t used_pct);
    // Colour level of the arc before the first reading. The empty arc has always drawn as
    // 100% used here (red) while the number placeholder reads green; the baseline renders record it.
    usage_level_t placeholder_gauge_level();
    // True when this layout draws a Header strip: the compositor then keeps view.header current.
    bool has_header_strip();
    // Vertical shift of mascot, gauges and texts for this Account count (the strip's height).
    int16_t content_dy(uint8_t account_count);
    // True when the weekly layer shows the reset time and the stale mark, not only the percentage.
    bool weekly_shows_reset();
    // True when entering/leaving Focus mode needs a full clear (the layout changes too much).
    bool focus_clears_background();
    // Draw the boot logo, staged through `stage` (the DMA sprite buffer, or nullptr).
    // The compositor owns the clear before, the backlight fade and the hold after.
    void draw_boot_logo(uint16_t *stage);
}

LAYOUT_INTERFACE_CHECK(HeroLayout);
