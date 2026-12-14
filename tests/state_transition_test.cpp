// The pure transition rules (src/state/state_transition.h) on their own: no
// Arduino, no FreeRTOS, no engines (the build for this test has no Arduino shim
// on the include path, so an Arduino include in the rules fails to compile).
// The transitions per state and Threshold are pinned through the shell in
// state_machine_test.cpp; this file covers what only the pure interface shows:
// the random source and the clock as inputs, the requests it returns, and the
// Unknown usage rule (ADR 0004) over every state.
#include "state_transition.h"
#include "../src/config/config.h"

#include <stdio.h>
#include <string.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Scripted random source: every call returns `value` and is counted.
struct Dice { uint32_t value; int calls; };
static uint32_t roll(void *ctx) { Dice *d = (Dice *)ctx; d->calls++; return d->value; }

static transition_inputs_t quiet_inputs() {
    transition_inputs_t in = {};
    in.wifi = APP_WIFI_CONNECTED;
    in.activity = ACTIVITY_IDLE;
    in.hidden_activity = ACTIVITY_IDLE;
    in.session_pct = 10;
    in.warning_pct = TOKEN_WARNING_PCT; in.low_pct = TOKEN_LOW_PCT; in.critical_pct = TOKEN_CRITICAL_PCT;
    in.usage_known = true;
    return in;
}

static transition_state_t in_state(app_state_t s, uint32_t entered_ms) {
    transition_state_t st = transition_initial(entered_ms);
    st.current = s;
    return st;
}

static void test_time_and_dice_are_inputs() {
    const transition_inputs_t in = quiet_inputs();
    // Same state, inputs, clock and dice: same answer, every time.
    for (int i = 0; i < 3; i++) {
        transition_state_t st = in_state(STATE_THINKING, 100);
        Dice d = { 7, 0 }; transition_random_t rng = { roll, &d };
        transition_result_t r = transition_evaluate(st, in, 100 + 3001, rng);
        CHECK(r.changed && r.next == STATE_IDLE && d.calls == 0, "thinking times out to idle without rolling");
    }
    // Elapsed time is now - enter: the same state is held at 3000 ms and released at 3001.
    transition_state_t st = in_state(STATE_THINKING, 4000000000u);   // near the 32-bit wrap
    Dice d = { 7, 0 }; transition_random_t rng = { roll, &d };
    CHECK(!transition_evaluate(st, in, 4000000000u + 3000, rng).changed, "held at 3000 ms");
    CHECK(transition_evaluate(st, in, 4000000000u + 3001, rng).next == STATE_IDLE, "released at 3001 ms");
    st = in_state(STATE_THINKING, 4294967000u);
    CHECK(transition_evaluate(st, in, 4294967000u + 3001u, rng).next == STATE_IDLE, "clock wrap is harmless");

    // The dice: IDLE rolls the micro-interaction only after 3 s, and picks by the second roll.
    st = in_state(STATE_IDLE, 0);
    d.value = 0; d.calls = 0;
    transition_result_t r = transition_evaluate(st, in, 3000, rng);
    CHECK(r.play == ANIM_NONE, "no micro-interaction before 3 s");
    st.idle_counter_ms = 0; d.calls = 0;
    r = transition_evaluate(st, in, 3001, rng);
    CHECK(r.play == ANIM_LOOK_LEFT && !r.changed, "roll 0, pick 0: look left");
    // A scripted sequence: first roll hits (0), second roll picks 1 (right).
    struct Seq { uint32_t v[2]; int n; } seq = { { 0, 1 }, 0 };
    transition_random_t sr = { [](void *c) -> uint32_t { Seq *s = (Seq *)c; return s->v[s->n < 1 ? s->n++ : 1]; }, &seq };
    st = in_state(STATE_IDLE, 0);
    r = transition_evaluate(st, in, 3001, sr);
    CHECK(r.play == ANIM_LOOK_RIGHT, "second roll picks look right");

    // The COOL dice: 1 in 1200, abundant tokens only, one roll per pass (after the micro roll).
    transition_inputs_t abundant = in; abundant.session_pct = 3;
    st = in_state(STATE_IDLE, 0); d.value = 1200; d.calls = 0;
    r = transition_evaluate(st, abundant, 0, rng);
    CHECK(r.changed && r.next == STATE_COOL, "a roll of 1200 hits the 1-in-1200 COOL dice");
    st = in_state(STATE_IDLE, 0); d.value = 1; d.calls = 0;
    r = transition_evaluate(st, abundant, 0, rng);
    CHECK(!r.changed && d.calls == 1, "a miss uses exactly one roll");
    transition_inputs_t busy = in; busy.session_pct = 6;
    st = in_state(STATE_IDLE, 0); d.value = 0; d.calls = 0;
    r = transition_evaluate(st, busy, 0, rng);
    CHECK(!r.changed && d.calls == 0, "no roll when tokens are not abundant");
}

