#include "inbox_lock.h"

#include <Arduino.h>

// =============================================================
// Inbox lock - FreeRTOS critical section (firmware only)
//
// The Inbox holds its lock only while it copies one event (a few hundred bytes at most),
// so a spinlock critical section is cheaper than a mutex and needs no creation step or
// heap: one static portMUX_TYPE, nothing else (a few bytes of RAM on the C3). On the
// single-core C3 the critical section just masks interrupts for that copy; on the
// dual-core Core2 the spinlock also excludes the other core. Never call anything that
// blocks between lock and unlock (the Inbox does not).
// =============================================================

static portMUX_TYPE _inbox_mux = portMUX_INITIALIZER_UNLOCKED;

static void _lock(void *) { portENTER_CRITICAL(&_inbox_mux); }
static void _unlock(void *) { portEXIT_CRITICAL(&_inbox_mux); }

const inbox_lock_t &inbox_platform_lock() {
    static const inbox_lock_t l = { _lock, _unlock, nullptr };
    return l;
}
