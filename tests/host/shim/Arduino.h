#pragma once
// Host stand-in for the Arduino core: only what the display code touches.
// Lives with the tests; firmware builds never see it.
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <type_traits>

#define PROGMEM
#define pgm_read_byte(addr) (*(const uint8_t *)(addr))

uint32_t millis();                 // test-controlled clock (see host_stubs.cpp)
uint32_t esp_random();             // test-controlled random source (see state_stubs.cpp)
inline void delay(uint32_t) {}

template <typename A, typename B> inline typename std::common_type<A, B>::type min(A a, B b) { return a < b ? a : b; }
template <typename A, typename B> inline typename std::common_type<A, B>::type max(A a, B b) { return a > b ? a : b; }

struct HostSerial {
    template <typename... Args> void printf(const char *, Args...) {}   // logs are dropped
};
extern HostSerial Serial;
