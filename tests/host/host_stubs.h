#pragma once
// Test-side controls for the host stand-ins in host_stubs.cpp.
#include <stdint.h>

namespace Host {
    void set_millis(uint32_t ms);
}
