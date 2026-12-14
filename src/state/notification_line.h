#pragma once

#include <stdint.h>

// =============================================================
// Notification line owner (spec #66, ticket #82)
//
// One component decides which message is current on the Notification line. Producers
// (the messenger's narration, the Detail text, per-Account notices such as "Data is old",
// link messages such as "Daemon offline") each own one priority slot and ask for a message;
// the line shows the highest-priority non-empty slot. Colliding messages therefore resolve
// by priority, not by whoever wrote last, and a lower priority never takes the line while a
// higher one holds it, so nothing flickers between two writers.
//
// Priority, lowest first: NARRATION (canned lines, the mascot narrating its state),
// DETAIL (what Claude is doing, "Reading main.py"), NOTICE (a problem with the displayed
// Account's data), LINK (the Daemon cannot be reached).
// Timing: a request may carry a duration; the message then ends by itself in tick().
//
// Pure data and no Arduino/FreeRTOS includes: host-tested (tests/notification_line_test.cpp).
// NOT thread-safe on its own: only the logic task touches it (state_machine.h threading
// rules); other tasks request a message with an EVENT_NOTIFY.
// =============================================================

#define NOTIF_TEXT_LEN 32   // same width as the view model's notification text
#define NOTIF_LINK_MS  4000 // a link message ("Daemon offline") ends by itself after this long

typedef enum : uint8_t {
    NOTIF_NARRATION = 0,
    NOTIF_DETAIL,
    NOTIF_NOTICE,
    NOTIF_LINK,
    NOTIF_PRIO_COUNT
} notif_prio_t;

class NotificationLine {
public:
    NotificationLine() { reset(); }

    void reset();

    // Ask for `text` at `prio`, replacing that priority's previous message. "" or nullptr
    // clears it. duration_ms 0 = until replaced or cleared. Text is cut to NOTIF_TEXT_LEN - 1.
    // Returns true when the current line changed.
    bool set(notif_prio_t prio, const char *text, uint32_t now_ms, uint32_t duration_ms = 0);
    bool clear(notif_prio_t prio) { return set(prio, "", 0); }

    // Ends messages whose duration has passed. Returns true when the current line changed.
    bool tick(uint32_t now_ms);

    const char *text() const { return _current; }
    // How many times the current line changed: a flicker shows up as extra changes.
    uint32_t changes() const { return _changes; }

private:
    struct Slot {
        char     text[NOTIF_TEXT_LEN];
        bool     timed;
        uint32_t ends_ms;
    };
    bool _recompute();

    Slot     _slot[NOTIF_PRIO_COUNT];
    char     _current[NOTIF_TEXT_LEN];
    uint32_t _changes;
};
