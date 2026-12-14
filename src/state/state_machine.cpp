#include "state_machine.h"
#include "app_state.h"
#include "state_transition.h"
#include "../i18n/i18n.h"
#include "accounts.h"
#include "inbox_lock.h"
#include "../api/status_payload.h"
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
static Inbox       _inbox(inbox_platform_lock());
static bool        _debug_override = false;
static volatile bool _swap_requested = false;  // set while applying a swipe event, consumed by evaluate()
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
static void _apply_state(app_state_t new_state, uint32_t now) {
    if (new_state == _st.current) return;

    const app_state_t old_state = _st.current;
    const state_anim_map_t *map = get_state_anim_map(new_state);
    const transition_enter_plan_t plan = transition_enter(_st, new_state, now, map);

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

static bool _evaluate(uint32_t now) {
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
    const transition_result_t r = transition_evaluate(_st, in, now, rng);

    if (r.consume_weekly_reset)  g_app_data.weekly_reset = false;
    if (r.consume_first_message) g_app_data.first_message_today = false;
    if (r.play != ANIM_NONE)     AnimEngine::play(r.play, true);
    if (r.deep_sleep_text)       DisplayEngine::set_focus_mode(true, "...");

    if (r.changed) {
        _apply_state(r.next, now);
        return true;
    }
    return false;
}

bool StateMachine::evaluate() { return _evaluate(millis()); }

void StateMachine::force_state(app_state_t new_state) {
    _apply_state(new_state, millis());
}

app_state_t StateMachine::get_state() {
    return _st.current;
}

const char* StateMachine::state_name(app_state_t state) {
    if (state < STATE_COUNT) return _state_names[state];
    return "UNKNOWN";
}

static void _enter_debug_state(app_state_t state, uint32_t now) {
    _debug_override = true;
    _apply_state(state, now);
    // force_state()/_apply_state() no-ops if `state` is already current —
    // re-apply chrome unconditionally so re-selecting the on-screen
    // expression still (re)engages the debug "just the mascot" look.
    _apply_display_chrome(_st.current);
}

void StateMachine::enter_debug_state(app_state_t state) { _enter_debug_state(state, millis()); }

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

// --- Inbox: post from any task, apply in the logic task's tick ---

static void _copy_str(char *dst, size_t n, const char *src) {
    strncpy(dst, src, n - 1);
    dst[n - 1] = '\0';
}

// Writes one parsed account's raw readings into its slot. Fields the payload omits keep
// their last value. What the reading means (Activity for an error code, Celebration on a
// Weekly window reset) is on_account_reading().
static void _apply_account(uint8_t index, const status_account_t &p) {
    account_t &a = Accounts::slot(index);
    const uint8_t prev_session = a.session_pct, prev_weekly = a.weekly_pct;

    if (p.has_s) a.session_pct = p.s;
    if (p.has_sr) a.session_reset_min = p.sr;
    if (p.has_w) a.weekly_pct = p.w;
    if (p.has_wr) a.weekly_reset_min = p.wr;
    if (p.has_ok) a.valid = p.ok;
    if (p.has_st) a.stale = p.st;
    if (p.has_lbl) _copy_str(a.label, sizeof(a.label), p.lbl);

    a.err[0] = '\0';
    if (p.has_err) _copy_str(a.err, sizeof(a.err), p.err);

    // Usage-source health. Absent from old daemons: the slot keeps "" and
    // nothing about the display changes.
    if (p.has_pi) a.poll_sec = p.pi;
    if (p.has_hs) _copy_str(a.hs, sizeof(a.hs), p.hs);

    a.activity = p.act;
    StateMachine::on_account_reading(index, index == Accounts::displayed(), a, prev_session, prev_weekly, p.has_err);
}

// Applies one parsed Status payload (logic task). This is what the API client used to do
// field by field on its own task.
static void _apply_status(const status_payload_t &sp, uint32_t now) {
    // Slots, bind and publish form one step: a touch swap must not see (or bind)
    // half-updated slots. Nothing below blocks.
    Accounts::Guard accounts_guard;
    Accounts::set_count(sp.has_a2 ? 2 : 1);
    _apply_account(0, sp.account[0]);
    if (sp.has_a2) _apply_account(1, sp.account[1]);

    if (sp.account[0].has_pi) g_app_data.tokens.poll_interval_sec = sp.account[0].pi;

    // GUI-configurable usage-% thresholds (Settings page). Omitted entirely by payloads
    // that don't set them (e.g. the CLI): the field keeps whatever it was (config.h's
    // TOKEN_*_PCT on first boot).
    if (sp.has_twp) g_app_data.tokens.warning_pct = sp.twp;
    if (sp.has_tlp) g_app_data.tokens.low_pct = sp.tlp;
    if (sp.has_tcp) g_app_data.tokens.critical_pct = sp.tcp;

    if (sp.has_src) _copy_str(g_app_data.tokens.source, sizeof(g_app_data.tokens.source), sp.src);
    else            strcpy(g_app_data.tokens.source, "api");

    // 'lang': UI language. Omitted payloads (e.g. from the CLI) leave the current value
    // untouched: a single dropped or malformed packet must not flip the language back.
    if (sp.has_lang) _copy_str(g_app_data.lang, sizeof(g_app_data.lang), sp.lang);

    if (sp.has_det) _copy_str(g_app_data.activity_detail, sizeof(g_app_data.activity_detail), sp.det);
    else            g_app_data.activity_detail[0] = '\0';

    // Rebind the displayed account into g_app_data (tokens, activity, error), then show it.
    // 'det' belongs to account 1 and is cleared by bind() when account 2 is displayed.
    Accounts::set_link_ok(true);
    Accounts::bind();
    Accounts::publish();

    g_app_data.tokens.fresh = true;
    g_app_data.last_api_update_ms = now;

    LOG_API("Status: 5h=%d%% (reset %luh %02lum), 7d=%d%%",
            g_app_data.tokens.session_pct,
            (unsigned long)(g_app_data.tokens.session_reset_min / 60), (unsigned long)(g_app_data.tokens.session_reset_min % 60),
            g_app_data.tokens.weekly_pct);
}

bool StateMachine::post(const event_t &e) { return _inbox.post(e); }

Inbox &StateMachine::inbox() { return _inbox; }

void StateMachine::apply_pending(uint32_t now_ms) {
    // The event is a local copy: the inbox lock is not held while it is applied.
    event_t e;
    while (_inbox.take(e)) {
        switch (e.kind) {
            case EVENT_STATUS:
                _apply_status(e.status, now_ms);
                break;
            case EVENT_SWIPE:
                // Left and right both pick "the other Account": at most two exist. The
                // Displayed account is not persisted (ADR 0003); boot shows account 1.
                if (Accounts::select(1 - Accounts::displayed())) on_account_swap();
                break;
            case EVENT_DEBUG:
                // Control-panel debug override: force any single state on screen (the
                // payload's readings were applied above, this only controls what the
                // machine and display show). "auto" hands control back.
                if (e.debug.force == FORCE_AUTO) exit_debug_override();
                else                              _enter_debug_state(e.debug.state, now_ms);
                break;
            default:
                break;
        }
    }
}

bool StateMachine::tick(uint32_t now_ms) {
    apply_pending(now_ms);
    return _evaluate(now_ms);
}
