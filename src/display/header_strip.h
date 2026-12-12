#pragma once

// =============================================================
// Header strip logic — pure, no hardware (host-tested, see
// tests/header_strip_test.cpp). Drawing lives in display_engine.cpp.
// =============================================================

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "../state/accounts.h"   // ACCOUNT_LABEL_LEN

#define HEADER_PULSE_PERIOD_MS 1200   // hidden-account dot: bright half, dim half

typedef enum : uint8_t { HDOT_OFF = 0, HDOT_DIM, HDOT_BRIGHT } header_dot_t;

// The strip shows only with two or more accounts.
inline bool header_strip_active(uint8_t account_count) { return account_count >= 2; }

// Vertical shift applied to the mascot, gauges and texts while the strip shows.
inline int16_t header_content_dy(uint8_t account_count, int16_t shift) {
    return header_strip_active(account_count) ? shift : 0;
}

// Copy the account label (at most ACCOUNT_LABEL_LEN characters) into out; "ACCT n" if empty.
inline void header_label(char *out, size_t cap, const char *label, uint8_t index) {
    if (cap == 0) return;
    if (!label || !label[0]) {
        snprintf(out, cap, "ACCT %u", (unsigned)index + 1);
        return;
    }
    size_t n = 0;
    while (label[n] && n < ACCOUNT_LABEL_LEN && n + 1 < cap) { out[n] = label[n]; n++; }
    out[n] = '\0';
}

inline bool header_page_dot_filled(uint8_t dot, uint8_t displayed) { return dot == displayed; }

// Small dot for the account that is not displayed: off unless it needs
// attention (working or at a limit), then it pulses.
inline header_dot_t header_hidden_dot(bool attention, uint32_t now_ms) {
    if (!attention) return HDOT_OFF;
    return (now_ms % HEADER_PULSE_PERIOD_MS) < HEADER_PULSE_PERIOD_MS / 2 ? HDOT_BRIGHT : HDOT_DIM;
}
