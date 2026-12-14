#pragma once
// Host stand-in for the FreeRTOS header accounts.cpp includes: a single-threaded test run
// has nothing to lock against, so the recursive mutex is a counter (lets a test see balance).
#include <stdint.h>

typedef int *SemaphoreHandle_t;
typedef uint32_t TickType_t;
#define portMAX_DELAY 0xFFFFFFFFu
