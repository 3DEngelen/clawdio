#include "state_machine.h"
#include "app_state.h"
#include "state_transition.h"
#include "../i18n/i18n.h"
#include "accounts.h"
#include "../animation/anim_engine.h"
#include "../display/display_engine.h"
#include "../display/contextual_messenger.h"
#include "../config/config.h"
#include "../utils/debug.h"

#include <Arduino.h>
#include <string.h>

// =============================================================
// State Machine Implementation
// =============================================================

// The rules live in state_transition.cpp (pure, host-tested); this file reads the
// shared data into the rules' inputs and applies what they return to the engines.
static transition_state_t _st = transition_initial(0);
static bool        _debug_override = false;
static volatile bool _swap_requested = false;  // set by the display task (touch swap), consumed by evaluate()
static volatile bool _wake_requested = false;  // set by the display task (touch), consumed by evaluate()

// --- State name strings ---
static const char* _state_names[] = {
    "BOOT", "WIFI_SETUP", "CONNECTING_WIFI", "APP_WIFI_FAILED", "IDLE",
    "THINKING", "READING", "WORKING", "COMPILING",
    "ANSWER_FINISHED", "LOW_TOKENS", "SAD", "ENDING",
    "OVERLOADED", "ERROR", "RATE_LIMITED", "LOGIN_REQUIRED", "SLEEPING", "YAWNING",
    "CELEBRATION", "HAPPY", "LOVE", "COOL"
};

// --- Focus/gauge chrome for a given state ---
// Factored out of _apply_state() so set_debug_override(false) can re-apply
// the current state's normal chrome immediately on unlock, instead of
// waiting for the next real transition to happen to call it.
static void _apply_display_chrome(app_state_t new_state) {
    // Apply Focus Mode and Gauge Mode for specific states
    if (new_state == STATE_CONNECTING_WIFI || new_state == STATE_BOOT) {
        DisplayEngine::set_focus_mode(true, new_state == STATE_BOOT ? I18n::tr(S_HL_BOOTING) : I18n::tr(S_HL_CONNECTING));
        DisplayEngine::set_gauge_mode(1); // GAUGE_MODE_LOADING
    } else if (new_state == STATE_WIFI_SETUP) {
        DisplayEngine::set_focus_mode(true, I18n::tr(S_HL_SETUP_WIFI));
        DisplayEngine::set_gauge_mode(1); // GAUGE_MODE_LOADING
    } else if (new_state == STATE_WIFI_FAILED) {
        DisplayEngine::set_focus_mode(true, I18n::tr(S_HL_OFFLINE));
        DisplayEngine::set_gauge_mode(0); // NORMAL
    } else if (new_state == STATE_ERROR) {
        // g_app_data.last_error is a dynamic error-code string (not a
        // translatable literal) — left exactly as-is when present.
        DisplayEngine::set_focus_mode(true, g_app_data.last_error[0] != '\0' ? g_app_data.last_error : I18n::tr(S_HL_API_ERROR));
        DisplayEngine::set_gauge_mode(0); // NORMAL
    } else if (new_state == STATE_RATE_LIMITED) {
        DisplayEngine::set_focus_mode(true, I18n::tr(S_RATELIM_0));
        DisplayEngine::set_gauge_mode(0); // NORMAL
    } else if (new_state == STATE_LOGIN_REQUIRED) {
        // "FACA LOGIN" (no cedilla) — the 5x7 bitmap font only covers ASCII
        // 32-126, matching the rest of the codebase's accent-free PT strings.
        DisplayEngine::set_focus_mode(true, I18n::tr(S_LOGIN_0));
        DisplayEngine::set_gauge_mode(0); // NORMAL
    } else if (new_state == STATE_SLEEPING || new_state == STATE_YAWNING) {
        DisplayEngine::set_focus_mode(true, new_state == STATE_SLEEPING ? "Zzz..." : "");
        DisplayEngine::set_gauge_mode(5); // GAUGE_MODE_OFF
    } else if (new_state == STATE_CELEBRATION) {
        DisplayEngine::set_focus_mode(true, ""); // Just the mascot
        DisplayEngine::set_gauge_mode(0); // NORMAL
    } else {
        DisplayEngine::set_focus_mode(false, "");

        // Percentage/"Used" text competes visually with the mascot + gauge
        // during activities, so hide it for those and restore it otherwise.
        bool is_activity = (new_state == STATE_THINKING || new_state == STATE_READING ||
                             new_state == STATE_WORKING || new_state == STATE_COMPILING);
        DisplayEngine::set_usage_visible(!is_activity);

        // Gauge dynamic colors for activities
        if (new_state == STATE_THINKING) {
            DisplayEngine::set_gauge_mode(3); // GAUGE_MODE_PULSE_BLUE
        } else if (new_state == STATE_READING) {
            DisplayEngine::set_gauge_mode(2); // GAUGE_MODE_RADAR
        } else if (new_state == STATE_COMPILING) {
            DisplayEngine::set_gauge_mode(1); // GAUGE_MODE_LOADING (spinner fits "building")
        } else if (new_state == STATE_ANSWER_FINISHED) {
            DisplayEngine::set_gauge_mode(4); // GAUGE_MODE_PULSE_GREEN
        } else if (new_state == STATE_COOL) {
            DisplayEngine::set_gauge_mode(6); // GAUGE_MODE_CYBERPUNK
        } else if (new_state == STATE_IDLE) {
            DisplayEngine::set_gauge_mode(7); // GAUGE_MODE_BREATHING
        } else {
            DisplayEngine::set_gauge_mode(0); // GAUGE_MODE_NORMAL
        }
    }

    // The CLI's "show me any expression on demand" mode: whatever state was
    // forced, always show just the mascot — overrides everything above.
    if (_debug_override) {
        DisplayEngine::set_focus_mode(true, "");
        DisplayEngine::set_gauge_mode(0);
    }
}

