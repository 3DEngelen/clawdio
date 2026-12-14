#pragma once
// Test-side controls for the host stand-ins in host_stubs.cpp.
#include <stdint.h>

namespace Host {
    void set_millis(uint32_t ms);
    // What the Accounts module would report to the Header strip.
    void set_accounts(uint8_t count, uint8_t displayed, const char *label, bool hidden_attention);
}
