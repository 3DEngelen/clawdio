#pragma once

// =============================================================
// C3 round layout (spec #64, ADR 0001): draws one layer of the screen from the display
// view model through the Panel interface, for the 240x240 round panel. Geometry is the
// round_layout_t struct (ROUND_LAYOUT) in the C3 board_layout.h. The compositor
// (display_engine.cpp) owns dirty layers, the sprite and Focus mode; it calls draw()
// for the layers below. Same interface as hero_layout.h.
// Only the C3 build has a round layout: the body of round_layout.cpp compiles to
// nothing where HAS_HERO_LAYOUT is 1.
// =============================================================

#include <stdint.h>
#include "display_engine.h"   // display_layer_t
#include "layout_frame.h"
#include "layout_interface.h"

namespace RoundLayout {
    // Layers handled here: GAUGE, PERCENTAGE, TIMER, WEEKLY_BADGE, NOTIFICATION.
    // Background, mascot and WiFi icon stay with the compositor. LAYER_HEADER draws nothing
    // (no touch, no second Account on this Board).
    void draw(display_layer_t layer, const layout_frame_t &f);

    // The arc fills with what is USED.
    float gauge_fill(uint8_t used_pct);
    // Colour level of the arc before the first reading (green, like the number placeholder).
    usage_level_t placeholder_gauge_level();
    // No Header strip: the compositor never touches Accounts for this layout.
    bool has_header_strip();
    int16_t content_dy(uint8_t account_count);
    // The weekly badge shows only the percentage.
    bool weekly_shows_reset();
    // Focus mode only recentres the text on this panel (the mascot is already centred).
    bool focus_clears_background();
    // Draw the Anthrive boot logo with "by:" above it. `stage` is unused (flash data is never DMA'd).
    void draw_boot_logo(uint16_t *stage);
}

LAYOUT_INTERFACE_CHECK(RoundLayout);
