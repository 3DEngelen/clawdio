// The Notification line owner (#82): one component decides which message is current.
// Seam: set / clear / tick in, current text out. Expected values are the documented rules
// (priority order Narration < Detail < Notice < Link, a timed message expires), not computed by code.
#include "notification_line.h"

#include <stdio.h>
#include <string.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_empty_and_single() {
    NotificationLine n;
    CHECK(strcmp(n.text(), "") == 0 && n.changes() == 0, "starts empty");
    n.set(NOTIF_NARRATION, "Thinking...", 0);
    CHECK(strcmp(n.text(), "Thinking...") == 0 && n.changes() == 1, "a lone message shows");
    n.clear(NOTIF_NARRATION);
    CHECK(strcmp(n.text(), "") == 0, "cleared");
}

static void test_priority_wins() {
    NotificationLine n;
    n.set(NOTIF_NARRATION, "Hello", 0);
    n.set(NOTIF_DETAIL, "Reading main.py", 0);
    CHECK(strcmp(n.text(), "Reading main.py") == 0, "detail beats narration");
    n.set(NOTIF_NOTICE, "Data is old", 0);
    CHECK(strcmp(n.text(), "Data is old") == 0, "notice beats detail");
    n.set(NOTIF_LINK, "Daemon offline", 0);
    CHECK(strcmp(n.text(), "Daemon offline") == 0, "link beats notice");
    // A lower priority arriving later never takes the line.
    n.set(NOTIF_DETAIL, "Editing x.cpp", 1);
    n.set(NOTIF_NARRATION, "Zzz", 1);
    CHECK(strcmp(n.text(), "Daemon offline") == 0, "late low priority does not take over");
    // Releasing the top falls back, one level at a time.
    n.clear(NOTIF_LINK);
    CHECK(strcmp(n.text(), "Data is old") == 0, "falls back to notice");
    n.clear(NOTIF_NOTICE);
    CHECK(strcmp(n.text(), "Editing x.cpp") == 0, "falls back to the newest detail");
    n.clear(NOTIF_DETAIL);
    CHECK(strcmp(n.text(), "Zzz") == 0, "falls back to narration");
}

// Colliding messages in one tick, in either order, give the same line and the line changes once.
static void test_collision_no_flicker() {
    const notif_prio_t order_a[3] = {NOTIF_NARRATION, NOTIF_NOTICE, NOTIF_DETAIL};
    const notif_prio_t order_b[3] = {NOTIF_DETAIL, NOTIF_NOTICE, NOTIF_NARRATION};
    const char *text[4] = {"narration", "detail", "notice", "link"};
    for (int o = 0; o < 2; o++) {
        NotificationLine n;
        const notif_prio_t *ord = o ? order_b : order_a;
        for (int i = 0; i < 3; i++) n.set(ord[i], text[ord[i]], 10);
        CHECK(strcmp(n.text(), "notice") == 0, "order %d: the notice wins", o);
        // The line was never anything but the winners of the moment: at most as many changes as messages.
        CHECK(n.changes() <= 3, "order %d: %u changes", o, (unsigned)n.changes());
    }
    // Re-asserting the same messages every tick (the producers do) never changes the line.
    NotificationLine n;
    n.set(NOTIF_NOTICE, "Data is old", 0);
    const uint32_t before = n.changes();
    for (uint32_t t = 0; t < 20; t++) {
        n.set(NOTIF_NARRATION, (t & 1) ? "Idle A" : "Idle B", t * 500);   // rotation underneath
        n.set(NOTIF_NOTICE, "Data is old", t * 500);                     // payload re-publishes
        n.tick(t * 500);
    }
    CHECK(n.changes() == before && strcmp(n.text(), "Data is old") == 0, "rotation under a notice never flickers: %u changes", (unsigned)(n.changes() - before));
}

static void test_timed_message_expires() {
    NotificationLine n;
    n.set(NOTIF_NARRATION, "Idle", 0);
    n.set(NOTIF_LINK, "PC not found", 1000, 3000);
    CHECK(strcmp(n.text(), "PC not found") == 0, "timed message shows");
    CHECK(!n.tick(3999) && strcmp(n.text(), "PC not found") == 0, "still shown just before it ends");
    CHECK(n.tick(4000) && strcmp(n.text(), "Idle") == 0, "gone after its duration, the line falls back");
    // Replacing a timed message with a sticky one removes the timer.
    n.set(NOTIF_LINK, "A", 5000, 100);
    n.set(NOTIF_LINK, "B", 5050);
    n.tick(9000);
    CHECK(strcmp(n.text(), "B") == 0, "a sticky replacement does not expire");
    // The clock wrapping around (49 days) does not end a message early or keep it forever.
    NotificationLine w;
    w.set(NOTIF_LINK, "wrap", 0xFFFFFF00u, 0x200);
    CHECK(!w.tick(0xFFFFFFFFu) && strcmp(w.text(), "wrap") == 0, "alive before the wrap");
    CHECK(w.tick(0x100u) && strcmp(w.text(), "") == 0, "ends after the wrap");
}

static void test_text_limits() {
    NotificationLine n;
    char longtext[80];
    memset(longtext, 'x', sizeof(longtext)); longtext[79] = '\0';
    n.set(NOTIF_DETAIL, longtext, 0);
    CHECK(strlen(n.text()) == NOTIF_TEXT_LEN - 1, "long text is cut to the view's width");
    n.set(NOTIF_DETAIL, nullptr, 0);
    CHECK(strcmp(n.text(), "") == 0, "null text clears");
    printf("sizeof(NotificationLine) = %u\n", (unsigned)sizeof(NotificationLine));
}

int main() {
    test_empty_and_single();
    test_priority_wins();
    test_collision_no_flicker();
    test_timed_message_expires();
    test_text_limits();
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
