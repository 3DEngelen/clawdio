// Characterization of the state machine through its public interface
// (StateMachine::evaluate / force_state / ...), with the engines it commands
// replaced by recording stand-ins (tests/host/state_stubs.cpp). It pins today's
// transitions per Expression state and per Threshold crossing; the expected
// values are written from the documented behaviour (docs/architecture.md and
// the rules in state_machine.cpp before the extraction), not computed by code.
// The one deliberate addition is the Unknown usage rule (ADR 0004).
#include "Arduino.h"
#include "state_stubs.h"
#include "../src/state/state_machine.h"
#include "../src/i18n/i18n_ids.h"
#include "../src/config/config.h"

#include <stdio.h>
#include <string.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static machine_data_t &MD() { return StateMachine::test_data(); }
// Touch asks to wake: an event, applied by the logic task before the next evaluation.
static void wake() { StateMachine::post(event_wake()); StateMachine::apply_pending(millis()); }
static const uint32_t T0 = 1000000;   // arbitrary clock origin, state entered here

// Put the machine in `s` (entered at T0) with the given inputs; Usage is a valid reading.
static void arrange(app_state_t s, activity_t act, int pct, uint32_t in_ms,
                    wifi_status_t wifi = APP_WIFI_CONNECTED, activity_t hidden = ACTIVITY_IDLE) {
    HostState::set_random(1);                       // no micro-interaction, no COOL dice
    HostState::reset_accounts();                    // boot: one account, account 1 displayed (ADR 0003)
    StateMachine::inbox().clear();
    HostState::set_hidden_activity(hidden);
    HostState::set_millis(T0);
    StateMachine::exit_debug_override();
    StateMachine::init();
    MD().tokens.warning_pct = TOKEN_WARNING_PCT;
    MD().tokens.low_pct = TOKEN_LOW_PCT;
    MD().tokens.critical_pct = TOKEN_CRITICAL_PCT;
    MD().tokens.session_pct = (uint8_t)pct;
    MD().tokens.has_session = true;                 // a real value was reported
    MD().tokens.has_weekly = true;
    MD().tokens.valid = true;
    MD().tokens.stale = false;
    MD().wifi_status = wifi;
    MD().activity = ACTIVITY_IDLE;
    MD().weekly_reset = false;
    MD().first_message_today = false;
    MD().last_error[0] = '\0';
    StateMachine::force_state(s);
    MD().activity = act;
    HostState::set_millis(T0 + in_ms);
    HostState::reset_log();
}

static app_state_t run_once(app_state_t s, activity_t act, int pct, uint32_t in_ms,
                            wifi_status_t wifi = APP_WIFI_CONNECTED, activity_t hidden = ACTIVITY_IDLE) {
    arrange(s, act, pct, in_ms, wifi, hidden);
    StateMachine::evaluate();
    return StateMachine::get_state();
}

#define EXPECT_NEXT(from, act, pct, in_ms, expected) do { \
    app_state_t got_ = run_once(from, act, pct, in_ms); \
    CHECK(got_ == (expected), "%s act=%d pct=%d t=%lu -> %s, want %s", StateMachine::state_name(from), (int)(act), (int)(pct), \
          (unsigned long)(in_ms), StateMachine::state_name(got_), StateMachine::state_name(expected)); } while (0)

// States that follow Claude's activity straight away (IDLE, LOW_TOKENS, SAD, ENDING).
static void follows_activity(app_state_t s, int pct) {
    EXPECT_NEXT(s, ACTIVITY_THINKING,       pct, 0, STATE_THINKING);
    EXPECT_NEXT(s, ACTIVITY_READING,        pct, 0, STATE_READING);
    EXPECT_NEXT(s, ACTIVITY_WRITING,        pct, 0, STATE_WORKING);
    EXPECT_NEXT(s, ACTIVITY_BUILDING,       pct, 0, STATE_COMPILING);
    EXPECT_NEXT(s, ACTIVITY_ERROR,          pct, 0, STATE_ERROR);
    EXPECT_NEXT(s, ACTIVITY_RATE_LIMIT,     pct, 0, STATE_RATE_LIMITED);
    EXPECT_NEXT(s, ACTIVITY_LOGIN_REQUIRED, pct, 0, STATE_LOGIN_REQUIRED);
    EXPECT_NEXT(s, ACTIVITY_DONE,           pct, 0, s);   // DONE only matters while working
}

// The common tail of an activity state: DONE, problems, and IDLE after a hold.
static void activity_tail(app_state_t s, uint32_t idle_after_ms) {
    EXPECT_NEXT(s, ACTIVITY_DONE,           10, 0, STATE_ANSWER_FINISHED);
    EXPECT_NEXT(s, ACTIVITY_ERROR,          10, 0, STATE_ERROR);
    EXPECT_NEXT(s, ACTIVITY_RATE_LIMIT,     10, 0, STATE_RATE_LIMITED);
    EXPECT_NEXT(s, ACTIVITY_LOGIN_REQUIRED, 10, 0, STATE_LOGIN_REQUIRED);
    EXPECT_NEXT(s, ACTIVITY_IDLE, 10, idle_after_ms,     s);
    EXPECT_NEXT(s, ACTIVITY_IDLE, 10, idle_after_ms + 1, STATE_IDLE);
}

static void test_boot_and_wifi() {
    CHECK(run_once(STATE_BOOT, ACTIVITY_IDLE, 0, 0, APP_WIFI_NEEDS_SETUP) == STATE_WIFI_SETUP, "boot needs setup");
    CHECK(run_once(STATE_BOOT, ACTIVITY_IDLE, 0, 0, APP_WIFI_OFF) == STATE_CONNECTING_WIFI, "boot connects");
    CHECK(run_once(STATE_BOOT, ACTIVITY_IDLE, 0, 0, APP_WIFI_CONNECTED) == STATE_CONNECTING_WIFI, "boot goes via connecting");

    CHECK(run_once(STATE_WIFI_SETUP, ACTIVITY_IDLE, 0, 0, APP_WIFI_CONNECTING) == STATE_CONNECTING_WIFI, "setup done");
    CHECK(run_once(STATE_WIFI_SETUP, ACTIVITY_IDLE, 0, 0, APP_WIFI_NEEDS_SETUP) == STATE_WIFI_SETUP, "still in setup");

    CHECK(run_once(STATE_CONNECTING_WIFI, ACTIVITY_IDLE, 0, 0, APP_WIFI_CONNECTED) == STATE_IDLE, "connected");
    CHECK(run_once(STATE_CONNECTING_WIFI, ACTIVITY_IDLE, 0, WIFI_RETRY_DELAY_MS, APP_WIFI_FAILED) == STATE_CONNECTING_WIFI, "failed, still retrying");
    CHECK(run_once(STATE_CONNECTING_WIFI, ACTIVITY_IDLE, 0, WIFI_RETRY_DELAY_MS + 1, APP_WIFI_FAILED) == STATE_WIFI_FAILED, "failed after retry delay");
    CHECK(run_once(STATE_CONNECTING_WIFI, ACTIVITY_IDLE, 0, 0, APP_WIFI_NEEDS_SETUP) == STATE_WIFI_SETUP, "lost credentials");

    CHECK(run_once(STATE_WIFI_FAILED, ACTIVITY_IDLE, 0, 0, APP_WIFI_CONNECTED) == STATE_IDLE, "recovered");
    CHECK(run_once(STATE_WIFI_FAILED, ACTIVITY_IDLE, 0, 0, APP_WIFI_CONNECTING) == STATE_CONNECTING_WIFI, "retrying");
    CHECK(run_once(STATE_WIFI_FAILED, ACTIVITY_IDLE, 0, 0, APP_WIFI_FAILED) == STATE_WIFI_FAILED, "still failed");
}

static void test_idle_and_thresholds() {
    follows_activity(STATE_IDLE, 10);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 10, 0, STATE_IDLE);
    // Threshold crossings from IDLE (defaults 50 / 80 / 95): a reading AT the threshold crosses it.
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 49, 0, STATE_IDLE);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 50, 0, STATE_LOW_TOKENS);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 79, 0, STATE_LOW_TOKENS);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 80, 0, STATE_SAD);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 94, 0, STATE_SAD);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 95, 0, STATE_ENDING);
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_IDLE, 100, 0, STATE_ENDING);
    // Activity beats the Threshold.
    EXPECT_NEXT(STATE_IDLE, ACTIVITY_THINKING, 99, 0, STATE_THINKING);

    // Thresholds are the Daemon's, not the defaults.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 30, 0);
    MD().tokens.warning_pct = 30; MD().tokens.low_pct = 60; MD().tokens.critical_pct = 90;
    StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_LOW_TOKENS, "custom warning threshold");
    MD().tokens.session_pct = 60; HostState::set_millis(T0 + 10); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_SAD, "custom low threshold");
    MD().tokens.session_pct = 90; HostState::set_millis(T0 + 20); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_ENDING, "custom critical threshold");

    // LOW_TOKENS <-> SAD <-> ENDING <-> OVERLOADED, and the way back down.
    follows_activity(STATE_LOW_TOKENS, 60);
    EXPECT_NEXT(STATE_LOW_TOKENS, ACTIVITY_IDLE, 49, 0, STATE_IDLE);
    EXPECT_NEXT(STATE_LOW_TOKENS, ACTIVITY_IDLE, 50, 0, STATE_LOW_TOKENS);
    EXPECT_NEXT(STATE_LOW_TOKENS, ACTIVITY_IDLE, 79, 0, STATE_LOW_TOKENS);
    EXPECT_NEXT(STATE_LOW_TOKENS, ACTIVITY_IDLE, 80, 0, STATE_SAD);
    follows_activity(STATE_SAD, 85);
    EXPECT_NEXT(STATE_SAD, ACTIVITY_IDLE, 79, 0, STATE_LOW_TOKENS);
    EXPECT_NEXT(STATE_SAD, ACTIVITY_IDLE, 80, 0, STATE_SAD);
    EXPECT_NEXT(STATE_SAD, ACTIVITY_IDLE, 94, 0, STATE_SAD);
    EXPECT_NEXT(STATE_SAD, ACTIVITY_IDLE, 95, 0, STATE_ENDING);
    follows_activity(STATE_ENDING, 96);
    EXPECT_NEXT(STATE_ENDING, ACTIVITY_IDLE, 94, 0, STATE_SAD);
    EXPECT_NEXT(STATE_ENDING, ACTIVITY_IDLE, 95, 0, STATE_ENDING);
    EXPECT_NEXT(STATE_ENDING, ACTIVITY_IDLE, 99, 0, STATE_ENDING);
    EXPECT_NEXT(STATE_ENDING, ACTIVITY_IDLE, 100, 0, STATE_OVERLOADED);
    // A Threshold beats activity in LOW_TOKENS/SAD/ENDING.
    EXPECT_NEXT(STATE_LOW_TOKENS, ACTIVITY_THINKING, 85, 0, STATE_SAD);
    EXPECT_NEXT(STATE_SAD, ACTIVITY_THINKING, 97, 0, STATE_ENDING);
    EXPECT_NEXT(STATE_ENDING, ACTIVITY_THINKING, 100, 0, STATE_OVERLOADED);

    // OVERLOADED holds until the reading drops under 50: that is a token reset.
    EXPECT_NEXT(STATE_OVERLOADED, ACTIVITY_THINKING, 100, 60000, STATE_OVERLOADED);
    EXPECT_NEXT(STATE_OVERLOADED, ACTIVITY_IDLE, 50, 0, STATE_OVERLOADED);
    EXPECT_NEXT(STATE_OVERLOADED, ACTIVITY_IDLE, 49, 0, STATE_CELEBRATION);
}

