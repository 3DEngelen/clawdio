#include "state_transition.h"
#include "../config/config.h"

#include <string.h>

// =============================================================
// State transition rules - see state_transition.h. No Arduino, no engines.
// =============================================================

#define NO_STATE STATE_COUNT   // "no target" in the tables below

// --- Activity -> state, in one place ---
// The state that mirrors what Claude is doing. ACTIVITY_DONE is not here: only an
// activity state turns it into ANSWER_FINISHED.
static app_state_t _state_for_activity(activity_t a) {
    switch (a) {
        case ACTIVITY_THINKING:       return STATE_THINKING;
        case ACTIVITY_READING:        return STATE_READING;
        case ACTIVITY_WRITING:        return STATE_WORKING;
        case ACTIVITY_BUILDING:       return STATE_COMPILING;
        case ACTIVITY_ERROR:          return STATE_ERROR;
        case ACTIVITY_RATE_LIMIT:     return STATE_RATE_LIMITED;
        case ACTIVITY_LOGIN_REQUIRED: return STATE_LOGIN_REQUIRED;
        default:                      return NO_STATE;
    }
}

static bool _is_problem_activity(activity_t a) {
    return a == ACTIVITY_ERROR || a == ACTIVITY_RATE_LIMIT || a == ACTIVITY_LOGIN_REQUIRED;
}

static bool _is_problem_state(app_state_t s) {
    return s == STATE_ERROR || s == STATE_RATE_LIMITED || s == STATE_LOGIN_REQUIRED;
}

// --- The four work states share one rule set; only these numbers differ ---
#define ACT(a) (1u << (a))
typedef struct {
    app_state_t state;
    uint16_t    switch_to;      // activities it hops to after ACTIVITY_SWITCH_MS (a bit per activity_t)
    uint32_t    idle_after_ms;  // ACTIVITY_IDLE for longer than this -> IDLE
    anim_id_t   escalation;     // one-shot interjection after STATE_ESCALATION_MS (ANIM_NONE = none)
} work_rule_t;

#define ACTIVITY_SWITCH_MS 1500
static const work_rule_t _work_rules[] = {
    { STATE_THINKING,  ACT(ACTIVITY_READING) | ACT(ACTIVITY_WRITING) | ACT(ACTIVITY_BUILDING),  3000, ANIM_CURIOUS    },
    { STATE_READING,   ACT(ACTIVITY_WRITING) | ACT(ACTIVITY_THINKING),                          2000, ANIM_NONE       },
    { STATE_WORKING,   ACT(ACTIVITY_BUILDING) | ACT(ACTIVITY_READING) | ACT(ACTIVITY_THINKING), 2000, ANIM_NONE       },
    { STATE_COMPILING, ACT(ACTIVITY_THINKING) | ACT(ACTIVITY_WRITING),                          3000, ANIM_LOOK_LEFT  },
};

static const work_rule_t *_work_rule(app_state_t s) {
    for (unsigned i = 0; i < sizeof(_work_rules) / sizeof(_work_rules[0]); i++)
        if (_work_rules[i].state == s) return &_work_rules[i];
    return nullptr;
}

transition_state_t transition_initial(uint32_t now_ms) {
    transition_state_t st;
    st.current = STATE_BOOT;
    st.previous = STATE_BOOT;
    st.enter_ms = now_ms;
    st.idle_counter_ms = 0;
    st.consecutive_errors = 0;
    st.escalation_fired = false;
    st.woke_up_recently = false;
    return st;
}

