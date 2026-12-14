// The Inbox through its public interface (post / take), built with a plain counting
// lock instead of FreeRTOS and with no Arduino shim. Scenarios are lists of events.
// The documented overflow rule (src/state/inbox.h) is tested here: Status payloads and
// the debug override coalesce, swipes queue in order up to SWIPE_CAPACITY, and when the
// swipe queue is full the NEWEST swipe is rejected and counted; a payload never evicts
// a swipe.
#include "inbox.h"

#include <stdio.h>
#include <string.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// A lock that only counts, so the test can see it is taken and released in pairs.
static int g_depth = 0, g_locks = 0, g_max_depth = 0;
static void lock_fn(void *) { g_locks++; if (++g_depth > g_max_depth) g_max_depth = g_depth; }
static void unlock_fn(void *) { g_depth--; }
static const inbox_lock_t kLock = { lock_fn, unlock_fn, nullptr };

static event_t status_with_session(uint8_t pct) {
    status_payload_t p;
    memset(&p, 0, sizeof(p));
    p.account[0].has_s = true;
    p.account[0].s = pct;
    return event_status(p);
}

// Everything pending, in the order take() hands it out.
struct Drained { event_t ev[32]; int n; };
static Drained drain(Inbox &in) {
    Drained d; d.n = 0;
    while (d.n < 32 && in.take(d.ev[d.n])) d.n++;
    return d;
}

static void test_empty_and_lock_balance() {
    Inbox in(kLock);
    event_t e;
    CHECK(!in.take(e), "an empty inbox yields nothing");
    in.post(event_swipe(SWIPE_LEFT));
    in.post(status_with_session(5));
    drain(in);
    CHECK(g_depth == 0 && g_locks > 0, "every lock is released (depth %d)", g_depth);
    CHECK(g_max_depth == 1, "the lock is never taken recursively (max depth %d)", g_max_depth);
}

static void test_status_coalesces_latest_wins() {
    Inbox in(kLock);
    in.post(status_with_session(10));
    in.post(status_with_session(20));
    in.post(status_with_session(30));
    const Drained d = drain(in);
    CHECK(d.n == 1, "three payloads coalesce to one (got %d)", d.n);
    CHECK(d.n == 1 && d.ev[0].kind == EVENT_STATUS && d.ev[0].status.account[0].s == 30, "latest payload wins");
    CHECK(in.dropped_swipes() == 0, "coalescing is not an overflow");
    in.post(status_with_session(40));
    CHECK(drain(in).n == 1, "a new payload after a drain is delivered");
}

static void test_swipes_kept_in_order() {
    Inbox in(kLock);
    in.post(event_swipe(SWIPE_LEFT));
    in.post(event_swipe(SWIPE_RIGHT));
    in.post(event_swipe(SWIPE_LEFT));
    const Drained d = drain(in);
    CHECK(d.n == 3, "swipes do not coalesce (got %d)", d.n);
    CHECK(d.n == 3 && d.ev[0].swipe == SWIPE_LEFT && d.ev[1].swipe == SWIPE_RIGHT && d.ev[2].swipe == SWIPE_LEFT, "swipes keep their order");
}

static void test_swipe_survives_payload_flood() {
    Inbox in(kLock);
    in.post(event_swipe(SWIPE_RIGHT));
    for (int i = 0; i < 100; i++) in.post(status_with_session((uint8_t)i));
    const Drained d = drain(in);
    int swipes = 0, statuses = 0;
    for (int i = 0; i < d.n; i++) { swipes += d.ev[i].kind == EVENT_SWIPE; statuses += d.ev[i].kind == EVENT_STATUS; }
    CHECK(swipes == 1 && statuses == 1, "a swipe is never dropped while payloads arrive (swipes %d, statuses %d)", swipes, statuses);
    CHECK(in.dropped_swipes() == 0, "no swipe counted as dropped");
}

