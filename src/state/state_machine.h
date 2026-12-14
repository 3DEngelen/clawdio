#pragma once

#include "app_state.h"
#include "accounts.h"

// =============================================================
// State Machine — Transition logic
// =============================================================

namespace StateMachine {

    // Initialize state machine
    void init();

    // Evaluate state transitions based on current app data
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
    // tick (back to IDLE, backlight full). Safe to call from another task; a
    // request made while awake is discarded.
    void request_wake();
    // Call after the displayed account changed, so a per-account problem
    // screen (login required etc.) is re-evaluated at once. Safe to call from
    // another task: it only posts a request for the logic task's next tick.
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