static void test_activity_states() {
    // THINKING: switches among the other work activities only after 1.5 s.
    EXPECT_NEXT(STATE_THINKING, ACTIVITY_READING,  10, 1500, STATE_THINKING);
    EXPECT_NEXT(STATE_THINKING, ACTIVITY_READING,  10, 1501, STATE_READING);
    EXPECT_NEXT(STATE_THINKING, ACTIVITY_WRITING,  10, 1501, STATE_WORKING);
    EXPECT_NEXT(STATE_THINKING, ACTIVITY_BUILDING, 10, 1501, STATE_COMPILING);
    EXPECT_NEXT(STATE_THINKING, ACTIVITY_THINKING, 10, 9000, STATE_THINKING);
    activity_tail(STATE_THINKING, 3000);
    // READING
    EXPECT_NEXT(STATE_READING, ACTIVITY_WRITING,  10, 1500, STATE_READING);
    EXPECT_NEXT(STATE_READING, ACTIVITY_WRITING,  10, 1501, STATE_WORKING);
    EXPECT_NEXT(STATE_READING, ACTIVITY_THINKING, 10, 1501, STATE_THINKING);
    EXPECT_NEXT(STATE_READING, ACTIVITY_BUILDING, 10, 9000, STATE_READING);   // READING never jumps to COMPILING
    activity_tail(STATE_READING, 2000);
    // WORKING
    EXPECT_NEXT(STATE_WORKING, ACTIVITY_BUILDING, 10, 1500, STATE_WORKING);
    EXPECT_NEXT(STATE_WORKING, ACTIVITY_BUILDING, 10, 1501, STATE_COMPILING);
    EXPECT_NEXT(STATE_WORKING, ACTIVITY_READING,  10, 1501, STATE_READING);
    EXPECT_NEXT(STATE_WORKING, ACTIVITY_THINKING, 10, 1501, STATE_THINKING);
    activity_tail(STATE_WORKING, 2000);
    // COMPILING
    EXPECT_NEXT(STATE_COMPILING, ACTIVITY_THINKING, 10, 1500, STATE_COMPILING);
    EXPECT_NEXT(STATE_COMPILING, ACTIVITY_THINKING, 10, 1501, STATE_THINKING);
    EXPECT_NEXT(STATE_COMPILING, ACTIVITY_WRITING,  10, 1501, STATE_WORKING);
    EXPECT_NEXT(STATE_COMPILING, ACTIVITY_READING,  10, 9000, STATE_COMPILING);   // COMPILING never jumps to READING
    activity_tail(STATE_COMPILING, 3000);

    // ANSWER_FINISHED: back to IDLE after 3 s, but new thinking cuts it short.
    EXPECT_NEXT(STATE_ANSWER_FINISHED, ACTIVITY_IDLE, 10, 3000, STATE_ANSWER_FINISHED);
    EXPECT_NEXT(STATE_ANSWER_FINISHED, ACTIVITY_IDLE, 10, 3001, STATE_IDLE);
    EXPECT_NEXT(STATE_ANSWER_FINISHED, ACTIVITY_THINKING, 10, 0, STATE_THINKING);
    EXPECT_NEXT(STATE_ANSWER_FINISHED, ACTIVITY_THINKING, 10, 9000, STATE_THINKING);
    EXPECT_NEXT(STATE_ANSWER_FINISHED, ACTIVITY_READING, 10, 0, STATE_ANSWER_FINISHED);
}

static void test_problem_states() {
    const struct { app_state_t s; activity_t own; } rows[] = {
        { STATE_ERROR, ACTIVITY_ERROR }, { STATE_RATE_LIMITED, ACTIVITY_RATE_LIMIT }, { STATE_LOGIN_REQUIRED, ACTIVITY_LOGIN_REQUIRED } };
    for (unsigned i = 0; i < 3; i++) {
        EXPECT_NEXT(rows[i].s, rows[i].own, 10, 60000, rows[i].s);            // problem persists
        EXPECT_NEXT(rows[i].s, ACTIVITY_IDLE, 10, 5000, rows[i].s);           // held 5 s
        EXPECT_NEXT(rows[i].s, ACTIVITY_IDLE, 10, 5001, STATE_IDLE);
        EXPECT_NEXT(rows[i].s, ACTIVITY_THINKING, 10, 5001, STATE_IDLE);      // any other activity ends it too
    }
}

static void test_sleep_and_wake() {
    // SLEEPING wakes on activity of either Account; a WiFi failure wins.
    EXPECT_NEXT(STATE_SLEEPING, ACTIVITY_IDLE, 10, 0, STATE_SLEEPING);
    EXPECT_NEXT(STATE_SLEEPING, ACTIVITY_THINKING, 10, 0, STATE_YAWNING);
    CHECK(run_once(STATE_SLEEPING, ACTIVITY_IDLE, 10, 0, APP_WIFI_CONNECTED, ACTIVITY_THINKING) == STATE_YAWNING, "hidden account wakes it");
    CHECK(run_once(STATE_SLEEPING, ACTIVITY_THINKING, 10, 0, APP_WIFI_FAILED) == STATE_WIFI_FAILED, "wifi failure wins over activity");
    // YAWNING lasts YAWN_DURATION_MS, then wakes or falls asleep.
    EXPECT_NEXT(STATE_YAWNING, ACTIVITY_IDLE, 10, YAWN_DURATION_MS, STATE_YAWNING);
    EXPECT_NEXT(STATE_YAWNING, ACTIVITY_IDLE, 10, YAWN_DURATION_MS + 1, STATE_SLEEPING);
    EXPECT_NEXT(STATE_YAWNING, ACTIVITY_THINKING, 10, YAWN_DURATION_MS + 1, STATE_IDLE);
    CHECK(run_once(STATE_YAWNING, ACTIVITY_IDLE, 10, YAWN_DURATION_MS + 1, APP_WIFI_CONNECTED, ACTIVITY_READING) == STATE_IDLE, "hidden account wakes the yawn");

    // Idle timeout: IDLE yawns after IDLE_TIMEOUT_MS of ticks; hidden activity keeps it awake.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    int ticks = 0;
    for (; ticks < IDLE_TIMEOUT_MS / LOGIC_TICK_MS + 5 && StateMachine::get_state() == STATE_IDLE; ticks++) {
        HostState::set_millis(T0 + (uint32_t)ticks * LOGIC_TICK_MS); StateMachine::evaluate();
    }
    CHECK(StateMachine::get_state() == STATE_YAWNING && ticks == IDLE_TIMEOUT_MS / LOGIC_TICK_MS, "idle timeout after %d ticks (state %s)", ticks, StateMachine::state_name(StateMachine::get_state()));
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0, APP_WIFI_CONNECTED, ACTIVITY_THINKING);
    for (ticks = 0; ticks < IDLE_TIMEOUT_MS / LOGIC_TICK_MS * 2; ticks++) {
        HostState::set_millis(T0 + (uint32_t)ticks * LOGIC_TICK_MS); StateMachine::evaluate();
    }
    CHECK(StateMachine::get_state() == STATE_IDLE, "hidden activity keeps the device awake");
    // The idle clock restarts after leaving IDLE.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    for (ticks = 0; ticks < 400; ticks++) { HostState::set_millis(T0 + ticks * 500u); StateMachine::evaluate(); }
    MD().activity = ACTIVITY_THINKING; HostState::set_millis(T0 + 400 * 500u); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_THINKING || StateMachine::get_state() == STATE_LOVE, "left idle: %s", StateMachine::state_name(StateMachine::get_state()));  // LOVE if an earlier wake-up is still pending
    HostState::set_millis(T0 + 400 * 500u + 500u); StateMachine::evaluate();   // a pass outside IDLE clears the idle clock
    MD().activity = ACTIVITY_IDLE; StateMachine::force_state(STATE_IDLE);
    for (ticks = 0; ticks < 400; ticks++) { HostState::set_millis(T0 + 300000u + ticks * 500u); StateMachine::evaluate(); }
    CHECK(StateMachine::get_state() == STATE_IDLE, "idle clock restarted after leaving IDLE");

    // A touch wake: SLEEPING/YAWNING go to IDLE, a pending WiFi failure still wins, awake discards it.
    arrange(STATE_SLEEPING, ACTIVITY_IDLE, 10, 0); wake(); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "touch wake from sleeping");
    arrange(STATE_YAWNING, ACTIVITY_IDLE, 10, 0); wake(); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "touch wake from yawning");
    arrange(STATE_SLEEPING, ACTIVITY_IDLE, 10, 0, APP_WIFI_FAILED); wake(); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_WIFI_FAILED, "wifi failure beats touch wake");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); wake(); StateMachine::evaluate();
    StateMachine::force_state(STATE_SLEEPING); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_SLEEPING, "a wake request made while awake is discarded");

    // Deep sleep text after 10 minutes.
    arrange(STATE_SLEEPING, ACTIVITY_IDLE, 10, 600000); StateMachine::evaluate();
    CHECK(strcmp(HostState::focus_text(), "...") != 0, "no deep sleep text at exactly 10 min");
    arrange(STATE_SLEEPING, ACTIVITY_IDLE, 10, 600001); StateMachine::evaluate();
    CHECK(HostState::focus_on() && strcmp(HostState::focus_text(), "...") == 0, "deep sleep text after 10 min");
}

