#pragma once

#include <stdint.h>
#include "usage_view.h"   // usage_level_t

// =============================================================
// Gauge Renderer — Circular arc for token usage
// =============================================================

namespace GaugeRenderer {

    // Dynamic Gauge Modes
    typedef enum : uint8_t {
        GAUGE_MODE_NORMAL = 0,    // Standard fill percentage
        GAUGE_MODE_LOADING,       // Spinning arc (Boot/Connecting)
        GAUGE_MODE_RADAR,         // Radar sweep (Reading)
        GAUGE_MODE_PULSE_BLUE,    // Pulsing deep blue (Thinking)
        GAUGE_MODE_PULSE_GREEN,   // Quick green flash (Done)
        GAUGE_MODE_OFF,           // Hidden (Sleep)
        GAUGE_MODE_CYBERPUNK,     // Cyberpunk mode
        GAUGE_MODE_BREATHING      // Gentle pulse for IDLE
    } gauge_mode_t;

    // Geometry of one arc. Angles: 0 = top, clockwise; the arc covers
    // start_deg .. start_deg + sweep_deg.
    struct GaugeSpec {
        int16_t center_x;
        int16_t center_y;
        int16_t radius_outer;
        int16_t radius_inner;
        float   start_deg;
        float   sweep_deg;
        bool    animated;   // Follow the dynamic mode (spinner, pulse, ...)
        bool    fill_is_remaining; // percentage is what is LEFT: colour by 100 - fill (HAS_HERO_LAYOUT boards)
    };

    // Initialize gauge renderer (pre-compute lookup tables)
    void init();

    // Set dynamic gauge mode
    void set_mode(gauge_mode_t mode);

    // Call periodically to animate dynamic modes. Returns true if redraw needed.
    bool tick();

    // Fill level that draws no fill at all (Unknown usage): the empty track only. A fill of 0
    // would still draw a sliver on the first degree.
    static const float GAUGE_FILL_NONE = -1.0f;

    // Render a gauge arc directly to the display
    //   spec        - Arc geometry
    //   percentage  - Fill level (0.0 to 1.0)
    //   level       - Threshold level of the usage shown (computed once by the caller)
    void render(const GaugeSpec &spec, float percentage, usage_level_t level);

    // The one Threshold colour: green / yellow / red for ok / warn / low.
    uint16_t level_color(usage_level_t level);

} // namespace GaugeRenderer