static void test_requests_are_data() {
    // Weekly window reset and first message: the rule asks the shell to consume the flag.
    transition_inputs_t in = quiet_inputs(); in.weekly_reset = true;
    transition_state_t st = in_state(STATE_IDLE, 0);
    Dice d = { 1, 0 }; transition_random_t rng = { roll, &d };
    transition_result_t r = transition_evaluate(st, in, 0, rng);
    CHECK(r.next == STATE_CELEBRATION && r.consume_weekly_reset && !r.consume_first_message, "celebration request");
    CHECK(in.weekly_reset, "inputs are not modified by the rules");
    in = quiet_inputs(); in.first_message_today = true; in.activity = ACTIVITY_WRITING;
    st = in_state(STATE_IDLE, 0);
    r = transition_evaluate(st, in, 0, rng);
    CHECK(r.next == STATE_LOVE && r.consume_first_message && !r.consume_weekly_reset, "first message request");
    // The flag is only consumed when it was used.
    in = quiet_inputs(); in.weekly_reset = true; st = in_state(STATE_THINKING, 0);
    r = transition_evaluate(st, in, 0, rng);
    CHECK(!r.consume_weekly_reset, "not consumed outside IDLE");
    // Deep sleep text.
    in = quiet_inputs(); st = in_state(STATE_SLEEPING, 0);
    CHECK(!transition_evaluate(st, in, 600000, rng).deep_sleep_text && transition_evaluate(st, in, 600001, rng).deep_sleep_text, "deep sleep text after 10 min");
    // Escalation is requested once, then spent until the state is entered again.
    in = quiet_inputs(); in.activity = ACTIVITY_THINKING; st = in_state(STATE_THINKING, 0);
    CHECK(transition_evaluate(st, in, STATE_ESCALATION_MS + 1, rng).play == ANIM_CURIOUS, "escalation");
    CHECK(transition_evaluate(st, in, STATE_ESCALATION_MS + 2, rng).play == ANIM_NONE, "escalation only once");
}

static void test_enter_bookkeeping() {
    transition_state_t st = transition_initial(0);
    state_anim_map_t map = { STATE_ERROR, ANIM_ERROR, ANIM_NONE, 255 };
    transition_enter_plan_t p = transition_enter(st, STATE_ERROR, 50, &map);
    CHECK(st.current == STATE_ERROR && st.previous == STATE_BOOT && st.enter_ms == 50 && st.consecutive_errors == 1, "enter records");
    CHECK(p.base == ANIM_ERROR && p.play == ANIM_ERROR && p.queue == ANIM_NONE, "plain plan");
    map.primary_anim = ANIM_OVERLOADED;
    transition_enter(st, STATE_RATE_LIMITED, 60, &map);
    p = transition_enter(st, STATE_LOGIN_REQUIRED, 70, &map);
    CHECK(st.consecutive_errors == ERROR_ANGER_THRESHOLD && p.base == ANIM_ANGRY && p.play == ANIM_ANGRY, "third problem in a row is angry");
    map.primary_anim = ANIM_IDLE;
    transition_enter(st, STATE_IDLE, 80, &map);
    CHECK(st.consecutive_errors == 0, "idle clears the count");
    p = transition_enter(st, STATE_ERROR, 90, nullptr);
    CHECK(p.base == ANIM_NONE && p.play == ANIM_NONE, "no map, no plan");
    st = in_state(STATE_YAWNING, 0);
    transition_enter(st, STATE_IDLE, 10, &map);
    CHECK(st.woke_up_recently, "yawning to idle is a wake-up");
    st = in_state(STATE_SLEEPING, 0);
    p = transition_enter(st, STATE_YAWNING, 10, &map);
    CHECK(p.play == ANIM_YAWNING && p.queue == ANIM_SURPRISED, "waking: yawn then surprise");
}

