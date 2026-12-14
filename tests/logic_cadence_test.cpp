// The logic task's tick schedule: no drift from a late wake-up, no burst after a stall.
#include "logic_cadence.h"

#include <stdio.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// The task as logic_task.cpp runs it: poll every `poll` ms, tick when due. Returns ticks in `run_ms`.
static int simulate(uint32_t start, uint32_t run_ms, uint32_t poll, uint32_t period) {
    uint32_t due = start; int ticks = 0;
    for (uint32_t now = start; now - start < run_ms; now += poll) {
        if ((int32_t)(now - due) >= 0) { ticks++; due = logic_next_tick(due, now, period); }
    }
    return ticks;
}

int main() {
    // A wake-up 30 ms late does not move the following ticks.
    CHECK(logic_next_tick(1000, 1030, 500) == 1500, "late by 30 ms: next is on the grid");
    // 20 s at a 50 ms poll that is 7 ms late on every wake-up (jitter): 40 ticks, not 36.
    CHECK(simulate(1000, 20000, 57, 500) >= 39, "no drift under jitter (%d)", simulate(1000, 20000, 57, 500));
    CHECK(simulate(1000, 20000, 50, 500) == 40, "exact grid: 40 ticks in 20 s (%d)", simulate(1000, 20000, 50, 500));
    // The old now + period scheduling on a 70 ms poll would give 20000/560 = 35 ticks.
    CHECK(simulate(1000, 20000, 70, 500) >= 38, "coarse poll still averages the period (%d)", simulate(1000, 20000, 70, 500));
    // A stall of several periods: one tick, then the cadence restarts from now (no burst).
    CHECK(logic_next_tick(1000, 5000, 500) == 5500, "after a long stall the schedule restarts");
    // Wrap-safe.
    CHECK(logic_next_tick(0xFFFFFF00u, 0xFFFFFF10u, 500) == 0xFFFFFF00u + 500u, "millis wraparound");
    printf("logic_cadence_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
