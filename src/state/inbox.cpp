#include "inbox.h"

// Holds the lock for exactly the scope of the copy.
struct InboxGuard {
    const inbox_lock_t &l;
    explicit InboxGuard(const inbox_lock_t &lk) : l(lk) { if (l.lock) l.lock(l.ctx); }
    ~InboxGuard() { if (l.unlock) l.unlock(l.ctx); }
    InboxGuard(const InboxGuard &) = delete;
    InboxGuard &operator=(const InboxGuard &) = delete;
};

bool Inbox::post(const event_t &e) {
    InboxGuard g(_lock);
    switch (e.kind) {
        case EVENT_STATUS:
            _status = e.status;
            _has_status = true;
            return true;
        case EVENT_DEBUG:
            _debug = e.debug;
            _has_debug = true;
            return true;
        case EVENT_SWIPE:
            if (_swipe_n >= SWIPE_CAPACITY) {
                _dropped_swipes++;
                return false;
            }
            _swipes[(_swipe_head + _swipe_n) % SWIPE_CAPACITY] = e.swipe;
            _swipe_n++;
            return true;
        default:
            return false;
    }
}

bool Inbox::take(event_t &out) {
    InboxGuard g(_lock);
    if (_has_status) {
        out = event_status(_status);
        _has_status = false;
        return true;
    }
    if (_swipe_n > 0) {
        out = event_swipe(_swipes[_swipe_head]);
        _swipe_head = (uint8_t)((_swipe_head + 1) % SWIPE_CAPACITY);
        _swipe_n--;
        return true;
    }
    if (_has_debug) {
        out = _debug.force == FORCE_AUTO ? event_debug_auto() : event_debug_state(_debug.state);
        _has_debug = false;
        return true;
    }
    return false;
}

void Inbox::clear() {
    InboxGuard g(_lock);
    _has_status = false;
    _has_debug = false;
    _swipe_head = 0;
    _swipe_n = 0;
    _dropped_swipes = 0;
}
