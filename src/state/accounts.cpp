#include "accounts.h"

#include <string.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// =============================================================
// Accounts Implementation
// =============================================================

static account_t _slots[ACCOUNT_MAX];
static uint8_t   _count = 1;
static uint8_t   _displayed = 0;
static bool      _link_ok = false;

static SemaphoreHandle_t _mutex() {
    static SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex();
    return m;
}
void Accounts::lock()   { xSemaphoreTakeRecursive(_mutex(), portMAX_DELAY); }
void Accounts::unlock() { xSemaphoreGiveRecursive(_mutex()); }

account_t& Accounts::slot(uint8_t index) {
    return _slots[index < ACCOUNT_MAX ? index : 0];
}

void Accounts::set_count(uint8_t n) {
    Guard g;
    _count = (n >= 2) ? 2 : 1;
    if (_displayed >= _count) _displayed = 0;
}

uint8_t Accounts::count()     { Guard g; return _count; }
uint8_t Accounts::displayed() { Guard g; return _displayed; }

void Accounts::set_link_ok(bool ok) {
    Guard g;
    _link_ok = ok;
    // Without a live daemon nobody is "working": a stale THINKING on the
    // hidden account must not keep the device awake forever.
    if (!ok) {
        for (uint8_t i = 0; i < ACCOUNT_MAX; i++) _slots[i].activity = ACTIVITY_IDLE;
    }
}

bool Accounts::select(uint8_t index) {
    Guard g;
    if (index >= _count || index == _displayed) return false;
    _displayed = index;
    return true;
}

activity_t Accounts::hidden_activity() {
    Guard g;
    if (_count < 2) return ACTIVITY_IDLE;
    // Only real work counts. A logged-out or erroring hidden account is a
    // problem, not activity, and must not keep the device awake.
    switch (_slots[1 - _displayed].activity) {
        case ACTIVITY_THINKING:
        case ACTIVITY_READING:
        case ACTIVITY_WRITING:
        case ACTIVITY_BUILDING:
        case ACTIVITY_DONE:
            return _slots[1 - _displayed].activity;
        default:
            return ACTIVITY_IDLE;
    }
}

bool Accounts::link_ok() { Guard g; return _link_ok; }

bool Accounts::hidden_needs_attention(uint8_t critical_pct) {
    Guard g;
    if (_count < 2) return false;
    const account_t &a = _slots[1 - _displayed];
    switch (a.activity) {
        case ACTIVITY_THINKING:
        case ACTIVITY_READING:
        case ACTIVITY_WRITING:
        case ACTIVITY_BUILDING:
        case ACTIVITY_RATE_LIMIT:
            return true;
        default:
            break;
    }
    return a.valid && a.session_pct >= critical_pct;
}
