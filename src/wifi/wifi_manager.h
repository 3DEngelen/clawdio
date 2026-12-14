#pragma once

#include <stdint.h>
#include "../state/app_state.h"   // wifi_status_t

// WiFi Manager — Connection and reconnection logic

namespace WiFiManager {
    void init();
    void connect();
    void disconnect();
    bool is_connected();
    uint8_t get_status();  // the wifi_status_t value
    wifi_status_t status();
    // WiFi task only. Stores the status and posts it to the state machine when it changed.
    void set_status(wifi_status_t s);
    int8_t get_rssi();
}
