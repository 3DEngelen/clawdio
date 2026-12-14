#include "state_machine.h"
#include "app_state.h"
#include "state_transition.h"
#include "../i18n/i18n.h"
#include "accounts.h"
#include "inbox_lock.h"
#include "../api/status_payload.h"
#include "notification_line.h"
#include "../animation/anim_engine.h"
#include "../display/view_model.h"
#include "../display/usage_view.h"
#include "../display/health_view.h"
#include "../display/header_strip.h"
#include "../display/contextual_messenger.h"
#include "../config/config.h"
#include "link_freshness.h"
#include "../utils/debug.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

// =============================================================
// State Machine Implementation
// =============================================================

// The USB transport (ticket #89) exists on the Core2 only; the C3 build compiles none of it.
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
#define USB_TRANSPORT 1
#else
#define USB_TRANSPORT 0
#endif

// The rules live in state_transition.cpp (pure, host-tested); this file reads the
// shared data into the rules' inputs and applies what they return to the engines.
static transition_state_t _st = transition_initial(0);
static Inbox       _inbox(inbox_platform_lock());
// NOTE: positional initialisation (the riscv32 GCC 8.4 mis-parses designated initialisers of nested aggregates).
static const machine_data_t _data_initial = {
    APP_WIFI_OFF,           // wifi_status
    ACTIVITY_IDLE,          // activity
    { 0, 0, 0, 0, 60, false, false, false, false, false, "",
      TOKEN_WARNING_PCT, TOKEN_LOW_PCT, TOKEN_CRITICAL_PCT }, // tokens
    0,                      // last_api_update_ms
    true,                   // first_message_today
    false,                  // weekly_reset
    "",                     // last_error
    ""                      // activity_detail
};
static machine_data_t D = _data_initial;     // the state machine's own data: logic task only
static NotificationLine _line;               // the one owner of the Notification line (notification_line.h)
static volatile uint8_t _activity_pub = ACTIVITY_IDLE;   // for the API task's poll interval (one byte, written by the logic task)

// The display snapshot (view_model.h). _view is the working copy only the logic task touches;
// _published is the copy the display task reads, replaced whole under the inbox lock seam.
static display_view_t _view = display_view_initial();
static display_view_t _published = display_view_initial();
static uint32_t       _seq = 1;              // bumped on every publish that changed something
static bool        _debug_override = false;
static volatile bool _swap_requested = false;  // set while applying a swipe event, consumed by evaluate()
static volatile bool _wake_requested = false;  // set while applying EVENT_WAKE (touch posts it), consumed by evaluate()

// --- USB transport (ticket #89; Core2 only, the C3 compiles none of it) ---
// The transport is an event (EVENT_TRANSPORT, posted once at boot). In USB mode there is no WiFi
// task and no polling: the only source is the Daemon's lines on the serial port, each one an
// EVENT_STATUS like any other payload. The logic task alone tracks when the last one was applied
// (the serial task never writes here); once USB_OFFLINE_MS pass without one the published
// snapshot shows the offline message instead of stale data (_apply_offline), and the next valid
// line brings the data back at once. Offline is an overlay on the published copy only: the
// working copy and the machine's states are untouched, so recovery needs no special case.
#if USB_TRANSPORT
static bool     _usb_mode = false;
static bool     _link_seen = false;     // a valid line has been applied since boot
static bool     _offline = false;       // USB mode and the last valid line is older than USB_OFFLINE_MS
static uint32_t _last_line_ms = 0;      // logic task clock when the last valid line was applied
static display_view_t _shown;           // the overlaid copy (static: the logic task's stack is small)

// Unknown usage, never a number (ADR 0004): the old reading is not offered, not even as 0%. The
// Header strip is cleared too (one Account, no label, no dot): a label and dot of a possibly stale
// second Account would claim a live link, and the Focus screen shows no strip anyway.
static void _apply_offline(display_view_t &v) {
    v.header.account_count = 1;
    v.header.displayed = 0;
    v.header.label[0] = '\0';
    v.header.hidden_dot = HDOT_OFF;
    v.header.hidden_attention = false;
    v.focus = true;
    strncpy(v.focus_text, I18n::tr(S_HL_NO_DATA), sizeof(v.focus_text) - 1);
    v.focus_text[sizeof(v.focus_text) - 1] = '\0';
    v.session.known = false;
    v.weekly.known = false;
    v.stale = false;
    v.usage_visible = false;
    v.notification[0] = '\0';
    v.detail[0] = '\0';
}

