#include "../config/config.h"

// Core2 only. The C3 env compiles this file too (build_src_filter is +<*>) and gets nothing.
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL

#include "serial_task.h"
#include "serial_status.h"
#include "api_client.h"
#include "../utils/debug.h"

#include <Arduino.h>

// =============================================================
// Serial Task: thin glue between the port and serial_status (the pure framing).
// Serial is begun by DBG_INIT in setup(); the Daemon writes to the same port the logs use.
// =============================================================

static serial_status_rx_t _rx;

static void _on_status(const status_payload_t &sp, void *) {
    ApiClient::post_status(sp);
}

static void _serial_task_fn(void *param) {
    LOG_API("Serial Task started on Core %d", xPortGetCoreID());
    serial_status_rx_init(&_rx);

    char chunk[64];
    while (true) {
        int avail = Serial.available();
        while (avail > 0) {
            size_t n = Serial.readBytes(chunk, avail < (int)sizeof(chunk) ? avail : (int)sizeof(chunk));
            if (n == 0) break;
            serial_status_rx_feed(&_rx, chunk, n, _on_status, nullptr);
            avail = Serial.available();
        }
        vTaskDelay(pdMS_TO_TICKS(SERIAL_POLL_MS));
    }
}

void SerialTask::start() {
    xTaskCreatePinnedToCore(
        _serial_task_fn,
        "serial_task",
        STACK_SERIAL_TASK,
        nullptr,
        PRIO_SERIAL_TASK,
        nullptr,
        CORE_NETWORK
    );
}

#endif  // HAS_USB_SERIAL
