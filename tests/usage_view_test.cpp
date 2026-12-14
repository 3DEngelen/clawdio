// Host test for the remaining-usage view logic (Core2 hero layout). No framework, no hardware:
//   g++ -std=c++17 -Wall -I src/display tests/usage_view_test.cpp -o usage_view_test && ./usage_view_test
#include <cstdio>
#include <cstring>
#include "usage_view.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main() {
    // Unknown usage is "--", never a number (ADR 0004); a known 0% is still "0%"; stale marks only a number.
    char u[16];
    usage_format_pct_known(u, sizeof(u), false, 0, false);  CHECK(!strcmp(u, "--"));
    usage_format_pct_known(u, sizeof(u), false, 100, true); CHECK(!strcmp(u, "--"));
    usage_format_pct_known(u, sizeof(u), true, 0, false);   CHECK(!strcmp(u, "0%"));
    usage_format_pct_known(u, sizeof(u), true, 42, true);   CHECK(!strcmp(u, "~42%"));

    // Remaining share, clamped to 0..100 (the daemon can report >100 or <0 on glitches).
    CHECK(usage_remaining_pct(0) == 100);
    CHECK(usage_remaining_pct(37) == 63);
    CHECK(usage_remaining_pct(100) == 0);
    CHECK(usage_remaining_pct(130) == 0);
    CHECK(usage_remaining_pct(-5) == 100);

    // Bar fill width: the bar shows what is LEFT.
    CHECK(usage_bar_fill_px(304, 100) == 304);
    CHECK(usage_bar_fill_px(304, 0) == 0);
    CHECK(usage_bar_fill_px(304, 50) == 152);
    CHECK(usage_bar_fill_px(120, 33) == 39);     // 39.6 truncates
    CHECK(usage_bar_fill_px(304, 150) == 304);   // clamped
    CHECK(usage_bar_fill_px(304, -4) == 0);

    // Colour level follows what is USED (warning 70, low 90), same thresholds as the stock layout.
    CHECK(usage_level(0, 70, 90) == USAGE_OK);
    CHECK(usage_level(69, 70, 90) == USAGE_OK);
    CHECK(usage_level(70, 70, 90) == USAGE_WARN);
    CHECK(usage_level(89, 70, 90) == USAGE_WARN);
    CHECK(usage_level(90, 70, 90) == USAGE_LOW);
    CHECK(usage_level(100, 70, 90) == USAGE_LOW);

    // Gauge fill (0..1) back to used percent. Remaining mode: fill 0.10 left = 90 used = LOW.
    CHECK(usage_used_from_fill(0.10f, true) == 90);
    CHECK(usage_used_from_fill(0.30f, true) == 70);
    CHECK(usage_used_from_fill(1.00f, true) == 0);
    CHECK(usage_used_from_fill(0.00f, true) == 100);
    CHECK(usage_used_from_fill(0.90f, false) == 90);
    CHECK(usage_used_from_fill(0.07f, false) == 7);
    CHECK(usage_level(usage_used_from_fill(0.29f, true), 70, 90) == USAGE_WARN);  // 29% left -> 71 used
    CHECK(usage_level(usage_used_from_fill(0.31f, true), 70, 90) == USAGE_OK);    // 31% left -> 69 used

    // Reset countdown text.
    char b[24];
    usage_format_reset(b, sizeof(b), 0);      CHECK(strcmp(b, "--") == 0);
    usage_format_reset(b, sizeof(b), 5);      CHECK(strcmp(b, "0h 05m") == 0);
    usage_format_reset(b, sizeof(b), 299);    CHECK(strcmp(b, "4h 59m") == 0);
    usage_format_reset(b, sizeof(b), 1439);   CHECK(strcmp(b, "23h 59m") == 0);
    usage_format_reset(b, sizeof(b), 1440);   CHECK(strcmp(b, "1d 0h") == 0);
    usage_format_reset(b, sizeof(b), 10000);  CHECK(strcmp(b, "6d 22h") == 0);
    usage_format_reset(b, 4, 10000);          CHECK(strcmp(b, "6d ") == 0);   // small buffer truncates safely

    // Percentage text: "~" marks a stale reading; out-of-range values clamp.
    usage_format_pct(b, sizeof(b), 42, false);  CHECK(strcmp(b, "42%") == 0);
    usage_format_pct(b, sizeof(b), 42, true);   CHECK(strcmp(b, "~42%") == 0);
    usage_format_pct(b, sizeof(b), 0, false);   CHECK(strcmp(b, "0%") == 0);
    usage_format_pct(b, sizeof(b), 130, false); CHECK(strcmp(b, "100%") == 0);
    usage_format_pct(b, 4, 100, true);          CHECK(strcmp(b, "~10") == 0);   // small buffer truncates safely

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
