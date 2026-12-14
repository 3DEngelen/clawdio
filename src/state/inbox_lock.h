#pragma once

#include "inbox.h"

// The platform side of the Inbox's lock seam: what StateMachine's inbox locks with.
// Firmware: inbox_lock_freertos.cpp (a FreeRTOS critical section). Host tests: a counting
// lock in tests/host/state_stubs.cpp. Neither is compiled into the other's build.
const inbox_lock_t &inbox_platform_lock();