// The offline screen shows from boot until the first valid line (the initial snapshot is
// Unknown usage, drawn as "--") and again whenever the link goes silent (ADR 0004).
static bool _show_offline() { return _usb_mode && (!_link_seen || _offline); }

static void _update_link(uint32_t now) {
    if (!_usb_mode) return;
    const bool off = !link_is_fresh(link_age_ms(now, _last_line_ms), USB_OFFLINE_MS);
    if (off && !_offline) Accounts::set_link_ok(false);   // without a Daemon nobody is "working"
    _offline = off;
}
#endif

// --- The display snapshot ---

static void _set_focus(bool on, const char *text) {
    _view.focus = on;
    if (on && text) {
        strncpy(_view.focus_text, text, sizeof(_view.focus_text) - 1);
        _view.focus_text[sizeof(_view.focus_text) - 1] = '\0';
    }
}

// Each request restarts the mode's animation, even for the same mode (gauge_seq tells the compositor).
static void _set_gauge(uint8_t mode) {
    _view.gauge_mode = mode;
    _view.gauge_seq++;
}

static uint8_t _wifi_icon(wifi_status_t w) {
    if (w == APP_WIFI_CONNECTED) return 2;
    if (w == APP_WIFI_CONNECTING || w == APP_WIFI_NEEDS_SETUP) return 1;   // setup: the AP is up and waiting, not a red X
    return 0;
}

// Rebuilds everything derived from the current data, then publishes the snapshot if it changed.
// Runs at the end of every logic-task entry point that can change what the screen shows.
static void _publish() {
    // Header strip: copy out of Accounts here, in the logic task, never in the display task.
    {
        Accounts::Guard guard;
        header_view_t &hv = _view.header;
        hv.account_count = Accounts::count();
        hv.displayed = Accounts::displayed();
        header_label(hv.label, sizeof(hv.label), Accounts::slot(hv.displayed).label, hv.displayed);
        hv.hidden_attention = Accounts::hidden_needs_attention(D.tokens.critical_pct);
    }
    _view.wifi = _wifi_icon(D.wifi_status);
#if USB_TRANSPORT
    if (_usb_mode) _view.wifi = 3;   // hidden: there is no WiFi to show
#endif
    _activity_pub = D.activity;
    strncpy(_view.notification, _line.text(), sizeof(_view.notification) - 1);
    _view.notification[sizeof(_view.notification) - 1] = '\0';
    strncpy(_view.detail, D.activity_detail, sizeof(_view.detail) - 1);
    _view.detail[sizeof(_view.detail) - 1] = '\0';

    const display_view_t *out = &_view;
#if USB_TRANSPORT
    if (_show_offline()) { _shown = _view; _apply_offline(_shown); out = &_shown; }
#endif
    if (display_view_equal(*out, _published)) return;   // field-wise: padding and bytes after a NUL are not a change
    const inbox_lock_t &l = inbox_platform_lock();   // the lock seam of #81: a short critical section around one struct copy
    if (l.lock) l.lock(l.ctx);
    memcpy(&_published, out, sizeof(_view));
    _seq++;
    if (l.unlock) l.unlock(l.ctx);
}

