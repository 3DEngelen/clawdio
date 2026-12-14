#include "touch_input.h"

#if defined(HAS_TOUCH) && HAS_TOUCH

#include "touch_gesture.h"
#include "../display/panel.h"
#include "../display/display_engine.h"
#include "../state/state_machine.h"
#include "../utils/debug.h"

static TouchGesture _gesture({ TOUCH_SWIPE_MIN_PX, TOUCH_TAP_MAX_PX, HEADER_STRIP_H });

void TouchInput::poll() {
    int16_t x = 0, y = 0;
    const Panel::touch_read_t r = Panel::touch_read(x, y);

    const app_state_t st = StateMachine::get_state();
    const touch_context_t ctx = {
        st == STATE_SLEEPING || st == STATE_YAWNING,
        DisplayEngine::is_focus_mode(),
        DisplayEngine::account_count(),   // from the snapshot the display task last applied
        // Login required belongs to the displayed account, so it must stay
        // swappable or the device traps you on the broken account.
        st == STATE_LOGIN_REQUIRED,
    };

    // A failed read is not a finger-up: the gesture holds the touch through a
    // short bus glitch instead of ending it with a partial swipe.
    const touch_action_t action = (r == Panel::TOUCH_READ_ERROR)
        ? _gesture.bus_error(ctx)
        : _gesture.update(r == Panel::TOUCH_DOWN, x, y, ctx);

    switch (action) {
        case TOUCH_WAKE:
            LOG_DISP("Touch: wake");
            StateMachine::post(event_wake());
            break;
        case TOUCH_SWAP:
            LOG_DISP("Touch: swap account");
            // Posted, not applied here: the logic task picks the other Account on its next
            // tick (state_machine.h). The gesture already checked that 2 Accounts exist.
            // A rejected swipe (queue full, see inbox.h) is logged: it can only happen when the
            // logic task has stalled, and then the log is the only trace of it.
            if (!StateMachine::post(event_swipe(SWIPE_LEFT))) {
                LOG_DISP("Touch: swap rejected, inbox full (%lu dropped)",
                         (unsigned long)StateMachine::inbox().dropped_swipes());
            }
            break;
        default:
            break;
    }
}

#endif