static void test_celebration_and_moods() {
    EXPECT_NEXT(STATE_CELEBRATION, ACTIVITY_THINKING, 10, 5000, STATE_CELEBRATION);
    EXPECT_NEXT(STATE_CELEBRATION, ACTIVITY_THINKING, 10, 5001, STATE_HAPPY);
    EXPECT_NEXT(STATE_HAPPY, ACTIVITY_IDLE, 10, 5000, STATE_HAPPY);
    EXPECT_NEXT(STATE_HAPPY, ACTIVITY_IDLE, 10, 5001, STATE_IDLE);
    EXPECT_NEXT(STATE_HAPPY, ACTIVITY_THINKING, 10, 0, STATE_THINKING);
    EXPECT_NEXT(STATE_LOVE, ACTIVITY_THINKING, 10, 3000, STATE_LOVE);
    EXPECT_NEXT(STATE_LOVE, ACTIVITY_THINKING, 10, 3001, STATE_IDLE);
    EXPECT_NEXT(STATE_COOL, ACTIVITY_IDLE, 3, 8000, STATE_COOL);
    EXPECT_NEXT(STATE_COOL, ACTIVITY_IDLE, 3, 8001, STATE_IDLE);
    EXPECT_NEXT(STATE_COOL, ACTIVITY_DONE, 3, 0, STATE_IDLE);       // any activity ends it
    EXPECT_NEXT(STATE_COOL, ACTIVITY_THINKING, 3, 0, STATE_IDLE);

    // HAPPY straight after a CELEBRATION earns a guaranteed COOL.
    arrange(STATE_CELEBRATION, ACTIVITY_IDLE, 10, 0);
    StateMachine::force_state(STATE_HAPPY);
    HostState::set_millis(T0 + 5001); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_COOL, "happy after celebration -> cool, got %s", StateMachine::state_name(StateMachine::get_state()));

    // Weekly window reset: CELEBRATION once, flag consumed, not on every payload; it beats activity.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); MD().weekly_reset = true; StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_CELEBRATION && !MD().weekly_reset, "weekly reset celebrates and clears the flag");
    arrange(STATE_IDLE, ACTIVITY_THINKING, 10, 0); MD().weekly_reset = true; StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_CELEBRATION, "weekly reset beats activity");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); MD().weekly_reset = true; StateMachine::evaluate();
    StateMachine::force_state(STATE_IDLE); HostState::set_millis(T0 + 100); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "no second celebration without a new reset");
    arrange(STATE_THINKING, ACTIVITY_THINKING, 10, 10); MD().weekly_reset = true; StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_THINKING && MD().weekly_reset, "reset flag is only consumed in IDLE");

    // First message of the day: LOVE once, only with activity.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); MD().first_message_today = true; StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE && MD().first_message_today, "first message waits for activity");
    MD().activity = ACTIVITY_THINKING; StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_LOVE && !MD().first_message_today, "first message -> LOVE");
    // Waking up: first activity after YAWNING -> IDLE is LOVE, once.
    arrange(STATE_SLEEPING, ACTIVITY_IDLE, 10, 0); StateMachine::force_state(STATE_YAWNING);
    MD().activity = ACTIVITY_THINKING; HostState::set_millis(T0 + YAWN_DURATION_MS + 1); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "woke up");
    HostState::set_millis(T0 + YAWN_DURATION_MS + 2); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_LOVE, "welcome back -> LOVE");
    StateMachine::force_state(STATE_IDLE); HostState::set_millis(T0 + 20000); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_THINKING, "welcome back fires once");
}

static void test_random_and_unknown_usage() {
    // Micro-interactions: after 3 s in IDLE, a 1-in-20 roll picks look left / right / blink.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 3001); HostState::set_random(0); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 1 && HostState::anim_last_played == ANIM_LOOK_LEFT, "roll 0 looks left");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 3001); HostState::set_random(1); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 0, "no micro-interaction on a miss");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 3000); HostState::set_random(0); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 0, "no micro-interaction in the first 3 s");

    // COOL dice: only with tokens abundant (<= 5%), 1 in 1200.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 5, 0); HostState::set_random(0); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_COOL, "abundant tokens can roll COOL");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 6, 0); HostState::set_random(0); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "not abundant, no COOL");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 0, 0); HostState::set_random(1); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "a miss on the COOL roll");

    // ADR 0004: Unknown usage (never read: not valid, not stale, 0) is not 0%.
    // It must never be the basis of an expression such as COOL ("tokens abundant").
    for (uint32_t r = 0; r < 2400; r++) {
        arrange(STATE_IDLE, ACTIVITY_IDLE, 0, 0);
        MD().tokens.valid = false; MD().tokens.stale = false;
        HostState::set_random(r); StateMachine::evaluate();
        if (StateMachine::get_state() != STATE_IDLE) { CHECK(false, "unknown usage left IDLE for %s (roll %lu)", StateMachine::state_name(StateMachine::get_state()), (unsigned long)r); break; }
    }
    // A reading of 0% that the Daemon did send (valid) is a real 0%.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 0, 0); MD().tokens.valid = true; HostState::set_random(0); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_COOL, "a known zero percent still rolls COOL");
    // So is an old reading that is reused (stale).
    arrange(STATE_IDLE, ACTIVITY_IDLE, 0, 0); MD().tokens.valid = false; MD().tokens.stale = true; HostState::set_random(0); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_COOL, "a stale zero percent reading is still a reading");
    // A stale reading that never had a value is not "~0%": unknown, no COOL.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 0, 0); MD().tokens.has_session = false; MD().tokens.valid = false; MD().tokens.stale = true;
    HostState::set_random(0); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "stale without a value is unknown usage, not abundant");
    // Unknown usage must not celebrate a "token reset", nor keep a Threshold mood alive:
    // there is no reading, so the Threshold states fall back to IDLE.
    arrange(STATE_OVERLOADED, ACTIVITY_IDLE, 0, 0); MD().tokens.valid = false; MD().tokens.stale = false; StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "unknown usage is not a token reset (got %s)", StateMachine::state_name(StateMachine::get_state()));
    const app_state_t moods[] = { STATE_LOW_TOKENS, STATE_SAD, STATE_ENDING };
    for (unsigned i = 0; i < 3; i++) {
        arrange(moods[i], ACTIVITY_IDLE, 0, 0); MD().tokens.valid = false; MD().tokens.stale = false; StateMachine::evaluate();
        CHECK(StateMachine::get_state() == STATE_IDLE, "unknown usage ends %s (got %s)", StateMachine::state_name(moods[i]), StateMachine::state_name(StateMachine::get_state()));
        arrange(moods[i], ACTIVITY_THINKING, 0, 0); MD().tokens.valid = false; MD().tokens.stale = false; StateMachine::evaluate();
        CHECK(StateMachine::get_state() == STATE_THINKING, "activity still wins with unknown usage (%s)", StateMachine::state_name(moods[i]));
    }
}

static void test_account_swap() {
    for (int i = 0; i < 3; i++) {
        const app_state_t s = i == 0 ? STATE_LOGIN_REQUIRED : (i == 1 ? STATE_RATE_LIMITED : STATE_ERROR);
        arrange(s, ACTIVITY_IDLE, 10, 0); StateMachine::on_account_swap(); StateMachine::evaluate();
        CHECK(StateMachine::get_state() == STATE_IDLE, "swap clears a per-account problem screen at once (%s)", StateMachine::state_name(s));
        arrange(s, ACTIVITY_IDLE, 10, 0); StateMachine::evaluate();
        CHECK(StateMachine::get_state() == s, "problem screen holds without a swap (%s)", StateMachine::state_name(s));
    }
    arrange(STATE_ERROR, ACTIVITY_ERROR, 10, 0); StateMachine::on_account_swap(); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_ERROR, "swap onto another erroring account stays");
    arrange(STATE_THINKING, ACTIVITY_THINKING, 10, 0); StateMachine::on_account_swap(); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_THINKING, "swap does not disturb other states");
    // The swap request is consumed by one pass.
    arrange(STATE_ERROR, ACTIVITY_ERROR, 10, 0); StateMachine::on_account_swap(); StateMachine::evaluate();
    MD().activity = ACTIVITY_IDLE; HostState::set_millis(T0 + 1); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "problem state forced to re-evaluate stays re-evaluated");
}