uint32_t StateMachine::read_snapshot(display_view_t &out) {
    const inbox_lock_t &l = inbox_platform_lock();
    if (l.lock) l.lock(l.ctx);
    memcpy(&out, &_published, sizeof(out));
    const uint32_t seq = _seq;
    if (l.unlock) l.unlock(l.ctx);
    return seq;
}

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
        _set_focus(true, new_state == STATE_BOOT ? I18n::tr(S_HL_BOOTING) : I18n::tr(S_HL_CONNECTING));
        _set_gauge(1); // GAUGE_MODE_LOADING
    } else if (new_state == STATE_WIFI_SETUP) {
        _set_focus(true, I18n::tr(S_HL_SETUP_WIFI));
        _set_gauge(1); // GAUGE_MODE_LOADING
    } else if (new_state == STATE_WIFI_FAILED) {
        _set_focus(true, I18n::tr(S_HL_OFFLINE));
        _set_gauge(0); // NORMAL
    } else if (new_state == STATE_ERROR) {
        // D.last_error is a dynamic error-code string (not a
        // translatable literal) — left exactly as-is when present.
        _set_focus(true, D.last_error[0] != '\0' ? D.last_error : I18n::tr(S_HL_API_ERROR));
        _set_gauge(0); // NORMAL
    } else if (new_state == STATE_RATE_LIMITED) {
        _set_focus(true, I18n::tr(S_RATELIM_0));
        _set_gauge(0); // NORMAL
    } else if (new_state == STATE_LOGIN_REQUIRED) {
        // "FACA LOGIN" (no cedilla) — the 5x7 bitmap font only covers ASCII
        // 32-126, matching the rest of the codebase's accent-free PT strings.
        _set_focus(true, I18n::tr(S_LOGIN_0));
        _set_gauge(0); // NORMAL
    } else if (new_state == STATE_SLEEPING || new_state == STATE_YAWNING) {
        _set_focus(true, new_state == STATE_SLEEPING ? "Zzz..." : "");
        _set_gauge(5); // GAUGE_MODE_OFF
    } else if (new_state == STATE_CELEBRATION) {
        _set_focus(true, ""); // Just the mascot
        _set_gauge(0); // NORMAL
    } else {
        _set_focus(false, "");

        // Percentage/"Used" text competes visually with the mascot + gauge
        // during activities, so hide it for those and restore it otherwise.
        bool is_activity = (new_state == STATE_THINKING || new_state == STATE_READING ||
                             new_state == STATE_WORKING || new_state == STATE_COMPILING);
        _view.usage_visible = !is_activity;

        // Gauge dynamic colors for activities
        if (new_state == STATE_THINKING) {
            _set_gauge(3); // GAUGE_MODE_PULSE_BLUE
        } else if (new_state == STATE_READING) {
            _set_gauge(2); // GAUGE_MODE_RADAR
        } else if (new_state == STATE_COMPILING) {
            _set_gauge(1); // GAUGE_MODE_LOADING (spinner fits "building")
        } else if (new_state == STATE_ANSWER_FINISHED) {
            _set_gauge(4); // GAUGE_MODE_PULSE_GREEN
        } else if (new_state == STATE_COOL) {
            _set_gauge(6); // GAUGE_MODE_CYBERPUNK
        } else if (new_state == STATE_IDLE) {
            _set_gauge(7); // GAUGE_MODE_BREATHING
        } else {
            _set_gauge(0); // GAUGE_MODE_NORMAL
        }
    }

    // The CLI's "show me any expression on demand" mode: whatever state was
    // forced, always show just the mascot — overrides everything above.
    if (_debug_override) {
        _set_focus(true, "");
        _set_gauge(0);
    }
}

// --- Apply state change ---
static void _apply_state(app_state_t new_state, uint32_t now) {
    if (new_state == _st.current) return;

    const app_state_t old_state = _st.current;
    const state_anim_map_t *map = get_state_anim_map(new_state);
    const transition_enter_plan_t plan = transition_enter(_st, new_state, now, map);

    LOG_STATE("Transition: %s -> %s",
              StateMachine::state_name(old_state),
              StateMachine::state_name(new_state));

    _apply_display_chrome(new_state);

    // Notify messenger (it asks for its narration through line())
    ContextualMessenger::on_state_change(new_state);

    if (map) {
        AnimEngine::set_base_anim(plan.base);
        AnimEngine::play(plan.play, true);
        if (plan.queue != ANIM_NONE) AnimEngine::queue(plan.queue);
        _view.brightness = map->backlight;
    }
}

// --- Public API ---

void StateMachine::init() {
    _st = transition_initial(millis());
    D = _data_initial;
    _line.reset();
    _view = display_view_initial();
    _debug_override = false;
    _swap_requested = false;
    _wake_requested = false;
    _activity_pub = ACTIVITY_IDLE;
#if USB_TRANSPORT
    _usb_mode = false; _link_seen = false; _offline = false;
    _last_line_ms = millis();
#endif
    _publish();
    LOG_STATE("State Machine initialized");
}