// ADR 0004: with Unknown usage, no state decision may rest on the 0 that is not a reading.
static void test_unknown_usage_never_decides() {
    const uint32_t times[] = { 0, 1500, 3001, 5001, 8001, 600001 };
    const uint32_t dice[] = { 0, 1, 2, 19, 20, 1199, 1200, 2400 };
    long cases = 0;
    for (int s = 0; s < STATE_COUNT; s++)
        for (int a = 0; a <= ACTIVITY_UNKNOWN; a++)
            for (unsigned ti = 0; ti < sizeof(times) / sizeof(times[0]); ti++)
                for (unsigned di = 0; di < sizeof(dice) / sizeof(dice[0]); di++)
                    for (int pct = 0; pct <= 100; pct += 50) {
                        transition_inputs_t in = quiet_inputs();
                        in.usage_known = false;
                        in.session_pct = (uint8_t)pct;          // whatever sits in the field
                        in.activity = (activity_t)a;
                        transition_state_t st = in_state((app_state_t)s, 0);
                        st.previous = STATE_IDLE;
                        Dice d = { dice[di], 0 }; transition_random_t rng = { roll, &d };
                        transition_result_t r = transition_evaluate(st, in, times[ti], rng);
                        cases++;
                        const app_state_t n = r.next;
                        const bool pct_state = n == STATE_LOW_TOKENS || n == STATE_SAD || n == STATE_ENDING || n == STATE_OVERLOADED;
                        CHECK(!pct_state, "unknown usage -> %d from state %d act %d", (int)n, s, a);
                        CHECK(n != STATE_CELEBRATION || s == STATE_CELEBRATION, "unknown usage celebrates from %d", s);
                        CHECK(n != STATE_COOL || s == STATE_COOL, "unknown usage rolled COOL from %d (dice %lu)", s, (unsigned long)dice[di]);
                    }
    printf("unknown usage: %ld cases\n", cases);

    // The same dice with a real 0% do roll COOL; and a real reading crosses the Thresholds.
    transition_inputs_t in = quiet_inputs(); in.session_pct = 0;
    transition_state_t st = in_state(STATE_IDLE, 0);
    Dice d = { 0, 0 }; transition_random_t rng = { roll, &d };
    CHECK(transition_evaluate(st, in, 0, rng).next == STATE_COOL, "a known zero percent can be COOL");
    in.session_pct = 85; st = in_state(STATE_IDLE, 0);
    CHECK(transition_evaluate(st, in, 0, rng).next == STATE_SAD, "a known 85 percent is SAD");
}