static void test_debug_override() {
    arrange(STATE_SAD, ACTIVITY_THINKING, 85, 5000);
    StateMachine::enter_debug_state(STATE_SAD);
    CHECK(StateMachine::is_debug_override() && HostState::focus_on() && HostState::focus_text()[0] == '\0' && HostState::gauge_mode() == 0, "debug shows just the mascot");
    CHECK(!StateMachine::evaluate() && StateMachine::get_state() == STATE_SAD, "debug freezes evaluate");
    StateMachine::enter_debug_state(STATE_COOL);
    CHECK(StateMachine::get_state() == STATE_COOL, "debug forces any state");
    StateMachine::exit_debug_override();
    CHECK(!StateMachine::is_debug_override() && !HostState::focus_on() && HostState::gauge_mode() == 6, "leaving debug re-applies the state's chrome");
}

static void test_enter_actions() {
    // Entering a state: engine commands.
    arrange(STATE_IDLE, ACTIVITY_THINKING, 10, 0); StateMachine::evaluate();
    CHECK(HostState::anim_last_base == ANIM_THINKING && HostState::anim_last_played == ANIM_SURPRISED, "IDLE -> THINKING startles");
    CHECK(HostState::messenger_last_state == STATE_THINKING, "messenger told");
    arrange(STATE_ERROR, ACTIVITY_IDLE, 10, 5001); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE && HostState::anim_last_played == ANIM_HAPPY, "ERROR -> IDLE is relieved");
    arrange(STATE_SLEEPING, ACTIVITY_THINKING, 10, 0); StateMachine::evaluate();
    CHECK(HostState::anim_last_played == ANIM_YAWNING && HostState::anim_last_queued == ANIM_SURPRISED, "waking yawns then startles");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); StateMachine::force_state(STATE_YAWNING);
    CHECK(HostState::anim_last_played == ANIM_YAWNING, "falling asleep yawns");
    arrange(STATE_IDLE, ACTIVITY_DONE, 10, 0); StateMachine::force_state(STATE_ANSWER_FINISHED);
    CHECK(HostState::anim_last_played == ANIM_SURPRISED, "state with an enter animation plays it");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); StateMachine::force_state(STATE_READING);
    CHECK(HostState::anim_last_played == ANIM_READING, "plain state plays its primary animation");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); StateMachine::force_state(STATE_SLEEPING);
    CHECK(HostState::brightness() == BL_BRIGHTNESS_DIM, "sleeping dims the backlight");
    StateMachine::force_state(STATE_IDLE);
    CHECK(HostState::brightness() == BL_BRIGHTNESS_FULL, "awake is full brightness");

    // Escalation: one interjection during a long THINKING / COMPILING stay.
    arrange(STATE_THINKING, ACTIVITY_THINKING, 10, STATE_ESCALATION_MS); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 0, "no escalation at exactly the limit");
    HostState::set_millis(T0 + STATE_ESCALATION_MS + 1); StateMachine::evaluate(); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 1 && HostState::anim_last_played == ANIM_CURIOUS, "thinking escalates once with CURIOUS");
    arrange(STATE_COMPILING, ACTIVITY_BUILDING, 10, STATE_ESCALATION_MS + 1); StateMachine::evaluate(); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 1 && HostState::anim_last_played == ANIM_LOOK_LEFT, "compiling escalates once with LOOK_LEFT");
    arrange(STATE_WORKING, ACTIVITY_WRITING, 10, STATE_ESCALATION_MS + 1); StateMachine::evaluate();
    CHECK(HostState::anim_play_count == 0, "working does not escalate");

    // Repeated problems without a clean resolution make the mascot angry.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::force_state(STATE_ERROR);        CHECK(HostState::anim_last_base == ANIM_ERROR, "1st error is calm");
    StateMachine::force_state(STATE_RATE_LIMITED); CHECK(HostState::anim_last_base == ANIM_OVERLOADED, "2nd problem is calm");
    StateMachine::force_state(STATE_LOGIN_REQUIRED);
    CHECK(HostState::anim_last_base == ANIM_ANGRY && HostState::anim_last_played == ANIM_ANGRY, "3rd in a row is angry");
    StateMachine::force_state(STATE_IDLE);
    StateMachine::force_state(STATE_ERROR);        CHECK(HostState::anim_last_base == ANIM_ERROR, "a clean IDLE resets the count");
}

static void test_chrome() {
    const struct { app_state_t s; bool focus; const char *text; int gauge; bool usage_visible; } rows[] = {
        { STATE_BOOT, true, "text", 1, true }, { STATE_WIFI_SETUP, true, "text", 1, true },
        { STATE_CONNECTING_WIFI, true, "text", 1, true }, { STATE_WIFI_FAILED, true, "text", 0, true },
        { STATE_RATE_LIMITED, true, "text", 0, true }, { STATE_LOGIN_REQUIRED, true, "text", 0, true },
        { STATE_SLEEPING, true, "Zzz...", 5, true }, { STATE_YAWNING, true, "", 5, true },
        { STATE_CELEBRATION, true, "", 0, true },
        { STATE_IDLE, false, "", 7, true }, { STATE_THINKING, false, "", 3, false }, { STATE_READING, false, "", 2, false },
        { STATE_WORKING, false, "", 0, false }, { STATE_COMPILING, false, "", 1, false },
        { STATE_ANSWER_FINISHED, false, "", 4, true }, { STATE_COOL, false, "", 6, true },
        { STATE_LOW_TOKENS, false, "", 0, true }, { STATE_SAD, false, "", 0, true }, { STATE_ENDING, false, "", 0, true },
        { STATE_OVERLOADED, false, "", 0, true }, { STATE_HAPPY, false, "", 0, true }, { STATE_LOVE, false, "", 0, true },
    };
    for (unsigned i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        // Start from a different state so the transition is real, then look at what the shell set.
        arrange(rows[i].s == STATE_COOL ? STATE_IDLE : STATE_COOL, ACTIVITY_IDLE, 10, 0);
        StateMachine::force_state(rows[i].s);
        CHECK(HostState::focus_on() == rows[i].focus && strcmp(HostState::focus_text(), rows[i].text) == 0 &&
              HostState::gauge_mode() == rows[i].gauge && HostState::usage_visible() == rows[i].usage_visible,
              "chrome of %s: focus=%d '%s' gauge=%d usage=%d", StateMachine::state_name(rows[i].s),
              HostState::focus_on(), HostState::focus_text(), HostState::gauge_mode(), HostState::usage_visible());
    }
    // ERROR shows the Daemon's error text when there is one.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); strcpy(MD().last_error, "E42"); StateMachine::force_state(STATE_ERROR);
    CHECK(HostState::focus_on() && strcmp(HostState::focus_text(), "E42") == 0, "error code shown");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0); StateMachine::force_state(STATE_ERROR);
    CHECK(HostState::focus_on() && strcmp(HostState::focus_text(), "text") == 0, "generic API error text without a code");
}

// The API client only reports readings (#80); the Celebration trigger and the error-to-Activity
// rule are the machine's. Drive them as the client does: fill a slot, then report it.
static account_t reading(uint8_t s, uint8_t w, activity_t act, const char *err, bool ok = true, bool stale = false) {
    account_t a = {};
    a.session_pct = s; a.weekly_pct = w; a.valid = ok; a.stale = stale; a.activity = act;
    if (err) strncpy(a.err, err, sizeof(a.err) - 1);
    return a;
}

// One poll of the Displayed account: new values arrive, the previous ones are the slot's.
static void poll(account_t &slot, uint8_t s, uint8_t w, activity_t act, const char *err) {
    const uint8_t ps = slot.session_pct, pw = slot.weekly_pct;
    slot.session_pct = s; slot.weekly_pct = w; slot.activity = act;
    slot.err[0] = '\0'; if (err) strncpy(slot.err, err, sizeof(slot.err) - 1);
    StateMachine::on_account_reading(0, true, slot, ps, pw, err != nullptr);
    // Accounts::bind() would copy these to the shared data.
    MD().activity = slot.activity;
    strncpy(MD().last_error, slot.err, sizeof(MD().last_error) - 1);
}

static void test_celebration_once_per_reset() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    account_t slot = reading(10, 60, ACTIVITY_IDLE, nullptr);
    poll(slot, 10, 60, ACTIVITY_IDLE, nullptr);
    CHECK(!MD().weekly_reset, "an ordinary payload does not celebrate");
    poll(slot, 10, 5, ACTIVITY_IDLE, nullptr);                     // Weekly window reset
    CHECK(MD().weekly_reset, "reset flagged");
    StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_CELEBRATION && !MD().weekly_reset, "celebrates and consumes the flag");
    HostState::set_millis(T0 + 5001); StateMachine::evaluate();   // CELEBRATION -> HAPPY
    // The next payloads still read a low Weekly: no second Celebration.
    for (int i = 0; i < 3; i++) {
        poll(slot, 10, 5, ACTIVITY_IDLE, nullptr);
        CHECK(!MD().weekly_reset, "later payloads do not celebrate again");
    }
    // The hidden account resetting does not celebrate.
    account_t other = reading(80, 80, ACTIVITY_IDLE, nullptr);
    StateMachine::on_account_reading(1, false, other, 80, 80, false);
    other.session_pct = 0;
    StateMachine::on_account_reading(1, false, other, 80, 80, false);
    CHECK(!MD().weekly_reset, "hidden account never celebrates");
}

