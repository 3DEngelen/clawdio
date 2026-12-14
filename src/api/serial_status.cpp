#include "serial_status.h"

void serial_status_rx_init(serial_status_rx_t *rx) {
    rx->len = 0;
    rx->overflow = false;
}

// One complete line (without its LF) is in rx->buf. Returns true when it was a valid payload.
static bool _handle_line(serial_status_rx_t *rx, status_payload_t &out) {
    size_t len = rx->len;
    if (len > 0 && rx->buf[len - 1] == '\r') len--;      // CRLF
    if (len == 0 || len > SERIAL_LINE_MAX) return false; // empty, or over the limit
    if (rx->buf[0] == SERIAL_LOG_PREFIX) return false;    // the firmware's own log output
    return parse_status_payload(rx->buf, len, out);       // garbage, truncated, not an object: false
}

size_t serial_status_rx_feed(serial_status_rx_t *rx, const char *data, size_t n,
                             serial_status_cb on_status, void *ctx) {
    size_t delivered = 0;
    for (size_t i = 0; i < n; i++) {
        char c = data[i];
        if (c == '\n') {
            bool over = rx->overflow;
            status_payload_t payload;
            if (!over && _handle_line(rx, payload)) {
                on_status(payload, ctx);
                delivered++;
            }
            rx->len = 0;
            rx->overflow = false;
            continue;
        }
        if (rx->overflow) continue;
        if (rx->len >= SERIAL_LINE_MAX + 1) {   // +1: room for the CR of a CRLF at the limit
            rx->overflow = true;
            continue;
        }
        rx->buf[rx->len++] = c;
    }
    return delivered;
}
