#pragma once
#include "FreeRTOS.h"

inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { static int depth = 0; return &depth; }
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t m, TickType_t) { ++*m; return 1; }
inline int xSemaphoreGiveRecursive(SemaphoreHandle_t m) { --*m; return 1; }
