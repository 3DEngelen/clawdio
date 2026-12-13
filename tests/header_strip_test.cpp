// Host test for the header strip logic. No framework, no hardware:
//   g++ -std=c++17 -Wall -I src/display tests/header_strip_test.cpp -o header_strip_test && ./header_strip_test
#include <cstdio>
#include <cstring>
#include "header_strip.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main() {
    // Strip only with 2+ accounts.
    CHECK(!header_strip_active(0));
    CHECK(!header_strip_active(1));
    CHECK(header_strip_active(2));

    // Content below the strip is pushed down only while it shows.
    CHECK(header_content_dy(1, 20) == 0);
    CHECK(header_content_dy(2, 20) == 20);

    // Label: at most ACCOUNT_LABEL_LEN (8) characters, never overruns the buffer, fallback when empty.
    char buf[16];
    header_label(buf, sizeof(buf), "work", 1);        CHECK(strcmp(buf, "work") == 0);
    header_label(buf, sizeof(buf), "personal", 0);    CHECK(strcmp(buf, "personal") == 0);   // exactly 8
    header_label(buf, sizeof(buf), "personal-acct", 0); CHECK(strcmp(buf, "personal") == 0); // cut at 8
    header_label(buf, sizeof(buf), "", 0);            CHECK(strcmp(buf, "ACCT 1") == 0);
    header_label(buf, sizeof(buf), nullptr, 1);       CHECK(strcmp(buf, "ACCT 2") == 0);
    header_label(buf, 4, "personal", 0);              CHECK(strcmp(buf, "per") == 0);        // small buffer

    // Page dots: exactly the displayed one is filled.
    CHECK(header_page_dot_filled(0, 0) && !header_page_dot_filled(1, 0));
    CHECK(!header_page_dot_filled(0, 1) && header_page_dot_filled(1, 1));

    // Hidden-account dot: off without attention, otherwise pulses with time.
    CHECK(header_hidden_dot(false, 0) == HDOT_OFF);
    CHECK(header_hidden_dot(false, 500) == HDOT_OFF);
    CHECK(header_hidden_dot(true, 0) == HDOT_BRIGHT);
    CHECK(header_hidden_dot(true, HEADER_PULSE_PERIOD_MS / 2 - 1) == HDOT_BRIGHT);
    CHECK(header_hidden_dot(true, HEADER_PULSE_PERIOD_MS / 2) == HDOT_DIM);
    CHECK(header_hidden_dot(true, HEADER_PULSE_PERIOD_MS) == HDOT_BRIGHT);   // wraps
    CHECK(header_hidden_dot(true, 0xFFFFFFFFu) != HDOT_OFF);

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
