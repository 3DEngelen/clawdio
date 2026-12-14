#pragma once
#include <Arduino.h>
#include "../config/config.h"
#include "../config/serial_protocol.h"

// =============================================================
// Debug Logging — Compile-time on/off
// =============================================================

// Every log line starts with SERIAL_LOG_PREFIX (config/serial_protocol.h): on the Core2 the
// Serial port is shared with the Daemon's Status payload lines, and the prefix tells them apart.
// DBG_PLAIN must therefore only be used for a whole line.
#define DEBUG_ENABLED  1

#if DEBUG_ENABLED
    // Core2: Serial is UART0 (CH9102); its RX buffer must be sized before begin() (serial_protocol.h).
    #if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
        #define DBG_INIT(baud)     Serial.setRxBufferSize(SERIAL_RX_BUFFER); Serial.begin(baud); while(!Serial) { delay(10); }
    #else
        #define DBG_INIT(baud)     Serial.begin(baud); while(!Serial) { delay(10); }
    #endif
    #define DBG(tag, fmt, ...) Serial.printf(SERIAL_LOG_PREFIX_STR "[%8lu][%-6s] " fmt "\n", millis(), tag, ##__VA_ARGS__)
    #define DBG_PLAIN(fmt, ...) Serial.printf(SERIAL_LOG_PREFIX_STR fmt, ##__VA_ARGS__)
#else
    #define DBG_INIT(baud)
    #define DBG(tag, fmt, ...)
    #define DBG_PLAIN(fmt, ...)
#endif

// Module-level convenience macros
#define LOG_WIFI(fmt, ...)  DBG("WIFI",  fmt, ##__VA_ARGS__)
#define LOG_API(fmt, ...)   DBG("API",   fmt, ##__VA_ARGS__)
#define LOG_ANIM(fmt, ...)  DBG("ANIM",  fmt, ##__VA_ARGS__)
#define LOG_DISP(fmt, ...)  DBG("DISP",  fmt, ##__VA_ARGS__)
#define LOG_STATE(fmt, ...) DBG("STATE", fmt, ##__VA_ARGS__)
#define LOG_SPRITE(fmt, ...) DBG("SPR",  fmt, ##__VA_ARGS__)
#define LOG_MAIN(fmt, ...)  DBG("MAIN",  fmt, ##__VA_ARGS__)
