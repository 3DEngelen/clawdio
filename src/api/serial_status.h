#pragma once

#include <stddef.h>
#include "status_payload.h"
#include "../config/serial_protocol.h"

// =============================================================
// Serial Status receiver: raw serial bytes in, parsed Status payloads out
//
// Pure (no Arduino, no globals): the serial task feeds it whatever the port delivered and gets a
// callback per complete, valid payload line. Everything else is dropped without a trace and
// without touching any state: empty or blank lines, lines over SERIAL_LINE_MAX, lines starting
// with SERIAL_LOG_PREFIX (the firmware's own log output), and lines the Status payload parser
// rejects (garbage, truncated JSON, not an object). LF and CRLF both end a line. After a
// dropped line the receiver is back in sync at the next line ending.
// =============================================================

typedef struct {
    char     buf[SERIAL_LINE_MAX + 1];   // +1: the CR of a CRLF at the limit
    uint16_t len;
    bool     overflow;   // the current line is over the limit: skip it up to its line ending
} serial_status_rx_t;

typedef void (*serial_status_cb)(const status_payload_t &payload, void *ctx);

void serial_status_rx_init(serial_status_rx_t *rx);

// Feeds `n` bytes. Calls `on_status` once per valid payload line completed by these bytes
// and returns how many that was.
size_t serial_status_rx_feed(serial_status_rx_t *rx, const char *data, size_t n,
                             serial_status_cb on_status, void *ctx);