transition_result_t transition_evaluate(transition_state_t &st, const transition_inputs_t &in,
                                        uint32_t now_ms, const transition_random_t &rng) {
    transition_result_t res;
    res.next = st.current;
    res.changed = false;
    res.consume_weekly_reset = false;
    res.consume_first_message = false;
    res.play = ANIM_NONE;
    res.deep_sleep_text = false;

    // After an account swap a per-account problem screen belongs to the account no
    // longer displayed: skip its 5 s hold so this pass re-evaluates straight away.
    if (in.swap_requested && _is_problem_state(st.current)) st.enter_ms = now_ms - 5001;
    const uint32_t in_state_ms = now_ms - st.enter_ms;

    const activity_t activity = in.activity;
    const bool known = in.usage_known;
    const uint8_t pct = in.session_pct;
    app_state_t next = st.current;
    const work_rule_t *work = _work_rule(st.current);

    if (work) {
        if (work->escalation != ANIM_NONE && !st.escalation_fired && in_state_ms > STATE_ESCALATION_MS) {
            res.play = work->escalation;
            st.escalation_fired = true;
        }
        if (in_state_ms > ACTIVITY_SWITCH_MS && (work->switch_to & ACT(activity))) {
            next = _state_for_activity(activity);
        } else if (activity == ACTIVITY_DONE) {
            next = STATE_ANSWER_FINISHED;
        } else if (_is_problem_activity(activity)) {
            next = _state_for_activity(activity);
        } else if (activity == ACTIVITY_IDLE && in_state_ms > work->idle_after_ms) {
            next = STATE_IDLE;
        }
    } else switch (st.current) {

        case STATE_BOOT:
            // USB mode (#89): no WiFi states at all; the first valid line ends the boot.
            if (in.usb_transport) { if (in.link_seen) next = STATE_IDLE; break; }
            next = (in.wifi == APP_WIFI_NEEDS_SETUP) ? STATE_WIFI_SETUP : STATE_CONNECTING_WIFI;
            break;

        case STATE_WIFI_SETUP:
            if (in.wifi == APP_WIFI_CONNECTING) next = STATE_CONNECTING_WIFI;
            break;

        case STATE_CONNECTING_WIFI:
            if (in.wifi == APP_WIFI_CONNECTED) {
                next = STATE_IDLE;
            } else if (in.wifi == APP_WIFI_FAILED && in_state_ms > WIFI_RETRY_DELAY_MS) {
                next = STATE_WIFI_FAILED;
            } else if (in.wifi == APP_WIFI_NEEDS_SETUP) {
                next = STATE_WIFI_SETUP;
            }
            break;

        case STATE_WIFI_FAILED:
            if (in.wifi == APP_WIFI_CONNECTED) next = STATE_IDLE;
            else if (in.wifi == APP_WIFI_CONNECTING) next = STATE_CONNECTING_WIFI;
            break;

        case STATE_IDLE:
            // Special events first.
            if (in.weekly_reset) {
                res.consume_weekly_reset = true;
                next = STATE_CELEBRATION;
                break;
            }
            if (in.first_message_today && activity != ACTIVITY_IDLE) {
                res.consume_first_message = true;
                next = STATE_LOVE;
                break;
            }
            if (st.woke_up_recently && activity != ACTIVITY_IDLE) {
                st.woke_up_recently = false;
                next = STATE_LOVE;
                break;
            }

            // Micro-interactions (look around, blink): LOGIC_TICK_MS is 500 ms, so a 1 in 20
            // roll is about one every 10 seconds.
            if (in_state_ms > 3000 && (rng.next(rng.ctx) % 20) == 0) {
                const uint32_t r = rng.next(rng.ctx) % 3;
                res.play = (r == 0) ? ANIM_LOOK_LEFT : (r == 1) ? ANIM_LOOK_RIGHT : ANIM_BLINK;
            }

            if (_state_for_activity(activity) != NO_STATE) {
                next = _state_for_activity(activity);
                break;
            }

            // Threshold crossings (pct is the used share, so higher is worse). Unknown usage
            // is not 0%: it crosses nothing (ADR 0004).
            if (known) {
                if (pct >= in.critical_pct)     { next = STATE_ENDING;     break; }
                if (pct >= in.low_pct)          { next = STATE_SAD;        break; }
                if (pct >= in.warning_pct)      { next = STATE_LOW_TOKENS; break; }
            }

            // Idle timeout -> yawning -> sleeping. The clock only runs while the hidden
            // Account is idle too (activity on either keeps the device awake).
            if (in.hidden_activity != ACTIVITY_IDLE) {
                st.idle_counter_ms = 0;
            } else {
                st.idle_counter_ms += LOGIC_TICK_MS;
            }
            if (st.idle_counter_ms >= IDLE_TIMEOUT_MS) {
                next = STATE_YAWNING;
                st.idle_counter_ms = 0;
            }

            // Random COOL when tokens are abundant: 1 in 1200 per tick, about one every 10
            // minutes. Needs a real reading: Unknown usage is not "abundant".
            if (known && pct <= TOKEN_GREAT_PCT && (rng.next(rng.ctx) % 1200) == 0) {
                next = STATE_COOL;
            }
            break;

        case STATE_ANSWER_FINISHED:
            if (in_state_ms > 3000) next = STATE_IDLE;
            if (activity == ACTIVITY_THINKING) next = STATE_THINKING;
            break;

        // The Threshold states: a warning overlay, not a lockout, so they keep reflecting
        // Claude's activity exactly like IDLE does.
        case STATE_LOW_TOKENS:
        case STATE_SAD:
        case STATE_ENDING: {
            if (known) {
                if (st.current == STATE_LOW_TOKENS) {
                    if (pct < in.warning_pct)  { next = STATE_IDLE; break; }
                    if (pct >= in.low_pct)     { next = STATE_SAD;  break; }
                } else if (st.current == STATE_SAD) {
                    if (pct < in.low_pct)      { next = STATE_LOW_TOKENS; break; }
                    if (pct >= in.critical_pct){ next = STATE_ENDING;     break; }
                } else {
                    if (pct < in.critical_pct) { next = STATE_SAD;        break; }
                    if (pct >= 100)            { next = STATE_OVERLOADED; break; }
                }
            }
            if (_state_for_activity(activity) != NO_STATE) next = _state_for_activity(activity);
            else if (!known) next = STATE_IDLE;   // no reading, so nothing to be sad about
            break;
        }

        case STATE_OVERLOADED:
            // Dropping under 50% is a token reset; with no reading there is nothing to celebrate.
            if (!known) next = STATE_IDLE;
            else if (pct < 50) next = STATE_CELEBRATION;
            break;

        case STATE_ERROR:
        case STATE_RATE_LIMITED:
        case STATE_LOGIN_REQUIRED:
            // Held 5 s, then back to IDLE once the problem is gone.
            if (_state_for_activity(activity) != st.current && in_state_ms > 5000) next = STATE_IDLE;
            break;

        case STATE_SLEEPING:
            if (activity != ACTIVITY_IDLE || in.hidden_activity != ACTIVITY_IDLE) next = STATE_YAWNING;
            if (in.wifi == APP_WIFI_FAILED && !in.usb_transport) next = STATE_WIFI_FAILED;
            // Deep sleep text after 10 minutes.
            if (in_state_ms > 600000) res.deep_sleep_text = true;
            break;

        case STATE_YAWNING:
            // The yawn plays once, then wake up or fall asleep.
            if (in_state_ms > YAWN_DURATION_MS) {
                next = (activity != ACTIVITY_IDLE || in.hidden_activity != ACTIVITY_IDLE) ? STATE_IDLE : STATE_SLEEPING;
            }
            break;

        case STATE_CELEBRATION:
            if (in_state_ms > 5000) next = STATE_HAPPY;
            break;

        case STATE_HAPPY:
            if (in_state_ms > 5000) {
                // After a weekly reset's CELEBRATION: a guaranteed victory lap instead of
                // leaving COOL to the 1-in-1200 roll.
                next = (st.previous == STATE_CELEBRATION) ? STATE_COOL : STATE_IDLE;
            }
            if (activity == ACTIVITY_THINKING) next = STATE_THINKING;
            break;

        case STATE_LOVE:
            if (in_state_ms > 3000) next = STATE_IDLE;
            break;

        case STATE_COOL:
            if (in_state_ms > 8000) next = STATE_IDLE;
            if (activity != ACTIVITY_IDLE) next = STATE_IDLE;
            break;

        default:
            next = STATE_IDLE;
            break;
    }

    // A touch woke the device: back to IDLE (the idle timer restarts, so it sleeps again only
    // after IDLE_TIMEOUT_MS). A pending WiFi failure wins.
    if (in.wake_requested) {
        if ((st.current == STATE_SLEEPING || st.current == STATE_YAWNING) &&
            (next == st.current || next == STATE_YAWNING)) {
            next = STATE_IDLE;
        }
    }

    // The idle clock only runs in IDLE.
    if (st.current != STATE_IDLE) st.idle_counter_ms = 0;

    res.next = next;
    res.changed = (next != st.current);
    return res;
}

