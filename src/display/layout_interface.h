#pragma once

// =============================================================
// The interface every Board layout module exposes (spec #64, ADR 0001), as a compile-time
// check. The compositor calls through `namespace Layout = BOARD_LAYOUT;` and has no
// per-Board branch, so a layout whose function has a different signature would only break
// on the Board that uses it. Each layout header ends with LAYOUT_INTERFACE_CHECK(<its
// namespace>): a new Board's layout copies that line and cannot drift from the others.
//
// What this does NOT check: that a layout draws the same SET of layers. Functions cannot be
// enumerated by the compiler; tests/display_baseline_test.cpp --dirty draws every layer
// through the layout and compares the set that paints something with the expected one.
// =============================================================

#include <type_traits>
#include "display_engine.h"   // display_layer_t
#include "layout_frame.h"

#define LAYOUT_INTERFACE_ASSERT(NS, FN, SIG) \
    static_assert(std::is_same<decltype(NS::FN), SIG>::value, #NS "::" #FN " must have signature " #SIG)

#define LAYOUT_INTERFACE_CHECK(NS) \
    LAYOUT_INTERFACE_ASSERT(NS, draw, void(display_layer_t, const layout_frame_t &)); \
    LAYOUT_INTERFACE_ASSERT(NS, gauge_fill, float(uint8_t)); \
    LAYOUT_INTERFACE_ASSERT(NS, placeholder_gauge_level, usage_level_t()); \
    LAYOUT_INTERFACE_ASSERT(NS, has_header_strip, bool()); \
    LAYOUT_INTERFACE_ASSERT(NS, content_dy, int16_t(uint8_t)); \
    LAYOUT_INTERFACE_ASSERT(NS, weekly_shows_reset, bool()); \
    LAYOUT_INTERFACE_ASSERT(NS, focus_clears_background, bool()); \
    LAYOUT_INTERFACE_ASSERT(NS, draw_boot_logo, void(uint16_t *))
