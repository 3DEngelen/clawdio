#pragma once

// =============================================================
// Usage-source health view — pure, no hardware (host-tested, see
// tests/health_view_test.cpp). The daemon sends 'hs' ("ok"|"deg"|"down")
// and, when down, the cause in 'err'.
// =============================================================

#include <stdint.h>
#include <string.h>

typedef enum : uint8_t {
    HN_NONE = 0,        // healthy, or an old daemon that sends no 'hs'
    HN_DEGRADED,        // primary source failing, fallback delivering: small marker
    HN_TOKEN_EXPIRED,   // down: log in again
    HN_RATE_LIMITED,    // down: waiting out a rate limit
    HN_DOWN             // down: any other cause
} health_notice_t;

inline bool health_is_down(const char *hs) { return hs && strcmp(hs, "down") == 0; }

inline health_notice_t health_notice(const char *hs, const char *err) {
    if (!hs || !hs[0]) return HN_NONE;
    if (strcmp(hs, "deg") == 0) return HN_DEGRADED;
    if (!health_is_down(hs)) return HN_NONE;
    if (err && (strcmp(err, "token_expired") == 0 || strcmp(err, "no_token") == 0)) return HN_TOKEN_EXPIRED;
    if (err && strcmp(err, "rate_limit") == 0) return HN_RATE_LIMITED;
    return HN_DOWN;
}

// A down source has no fresh reading: the last one is shown dimmed and marked
// stale (the "~" prefix), never replaced by a zero.
inline bool health_forces_stale(const char *hs) { return health_is_down(hs); }

// Minutes to show for "retrying in N min": rounded up, at least 1. 'pi' is the
// daemon's seconds until the next poll; 0 means unknown (returns 0).
inline uint32_t health_retry_minutes(uint32_t poll_interval_sec) {
    if (poll_interval_sec == 0) return 0;
    uint32_t m = (poll_interval_sec + 59) / 60;
    return m ? m : 1;
}
