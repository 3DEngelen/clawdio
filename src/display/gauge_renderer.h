#pragma once

#include <stdint.h>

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

    // Render a gauge arc directly to the display
    //   spec        - Arc geometry
    //   percentage  - Fill level (0.0 to 1.0)
    void render(const GaugeSpec &spec, float percentage);

    // Get gauge color for a given percentage
    uint16_t get_color(float percentage);

} // namespace GaugeRenderer
