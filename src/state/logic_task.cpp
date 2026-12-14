#include "logic_task.h"
#include "state_machine.h"
#include "app_state.h"
#include "logic_cadence.h"
#include "../display/contextual_messenger.h"
#include "../config/config.h"
#include "../utils/debug.h"

#include <Arduino.h>

// =============================================================
// Logic Task - the only task that applies events and evaluates the state machine.
// Every INBOX_POLL_MS it drains the inbox (a swipe or payload shows within ~50 ms);
// every LOGIC_TICK_MS it also evaluates the transitions (tick). Threading rules: state_machine.h
// =============================================================

static void _logic_task_fn(void *param) {
    LOG_STATE("Logic Task started on Core %d", xPortGetCoreID());
    
    StateMachine::init();
    ContextualMessenger::init();
    
    uint32_t next_tick = millis();
    while (true) {
        const uint32_t now = millis();
        if ((int32_t)(now - next_tick) >= 0) {
            // Apply pending events, then evaluate state transitions
            StateMachine::tick(now);
            ContextualMessenger::tick();
            next_tick = logic_next_tick(next_tick, now, LOGIC_TICK_MS);   // no drift from a late wake-up
        } else {
            StateMachine::apply_pending(now);
        }

        vTaskDelay(pdMS_TO_TICKS(INBOX_POLL_MS));
    }
}

void LogicTask::start() {
    xTaskCreatePinnedToCore(
        _logic_task_fn,
        "logic_task",
        STACK_LOGIC_TASK,
        nullptr,
        PRIO_LOGIC_TASK,
        nullptr,
        CORE_RENDER
    );
}
