#include "wifi_manager.h"
#include "wifi_provisioning.h"
#include "../config/secrets.h"
#include "../config/config.h"
#include "../state/app_state.h"
#include "../state/state_machine.h"
#include "../utils/debug.h"

#include <WiFi.h>

// =============================================================
// WiFi Manager Implementation
// =============================================================

static bool _initialized = false;

// The connection status is owned here (written by the WiFi task, read by the API task: one byte).
// Every change is also posted to the state machine, which is the only place that acts on it.
static volatile uint8_t _status = APP_WIFI_OFF;

wifi_status_t WiFiManager::status() { return (wifi_status_t)_status; }

void WiFiManager::set_status(wifi_status_t s) {
    if (_status == s) return;
    _status = s;
    StateMachine::post(event_wifi(s));
}

void WiFiManager::init() {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    _initialized = true;
    LOG_WIFI("WiFi Manager initialized");
}

void WiFiManager::connect() {
    if (!_initialized) init();
    
    char ssid[64] = {0};
    char pass[64] = {0};
    
    if (WifiProvisioning::has_credentials()) {
        WifiProvisioning::get_credentials(ssid, sizeof(ssid), pass, sizeof(pass));
    } else {
        // Fallback to secrets.h or enter setup mode if secrets are default
        if (strlen(WIFI_SSID) > 0 && strcmp(WIFI_SSID, "YOUR_WIFI_SSID") != 0) {
            strncpy(ssid, WIFI_SSID, sizeof(ssid) - 1);
            strncpy(pass, WIFI_PASSWORD, sizeof(pass) - 1);
        } else {
            LOG_WIFI("No credentials found, entering setup mode");
            set_status(APP_WIFI_NEEDS_SETUP);
            return;
        }
    }
    
    LOG_WIFI("Connecting to: %s", ssid);
    set_status(APP_WIFI_CONNECTING);
    
    WiFi.begin(ssid, pass);
    
    // Wait up to 10 seconds for connection
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - start) < WIFI_RETRY_DELAY_MS) {
        delay(100);
    }
    
    if (WiFi.status() == WL_CONNECTED) {
        set_status(APP_WIFI_CONNECTED);
        LOG_WIFI("Connected! IP: %s, RSSI: %d dBm", 
                 WiFi.localIP().toString().c_str(), WiFi.RSSI());
                 
        // Sync time for contextual greetings (GMT-3 for Brazil)
        configTime(-10800, 0, "pool.ntp.org");
    } else {
        set_status(APP_WIFI_FAILED);
        LOG_WIFI("Connection failed (status: %d)", WiFi.status());
    }
}

void WiFiManager::disconnect() {
    WiFi.disconnect();
    set_status(APP_WIFI_OFF);
    LOG_WIFI("Disconnected");
}

bool WiFiManager::is_connected() {
    bool connected = (WiFi.status() == WL_CONNECTED);
    
    // Keep the status (and the state machine) in step with the radio
    if (connected && status() != APP_WIFI_CONNECTED) {
        set_status(APP_WIFI_CONNECTED);
    } else if (!connected && status() == APP_WIFI_CONNECTED) {
        set_status(APP_WIFI_FAILED);
    }
    
    return connected;
}

uint8_t WiFiManager::get_status() {
    return (uint8_t)status();
}

int8_t WiFiManager::get_rssi() {
    return WiFi.RSSI();
}
