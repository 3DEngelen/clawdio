#include "wifi_task.h"
#include "wifi_manager.h"
#include "wifi_provisioning.h"
#include "../config/config.h"
#include "../state/app_state.h"
#include "../utils/debug.h"

#include <Arduino.h>

// =============================================================
// WiFi Task — Monitors connection, triggers reconnect
// =============================================================

static void _wifi_task_fn(void *param) {
    LOG_WIFI("WiFi Task started on Core %d", xPortGetCoreID());
    
    WiFiManager::init();
    WiFiManager::connect();

    bool setup_mode = false;
    uint8_t consecutive_failures = 0;

    while (true) {
        if (WiFiManager::status() == APP_WIFI_NEEDS_SETUP) {
            if (!setup_mode) {
                WifiProvisioning::start();
                setup_mode = true;
                // No station connection yet, but the AP is up and waiting: the state
                // machine shows the yellow "connecting" icon for NEEDS_SETUP.
            }
            WifiProvisioning::tick();
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        
        // Normal WiFi handling
        // Check connection status
        bool connected = WiFiManager::is_connected();
        
        // (The WiFi icon follows the posted status: the state machine derives it.)

        // Reconnect if needed
        if (!connected) {
            LOG_WIFI("Connection lost, reconnecting...");
            WiFiManager::set_status(APP_WIFI_CONNECTING);
            WiFiManager::connect();

            if (WiFiManager::is_connected()) {
                consecutive_failures = 0;
            } else {
                consecutive_failures++;
                LOG_WIFI("Connect attempt failed (%d/%d)", consecutive_failures, WIFI_SETUP_FALLBACK_RETRIES);

                // Saved (or secrets.h) credentials are bad and every retry keeps
                // failing the same way forever with no way back to setup —
                // that's the "device just hangs" trap. Clear whatever's saved
                // and drop back into the provisioning portal so the user can
                // fix it without a manual reflash.
                if (consecutive_failures >= WIFI_SETUP_FALLBACK_RETRIES) {
                    LOG_WIFI("Too many failed attempts — clearing saved credentials, back to setup mode");
                    WifiProvisioning::clear_credentials();
                    WiFiManager::set_status(APP_WIFI_NEEDS_SETUP);
                    consecutive_failures = 0;
                }
            }
        } else {
            consecutive_failures = 0;
        }

        // Sleep — check connection periodically
        vTaskDelay(pdMS_TO_TICKS(connected ? 5000 : WIFI_RETRY_DELAY_MS));
    }
}

void WiFiTask::start() {
    xTaskCreatePinnedToCore(
        _wifi_task_fn,
        "wifi_task",
        STACK_WIFI_TASK,
        nullptr,
        PRIO_WIFI_TASK,
        nullptr,
        CORE_NETWORK
    );
}
