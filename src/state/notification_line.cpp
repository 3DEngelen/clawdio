#include "notification_line.h"

#include <string.h>

void NotificationLine::reset() {
    memset(_slot, 0, sizeof(_slot));
    memset(_current, 0, sizeof(_current));
    _changes = 0;
}

bool NotificationLine::_recompute() {
    const char *winner = "";
    for (int p = NOTIF_PRIO_COUNT - 1; p >= 0; p--) {
        if (_slot[p].text[0] != '\0') { winner = _slot[p].text; break; }
    }
    if (strcmp(winner, _current) == 0) return false;
    memcpy(_current, winner, NOTIF_TEXT_LEN);
    _changes++;
    return true;
}

bool NotificationLine::set(notif_prio_t prio, const char *text, uint32_t now_ms, uint32_t duration_ms) {
    if (prio >= NOTIF_PRIO_COUNT) return false;
    Slot &s = _slot[prio];
    memset(s.text, 0, sizeof(s.text));
    if (text) strncpy(s.text, text, sizeof(s.text) - 1);
    s.timed = duration_ms != 0 && s.text[0] != '\0';
    s.ends_ms = now_ms + duration_ms;
    return _recompute();
}

bool NotificationLine::tick(uint32_t now_ms) {
    for (int p = 0; p < NOTIF_PRIO_COUNT; p++) {
        // Wrap-safe: the difference, not the values, is compared.
        if (_slot[p].timed && (int32_t)(now_ms - _slot[p].ends_ms) >= 0) {
            _slot[p].text[0] = '\0';
            _slot[p].timed = false;
        }
    }
    return _recompute();
}
