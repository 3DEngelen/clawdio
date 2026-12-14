#include "display_task.h"
#include "display_engine.h"
#include "../config/config.h"
#include "../utils/debug.h"
#include "../input/touch_input.h"
#include "../state/state_machine.h"

#include <Arduino.h>

// =============================================================
// Display Task — Renders dirty layers at ~30 Hz
// =============================================================

static void _display_task_fn(void *param) {
    LOG_DISP("Display Task started on Core %d", xPortGetCoreID());
    
    // Display engine init is done in main before tasks start
    
    uint32_t seen_seq = 0;   // the first snapshot (sequence 1) is always applied
    while (true) {
        // Touch (Core2 only; empty inline elsewhere): same task as the panel
        TouchInput::poll();

        // The state machine's published snapshot is everything the screen shows: copy it
        // (a short critical section) and apply it when it is new. Nothing else of the state
        // machine is read here.
        display_view_t view;
        const uint32_t seq = StateMachine::read_snapshot(view);
        if (seq != seen_seq) {
            seen_seq = seq;
            DisplayEngine::apply(view);
        }

        // Update dynamic animations (gauge modes)
        DisplayEngine::update();

        // Render any dirty layers
        DisplayEngine::render();
        
        // Target ~30 FPS for display refresh
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}

void DisplayTask::start() {
    xTaskCreatePinnedToCore(
        _display_task_fn,
        "disp_task",
        STACK_DISPLAY_TASK,
        nullptr,
        PRIO_DISPLAY_TASK,
        nullptr,
        CORE_RENDER
    );
}
