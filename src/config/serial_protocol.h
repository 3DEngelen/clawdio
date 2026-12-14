#pragma once

// =============================================================
// USB serial protocol constants, shared with the Daemon (daemon/ uses the same character)
//
// The Core2's USB serial port carries two things: Status payloads from the Daemon (one JSON
// object per line) and the firmware's own log output. Every firmware log line starts with
// SERIAL_LOG_PREFIX so the two can share the port: the receiver ignores lines that start with
// it, and the Daemon ignores device lines that start with it.
// =============================================================

#define SERIAL_LOG_PREFIX      '#'
#define SERIAL_LOG_PREFIX_STR  "#"   // the same character, for string-literal concatenation

// Longest accepted Status payload line, in bytes, excluding the line ending. The largest
// real payload (two accounts, every optional field) is about 350 bytes.
#define SERIAL_LINE_MAX        640

// UART receive ring buffer, set with Serial.setRxBufferSize() before Serial.begin() (see DBG_INIT in
// utils/debug.h; the Arduino-ESP32 core 2.x refuses to resize once begun). On the Core2 Serial is
// UART0, the CH9102 bridge. At 115200 baud (8N1) the port delivers 11520 bytes/s, about 230 bytes
// per 20 ms serial task poll (SERIAL_POLL_MS), and the core's default 256-byte buffer would overflow
// as soon as the task is delayed by one more poll (a payload line is up to SERIAL_LINE_MAX bytes).
// Twice the longest line holds two whole lines: 1280 bytes is about 111 ms of line rate, over five
// polls of slack.
#define SERIAL_RX_BUFFER       (2 * SERIAL_LINE_MAX)
