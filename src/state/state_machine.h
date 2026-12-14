#pragma once

#include "app_state.h"
#include "accounts.h"
#include "inbox.h"
#include "notification_line.h"
#include "../display/view_model.h"

// =============================================================
// State Machine - transition logic behind one inbox
//
// THREADING RULES (the one place they are written down; inbox.h has the queue's side)
//   Who POSTS    any task, through post(): the API task (a parsed Status payload, a link
//                failure, a message for the Notification line, the control panel's debug
//                override), the display task (touch swipe, touch wake), the WiFi task (its
//                connection status), the Setup portal / Daemon Mode path (debug override).
//                post() only copies the event into the bounded Inbox under a short critical
//                section. Nothing else of this module is callable from another task, with the
//                three reads below.
//   Who APPLIES  only the logic task, in tick() / apply_pending(). Applying an event writes
//                the machine's own data and the Accounts slots, and runs the transitions and
//                the engine commands, so there is exactly one writer of the Expression state and
//                of everything the payload carries. enter_debug_state / exit_debug_override /
//                force_state / evaluate / on_account_reading / on_account_swap /
//                on_link_failure / show_focus_text / line() are the logic task's (or a test's)
//                calls; no other task may call them.
//   Who READS    * the display task: read_snapshot() returns a consistent copy of the published
//                  display_view_t (display/view_model.h), made under the inbox lock seam, one
//                  struct copy long. The display task reads nothing else of the machine.
//                * get_state() and activity() are single-byte reads of values only the logic task
//                  writes (the touch gesture and the API poll interval); a read can be one tick
//                  old, which both tolerate.
//                There is NO global app data any more: the machine's data is private to
//                state_machine.cpp. Accounts keeps its recursive mutex (accounts.h), taken by the
//                logic task only.
//   USB mode (Core2, ticket #89): the transport is an event too (EVENT_TRANSPORT, posted once at
//   boot). The serial task posts each valid line as an EVENT_STATUS, and the logic task alone
//   records when the last one was applied; silence for USB_OFFLINE_MS publishes the offline
//   snapshot (link_freshness.h is the rule). The serial task writes nothing here.
//   Nothing is a direct cross-task write: the wake request, the link failure and the WiFi
//   status are events (EVENT_WAKE, EVENT_LINK_FAILURE, EVENT_WIFI), and the messages other tasks
//   put on the Notification line are EVENT_NOTIFY.
//
// WHICH CALLS BELONG TO WHOM (this header, by function)
//   Any task:        post(), read_snapshot(), inbox().dropped_swipes(), get_state(), activity(),
//                    state_name(), is_debug_override() (one-byte reads).
//   Logic task only (or a host test standing in for it; none of these locks anything):
//                    init(), tick(), apply_pending(), evaluate(), force_state(),
//                    enter_debug_state(), exit_debug_override(), on_account_swap(),
//                    on_account_reading(), on_link_failure(), show_focus_text(), line(),
//                    activity_detail(). Other tasks reach the same effects through events
//                    (event_debug_state / event_debug_auto, event_swipe, event_link_failure,
//                    event_notify_*), never by calling these.
//   Tests only:      test_data(), inbox().clear().
//
// THE NOTIFICATION LINE has one owner, NotificationLine (notification_line.h), held here: the
// messenger's narration, the Detail text, the per-Account notice and the link messages are
// priority slots, the highest non-empty one is shown, and the published snapshot carries the
// result. Colliding messages resolve by priority, so the line does not flicker between writers.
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

    // The published display snapshot, copied under a short critical section (the inbox lock
    // seam). Safe from ANY task; the display task is the reader. Returns the snapshot's sequence
    // number: it changes whenever the snapshot may differ from the one read before, so the
    // reader can skip a frame that has nothing new.
    uint32_t read_snapshot(display_view_t &out);

    // The Notification line's owner (logic task only: the messenger asks for narration and Detail
    // through it; other tasks post EVENT_NOTIFY).
    NotificationLine &line();

    // The current 'det' text, and the bound Account's Activity (logic task; activity() is also
    // a one-byte read for the API task's poll interval).
    const char *activity_detail();
    activity_t  activity();

    // Logic task only: a new Focus mode text while Focus mode is on (the messenger's setup
    // and connecting rotation).
    void show_focus_text(const char *text);

    // Tests only: the machine's private data, to arrange a scenario directly.
    machine_data_t &test_data();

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
    // Logic task only: the API task posts event_link_failure().
    void on_link_failure(const char *message, bool usage_invalid);

} // namespace StateMachine
