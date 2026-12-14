// The USB link freshness rule (ticket #89): pure function of the time since the last valid
// Status line and a threshold. Expected values are written from the rule's definition
// (live up to and including the threshold, offline one millisecond later), not computed.
#include "link_freshness.h"

#include <stdio.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main() {
    const uint32_t T = 15000;
    CHECK(link_is_fresh(0, T), "a line just arrived");
    CHECK(link_is_fresh(T - 1, T), "one ms before the threshold is live");
    CHECK(link_is_fresh(T, T), "exactly at the threshold is still live");
    CHECK(!link_is_fresh(T + 1, T), "one ms past the threshold is offline");
    CHECK(!link_is_fresh(4000000000u, T), "long silence is offline");
    CHECK(!link_is_fresh(1, 0), "a zero threshold allows no silence");
    CHECK(link_is_fresh(0, 0), "a zero threshold accepts a line this very ms");

    // Age across the 32-bit millis() wrap: 20 ms after the line, clock wrapped in between.
    CHECK(link_age_ms(10, 0xFFFFFFF6u) == 20, "age survives the clock wrap");
    CHECK(link_age_ms(5000, 5000) == 0, "age of a line this ms");
    CHECK(link_is_fresh(link_age_ms(T - 1, 0), T) && !link_is_fresh(link_age_ms(T + 1, 0), T), "age and rule compose");

    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
