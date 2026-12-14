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
