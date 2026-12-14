#pragma once

#include <stdint.h>
#include "view_model.h"
#include "../config/config.h"

// =============================================================
// Display Engine — Dirty-region compositor
// =============================================================

// Dirty layer flags
typedef enum : uint8_t {
    LAYER_BACKGROUND  = 0,    // Full-screen background (boot only)
    LAYER_GAUGE       = 1,    // Token gauge arc
    LAYER_MASCOT      = 2,    // Mascot sprite (128×128)
    LAYER_PERCENTAGE  = 3,    // Token percentage text
    LAYER_TIMER       = 4,    // Reset timer text
    LAYER_WIFI_ICON   = 5,    // WiFi status icon
    LAYER_NOTIFICATION = 6,   // Bottom notification text
    LAYER_WEEKLY_BADGE = 7,   // Secondary 7-day usage readout (always visible)
    LAYER_HEADER      = 8,    // Account strip (the Core2 layout with 2+ accounts; a no-op elsewhere)

    LAYER_COUNT
} display_layer_t;

namespace DisplayEngine {

    // Initialize the display engine and allocate buffers
    void init();
    
    // Play the boot signature animation
    void play_boot_animation();

    // Mark a layer as needing redraw
    void mark_dirty(display_layer_t layer);

    // Render all dirty layers to the display
    // Called from the Display Task each frame
    void render();

    // Force redraw of all layers
    void redraw_all();

    // Update internal animations (e.g. dynamic gauge). 
    // Called from the Display Task before render.
    void update();

    // Update sprite buffer with new frame data
    // Called from Animation Task when frame changes
    void update_sprite(const uint16_t *frame_data);

    // Show a snapshot of the state machine (ticket #82): the ONLY way the screen's content
    // changes. The display task copies the published display_view_t (see the state machine module)
    // and hands it here; nothing else calls into the engine from another task. What differs from
    // the previous snapshot marks its layers dirty; an identical one does nothing. Display task only.
    void apply(const display_view_t &view);

    // True while the centred-mascot focus layout is showing (boot, offline,
    // errors, sleeping, activity states...). Touch swaps are ignored then.
    bool is_focus_mode();

    // Accounts in the Header strip as last applied (1 until a snapshot says otherwise).
    uint8_t account_count();

} // namespace DisplayEngine
