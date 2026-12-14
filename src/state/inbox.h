#pragma once

#include <stdint.h>
#include <string.h>
#include "../api/status_payload.h"   // the parsed Status payload is the Status event's data

// =============================================================
// Inbox - the bounded queue between every other task and the logic task
//
// THREADING RULES (the whole state machine follows these; see state_machine.h)
//   post()   any task: API task (Status payload, debug override), display task (touch
//            swipe), Setup portal / Daemon Mode path (debug override). Never blocks
//            beyond a few microseconds of lock, never allocates, never calls into
//            another module.
//   take()   the logic task only, from StateMachine::tick(). Nothing else removes events.
//   The lock is the only shared-state guard here; it is held just while an event is
//   copied in or out, never while one is applied.
//
// EVENTS are plain data (a tagged union, trivially copyable): tests build any scenario
// by listing events.
//   EVENT_STATUS  the parsed Status payload. Coalesces: only the newest is kept
//                 ("latest wins"). A payload is a full snapshot, absent fields keep their
//                 value on apply, so a skipped older one loses nothing the newer lacks.
//   EVENT_SWIPE   touch swipe left/right. Kept in order, never coalesced.
//   EVENT_DEBUG   the control panel's debug state override ("auto" or a forced state).
//                 Coalesces: latest wins (it is a setting, not a gesture).
//
// OVERFLOW RULE (bounded, static, never grows, never blocks)
//   Status and debug overrides have one slot each, so they cannot overflow and can never
//   evict a swipe. Swipes have SWIPE_CAPACITY slots. When that queue is full (the logic
//   task has not run for SWIPE_CAPACITY swipes), the NEWEST swipe is rejected: post()
//   returns false and dropped_swipes() counts it. The oldest are kept, so the ones the
//   user made first are not silently undone. A swipe is therefore never dropped while
//   payloads arrive; it can be dropped only by more than SWIPE_CAPACITY swipes between
//   two logic ticks (500 ms), which a finger cannot do.
//
// take() order: the Status payload, then swipes oldest first, then the debug override.
// Order between different kinds is not preserved (each kind is independent state).
//
// THE LOCK is a seam: inbox_lock_t is two function pointers. Firmware passes a FreeRTOS
// critical section (inbox_lock_freertos.cpp); host tests pass a counting or no-op lock, so
// this file compiles and is tested without FreeRTOS or Arduino.
// =============================================================

typedef struct {
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    void *ctx;
} inbox_lock_t;

typedef enum : uint8_t {
    EVENT_NONE = 0,
    EVENT_STATUS,
    EVENT_SWIPE,
    EVENT_DEBUG
} event_kind_t;

typedef enum : uint8_t { SWIPE_LEFT = 0, SWIPE_RIGHT } swipe_dir_t;

typedef struct {
    force_kind_t force;     // FORCE_AUTO (hand control back) or FORCE_STATE
    app_state_t  state;     // valid when force == FORCE_STATE
} debug_event_t;

typedef struct {
    event_kind_t kind;
    union {
        status_payload_t status;
        swipe_dir_t      swipe;
        debug_event_t    debug;
    };
} event_t;

// Builders, so a scenario reads as a list.
static inline event_t event_status(const status_payload_t &p) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_STATUS; e.status = p; return e;
}
static inline event_t event_swipe(swipe_dir_t d) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_SWIPE; e.swipe = d; return e;
}
static inline event_t event_debug_state(app_state_t s) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_DEBUG; e.debug.force = FORCE_STATE; e.debug.state = s; return e;
}
static inline event_t event_debug_auto() {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_DEBUG; e.debug.force = FORCE_AUTO; e.debug.state = STATE_BOOT; return e;
}

class Inbox {
public:
    static const uint8_t SWIPE_CAPACITY = 8;

    explicit Inbox(const inbox_lock_t &lock) : _lock(lock) {}

    // Safe from any task. Returns false only when a swipe was rejected (overflow rule).
    bool post(const event_t &e);

    // Logic task only. Moves the next pending event into `out`; false when none.
    bool take(event_t &out);

    // Swipes rejected by the overflow rule since the last clear().
    uint32_t dropped_swipes() const { return _dropped_swipes; }

    // Empties the inbox and the counter. Tests and a re-init only.
    void clear();

private:
    inbox_lock_t  _lock;
    status_payload_t _status;
    bool          _has_status = false;
    swipe_dir_t   _swipes[SWIPE_CAPACITY];
    uint8_t       _swipe_head = 0, _swipe_n = 0;
    debug_event_t _debug;
    bool          _has_debug = false;
    uint32_t      _dropped_swipes = 0;
};