transition_enter_plan_t transition_enter(transition_state_t &st, app_state_t next, uint32_t now_ms,
                                         const state_anim_map_t *map) {
    const app_state_t old_state = st.current;
    st.current = next;
    st.previous = old_state;
    st.enter_ms = now_ms;
    st.escalation_fired = false;

    // Repeated failures make the mascot visibly fed up (ANIM_ANGRY) instead of
    // the same calm loop; a clean IDLE or ANSWER_FINISHED starts the count over.
    if (_is_problem_state(next)) {
        st.consecutive_errors++;
    } else if (next == STATE_IDLE || next == STATE_ANSWER_FINISHED) {
        st.consecutive_errors = 0;
    }

    // A real wake-up: the first activity afterwards is a LOVE ("welcome back").
    if (old_state == STATE_YAWNING && next == STATE_IDLE) st.woke_up_recently = true;

    transition_enter_plan_t plan;
    plan.base = ANIM_NONE;
    plan.play = ANIM_NONE;
    plan.queue = ANIM_NONE;
    if (!map) return plan;

    const bool angry = _is_problem_state(next) && st.consecutive_errors >= ERROR_ANGER_THRESHOLD;
    plan.base = angry ? ANIM_ANGRY : map->primary_anim;
    if (angry) {
        plan.play = ANIM_ANGRY;
    } else if (old_state == STATE_SLEEPING && next == STATE_YAWNING) {
        plan.play = ANIM_YAWNING;      // waking up: yawn, then startle
        plan.queue = ANIM_SURPRISED;
    } else if (next == STATE_YAWNING) {
        plan.play = ANIM_YAWNING;      // falling asleep
    } else if (old_state == STATE_IDLE && (next == STATE_THINKING || next == STATE_WORKING || next == STATE_LOW_TOKENS)) {
        plan.play = ANIM_SURPRISED;
    } else if (old_state == STATE_ERROR && next == STATE_IDLE) {
        plan.play = ANIM_HAPPY;
    } else if (map->enter_anim != ANIM_NONE) {
        plan.play = map->enter_anim;
    } else {
        plan.play = map->primary_anim;
    }
    return plan;
}

// --- Reading policy (#80) ---
activity_t transition_reading_activity(activity_t reported, const char *err) {
    // Priority: local Activity > error > idle.
    if (reported != ACTIVITY_IDLE || err == nullptr || err[0] == '\0') return reported;
    if (strcmp(err, "rate_limit") == 0) return ACTIVITY_RATE_LIMIT;
    if (strcmp(err, "token_expired") == 0 || strcmp(err, "no_token") == 0) return ACTIVITY_LOGIN_REQUIRED;
    return ACTIVITY_ERROR;
}

bool transition_usage_known(bool has_value, bool valid, bool stale) {
    return has_value && (valid || stale);
}

const char *transition_missing_error(bool primary, bool valid, bool stale) {
    return (!primary && !valid && !stale) ? "no_token" : "";
}

bool transition_weekly_reset_seen(bool displayed, uint8_t prev_session, uint8_t session,
                                  uint8_t prev_weekly, uint8_t weekly) {
    if (!displayed) return false;
    return (prev_session >= 20 && session < 10) || (prev_weekly >= 20 && weekly < 10);
}