static void test_error_to_activity_and_focus() {
    const struct { const char *err; activity_t act; app_state_t state; const char *focus; } rows[] = {
        { "rate_limit",    ACTIVITY_RATE_LIMIT,     STATE_RATE_LIMITED,  "text" },
        { "token_expired", ACTIVITY_LOGIN_REQUIRED, STATE_LOGIN_REQUIRED, "text" },
        { "no_token",      ACTIVITY_LOGIN_REQUIRED, STATE_LOGIN_REQUIRED, "text" },
        { "E42",           ACTIVITY_ERROR,          STATE_ERROR,         "E42" },
    };
    for (unsigned i = 0; i < 4; i++) {
        arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
        account_t slot = reading(10, 10, ACTIVITY_IDLE, nullptr, false);
        poll(slot, 10, 10, ACTIVITY_IDLE, rows[i].err);
        CHECK(slot.activity == rows[i].act, "%s -> activity %d", rows[i].err, (int)slot.activity);
        StateMachine::evaluate();
        CHECK(StateMachine::get_state() == rows[i].state && HostState::focus_on() &&
              strcmp(HostState::focus_text(), rows[i].focus) == 0,
              "%s -> %s focus '%s'", rows[i].err, StateMachine::state_name(StateMachine::get_state()), HostState::focus_text());
    }
    // Account 2 without an error code, logged out (not stale): Login required.
    account_t a2 = reading(0, 0, ACTIVITY_IDLE, nullptr, false, false);
    StateMachine::on_account_reading(1, false, a2, 0, 0, false);
    CHECK(strcmp(a2.err, "no_token") == 0 && a2.activity == ACTIVITY_LOGIN_REQUIRED, "account 2 logged out");
    account_t a2s = reading(0, 0, ACTIVITY_IDLE, nullptr, false, true);
    StateMachine::on_account_reading(1, false, a2s, 0, 0, false);
    CHECK(a2s.err[0] == '\0' && a2s.activity == ACTIVITY_IDLE, "account 2 stale is only no data");
    // Local activity beats the error.
    account_t busy = reading(0, 0, ACTIVITY_THINKING, "rate_limit");
    StateMachine::on_account_reading(0, true, busy, 0, 0, true);
    CHECK(busy.activity == ACTIVITY_THINKING, "work beats error");

    // The link to the Daemon failing is an error Activity with the message.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    MD().tokens.valid = true;
    StateMachine::on_link_failure("PC offline", true);
    CHECK(MD().activity == ACTIVITY_ERROR && !MD().tokens.valid && strcmp(MD().last_error, "PC offline") == 0, "link failure");
    StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_ERROR && strcmp(HostState::focus_text(), "PC offline") == 0, "link failure focus");
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::on_link_failure(nullptr, false);
    CHECK(MD().activity == ACTIVITY_ERROR && MD().tokens.valid, "no message: only the activity");
}

// ---- Events (#81): scenarios are lists of events posted from "other tasks" and applied by tick ----

// A Status payload as the parser would hand it over: Account 1's readings.
static status_payload_t payload(uint8_t s, uint8_t w, activity_t act = ACTIVITY_IDLE, const char *err = nullptr) {
    status_payload_t p;
    memset(&p, 0, sizeof(p));
    status_account_t &a = p.account[0];
    a.has_s = true; a.s = s; a.has_w = true; a.w = w; a.has_ok = true; a.ok = true; a.act = act;
    if (err) { a.has_err = true; strncpy(a.err, err, sizeof(a.err) - 1); }
    return p;
}
// Two Accounts: the second one's readings and Activity.
static status_payload_t payload2(status_payload_t p, uint8_t s2, activity_t act2 = ACTIVITY_IDLE) {
    p.has_a2 = true;
    status_account_t &b = p.account[1];
    b.has_s = true; b.s = s2; b.has_w = true; b.w = 10; b.has_ok = true; b.ok = true; b.act = act2;
    return p;
}
static uint32_t g_t = 0;
static bool tick_at(uint32_t dt) { g_t = T0 + dt; HostState::set_millis(g_t); return StateMachine::tick(g_t); }

static void test_post_is_applied_only_by_tick() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(85, 10)));
    StateMachine::post(event_swipe(SWIPE_LEFT));
    StateMachine::post(event_debug_state(STATE_COOL));
    CHECK(MD().tokens.session_pct == 10 && StateMachine::get_state() == STATE_IDLE && !StateMachine::is_debug_override(),
          "post changes no state, no shared data");
    tick_at(0);
    CHECK(MD().tokens.session_pct == 85, "tick applies the payload");
    CHECK(HostState::inbox_lock_depth() == 0 && HostState::inbox_lock_max_depth() == 1, "inbox lock taken and released in pairs");
}

static void test_status_event_drives_the_machine() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(85, 10)));
    tick_at(500);
    CHECK(StateMachine::get_state() == STATE_SAD && MD().tokens.valid && MD().last_api_update_ms == g_t,
          "85%% -> SAD, bound and stamped (state %s)", StateMachine::state_name(StateMachine::get_state()));
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 10, ACTIVITY_THINKING)));
    tick_at(500);
    CHECK(StateMachine::get_state() == STATE_THINKING, "activity from the payload -> THINKING");
    // Latest wins: three payloads between ticks act as the last one.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(85, 10)));
    StateMachine::post(event_status(payload(97, 10)));
    StateMachine::post(event_status(payload(10, 10)));
    tick_at(500);
    CHECK(MD().tokens.session_pct == 10 && StateMachine::get_state() == STATE_IDLE, "coalesced payloads: the newest wins");
}

static void test_unknown_fields_keep_their_value() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(40, 25)));
    tick_at(500);
    status_payload_t empty; memset(&empty, 0, sizeof(empty));
    empty.account[0].has_ok = true; empty.account[0].ok = true;     // no readings at all
    StateMachine::post(event_status(empty));
    tick_at(1000);
    CHECK(MD().tokens.session_pct == 40 && MD().tokens.weekly_pct == 25, "absent fields keep their last value");
}

static void test_swipe_changes_displayed_account() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    CHECK(Accounts::displayed() == 0, "boot shows account 1 (ADR 0003)");
    StateMachine::post(event_status(payload2(payload(10, 10), 85, ACTIVITY_THINKING)));
    tick_at(500);
    // The Displayed account decides the Mascot; the other one only shows in the header (ADR 0003).
    CHECK(Accounts::displayed() == 0 && MD().tokens.session_pct == 10 && StateMachine::get_state() == STATE_IDLE,
          "account 1 displayed: its usage and Activity");
    StateMachine::post(event_swipe(SWIPE_LEFT));
    tick_at(1000);
    CHECK(Accounts::displayed() == 1 && MD().tokens.session_pct == 85, "a swipe switches the Displayed account");
    CHECK(StateMachine::get_state() == STATE_THINKING, "and the Mascot follows it (%s)", StateMachine::state_name(StateMachine::get_state()));
    StateMachine::post(event_swipe(SWIPE_RIGHT));
    tick_at(1500);
    CHECK(Accounts::displayed() == 0 && MD().tokens.session_pct == 10, "swiping back shows account 1");
    // One Account: nothing to switch to.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 10)));
    tick_at(500);
    StateMachine::post(event_swipe(SWIPE_LEFT));
    tick_at(1000);
    CHECK(Accounts::displayed() == 0, "a swipe with one Account changes nothing");
}

static void test_swipe_clears_problem_screen_of_the_other_account() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload2(payload(10, 10, ACTIVITY_IDLE, "no_token"), 20)));
    tick_at(500);
    CHECK(StateMachine::get_state() == STATE_LOGIN_REQUIRED, "account 1 logged out -> Login required");
    StateMachine::post(event_swipe(SWIPE_LEFT));
    tick_at(1000);
    CHECK(StateMachine::get_state() == STATE_IDLE && MD().tokens.session_pct == 20, "swiping off a per-account problem screen re-evaluates at once");
}

static void test_swipe_never_dropped_while_payloads_arrive() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload2(payload(10, 10), 60)));
    tick_at(500);
    StateMachine::post(event_swipe(SWIPE_LEFT));
    for (int i = 0; i < 200; i++) StateMachine::post(event_status(payload2(payload((uint8_t)(10 + i % 5), 10), 60)));
    tick_at(1000);
    CHECK(Accounts::displayed() == 1 && StateMachine::inbox().dropped_swipes() == 0, "the swipe is applied after a flood of payloads");
}

static void test_swipe_overflow_rule_through_the_machine() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload2(payload(10, 10), 60)));
    tick_at(500);
    // SWIPE_CAPACITY + 1 swipes before a tick: the newest is rejected, the 8 oldest are applied (even -> back on account 1).
    for (unsigned i = 0; i < Inbox::SWIPE_CAPACITY + 1; i++) StateMachine::post(event_swipe(SWIPE_LEFT));
    tick_at(1000);
    CHECK(StateMachine::inbox().dropped_swipes() == 1 && Accounts::displayed() == 0, "overflow: newest swipe rejected and counted (displayed %u)", (unsigned)Accounts::displayed());
}

static void test_debug_override_is_an_event() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_debug_state(STATE_SAD));
    tick_at(500);
    CHECK(StateMachine::is_debug_override() && StateMachine::get_state() == STATE_SAD && HostState::focus_on() && HostState::focus_text()[0] == '\0',
          "the override applies on tick: just the mascot");
    StateMachine::post(event_status(payload(10, 10, ACTIVITY_THINKING)));
    tick_at(1000);
    CHECK(StateMachine::get_state() == STATE_SAD && MD().activity == ACTIVITY_THINKING, "payloads still apply while the machine is frozen");
    StateMachine::post(event_debug_auto());
    tick_at(1500);
    CHECK(!StateMachine::is_debug_override(), "auto hands control back");
    // Re-selecting the state already on screen still engages the debug look.
    arrange(STATE_SAD, ACTIVITY_IDLE, 90, 0);
    StateMachine::post(event_debug_state(STATE_SAD));
    tick_at(500);
    CHECK(StateMachine::is_debug_override() && HostState::focus_on(), "forcing the current state engages debug");
}

