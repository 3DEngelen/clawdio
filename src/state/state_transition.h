#pragma once

// =============================================================
// State transition rules (spec #66, step 1) - pure, no hardware.
//
// The Expression state rules as a function of (state, inputs, time, random
// source). No Arduino, no FreeRTOS, no engine calls: every effect is returned
// as data and the shell (state_machine.cpp) applies it. Host-tested in
// tests/state_transition_test.cpp (and, through the shell, in
// tests/state_machine_test.cpp).
//
// Usage: build transition_inputs_t from the shared data, call
// transition_evaluate(); when result.changed, call transition_enter() for the
// bookkeeping and the animation plan of the new state.
// =============================================================

#include <stdint.h>
#include "app_state.h"

// What the machine remembers between passes (owned by the logic task).
typedef struct {
    app_state_t current;
    app_state_t previous;
    uint32_t    enter_ms;            // clock reading when `current` was entered
    uint32_t    idle_counter_ms;     // IDLE time with both Accounts idle
    uint8_t     consecutive_errors;  // problem states entered since the last clean IDLE
    bool        escalation_fired;    // one-shot interjection of a long THINKING/COMPILING stay
    bool        woke_up_recently;    // YAWNING -> IDLE happened; the next activity is a LOVE
} transition_state_t;

// What the machine reads on a pass.
typedef struct {
    wifi_status_t wifi;
    activity_t    activity;            // Displayed account
    activity_t    hidden_activity;     // the other Account (keeps the device awake)
    uint8_t       session_pct;         // used share of the Session window, 0..100
    uint8_t       warning_pct;         // Thresholds: >= -> LOW_TOKENS
    uint8_t       low_pct;             //             >= -> SAD
    uint8_t       critical_pct;        //             >= -> ENDING (100 -> OVERLOADED)
    bool          usage_known;         // false = Unknown usage: session_pct means nothing (ADR 0004)
    bool          weekly_reset;        // pending Weekly window reset (CELEBRATION once)
    bool          first_message_today; // pending first activity of the day (LOVE once)
    bool          swap_requested;      // Displayed account changed since the last pass
    bool          wake_requested;      // touch woke the device since the last pass
    bool          usb_transport;       // USB mode (#89): no WiFi states are ever entered
    bool          link_seen;           // USB mode: a valid Status line has arrived since boot
} transition_inputs_t;

// Random source: returns 32 random bits. A test passes a scripted one.
typedef struct {
    uint32_t (*next)(void *ctx);
    void      *ctx;
} transition_random_t;

// What a pass asks the shell to do.
typedef struct {
    app_state_t next;                  // == current when nothing changes
    bool        changed;
    bool        consume_weekly_reset;  // clear inputs.weekly_reset
    bool        consume_first_message; // clear inputs.first_message_today
    anim_id_t   play;                  // one-shot animation now (micro-interaction, escalation); ANIM_NONE = none
    bool        deep_sleep_text;       // show "..." instead of "Zzz..." (SLEEPING for over 10 minutes)
} transition_result_t;

// What entering a state plays (map = the state's row of the animation table).
typedef struct {
    anim_id_t base;                    // looping base animation
    anim_id_t play;                    // forced one-shot on entry
    anim_id_t queue;                   // played after `play`; ANIM_NONE = none
} transition_enter_plan_t;

// One logic pass. Updates st's timers (idle clock, escalation, swap hold) but does not
// change `current`: the shell applies a changed state with transition_enter().
transition_result_t transition_evaluate(transition_state_t &st, const transition_inputs_t &in,
                                        uint32_t now_ms, const transition_random_t &rng);

// Switch st to `next` (must differ from st.current) and return what to play.
transition_enter_plan_t transition_enter(transition_state_t &st, app_state_t next, uint32_t now_ms,
                                         const state_anim_map_t *map);

// A fresh machine: BOOT, clock started at now_ms.
transition_state_t transition_initial(uint32_t now_ms);

// --- Reading policy (#80): what a reported reading means ---
// The API client only reports readings (HTTP, parsing, posting). What they mean for the
// screen is decided here, pure and host-tested.

// The Activity of one Account: its local Activity wins; with none, an error code maps to
// RATE_LIMIT ("rate_limit"), LOGIN_REQUIRED ("token_expired", "no_token") or ERROR (any other).
activity_t transition_reading_activity(activity_t reported, const char *err);

// The error code an Account gets when the Daemon sent none: an older Daemon sends none for
// account 2, so a logged-out account (not valid, not merely stale) reads as "no_token".
// "" for anything else. `primary` = account 1.
const char *transition_missing_error(bool primary, bool valid, bool stale);

// Unknown usage, defined once (ADR 0004) for the display's `known` flags and the rules'
// `usage_known` input: a reading is known only when a real value was ever reported for it
// (`has_value`: the Daemon sent the number, it is not the slot's initial 0) AND the reading is
// valid or an old one reused (stale). A valid 0% is known; a stale reading with no value behind
// it, a failed auth (neither valid nor stale) and absent usage fields are unknown.
bool transition_usage_known(bool has_value, bool valid, bool stale);

// A Weekly window reset (Celebration): the Displayed account's Session or Weekly usage fell
// from >= 20 to < 10 between two readings. Edge-triggered on the previous reading, so it is
// true for one payload per reset, not for every payload that reads low.
bool transition_weekly_reset_seen(bool displayed, uint8_t prev_session, uint8_t session,
                                  uint8_t prev_weekly, uint8_t weekly);
