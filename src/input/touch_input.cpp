#include "touch_input.h"

#if defined(HAS_TOUCH) && HAS_TOUCH

#include "touch_gesture.h"
#include "../display/panel.h"
#include "../display/display_engine.h"
#include "../state/accounts.h"
#include "../state/state_machine.h"
#include "../utils/debug.h"

static TouchGesture _gesture({ TOUCH_SWIPE_MIN_PX, TOUCH_TAP_MAX_PX, HEADER_STRIP_H });

void TouchInput::poll() {
    int16_t x = 0, y = 0;
    const bool down = Panel::touch_read(x, y);

    const app_state_t st = StateMachine::get_state();
    const touch_context_t ctx = {
        st == STATE_SLEEPING || st == STATE_YAWNING,
        DisplayEngine::is_focus_mode(),
        Accounts::count(),
        // Login required belongs to the displayed account, so it must stay
        // swappable or the device traps you on the broken account.
        st == STATE_LOGIN_REQUIRED,
    };

    switch (_gesture.update(down, x, y, ctx)) {
        case TOUCH_WAKE:
            LOG_DISP("Touch: wake");
            StateMachine::request_wake();
            break;
        case TOUCH_SWAP:
            LOG_DISP("Touch: swap account");
            if (Accounts::select(1 - Accounts::displayed())) {
                StateMachine::on_account_swap();
            }
            break;
        default:
            break;
    }
}

#endif