static void test_celebration_from_events() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 60)));
    tick_at(500);
    CHECK(StateMachine::get_state() == STATE_IDLE, "ordinary payload: no Celebration");
    StateMachine::post(event_status(payload(10, 5)));              // Weekly window reset
    tick_at(1000);
    CHECK(StateMachine::get_state() == STATE_CELEBRATION, "a reset celebrates (%s)", StateMachine::state_name(StateMachine::get_state()));
    tick_at(6500);                                                  // CELEBRATION -> HAPPY
    for (int i = 0; i < 3; i++) {
        StateMachine::post(event_status(payload(10, 5)));
        tick_at(7000 + 500 * i);
        CHECK(StateMachine::get_state() != STATE_CELEBRATION, "no second Celebration for the same reset");
    }
}

static void test_error_code_from_events() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 10, ACTIVITY_IDLE, "rate_limit")));
    tick_at(500);
    CHECK(StateMachine::get_state() == STATE_RATE_LIMITED && strcmp(HostState::focus_text(), "text") == 0, "rate_limit code -> Rate limited");
}

// ---------------------------------------------------------------- #82: events, snapshot, Notification line

// The events other tasks used to write directly are events now: WiFi status, wake, link failure.
static void test_cross_task_writes_are_events() {
    arrange(STATE_CONNECTING_WIFI, ACTIVITY_IDLE, 0, 0, APP_WIFI_CONNECTING);
    StateMachine::post(event_wifi(APP_WIFI_CONNECTED));
    CHECK(MD().wifi_status == APP_WIFI_CONNECTING, "posting the WiFi status writes nothing");
    tick_at(0);
    CHECK(StateMachine::get_state() == STATE_IDLE && HostState::snapshot().wifi == 2, "the WiFi event moves the machine and the icon");
    StateMachine::post(event_wifi(APP_WIFI_FAILED));
    tick_at(500);
    CHECK(HostState::snapshot().wifi == 0, "failed WiFi: icon off");
    StateMachine::post(event_wifi(APP_WIFI_NEEDS_SETUP));
    tick_at(1000);
    CHECK(HostState::snapshot().wifi == 1, "setup: the connecting icon");

    arrange(STATE_SLEEPING, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_wake());
    tick_at(0);
    CHECK(StateMachine::get_state() == STATE_YAWNING || StateMachine::get_state() == STATE_IDLE, "the wake event wakes the device");

    // A failed poll: error Activity, usage no longer valid, the Accounts' link down.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 10)));
    tick_at(0);
    StateMachine::post(event_link_failure(S_DAEMON_OFFLINE, true));
    CHECK(MD().activity != ACTIVITY_ERROR, "posting the failure writes nothing");
    tick_at(500);
    CHECK(MD().activity == ACTIVITY_ERROR && !MD().tokens.valid && !Accounts::link_ok(), "the failure event is applied by the logic task");
    CHECK(StateMachine::get_state() == STATE_ERROR && StateMachine::activity() == ACTIVITY_ERROR, "the machine shows the error");
    // Only the link down (WiFi off): no error Activity.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 10)));
    tick_at(0);
    StateMachine::post(event_link_failure(-1, false, false));
    tick_at(500);
    CHECK(MD().activity == ACTIVITY_IDLE && !Accounts::link_ok(), "link down without an error Activity");
}

static status_payload_t stale_payload(uint8_t s) {
    status_payload_t p = payload(s, 10);
    p.account[0].has_st = true; p.account[0].st = true;
    return p;
}

// Colliding messages resolve by priority through the whole machine, and the published line never
// flickers between writers.
static void test_notification_line_priority_and_no_flicker() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(stale_payload(10)));
    tick_at(0);
    CHECK(strcmp(HostState::notification(), "text") == 0, "stale data: the notice shows");   // the i18n stub returns "text"
    // Narration (the messenger) and Detail ask for the line underneath it.
    StateMachine::line().set(NOTIF_NARRATION, "Idle line", g_t);
    StateMachine::line().set(NOTIF_DETAIL, "Reading main.py", g_t);
    tick_at(500);
    CHECK(strcmp(HostState::notification(), "text") == 0, "the notice beats Detail and narration");
    // A link message from another task beats the notice.
    StateMachine::post(event_notify_text(NOTIF_LINK, "PC not found"));
    tick_at(1000);
    CHECK(strcmp(HostState::notification(), "PC not found") == 0, "the link message beats the notice");
    // The Daemon answers: the link message ends, the notice is back.
    StateMachine::post(event_status(stale_payload(10)));
    tick_at(1500);
    CHECK(strcmp(HostState::notification(), "text") == 0, "a payload ends the link message");
    // Fresh data (stale cleared): no notice, Detail shows over narration.
    status_payload_t fresh = payload(10, 10);
    fresh.account[0].has_st = true; fresh.account[0].st = false;
    StateMachine::post(event_status(fresh));
    tick_at(2000);
    CHECK(strcmp(HostState::notification(), "Reading main.py") == 0, "no notice: Detail beats narration");
    StateMachine::line().clear(NOTIF_DETAIL);
    tick_at(2500);
    CHECK(strcmp(HostState::notification(), "Idle line") == 0, "then narration");

    // No flicker: every payload re-publishes the notice and the messenger rotates narration underneath;
    // the published line changes only when the winner does.
    StateMachine::post(event_status(stale_payload(10)));
    tick_at(3000);
    const uint32_t before = StateMachine::line().changes();
    char seen[40] = ""; int visible_changes = 0;
    for (int i = 0; i < 30; i++) {
        StateMachine::line().set(NOTIF_NARRATION, (i & 1) ? "Idle A" : "Idle B", g_t);
        StateMachine::post(event_status(stale_payload((uint8_t)(10 + i % 2))));
        tick_at(3500 + (uint32_t)i * 500);
        if (strcmp(seen, HostState::notification()) != 0) { strcpy(seen, HostState::notification()); visible_changes++; }
    }
    CHECK(StateMachine::line().changes() == before, "the line did not change once under 30 colliding writes (%u)", (unsigned)(StateMachine::line().changes() - before));
    CHECK(visible_changes == 1 && strcmp(seen, "text") == 0, "the screen saw one message (%d changes)", visible_changes);
}

// A timed message ends by itself.
static void test_timed_notification_ends() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_notify_text(NOTIF_LINK, "Searching PC...", 2000));
    tick_at(0);
    CHECK(strcmp(HostState::notification(), "Searching PC...") == 0, "timed message shows");
    tick_at(1999);
    CHECK(strcmp(HostState::notification(), "Searching PC...") == 0, "still shown");
    tick_at(2000);
    CHECK(strcmp(HostState::notification(), "") == 0, "gone after its duration");
}

// The snapshot is one consistent picture of the machine, and only changes when something did.
static void test_snapshot_consistency() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    display_view_t a, b;
    const uint32_t s0 = StateMachine::read_snapshot(a);
    tick_at(0);
    tick_at(500);
    const uint32_t s1 = StateMachine::read_snapshot(b);
    CHECK(s1 == s0 || memcmp(&a, &b, sizeof(a)) != 0, "the sequence moves only with a change");

    StateMachine::post(event_status(payload(42, 17)));
    tick_at(1000);
    display_view_t v; const uint32_t s2 = StateMachine::read_snapshot(v);
    CHECK(s2 != s1, "a payload publishes a new snapshot");
    CHECK(v.has_reading && v.session.used_pct == 42 && v.weekly.used_pct == 17 && v.session.level == USAGE_OK &&
          v.session.known && !v.stale, "the snapshot carries the payload");
    CHECK(v.focus == HostState::focus_on() && v.gauge_mode == HostState::gauge_mode(), "chrome comes from the same snapshot");
    // Nothing changed: the same sequence (the display task can skip the frame).
    tick_at(1500); tick_at(2000);
    display_view_t w; const uint32_t s3 = StateMachine::read_snapshot(w);
    CHECK(s3 == s2 && memcmp(&v, &w, sizeof(v)) == 0, "an idle tick leaves the snapshot alone");

    // Thresholds are applied to the same readings (defaults 50 / 80).
    StateMachine::post(event_status(payload(85, 55)));
    tick_at(2500);
    StateMachine::read_snapshot(v);
    CHECK(v.session.level == USAGE_LOW && v.weekly.level == USAGE_WARN, "levels come from the thresholds");

    // Every state change publishes its chrome in one step: focus text, gauge mode, brightness together.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::force_state(STATE_SLEEPING);
    StateMachine::read_snapshot(v);
    CHECK(v.focus && strcmp(v.focus_text, "Zzz...") == 0 && v.gauge_mode == 5 && v.brightness == BL_BRIGHTNESS_DIM,
          "SLEEPING: Zzz, gauge off, dim - in one snapshot");
    // Two Accounts: the Header strip comes from the snapshot, not from Accounts.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload2(payload(10, 10), 96, ACTIVITY_THINKING)));
    tick_at(0);
    StateMachine::read_snapshot(v);
    CHECK(v.header.account_count == 2 && v.header.displayed == 0 && v.header.hidden_attention, "header strip in the snapshot");
    StateMachine::post(event_swipe(SWIPE_LEFT));
    tick_at(500);
    StateMachine::read_snapshot(v);
    CHECK(v.header.displayed == 1 && v.session.used_pct == 96, "a swipe publishes the other Account's usage with its header");
    printf("sizeof: display_view_t=%u event_t=%u Inbox=%u NotificationLine=%u machine_data_t=%u\n",
           (unsigned)sizeof(display_view_t), (unsigned)sizeof(event_t), (unsigned)sizeof(Inbox),
           (unsigned)sizeof(NotificationLine), (unsigned)sizeof(machine_data_t));
}