static void test_overflow_rule() {
    Inbox in(kLock);
    for (unsigned i = 0; i < Inbox::SWIPE_CAPACITY; i++) {
        CHECK(in.post(event_swipe(i % 2 ? SWIPE_RIGHT : SWIPE_LEFT)), "swipe %u fits", i);
    }
    CHECK(!in.post(event_swipe(SWIPE_RIGHT)), "the swipe that overflows is rejected (post returns false)");
    CHECK(!in.post(event_swipe(SWIPE_LEFT)), "and again");
    CHECK(in.dropped_swipes() == 2, "rejected swipes are counted (got %u)", (unsigned)in.dropped_swipes());
    CHECK(in.post(status_with_session(50)), "a payload is still accepted when the swipe queue is full");
    CHECK(in.post(event_debug_auto()), "so is a debug override");
    const Drained d = drain(in);
    int swipes = 0;
    for (int i = 0; i < d.n; i++) swipes += d.ev[i].kind == EVENT_SWIPE;
    CHECK(swipes == (int)Inbox::SWIPE_CAPACITY, "the oldest swipes were kept (got %d)", swipes);
    // The kept ones are the first eight, in order: LEFT, RIGHT, LEFT ...
    bool in_order = true; int k = 0;
    for (int i = 0; i < d.n; i++) {
        if (d.ev[i].kind != EVENT_SWIPE) continue;
        if (d.ev[i].swipe != (k % 2 ? SWIPE_RIGHT : SWIPE_LEFT)) in_order = false;
        k++;
    }
    CHECK(in_order, "kept swipes are the oldest, in order");
    // Draining frees the room.
    CHECK(in.post(event_swipe(SWIPE_LEFT)), "room again after a drain");
}

static void test_debug_override_latest_wins_and_clear() {
    Inbox in(kLock);
    in.post(event_debug_state(STATE_SAD));
    in.post(event_debug_state(STATE_COOL));
    Drained d = drain(in);
    CHECK(d.n == 1 && d.ev[0].kind == EVENT_DEBUG && d.ev[0].debug.force == FORCE_STATE && d.ev[0].debug.state == STATE_COOL,
          "debug overrides coalesce, latest wins");
    in.post(event_debug_state(STATE_SAD));
    in.post(event_debug_auto());
    d = drain(in);
    CHECK(d.n == 1 && d.ev[0].debug.force == FORCE_AUTO, "auto after a forced state replaces it");
    in.post(event_swipe(SWIPE_LEFT));
    in.post(status_with_session(1));
    in.clear();
    CHECK(drain(in).n == 0 && in.dropped_swipes() == 0, "clear empties the inbox and the counter");
}

static void test_take_order_across_kinds() {
    Inbox in(kLock);
    in.post(event_debug_state(STATE_SAD));
    in.post(event_swipe(SWIPE_LEFT));
    in.post(status_with_session(7));
    const Drained d = drain(in);
    CHECK(d.n == 3 && d.ev[0].kind == EVENT_STATUS && d.ev[1].kind == EVENT_SWIPE && d.ev[2].kind == EVENT_DEBUG,
          "take order: payload, swipes, debug override");
}

// The events other tasks used to write directly (#82): WiFi status, wake, link failure, a message.
static void test_cross_task_events() {
    Inbox in(kLock);
    in.post(event_wifi(APP_WIFI_CONNECTING));
    in.post(event_wifi(APP_WIFI_CONNECTED));
    in.post(event_wake());
    in.post(event_wake());
    in.post(event_notify_id(NOTIF_LINK, 5));
    in.post(event_notify_text(NOTIF_LINK, "PC not found", 2000));
    in.post(event_link_failure(3, true));
    Drained d = drain(in);
    CHECK(d.n == 4, "wifi, wake, notify and failure each coalesce to one (got %d)", d.n);
    CHECK(d.n == 4 && d.ev[0].kind == EVENT_LINK_FAILURE && d.ev[0].link.message_id == 3 && d.ev[0].link.usage_invalid && d.ev[0].link.mark_error, "failure first");
    CHECK(d.n == 4 && d.ev[1].kind == EVENT_WIFI && d.ev[1].wifi == APP_WIFI_CONNECTED, "wifi: latest wins");
    CHECK(d.n == 4 && d.ev[2].kind == EVENT_NOTIFY && d.ev[2].notify.text_id == -1 && strcmp(d.ev[2].notify.text, "PC not found") == 0 &&
          d.ev[2].notify.prio == NOTIF_LINK && d.ev[2].notify.duration_ms == 2000, "notify: latest wins");
    CHECK(d.n == 4 && d.ev[3].kind == EVENT_WAKE, "wake");
}

static void test_status_discards_older_failure_but_not_the_reverse() {
    Inbox in(kLock);
    in.post(event_link_failure(-1, false));
    in.post(status_with_session(10));
    Drained d = drain(in);
    CHECK(d.n == 1 && d.ev[0].kind == EVENT_STATUS, "a payload after a failure: the failure is stale");
    in.post(status_with_session(10));
    in.post(event_link_failure(-1, false));
    d = drain(in);
    CHECK(d.n == 2 && d.ev[0].kind == EVENT_STATUS && d.ev[1].kind == EVENT_LINK_FAILURE, "a failure after a payload keeps both, in order");
}

