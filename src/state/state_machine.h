#pragma once

#include "app_state.h"
#include "accounts.h"
#include "inbox.h"

// =============================================================
// State Machine - transition logic behind one inbox
//
// THREADING RULES (the one place they are written down; inbox.h has the queue's side)
//   Who POSTS    any task, through post(): the API task (a parsed Status payload and the
//                control panel's debug override), the display task (touch swipe), the
//                Setup portal / Daemon Mode path (debug override). post() only copies the
//                event into the bounded Inbox under a short critical section.
//   Who APPLIES  only the logic task, in tick() / apply_pending(). Applying an event writes
//                g_app_data and the Accounts slots, and runs the transitions and the engine
//                commands, so there is exactly one writer of the Expression state and of
//                everything the payload carries. The debug override is applied there too,
//                no longer on the API task. enter_debug_state / exit_debug_override /
//                force_state / evaluate / on_account_reading / on_account_swap are the logic
//                task's (or a test's) calls; no other task may call them.
//   Who READS    get_state() and the g_app_data fields are plain reads of values only the
//                logic task writes: other tasks (touch, API poll interval, messenger) may
//                read them but there is NO MUTEX around g_app_data. A read can be one tick
//                old and, for a string, a tick can land in the middle of the copy; a
//                consistent snapshot for the display is the next ticket (#82). Accounts
//                keeps its own recursive mutex (accounts.h): the logic task takes it while
//                applying, the display task for the Header strip.
//   Known exceptions, still direct writes from other tasks, to be posted in #82:
//                request_wake() (one flag, touch), on_link_failure() (API task writes
//                g_app_data.activity / last_error), and g_app_data.wifi_status (WiFi task).
// =============================================================

namespace StateMachine {

    // Initialize state machine
    void init();

    // Safe from ANY task: queue an event for the logic task (see the rules above and the
    // overflow rule in inbox.h). Returns false only when a swipe was rejected because the
    // swipe queue was full.
    bool post(const event_t &e);

    // LOGIC TASK ONLY, every LOGIC_TICK_MS: apply every pending event, then evaluate the
    // transitions at `now_ms`. Returns true if the state changed.
    bool tick(uint32_t now_ms);

    // LOGIC TASK ONLY: apply every pending event without evaluating transitions. The logic
    // task calls it every INBOX_POLL_MS between ticks so a swipe or a payload shows within
    // ~50 ms instead of waiting up to a whole LOGIC_TICK_MS; the transition cadence (and so
    // the random micro-interaction rate) stays one evaluation per LOGIC_TICK_MS.
    void apply_pending(uint32_t now_ms);

    // The queue, for its statistics (dropped_swipes) and for tests (clear). Do not call
    // take() on it outside tick().
    Inbox &inbox();

    // Evaluate state transitions based on current app data (logic task / tests).
    // Returns true if state changed
    bool evaluate();

    // Force a state transition (bypasses normal logic)
    void force_state(app_state_t new_state);

    // Get current state
    app_state_t get_state();

    // Get state name string (for debug logging)
    const char* state_name(app_state_t state);

    // The CLI control panel's "show me any expression on demand" mode.
    // Freezes evaluate() (no automatic transitions) and always shows just
    // the mascot (gauge/%/timer hidden), regardless of which state this is —
    // including re-forcing the state already on screen, unlike force_state()
    // above, which no-ops if there's nothing to transition.
    void enter_debug_state(app_state_t state);

    // Leaves debug mode and immediately re-applies the current state's
    // normal chrome, instead of waiting for the next real transition.
    void exit_debug_override();

    bool is_debug_override();

    // Ask the logic task to wake the device from SLEEPING/YAWNING on its next
    // tick (back to IDLE, backlight full). Safe to call from another task (a single
    // flag, see the known exceptions above); a request made while awake is discarded.
    void request_wake();
    // Call after the displayed account changed, so a per-account problem
    // screen (login required etc.) is re-evaluated at once. Logic task only: a swipe
    // event calls it itself.
    void on_account_swap();

    // The API client reports one Account's reading (slot `a` already holds the new raw values,
    // prev_* are the values it held before). The machine decides what it means: the Account's
    // Activity (error code -> RATE_LIMIT / LOGIN_REQUIRED / ERROR, a missing code for a logged-out
    // account 2) and, for the Displayed account, whether a Weekly window reset asks for a
    // Celebration. `has_err` = the payload carried an error code (even an empty one).
    void on_account_reading(uint8_t index, bool displayed, account_t &a,
                            uint8_t prev_session_pct, uint8_t prev_weekly_pct, bool has_err);

    // The Daemon could not be reached or its answer was unusable: an error Activity. `message`
    // (nullable) becomes the error text; `usage_invalid` also marks the usage reading not valid.
    void on_link_failure(const char *message, bool usage_invalid);

} // namespace StateMachine