// A link message from the API task ends by itself, as the old messenger rotation overwrote it
// within ~4 s; it must not outlive narration for good.
static void test_link_message_ends_by_itself() {
    HostState::set_tr_echo(true);
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::line().set(NOTIF_NARRATION, "Idle line", T0);
    StateMachine::post(event_link_message(S_DAEMON_OFFLINE));
    tick_at(0);
    char want[16]; snprintf(want, sizeof(want), "#%d", (int)S_DAEMON_OFFLINE);
    CHECK(strcmp(HostState::notification(), want) == 0, "the link message shows (%s)", HostState::notification());
    tick_at(NOTIF_LINK_MS - 500);
    CHECK(strcmp(HostState::notification(), want) == 0, "still shown just before its time");
    tick_at(NOTIF_LINK_MS);
    CHECK(strcmp(HostState::notification(), "Idle line") == 0, "after %d ms the narration is back (%s)", NOTIF_LINK_MS, HostState::notification());
    HostState::set_tr_echo(false);
}

// Two messages at different priorities between two ticks both arrive: boot narration is not
// lost to the API task's link message and the link message wins the line meanwhile.
static void test_two_notifies_between_ticks() {
    HostState::set_tr_echo(true);
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_notify_id(NOTIF_NARRATION, S_CONNECTING_SHORT));
    StateMachine::post(event_link_message(S_SEARCHING_PC));
    tick_at(0);
    char link[16], narr[16];
    snprintf(link, sizeof(link), "#%d", (int)S_SEARCHING_PC); snprintf(narr, sizeof(narr), "#%d", (int)S_CONNECTING_SHORT);
    CHECK(strcmp(HostState::notification(), link) == 0, "the link message shows (%s)", HostState::notification());
    StateMachine::post(event_notify_text(NOTIF_LINK, ""));   // discovery answered
    tick_at(500);
    CHECK(strcmp(HostState::notification(), narr) == 0, "the narration was kept underneath (%s)", HostState::notification());
    HostState::set_tr_echo(false);
}

// Story 20: Stale data and Login required lead to the right message.
static void test_stale_and_login_messages() {
    HostState::set_tr_echo(true);
    char stale[16], login[16];
    snprintf(stale, sizeof(stale), "#%d", (int)S_DATA_STALE); snprintf(login, sizeof(login), "#%d", (int)S_LOGIN_0);
    // Stale: the old reading stays on screen (no Focus mode) with the "Data is old" notice.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(stale_payload(10)));
    tick_at(0);
    CHECK(!HostState::focus_on() && StateMachine::get_state() == STATE_IDLE, "stale data keeps the normal screen");
    CHECK(strcmp(HostState::notification(), stale) == 0, "stale data: the Data is old notice (%s)", HostState::notification());
    CHECK(HostState::snapshot().stale, "the snapshot marks the reading stale");
    // Login required: Focus mode with the login text.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    status_payload_t p = payload(10, 10);
    p.account[0].has_ok = true; p.account[0].ok = false;
    p.account[0].has_err = true; strcpy(p.account[0].err, "token_expired");
    StateMachine::post(event_status(p));
    tick_at(0);
    CHECK(StateMachine::get_state() == STATE_LOGIN_REQUIRED && HostState::focus_on() && strcmp(HostState::focus_text(), login) == 0,
          "login required: Focus mode with the login text (%s)", HostState::focus_text());
    CHECK(strcmp(HostState::notification(), login) == 0, "login required: the notice too (%s)", HostState::notification());
    HostState::set_tr_echo(false);
}

// The change check compares what the screen shows, not padding or bytes after a string's NUL.
static void test_snapshot_equality_ignores_padding() {
    display_view_t a = display_view_initial(), b = display_view_initial();
    // Poison the bytes after the NUL of the strings: same picture, different leftovers.
    strcpy(a.notification, "hi"); strcpy(b.notification, "hi");
    memset(a.notification + 3, 0x11, sizeof(a.notification) - 3); memset(b.notification + 3, 0x22, sizeof(b.notification) - 3);
    strcpy(a.header.label, "AB"); strcpy(b.header.label, "AB");
    memset(a.header.label + 3, 0x11, 2); memset(b.header.label + 3, 0x22, 2);
    CHECK(display_view_equal(a, b), "bytes after a NUL are not a change");
    b.notification[0] = 'H';
    CHECK(!display_view_equal(a, b), "different text is a change");
    b = a; b.session.used_pct = 1;   CHECK(!display_view_equal(a, b), "used_pct");
    b = a; b.weekly.reset_sec = 1;   CHECK(!display_view_equal(a, b), "weekly reset");
    b = a; b.stale = true;           CHECK(!display_view_equal(a, b), "stale");
    b = a; b.header.hidden_attention = true; CHECK(!display_view_equal(a, b), "header attention");
    b = a; b.gauge_seq++;            CHECK(!display_view_equal(a, b), "gauge_seq");
    b = a; b.wifi = 2;               CHECK(!display_view_equal(a, b), "wifi");
    b = a; b.focus_text[0] = 'x';    CHECK(!display_view_equal(a, b), "focus text");
    // Through the machine: an idle tick does not publish even after the working copy was rebuilt
    // over different leftover bytes.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    StateMachine::post(event_status(payload(10, 10)));
    tick_at(0);
    display_view_t v; const uint32_t s0 = StateMachine::read_snapshot(v);
    for (int i = 1; i <= 6; i++) tick_at(500u * (uint32_t)i);
    CHECK(StateMachine::read_snapshot(v) == s0, "an unchanged picture does not bump the sequence");
}

// ---- USB transport (#89) ----

// The state machine in USB mode: the transport arrives as an event, like everything else.
static void arrange_usb() {
    arrange(STATE_BOOT, ACTIVITY_IDLE, 0, 0, APP_WIFI_OFF);
    StateMachine::post(event_transport(TRANSPORT_USB));
    HostState::set_tr_echo(true);
}
static bool shows_no_data() {
    char want[16]; snprintf(want, sizeof(want), "#%d", (int)S_HL_NO_DATA);
    return HostState::focus_on() && strcmp(HostState::focus_text(), want) == 0;
}
// A state that must never be entered in USB mode.
static bool is_wifi_state(app_state_t s) { return s == STATE_CONNECTING_WIFI || s == STATE_WIFI_FAILED || s == STATE_WIFI_SETUP; }

static void test_usb_boot_enters_no_wifi_state() {
    arrange_usb();
    for (uint32_t t = 0; t <= 2 * USB_OFFLINE_MS; t += 500) {
        tick_at(t);
        CHECK(!is_wifi_state(StateMachine::get_state()), "t=%lu in WiFi state %s", (unsigned long)t, StateMachine::state_name(StateMachine::get_state()));
    }
    CHECK(StateMachine::get_state() == STATE_BOOT, "still BOOT: no line ever arrived (%s)", StateMachine::state_name(StateMachine::get_state()));
    CHECK(HostState::snapshot().wifi == 3, "no WiFi icon in USB mode (hidden marker 3, got %d)", HostState::snapshot().wifi);
    HostState::set_tr_echo(false);
}

static void test_usb_live_data_from_the_serial_path() {
    arrange_usb();
    tick_at(0);
    CHECK(shows_no_data() && !HostState::snapshot().session.known,
          "before the first line the offline/unknown screen shows, not the 0%% placeholder (ADR 0004)");
    // The serial task posts the parsed payload exactly like the API task does.
    StateMachine::post(event_status(payload(42, 17)));
    tick_at(500);
    display_view_t v = HostState::snapshot();
    CHECK(StateMachine::get_state() == STATE_IDLE, "first line ends BOOT (%s)", StateMachine::state_name(StateMachine::get_state()));
    CHECK(!v.focus && v.has_reading && v.session.known && v.session.used_pct == 42 && v.weekly.used_pct == 17,
          "live data shown without WiFi");
    CHECK(v.wifi == 3, "icon stays hidden");
    HostState::set_tr_echo(false);
}

static void test_usb_offline_at_and_after_the_threshold() {
    arrange_usb();
    tick_at(0);
    StateMachine::post(event_status(payload(42, 17)));
    tick_at(1000);                                   // the line is applied at 1000
    tick_at(1000 + USB_OFFLINE_MS);
    CHECK(!shows_no_data(), "exactly at the threshold is still live");
    tick_at(1000 + USB_OFFLINE_MS + 1);
    CHECK(shows_no_data(), "one ms past the threshold is offline (focus '%s')", HostState::focus_text());
    HostState::set_tr_echo(false);
}