static uint32_t _random_bits(void *) { return esp_random(); }

static bool _evaluate_rules(uint32_t now) {
    if (_debug_override) return false;

    transition_inputs_t in;
    in.wifi                = D.wifi_status;
    in.activity            = D.activity;
    in.hidden_activity     = ACTIVITY_IDLE;
    // Only the states that read the hidden Account's activity take the Accounts lock.
    if (_st.current == STATE_IDLE || _st.current == STATE_SLEEPING || _st.current == STATE_YAWNING) {
        in.hidden_activity = Accounts::hidden_activity();
    }
    const token_data_t &t  = D.tokens;
    in.session_pct         = t.session_pct;
    in.warning_pct         = t.warning_pct;
    in.low_pct             = t.low_pct;
    in.critical_pct        = t.critical_pct;
    // Unknown usage (ADR 0004): the same definition the display's known flags use.
    in.usage_known         = transition_usage_known(t.has_session, t.valid, t.stale);
    in.weekly_reset        = D.weekly_reset;
    in.first_message_today = D.first_message_today;
    in.swap_requested      = _swap_requested;
    in.wake_requested      = _wake_requested;
    _swap_requested = false;
    _wake_requested = false;
#if USB_TRANSPORT
    in.usb_transport = _usb_mode;
    in.link_seen     = _link_seen;
    if (_offline) {   // stale data decides nothing: no old activity, no Threshold on an old reading
        in.activity = ACTIVITY_IDLE;
        in.hidden_activity = ACTIVITY_IDLE;
        in.usage_known = false;
    }
#endif

    transition_random_t rng = { _random_bits, nullptr };
    const transition_result_t r = transition_evaluate(_st, in, now, rng);

    if (r.consume_weekly_reset)  D.weekly_reset = false;
    if (r.consume_first_message) D.first_message_today = false;
    if (r.play != ANIM_NONE)     AnimEngine::play(r.play, true);
    if (r.deep_sleep_text)       _set_focus(true, "...");

    if (r.changed) {
        _apply_state(r.next, now);
        return true;
    }
    return false;
}

// Evaluates the transitions, then publishes: a transition changes what the screen shows.
static bool _evaluate(uint32_t now) {
#if USB_TRANSPORT
    _update_link(now);
#endif
    const bool changed = _evaluate_rules(now);
    _line.tick(now);
    _publish();
    return changed;
}

bool StateMachine::evaluate() { return _evaluate(millis()); }

void StateMachine::force_state(app_state_t new_state) {
    _apply_state(new_state, millis());
    _publish();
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
    _publish();
}

void StateMachine::enter_debug_state(app_state_t state) { _enter_debug_state(state, millis()); }

void StateMachine::exit_debug_override() {
    _debug_override = false;
    _apply_display_chrome(_st.current);
    _publish();
}

bool StateMachine::is_debug_override() {
    return _debug_override;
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
        D.weekly_reset = true;
    }
}

