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
            _has_link = false;      // the poll after the failure worked
            return true;
        case EVENT_TRANSPORT:
            _transport = e.transport;
            _has_transport = true;
            return true;
        case EVENT_WIFI:
            _wifi = e.wifi;
            _has_wifi = true;
            return true;
        case EVENT_WAKE:
            _has_wake = true;
            return true;
        case EVENT_LINK_FAILURE:
            _link = e.link;
            _has_link = true;
            return true;
        case EVENT_NOTIFY:
            if (e.notify.prio >= NOTIF_PRIO_COUNT) return false;
            _notify[e.notify.prio] = e.notify;
            _has_notify[e.notify.prio] = true;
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
    if (_has_transport) {
        out = event_transport(_transport);
        _has_transport = false;
        return true;
    }
    if (_has_status) {
        out = event_status(_status);
        _has_status = false;
        return true;
    }
    if (_has_link) {
        out = event_link_failure(_link.message_id, _link.usage_invalid, _link.mark_error);
        _has_link = false;
        return true;
    }
    if (_has_wifi) {
        out = event_wifi(_wifi);
        _has_wifi = false;
        return true;
    }
    for (int p = NOTIF_PRIO_COUNT - 1; p >= 0; p--) {
        if (!_has_notify[p]) continue;
        memset(&out, 0, sizeof(out));
        out.kind = EVENT_NOTIFY;
        out.notify = _notify[p];
        _has_notify[p] = false;
        return true;
    }
    if (_swipe_n > 0) {
        out = event_swipe(_swipes[_swipe_head]);
        _swipe_head = (uint8_t)((_swipe_head + 1) % SWIPE_CAPACITY);
        _swipe_n--;
        return true;
    }
    if (_has_wake) {
        out = event_wake();
        _has_wake = false;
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
    _has_wifi = _has_wake = _has_link = _has_transport = false;
    for (int p = 0; p < NOTIF_PRIO_COUNT; p++) _has_notify[p] = false;
    _swipe_head = 0;
    _swipe_n = 0;
    _dropped_swipes = 0;
}