// --- Apply state change ---
static void _apply_state(app_state_t new_state) {
    if (new_state == _st.current) return;

    const app_state_t old_state = _st.current;
    const state_anim_map_t *map = get_state_anim_map(new_state);
    const transition_enter_plan_t plan = transition_enter(_st, new_state, millis(), map);

    g_app_data.previous_state = old_state;
    g_app_data.current_state = new_state;

    LOG_STATE("Transition: %s -> %s",
              StateMachine::state_name(old_state),
              StateMachine::state_name(new_state));

    // Notify messenger
    ContextualMessenger::on_state_change(new_state);

    _apply_display_chrome(new_state);

    if (map) {
        AnimEngine::set_base_anim(plan.base);
        AnimEngine::play(plan.play, true);
        if (plan.queue != ANIM_NONE) AnimEngine::queue(plan.queue);
        DisplayEngine::set_brightness(map->backlight);
    }
}

// --- Public API ---

void StateMachine::init() {
    _st = transition_initial(millis());
    LOG_STATE("State Machine initialized");
}

static uint32_t _random_bits(void *) { return esp_random(); }

bool StateMachine::evaluate() {
    if (_debug_override) return false;

    transition_inputs_t in;
    in.wifi                = g_app_data.wifi_status;
    in.activity            = g_app_data.activity;
    in.hidden_activity     = ACTIVITY_IDLE;
    // Only the states that read the hidden Account's activity take the Accounts lock.
    if (_st.current == STATE_IDLE || _st.current == STATE_SLEEPING || _st.current == STATE_YAWNING) {
        in.hidden_activity = Accounts::hidden_activity();
    }
    const token_data_t &t  = g_app_data.tokens;
    in.session_pct         = t.session_pct;
    in.warning_pct         = t.warning_pct;
    in.low_pct             = t.low_pct;
    in.critical_pct        = t.critical_pct;
    // Unknown usage (ADR 0004): nothing was ever reported - not valid, not an old reading
    // reused, and the 0 is just the initial value. It must not read as 0%.
    in.usage_known         = t.valid || t.stale || t.session_pct != 0;
    in.weekly_reset        = g_app_data.weekly_reset;
    in.first_message_today = g_app_data.first_message_today;
    in.swap_requested      = _swap_requested;
    in.wake_requested      = _wake_requested;
    _swap_requested = false;
    _wake_requested = false;

    transition_random_t rng = { _random_bits, nullptr };
    const transition_result_t r = transition_evaluate(_st, in, millis(), rng);

    if (r.consume_weekly_reset)  g_app_data.weekly_reset = false;
    if (r.consume_first_message) g_app_data.first_message_today = false;
    if (r.play != ANIM_NONE)     AnimEngine::play(r.play, true);
    if (r.deep_sleep_text)       DisplayEngine::set_focus_mode(true, "...");

    if (r.changed) {
        _apply_state(r.next);
        return true;
    }
    return false;
}

void StateMachine::force_state(app_state_t new_state) {
    _apply_state(new_state);
}

app_state_t StateMachine::get_state() {
    return _st.current;
}

const char* StateMachine::state_name(app_state_t state) {
    if (state < STATE_COUNT) return _state_names[state];
    return "UNKNOWN";
}

void StateMachine::enter_debug_state(app_state_t state) {
    _debug_override = true;
    force_state(state);
    // force_state()/_apply_state() no-ops if `state` is already current —
    // re-apply chrome unconditionally so re-selecting the on-screen
    // expression still (re)engages the debug "just the mascot" look.
    _apply_display_chrome(_st.current);
}

void StateMachine::exit_debug_override() {
    _debug_override = false;
    _apply_display_chrome(_st.current);
}

bool StateMachine::is_debug_override() {
    return _debug_override;
}

void StateMachine::request_wake() {
    _wake_requested = true;
}

void StateMachine::on_account_swap() {
    _swap_requested = true;
}

void StateMachine::on_account_reading(uint8_t index, bool displayed, account_t &a,
                                      uint8_t prev_session_pct, uint8_t prev_weekly_pct, bool has_err) {
    if (!has_err) {
        strncpy(a.err, transition_missing_error(index == 0, a.valid, a.stale), sizeof(a.err) - 1);
        a.err[sizeof(a.err) - 1] = '\0';
    }
    a.activity = transition_reading_activity(a.activity, a.err);
    if (transition_weekly_reset_seen(displayed, prev_session_pct, a.session_pct, prev_weekly_pct, a.weekly_pct)) {
        g_app_data.weekly_reset = true;
    }
}

void StateMachine::on_link_failure(const char *message, bool usage_invalid) {
    if (usage_invalid) g_app_data.tokens.valid = false;
    if (message) {
        strncpy(g_app_data.last_error, message, sizeof(g_app_data.last_error) - 1);
        g_app_data.last_error[sizeof(g_app_data.last_error) - 1] = '\0';
    }
    g_app_data.activity = ACTIVITY_ERROR;
}