// One definition of "known" for the display and the rules (ADR 0004): driven as the Daemon sends it,
// through the published snapshot. Unknown is never drawn as 0%.
static void apply_status(const status_payload_t &p) {
    StateMachine::post(event_status(p));
    tick_at(0);
}
static void test_known_flags_follow_one_definition() {
    // Absent usage fields (s, w, ok all missing): a fresh Daemon with no reading yet.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    status_payload_t p; memset(&p, 0, sizeof(p));
    apply_status(p);
    display_view_t v = HostState::snapshot();
    CHECK(!v.session.known && !v.weekly.known, "absent usage fields: unknown, not 0%%");

    // ok=false, no stale flag, no value: auth failed with no reading.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    memset(&p, 0, sizeof(p)); p.account[0].has_ok = true; p.account[0].ok = false;
    apply_status(p);
    v = HostState::snapshot();
    CHECK(!v.session.known && !v.weekly.known && !v.stale, "ok=false without stale and without a value: unknown");

    // Stale with a real previous value: still shown (~NN%).
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    apply_status(payload(42, 17));
    memset(&p, 0, sizeof(p)); p.account[0].has_ok = true; p.account[0].ok = true; p.account[0].has_st = true; p.account[0].st = true;
    apply_status(p);
    v = HostState::snapshot();
    CHECK(v.session.known && v.weekly.known && v.stale && v.session.used_pct == 42 && v.weekly.used_pct == 17,
          "stale keeps the previous real value");

    // Stale without any value (the Daemon's initial state: ok=false, st=true): unknown, not "~0%".
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    memset(&p, 0, sizeof(p)); p.account[0].has_ok = true; p.account[0].ok = false; p.account[0].has_st = true; p.account[0].st = true;
    apply_status(p);
    v = HostState::snapshot();
    CHECK(!v.session.known && !v.weekly.known && v.stale, "stale without a value: unknown");

    // A real valid 0% is known.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    apply_status(payload(0, 0));
    v = HostState::snapshot();
    CHECK(v.session.known && v.weekly.known && v.session.used_pct == 0, "valid 0%% stays known");

    // Session reported, weekly absent: only the session is known.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    memset(&p, 0, sizeof(p)); p.account[0].has_s = true; p.account[0].s = 30; p.account[0].has_ok = true; p.account[0].ok = true;
    apply_status(p);
    v = HostState::snapshot();
    CHECK(v.session.known && !v.weekly.known, "weekly known only with a weekly value");

    // The machine decides with the same definition: no Threshold mood or COOL on unknown usage.
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);
    memset(&p, 0, sizeof(p)); p.account[0].has_ok = true; p.account[0].ok = false; p.account[0].has_st = true; p.account[0].st = true;
    apply_status(p);
    HostState::set_random(0); StateMachine::evaluate();
    CHECK(StateMachine::get_state() == STATE_IDLE, "unknown usage through a payload rolls no COOL");
}

static void test_usb_offline_never_draws_unknown_usage_as_zero() {
    arrange_usb();
    tick_at(0);
    // Offline before any reading ever arrived.
    tick_at(USB_OFFLINE_MS + 1);
    display_view_t v = HostState::snapshot();
    CHECK(shows_no_data(), "offline with no data ever");
    CHECK(!v.session.known && !v.weekly.known, "no reading ever: usage stays Unknown, never 0%% (ADR 0004)");
    CHECK(v.notification[0] == '\0' && v.detail[0] == '\0', "no stale text on the offline screen");
    // Offline after a real reading: the old numbers must not be offered either.
    arrange_usb();
    tick_at(0);
    StateMachine::post(event_status(payload(0, 0)));    // a genuine, valid 0%
    tick_at(500);
    CHECK(HostState::snapshot().session.known, "a valid 0%% reading is known while live");
    tick_at(500 + USB_OFFLINE_MS + 1);
    v = HostState::snapshot();
    CHECK(shows_no_data() && !v.session.known && !v.weekly.known, "offline hides the old reading: Unknown, not 0%%");
    HostState::set_tr_echo(false);
}

// The offline screen has no Header strip: a stale second Account's label and dot would claim a
// live link. Cleared before the first line and after the link goes silent, back with the data.
static void test_usb_offline_clears_the_header_strip() {
    arrange_usb();
    tick_at(0);
    display_view_t v = HostState::snapshot();
    CHECK(v.header.account_count == 1 && v.header.label[0] == '\0' && v.header.hidden_dot == HDOT_OFF,
          "no strip before the first line");
    StateMachine::post(event_status(payload2(payload(42, 17, ACTIVITY_IDLE), 80, ACTIVITY_THINKING)));
    tick_at(500);
    v = HostState::snapshot();
    CHECK(v.header.account_count == 2 && v.header.label[0] != '\0' && v.header.hidden_attention, "live: the strip shows both Accounts");
    tick_at(500 + USB_OFFLINE_MS + 1);
    v = HostState::snapshot();
    CHECK(shows_no_data(), "offline");
    CHECK(v.header.account_count == 1 && v.header.label[0] == '\0' && v.header.hidden_dot == HDOT_OFF && !v.header.hidden_attention,
          "offline: the strip is cleared (count %d, label '%s')", (int)v.header.account_count, v.header.label);
    StateMachine::post(event_status(payload2(payload(43, 17, ACTIVITY_IDLE), 80, ACTIVITY_THINKING)));
    tick_at(500 + USB_OFFLINE_MS + 600);
    v = HostState::snapshot();
    CHECK(!shows_no_data() && v.header.account_count == 2 && v.header.label[0] != '\0', "data resumed: the strip is back");
    HostState::set_tr_echo(false);
}

static void test_usb_recovers_when_data_resumes() {
    arrange_usb();
    tick_at(0);
    StateMachine::post(event_status(payload(42, 17)));
    tick_at(500);
    tick_at(500 + USB_OFFLINE_MS + 1);
    CHECK(shows_no_data(), "offline");
    // The next valid line brings the screen back at once (apply_pending, not a 500 ms tick).
    StateMachine::post(event_status(payload(55, 20)));
    g_t = T0 + 500 + USB_OFFLINE_MS + 50; HostState::set_millis(g_t);
    StateMachine::apply_pending(g_t);
    display_view_t v = HostState::snapshot();
    CHECK(!shows_no_data() && !v.focus && v.session.known && v.session.used_pct == 55, "recovered with the new data");
    tick_at(500 + USB_OFFLINE_MS + 550);
    CHECK(!shows_no_data() && HostState::snapshot().session.used_pct == 55, "and stays live");
    // A further silence goes offline again, from the new line's time.
    tick_at(500 + USB_OFFLINE_MS + 50 + USB_OFFLINE_MS);
    CHECK(!shows_no_data(), "the threshold counts from the latest line");
    tick_at(500 + USB_OFFLINE_MS + 50 + USB_OFFLINE_MS + 1);
    CHECK(shows_no_data(), "offline again");
    HostState::set_tr_echo(false);
}

static void test_usb_offline_does_not_keep_stale_activity() {
    arrange_usb();
    tick_at(0);
    StateMachine::post(event_status(payload(42, 17, ACTIVITY_THINKING)));
    tick_at(500);    // BOOT -> IDLE
    tick_at(1000);   // IDLE follows the activity
    CHECK(StateMachine::get_state() == STATE_THINKING, "thinking while live (%s)", StateMachine::state_name(StateMachine::get_state()));
    tick_at(500 + USB_OFFLINE_MS + 1);
    tick_at(500 + USB_OFFLINE_MS + 3600);
    CHECK(shows_no_data() && StateMachine::get_state() == STATE_IDLE, "stale THINKING is not kept while offline (%s)", StateMachine::state_name(StateMachine::get_state()));
    HostState::set_tr_echo(false);
}

static void test_usb_most_recent_payload_wins() {
    arrange_usb();
    tick_at(0);
    // Both transports can post; there is no priority, the latest one posted is applied.
    StateMachine::post(event_status(payload(30, 10)));   // e.g. HTTP
    StateMachine::post(event_status(payload(77, 10)));   // e.g. USB, newer
    tick_at(500);
    CHECK(HostState::snapshot().session.used_pct == 77, "the newest payload wins");
    StateMachine::post(event_status(payload(31, 10)));
    tick_at(1000);
    CHECK(HostState::snapshot().session.used_pct == 31, "and again, whichever transport it came from");
    HostState::set_tr_echo(false);
}

static void test_wifi_mode_never_goes_offline_on_silence() {
    arrange(STATE_IDLE, ACTIVITY_IDLE, 10, 0);   // WiFi mode (the default)
    StateMachine::post(event_status(payload(42, 17)));
    tick_at(0);
    for (uint32_t t = 500; t <= 10 * USB_OFFLINE_MS; t += 500) tick_at(t);
    display_view_t v = HostState::snapshot();
    CHECK(!v.focus && v.session.known && v.session.used_pct == 42 && StateMachine::get_state() == STATE_IDLE,
          "WiFi mode: silence leaves the screen exactly as before");
    CHECK(v.wifi == 2, "WiFi icon unchanged in WiFi mode (got %d)", v.wifi);
}

int main() {
    test_usb_boot_enters_no_wifi_state();
    test_usb_live_data_from_the_serial_path();
    test_usb_offline_at_and_after_the_threshold();
    test_usb_offline_never_draws_unknown_usage_as_zero();
    test_known_flags_follow_one_definition();
    test_usb_offline_clears_the_header_strip();
    test_usb_recovers_when_data_resumes();
    test_usb_offline_does_not_keep_stale_activity();
    test_usb_most_recent_payload_wins();
    test_wifi_mode_never_goes_offline_on_silence();
    test_link_message_ends_by_itself();
    test_two_notifies_between_ticks();
    test_stale_and_login_messages();
    test_snapshot_equality_ignores_padding();
    test_cross_task_writes_are_events();
    test_notification_line_priority_and_no_flicker();
    test_timed_notification_ends();
    test_snapshot_consistency();
    test_celebration_once_per_reset();
    test_error_to_activity_and_focus();
    test_boot_and_wifi();
    test_idle_and_thresholds();
    test_activity_states();
    test_problem_states();
    test_sleep_and_wake();
    test_celebration_and_moods();
    test_random_and_unknown_usage();
    test_account_swap();
    test_debug_override();
    test_enter_actions();
    test_chrome();
    test_post_is_applied_only_by_tick();
    test_status_event_drives_the_machine();
    test_unknown_fields_keep_their_value();
    test_swipe_changes_displayed_account();
    test_swipe_clears_problem_screen_of_the_other_account();
    test_swipe_never_dropped_while_payloads_arrive();
    test_swipe_overflow_rule_through_the_machine();
    test_debug_override_is_an_event();
    test_celebration_from_events();
    test_error_code_from_events();
    printf("state_machine_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
