#pragma once

#include <stdint.h>
#include <string.h>
#include "../api/status_payload.h"   // the parsed Status payload is the Status event's data
#include "app_state.h"                // wifi_status_t
#include "notification_line.h"        // notif_prio_t, NOTIF_TEXT_LEN
#include "../config/transport.h"      // transport_t

// =============================================================
// Inbox - the bounded queue between every other task and the logic task
//
// THREADING RULES (the whole state machine follows these; see state_machine.h)
//   post()   any task: API task (Status payload, debug override), display task (touch
//            swipe), Setup portal / Daemon Mode path (debug override). Never blocks
//            beyond a few microseconds of lock, never allocates, never calls into
//            another module.
//   take()   the logic task only, from StateMachine::tick(). Nothing else removes events.
//   The inbox lock is held just while an event is copied in or out, never while one is
//   applied. The same lock seam also guards the display snapshot's publish and read
//   (state_machine.cpp), one struct copy long.
//
// EVENTS are plain data (a tagged union, trivially copyable): tests build any scenario
// by listing events.
//   EVENT_STATUS  the parsed Status payload. Coalesces: only the newest is kept
//                 ("latest wins"). A payload is a full snapshot, absent fields keep their
//                 value on apply, so a skipped older one loses nothing the newer lacks.
//   EVENT_SWIPE   touch swipe left/right. Kept in order, never coalesced.
//   EVENT_DEBUG   the control panel's debug state override ("auto" or a forced state).
//                 Coalesces: latest wins (it is a setting, not a gesture).
//   EVENT_WIFI    the WiFi task's connection status. Coalesces: latest wins (a level, not a gesture).
//   EVENT_WAKE    touch asks to wake from SLEEPING/YAWNING. One flag: several are one request.
//   EVENT_LINK_FAILURE  the API task could not reach the Daemon or got an unusable answer.
//                 Coalesces: latest wins. A newer Status payload discards a pending failure (the
//                 poll that followed it worked); a failure never discards a pending payload.
//   EVENT_TRANSPORT  the device's transport setting (WiFi / USB), posted once at boot (#89).
//                 Coalesces: latest wins (a level). Taken before a payload, so the mode is known
//                 when the first line is applied.
//   EVENT_NOTIFY  a message for the Notification line from another task ("Searching PC...").
//                 One slot per priority, latest wins within a priority: a boot narration and a
//                 link message posted between two logic polls both arrive, none lost to the other.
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
// take() order: the transport setting, the Status payload, the link failure, the WiFi status, the notifications
// (highest priority first), swipes oldest first, the wake request, then the debug override.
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
    EVENT_DEBUG,
    EVENT_WIFI,
    EVENT_WAKE,
    EVENT_LINK_FAILURE,
    EVENT_NOTIFY,
    EVENT_TRANSPORT
} event_kind_t;

typedef enum : uint8_t { SWIPE_LEFT = 0, SWIPE_RIGHT } swipe_dir_t;

typedef struct {
    force_kind_t force;     // FORCE_AUTO (hand control back) or FORCE_STATE
    app_state_t  state;     // valid when force == FORCE_STATE
} debug_event_t;

// A poll that failed. The state machine decides what it means (an error Activity, the usage
// reading no longer valid, the Accounts' link down). message_id is an i18n id resolved by the logic
// task (-1 = no message), so the posting task never reads the language.
typedef struct {
    int16_t message_id;     // i18n_id_t or -1: becomes the error text
    bool    usage_invalid;  // also mark the usage reading not valid
    bool    mark_error;     // false: only the link is down (no error Activity, e.g. WiFi is off)
} link_failure_event_t;

// A message for the Notification line: text_id (i18n_id_t, resolved by the logic task) or, when
// -1, the literal text. Empty text clears the priority's slot.
typedef struct {
    notif_prio_t prio;
    int16_t      text_id;
    uint32_t     duration_ms;   // 0 = until replaced or cleared
    char         text[NOTIF_TEXT_LEN];
} notify_event_t;

typedef struct {
    event_kind_t kind;
    union {
        status_payload_t     status;
        swipe_dir_t          swipe;
        debug_event_t        debug;
        wifi_status_t        wifi;
        link_failure_event_t link;
        notify_event_t       notify;
        transport_t          transport;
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

static inline event_t event_wifi(wifi_status_t w) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_WIFI; e.wifi = w; return e;
}
static inline event_t event_transport(transport_t t) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_TRANSPORT; e.transport = t; return e;
}
static inline event_t event_wake() {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_WAKE; return e;
}
static inline event_t event_link_failure(int16_t message_id, bool usage_invalid, bool mark_error = true) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_LINK_FAILURE; e.link.message_id = message_id;
    e.link.usage_invalid = usage_invalid; e.link.mark_error = mark_error; return e;
}
static inline event_t event_notify_id(notif_prio_t prio, int16_t text_id, uint32_t duration_ms = 0) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_NOTIFY; e.notify.prio = prio; e.notify.text_id = text_id; e.notify.duration_ms = duration_ms; return e;
}
// The API task's link messages ("Searching PC", "PC not found", "Daemon offline") end by
// themselves after NOTIF_LINK_MS, as the old code's messenger rotation overwrote them within
// ~4 s; a successful Status or discovery clears them sooner.
static inline event_t event_link_message(int16_t text_id) {
    return event_notify_id(NOTIF_LINK, text_id, NOTIF_LINK_MS);
}
static inline event_t event_notify_text(notif_prio_t prio, const char *text, uint32_t duration_ms = 0) {
    event_t e; memset(&e, 0, sizeof(e));
    e.kind = EVENT_NOTIFY; e.notify.prio = prio; e.notify.text_id = -1; e.notify.duration_ms = duration_ms;
    if (text) strncpy(e.notify.text, text, sizeof(e.notify.text) - 1);
    return e;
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
    wifi_status_t _wifi = APP_WIFI_OFF;
    bool          _has_wifi = false;
    bool          _has_wake = false;
    transport_t   _transport = TRANSPORT_DEFAULT;
    bool          _has_transport = false;
    link_failure_event_t _link;
    bool          _has_link = false;
    notify_event_t _notify[NOTIF_PRIO_COUNT];
    bool          _has_notify[NOTIF_PRIO_COUNT] = {};
    uint32_t      _dropped_swipes = 0;
};