void StateMachine::on_link_failure(const char *message, bool usage_invalid) {
    if (usage_invalid) D.tokens.valid = false;
    if (message) {
        strncpy(D.last_error, message, sizeof(D.last_error) - 1);
        D.last_error[sizeof(D.last_error) - 1] = '\0';
    }
    D.activity = ACTIVITY_ERROR;
    _publish();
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

    if (p.has_s) { a.session_pct = p.s; a.has_session = true; }
    if (p.has_sr) a.session_reset_min = p.sr;
    if (p.has_w) { a.weekly_pct = p.w; a.has_weekly = true; }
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

// Copies the displayed Account's slot into the machine's own data (tokens, activity, error): the
// state machine, the mascot and the gauges stay single-instance. 'det' belongs to account 1 and
// is cleared when account 2 is displayed. Logic task only (the Accounts lock is taken inside).
static void _bind_displayed() {
    Accounts::Guard g;
    const account_t &a = Accounts::slot(Accounts::displayed());
    token_data_t &t = D.tokens;
    t.has_session       = a.has_session;
    t.has_weekly        = a.has_weekly;
    t.session_pct       = a.session_pct;
    t.session_reset_min = a.session_reset_min;
    t.weekly_pct        = a.weekly_pct;
    t.weekly_reset_min  = a.weekly_reset_min;
    t.valid             = a.valid;
    // A down source has no fresh reading: keep the last one, dimmed and "~"-marked.
    t.stale             = a.stale || health_forces_stale(a.hs);
    D.activity = a.activity;
    _copy_str(D.last_error, sizeof(D.last_error), a.err);
    if (Accounts::displayed() != 0) D.activity_detail[0] = '\0';
}

static bool _is_login_error(const char *err) {
    return strcmp(err, "token_expired") == 0 || strcmp(err, "no_token") == 0;
}

// What the displayed Account's data shows on the Notification line, as the NOTICE priority. Nothing
// to say clears it, so the narration or the Detail underneath shows again.
static void _refresh_notice(uint32_t now) {
    Accounts::Guard g;
    const token_data_t &t = D.tokens;
    const account_t &a = Accounts::slot(Accounts::displayed());
    const health_notice_t hn = health_notice(a.hs, D.last_error);
    const char *text = "";
    char buf[40];

    if (!t.valid && _is_login_error(D.last_error)) {
        text = I18n::tr(S_LOGIN_0);
    } else if (hn == HN_TOKEN_EXPIRED) {
        text = I18n::tr(S_SRC_TOKEN);
    } else if (hn == HN_RATE_LIMITED) {
        const uint32_t mins = health_retry_minutes(a.poll_sec);
        if (mins) snprintf(buf, sizeof(buf), I18n::tr(S_SRC_RATE), (unsigned)mins);
        else      snprintf(buf, sizeof(buf), "%s", I18n::tr(S_SRC_RATE_SOON));
        text = buf;
    } else if (hn == HN_DOWN) {
        text = I18n::tr(S_SRC_DOWN);
    } else if (!t.valid && !t.stale) {
        text = I18n::tr(S_AUTH_FAILED);
    } else if (t.stale) {
        text = I18n::tr(S_DATA_STALE);
    } else if (hn == HN_DEGRADED) {
        text = I18n::tr(S_SRC_DEGRADED);   // small marker: fallback source
    }
    _line.set(NOTIF_NOTICE, text, now);
}

// Feeds the usage numbers of the bound Account into the snapshot (what the display shows as gauge,
// percentage, countdown and weekly readout), and the notice. A reading has arrived from here on.
static void _publish_usage(uint32_t now) {
    const token_data_t &t = D.tokens;
    _view.has_reading = true;
    _view.session.known = transition_usage_known(t.has_session, t.valid, t.stale);
    _view.session.used_pct = t.session_pct;
    _view.session.reset_sec = t.session_reset_min * 60u;
    _view.session.level = usage_level(t.session_pct, t.warning_pct, t.low_pct);
    _view.weekly.known = transition_usage_known(t.has_weekly, t.valid, t.stale);
    _view.weekly.used_pct = t.weekly_pct;
    _view.weekly.reset_sec = t.weekly_reset_min * 60u;
    _view.weekly.level = usage_level(t.weekly_pct, t.warning_pct, t.low_pct);
    _view.stale = t.stale;
    _refresh_notice(now);
}

// Applies one parsed Status payload (logic task). This is what the API client used to do
// field by field on its own task.
static void _apply_status(const status_payload_t &sp, uint32_t now) {
    // The Accounts lock covers the slot writes, the bind and the usage/notice step as one
    // consistent step (it is recursive: the helpers take it too). It is released before the
    // serial log, so a slow UART never holds it.
    {
        Accounts::Guard accounts_guard;
        Accounts::set_count(sp.has_a2 ? 2 : 1);
        _apply_account(0, sp.account[0]);
        if (sp.has_a2) _apply_account(1, sp.account[1]);

        if (sp.account[0].has_pi) D.tokens.poll_interval_sec = sp.account[0].pi;

        // GUI-configurable usage-% thresholds (Settings page). Omitted entirely by payloads
        // that don't set them (e.g. the CLI): the field keeps whatever it was (config.h's
        // TOKEN_*_PCT on first boot).
        if (sp.has_twp) D.tokens.warning_pct = sp.twp;
        if (sp.has_tlp) D.tokens.low_pct = sp.tlp;
        if (sp.has_tcp) D.tokens.critical_pct = sp.tcp;

        if (sp.has_src) _copy_str(D.tokens.source, sizeof(D.tokens.source), sp.src);
        else            strcpy(D.tokens.source, "api");

        // 'lang': UI language. Omitted payloads (e.g. from the CLI) leave the current value
        // untouched: a single dropped or malformed packet must not flip the language back.
        if (sp.has_lang) I18n::set_lang(sp.lang);

        if (sp.has_det) _copy_str(D.activity_detail, sizeof(D.activity_detail), sp.det);
        else            D.activity_detail[0] = '\0';

        // Rebind the displayed account (tokens, activity, error), then show it.
        Accounts::set_link_ok(true);
        _bind_displayed();
        _line.clear(NOTIF_LINK);    // the Daemon answered: a link message is over
        _publish_usage(now);
    }

    D.tokens.fresh = true;
    D.last_api_update_ms = now;
#if USB_TRANSPORT
    _link_seen = true;       // a valid line (from either transport): the link is live from this moment
    _last_line_ms = now;
    _offline = false;
#endif

    LOG_API("Status: 5h=%d%% (reset %luh %02lum), 7d=%d%%",
            D.tokens.session_pct,
            (unsigned long)(D.tokens.session_reset_min / 60), (unsigned long)(D.tokens.session_reset_min % 60),
            D.tokens.weekly_pct);
}

bool StateMachine::post(const event_t &e) { return _inbox.post(e); }

Inbox &StateMachine::inbox() { return _inbox; }

NotificationLine &StateMachine::line() { return _line; }
const char *StateMachine::activity_detail() { return D.activity_detail; }
activity_t StateMachine::activity() { return (activity_t)_activity_pub; }
machine_data_t &StateMachine::test_data() { return D; }

void StateMachine::show_focus_text(const char *text) {
    _set_focus(true, text);
    _publish();
}

void StateMachine::apply_pending(uint32_t now_ms) {
    // The event is a local copy: the inbox lock is not held while it is applied.
    event_t e;
    while (_inbox.take(e)) {
        switch (e.kind) {
            case EVENT_STATUS:
                _apply_status(e.status, now_ms);
                break;
            case EVENT_LINK_FAILURE:
                if (e.link.mark_error) {
                    on_link_failure(e.link.message_id >= 0 ? I18n::tr((i18n_id_t)e.link.message_id) : nullptr,
                                    e.link.usage_invalid);
                }
                // Without a live daemon nobody is "working" (Accounts::set_link_ok).
                Accounts::set_link_ok(false);
                break;
            case EVENT_WIFI:
                D.wifi_status = e.wifi;
                break;
            case EVENT_TRANSPORT:
#if USB_TRANSPORT
                _usb_mode = (e.transport == TRANSPORT_USB);
                _last_line_ms = now_ms;   // the first line has USB_OFFLINE_MS from now to arrive
                _offline = false;
#endif
                break;
            case EVENT_WAKE:
                _wake_requested = true;
                break;
            case EVENT_NOTIFY:
                _line.set(e.notify.prio,
                          e.notify.text_id >= 0 ? I18n::tr((i18n_id_t)e.notify.text_id) : e.notify.text,
                          now_ms, e.notify.duration_ms);
                break;
            case EVENT_SWIPE:
                // Left and right both pick "the other Account": at most two exist. The
                // Displayed account is not persisted (ADR 0003); boot shows account 1.
                if (Accounts::select(1 - Accounts::displayed())) {
                    // Takes effect on the screen at once once the daemon link is up.
                    if (Accounts::link_ok()) {
                        _bind_displayed();
                        _publish_usage(now_ms);
                    }
                    on_account_swap();
                }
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
    _line.tick(now_ms);
    _publish();
}

bool StateMachine::tick(uint32_t now_ms) {
    apply_pending(now_ms);
    return _evaluate(now_ms);
}
