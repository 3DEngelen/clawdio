// Host test for the usage-source health view logic. No framework, no hardware:
//   g++ -std=c++17 -Wall -I src/display tests/health_view_test.cpp -o health_view_test && ./health_view_test
#include <cstdio>
#include "health_view.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main() {
    // Old daemons send no hs: nothing changes.
    CHECK(health_notice(nullptr, nullptr) == HN_NONE);
    CHECK(health_notice("", "rate_limit") == HN_NONE);
    CHECK(health_notice("ok", nullptr) == HN_NONE);
    CHECK(health_notice("bogus", "token_expired") == HN_NONE);

    CHECK(health_notice("deg", nullptr) == HN_DEGRADED);
    CHECK(health_notice("deg", "") == HN_DEGRADED);

    CHECK(health_notice("down", "token_expired") == HN_TOKEN_EXPIRED);
    CHECK(health_notice("down", "no_token") == HN_TOKEN_EXPIRED);
    CHECK(health_notice("down", "rate_limit") == HN_RATE_LIMITED);
    CHECK(health_notice("down", "api_error") == HN_DOWN);
    CHECK(health_notice("down", nullptr) == HN_DOWN);

    CHECK(health_forces_stale("down"));
    CHECK(!health_forces_stale("deg"));
    CHECK(!health_forces_stale("ok"));
    CHECK(!health_forces_stale(nullptr));

    CHECK(health_retry_minutes(0) == 0);
    CHECK(health_retry_minutes(1) == 1);
    CHECK(health_retry_minutes(60) == 1);
    CHECK(health_retry_minutes(61) == 2);
    CHECK(health_retry_minutes(600) == 10);

    if (failures == 0) std::printf("health_view_test: all passed\n");
    return failures ? 1 : 0;
}