// What the API client reports and the rules decide (#80): the Activity for an error code,
// the code an account without one gets, and when a Weekly window reset is seen.
static void test_reading_policy() {
    CHECK(transition_reading_activity(ACTIVITY_IDLE, "rate_limit") == ACTIVITY_RATE_LIMIT, "rate_limit");
    CHECK(transition_reading_activity(ACTIVITY_IDLE, "token_expired") == ACTIVITY_LOGIN_REQUIRED, "token_expired");
    CHECK(transition_reading_activity(ACTIVITY_IDLE, "no_token") == ACTIVITY_LOGIN_REQUIRED, "no_token");
    CHECK(transition_reading_activity(ACTIVITY_IDLE, "E42") == ACTIVITY_ERROR, "any other code is an error");
    CHECK(transition_reading_activity(ACTIVITY_IDLE, "") == ACTIVITY_IDLE, "no error: idle stays idle");
    // Local Activity beats an error.
    CHECK(transition_reading_activity(ACTIVITY_THINKING, "rate_limit") == ACTIVITY_THINKING, "work beats error");
    CHECK(transition_reading_activity(ACTIVITY_DONE, "no_token") == ACTIVITY_DONE, "done beats error");

    CHECK(strcmp(transition_missing_error(false, false, false), "no_token") == 0, "logged-out account 2 needs login");
    CHECK(transition_missing_error(false, false, true)[0] == '\0', "stale is just no data yet");
    CHECK(transition_missing_error(false, true, false)[0] == '\0', "valid account has no error");
    CHECK(transition_missing_error(true, false, false)[0] == '\0', "account 1 gets no default");

    // Weekly window reset: the Displayed account's Session or Weekly fell from >= 20 to < 10.
    CHECK(transition_weekly_reset_seen(true, 20, 9, 50, 50), "session reset");
    CHECK(transition_weekly_reset_seen(true, 50, 50, 20, 9), "weekly reset");
    CHECK(!transition_weekly_reset_seen(true, 19, 0, 19, 0), "was not high enough");
    CHECK(!transition_weekly_reset_seen(true, 30, 10, 30, 10), "not low enough");
    CHECK(!transition_weekly_reset_seen(false, 90, 0, 90, 0), "the hidden account never celebrates (ADR 0003)");
    CHECK(!transition_weekly_reset_seen(true, 0, 0, 0, 0), "unchanged low reading");
}

// USB transport (ticket #89): there is no WiFi, so BOOT never goes through the WiFi states;
// it waits for the first valid line and then goes straight to IDLE.
static void test_usb_transport_skips_wifi_states() {
    transition_inputs_t in = quiet_inputs();
    in.usb_transport = true;
    in.wifi = APP_WIFI_OFF;   // nothing ever posts a WiFi status in USB mode
    Dice d = { 7, 0 }; transition_random_t rng = { roll, &d };

    transition_state_t st = in_state(STATE_BOOT, 0);
    in.link_seen = false;
    CHECK(!transition_evaluate(st, in, 100, rng).changed, "USB boot waits for the first line");
    in.link_seen = true;
    transition_result_t r = transition_evaluate(st, in, 200, rng);
    CHECK(r.changed && r.next == STATE_IDLE, "USB boot goes straight to IDLE after the first line");

    // A WiFi failure status (never posted in USB mode) is not acted on either.
    in.wifi = APP_WIFI_FAILED;
    st = in_state(STATE_IDLE, 0);
    CHECK(!transition_evaluate(st, in, 100, rng).changed, "IDLE stays IDLE in USB mode");
    st = in_state(STATE_SLEEPING, 0);
    CHECK(transition_evaluate(st, in, 100, rng).next == STATE_SLEEPING, "SLEEPING never enters WIFI_FAILED in USB mode");

    // WiFi mode is untouched by link_seen.
    transition_inputs_t wifi = quiet_inputs();
    wifi.link_seen = true; wifi.wifi = APP_WIFI_OFF;
    st = in_state(STATE_BOOT, 0);
    CHECK(transition_evaluate(st, wifi, 100, rng).next == STATE_CONNECTING_WIFI, "WiFi boot still connects");
}

// The one definition of "known" (ADR 0004): a real value was ever reported AND the reading is valid
// or an old one reused (stale). Expected values are the definition written out, not recomputed.
static void test_usage_known_definition() {
    CHECK(transition_usage_known(true, true, false), "a valid reading is known (a real 0%% included)");
    CHECK(transition_usage_known(true, false, true), "a stale reading with a real value is known (~NN%%)");
    CHECK(transition_usage_known(true, true, true), "valid and stale with a value is known");
    CHECK(!transition_usage_known(true, false, false), "auth failed, nothing reused: unknown");
    CHECK(!transition_usage_known(false, true, false), "valid but no value ever reported: unknown");
    CHECK(!transition_usage_known(false, false, true), "stale without a value: unknown, never ~0%%");
    CHECK(!transition_usage_known(false, false, false), "nothing at all: unknown");
}

int main() {
    test_usage_known_definition();
    test_usb_transport_skips_wifi_states();
    test_reading_policy();
    test_time_and_dice_are_inputs();
    test_requests_are_data();
    test_enter_bookkeeping();
    test_unknown_usage_never_decides();
    printf("state_transition_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
