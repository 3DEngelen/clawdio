#pragma once

#include <stdint.h>

// =============================================================
// Logic task cadence - when the next full evaluation is due. Pure, host-tested
// (tests/logic_cadence_test.cpp).
//
// The logic task wakes every INBOX_POLL_MS, so it notices a due tick up to one poll late.
// Scheduling the next tick from that late `now` (now + period) would stretch the period by
// the lateness every time (~550 ms instead of 500) and slow the idle counter and the random
// micro-interaction rate that are counted in ticks. The next tick is scheduled from the
// previous due time instead, so the average period is exactly `period_ms`. If the task fell
// behind by a whole period or more (a long stall), it does not replay the missed ticks: the
// schedule restarts one period after `now`.
// =============================================================
static inline uint32_t logic_next_tick(uint32_t due_ms, uint32_t now_ms, uint32_t period_ms) {
    const uint32_t next = due_ms + period_ms;
    // Wrap-safe: the difference, not the values, is compared.
    return (int32_t)(now_ms - next) >= 0 ? now_ms + period_ms : next;
}
