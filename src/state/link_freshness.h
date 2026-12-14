#pragma once

// =============================================================
// USB link freshness (ticket #89, spec #86) - pure, no Arduino, no FreeRTOS.
//
// In USB mode the Daemon is the only source of data and it re-sends at a fixed heartbeat, so the
// absence of valid Status lines is how the Device tells a quiet Daemon from a dead link. The
// rule is a function of the time since the last valid line and a threshold (USB_OFFLINE_MS in
// config.h); the state machine feeds it and shows the offline message when it says no.
// =============================================================

#include <stdint.h>

// Milliseconds since the last valid line, correct across the 32-bit millis() wrap.
static inline uint32_t link_age_ms(uint32_t now_ms, uint32_t last_line_ms) {
    return now_ms - last_line_ms;
}

// True while the link is live: silence of exactly `threshold_ms` is still live, one millisecond
// more is offline.
static inline bool link_is_fresh(uint32_t since_last_line_ms, uint32_t threshold_ms) {
    return since_last_line_ms <= threshold_ms;
}