static void test_new_events_never_evict_swipes() {
    Inbox in(kLock);
    for (int i = 0; i < Inbox::SWIPE_CAPACITY; i++) in.post(event_swipe(SWIPE_LEFT));
    in.post(event_wifi(APP_WIFI_FAILED)); in.post(event_wake()); in.post(event_notify_text(NOTIF_LINK, "x"));
    in.post(event_link_failure(1, false));
    const Drained d = drain(in);
    int swipes = 0; for (int i = 0; i < d.n; i++) if (d.ev[i].kind == EVENT_SWIPE) swipes++;
    CHECK(swipes == Inbox::SWIPE_CAPACITY && in.dropped_swipes() == 0, "all swipes kept (%d)", swipes);
    in.post(event_wake()); in.post(event_wifi(APP_WIFI_OFF));
    in.clear();
    CHECK(drain(in).n == 0, "clear empties the new slots too");
}

// Two messages at different priorities between two logic polls: the lower one must not lose
// the higher one (boot narration "Connecting" vs the API task's link message), and the other
// way round. Within one priority the latest still wins.
static void test_notify_one_slot_per_priority() {
    Inbox in(kLock);
    in.post(event_notify_id(NOTIF_LINK, 7, 4000));
    in.post(event_notify_id(NOTIF_NARRATION, 9));
    Drained d = drain(in);
    CHECK(d.n == 2, "a narration after a link message keeps both (got %d)", d.n);
    CHECK(d.n == 2 && d.ev[0].notify.prio == NOTIF_LINK && d.ev[0].notify.text_id == 7 && d.ev[0].notify.duration_ms == 4000,
          "the higher priority is handed out first, intact");
    CHECK(d.n == 2 && d.ev[1].notify.prio == NOTIF_NARRATION && d.ev[1].notify.text_id == 9, "the lower one is not lost");
    in.post(event_notify_text(NOTIF_NARRATION, "a"));
    in.post(event_notify_text(NOTIF_LINK, "b"));
    in.post(event_notify_text(NOTIF_NARRATION, "c"));
    d = drain(in);
    CHECK(d.n == 2 && strcmp(d.ev[1].notify.text, "c") == 0, "same priority: latest wins");
    in.post(event_notify_text(NOTIF_DETAIL, "x"));
    in.clear();
    CHECK(drain(in).n == 0, "clear empties every notify slot");
}

// A link message is built with the duration the old code's messenger rotation gave it.
static void test_link_message_is_timed() {
    const event_t e = event_link_message(5);
    CHECK(e.kind == EVENT_NOTIFY && e.notify.prio == NOTIF_LINK && e.notify.text_id == 5 && e.notify.duration_ms == NOTIF_LINK_MS && NOTIF_LINK_MS > 0,
          "a link message ends by itself");
}

// The transport setting (#89) is an event too. It coalesces (a level, latest wins) and is taken
// before a payload, so the mode is known when the first line is applied.
static void test_transport_event() {
    Inbox in(kLock);
    in.post(status_with_session(7));
    in.post(event_transport(TRANSPORT_WIFI));
    in.post(event_transport(TRANSPORT_USB));
    in.post(event_swipe(SWIPE_LEFT));
    const Drained d = drain(in);
    CHECK(d.n == 3, "one transport event (got %d)", d.n);
    CHECK(d.n == 3 && d.ev[0].kind == EVENT_TRANSPORT && d.ev[0].transport == TRANSPORT_USB, "transport first, latest wins");
    CHECK(d.n == 3 && d.ev[1].kind == EVENT_STATUS, "then the payload");
    in.post(event_transport(TRANSPORT_USB));
    in.clear();
    CHECK(drain(in).n == 0, "clear drops it");
}

int main() {
    test_transport_event();
    test_notify_one_slot_per_priority();
    test_link_message_is_timed();
    test_cross_task_events();
    test_status_discards_older_failure_but_not_the_reverse();
    test_new_events_never_evict_swipes();
    test_empty_and_lock_balance();
    test_status_coalesces_latest_wins();
    test_swipes_kept_in_order();
    test_swipe_survives_payload_flood();
    test_overflow_rule();
    test_debug_override_latest_wins_and_clear();
    test_take_order_across_kinds();
    printf("inbox_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
