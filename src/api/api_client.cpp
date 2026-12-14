#include "api_client.h"
#include "status_payload.h"
#include "../config/config.h"
#include "../config/secrets.h"
#include "../state/state_machine.h"
#include "../wifi/wifi_manager.h"
#include "../i18n/i18n_ids.h"
#include "../utils/debug.h"

#include <HTTPClient.h>
#include <Arduino.h>
#include <WiFiUdp.h>

// =============================================================
// API Client Implementation
// =============================================================

static HTTPClient _http;
static WiFiUDP _udp;
static String _dynamic_endpoint = "";
static const int DISCOVERY_PORT = 52944;

void ApiClient::init() {
    LOG_API("API Client initialized");
    LOG_API("Default Endpoint: %s", API_ENDPOINT);
}

bool ApiClient::discover_server() {
    if (_dynamic_endpoint.length() > 0) return true;
    
    LOG_API("Starting UDP Discovery...");
    // Messages for the Notification line are events: the logic task's NotificationLine decides what shows.
    StateMachine::post(event_link_message(S_SEARCHING_PC));
    
    _udp.begin(DISCOVERY_PORT);
    
    // Broadcast discover message
    IPAddress broadcastIp(255, 255, 255, 255);
    _udp.beginPacket(broadcastIp, DISCOVERY_PORT);
    _udp.print("CLAWDIO_DISCOVER");
    _udp.endPacket();
    
    // Wait for response up to 2 seconds
    uint32_t start = millis();
    while (millis() - start < 2000) {
        int packetSize = _udp.parsePacket();
        if (packetSize) {
            char buf[64];
            int len = _udp.read(buf, sizeof(buf) - 1);
            if (len > 0) {
                buf[len] = '\0';
                String msg = String(buf);
                if (msg.startsWith("CLAWDIO_HERE:")) {
                    // "CLAWDIO_HERE:" is 13 chars (was 14 for the old "CLAUDIAL_HERE:" prefix).
                    String portStr = msg.substring(13);
                    _dynamic_endpoint = "http://" + _udp.remoteIP().toString() + ":" + portStr + "/api/status";
                    LOG_API("Discovered server: %s", _dynamic_endpoint.c_str());
                    StateMachine::post(event_notify_text(NOTIF_LINK, ""));
                    _udp.stop();
                    return true;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    
    LOG_API("Discovery timeout.");
    StateMachine::post(event_link_message(S_PC_NOT_FOUND));
    _udp.stop();
    return false;
}

void ApiClient::reset_discovery() {
    _dynamic_endpoint = "";
}

bool ApiClient::fetch_status() {
    if (WiFiManager::get_status() != APP_WIFI_CONNECTED) {
        // Only the link is down: no error Activity, the WiFi state already says why.
        StateMachine::post(event_link_failure(-1, false, false));
        return false;
    }
    
    if (_dynamic_endpoint.length() == 0) {
        if (!discover_server()) {
            StateMachine::post(event_link_failure(S_PC_OFFLINE, false));
            return false;
        }
    }
    
    _http.begin(_dynamic_endpoint);
    _http.setTimeout(API_TIMEOUT_MS);
    
    int httpCode = _http.GET();
    
    if (httpCode != HTTP_CODE_OK) {
        LOG_API("HTTP error: %d", httpCode);
        _http.end();
        StateMachine::post(event_link_failure(S_DAEMON_OFFLINE, true));
        StateMachine::post(event_link_message(S_DAEMON_OFFLINE));
        return false;
    }
    
    String payload = _http.getString();
    _http.end();
    
    // Parse JSON response
    status_payload_t sp;
    if (!parse_status_payload(payload.c_str(), payload.length(), sp)) {
        LOG_API("Status payload is not a JSON object");
        StateMachine::post(event_link_failure(-1, false));
        return false;
    }

    post_status(sp);
    return true;
}

void ApiClient::post_status(const status_payload_t &sp) {
    // Everything below the parse belongs to the logic task: the payload is posted as one
    // event and applied on its next tick (state_machine.h has the threading rules). The
    // debug override is its own event, no longer applied on this task. post() copies the
    // event under a short critical section and never blocks; a newer payload replaces an
    // unapplied older one (latest wins).
    StateMachine::post(event_status(sp));
    if (sp.force == FORCE_AUTO)       StateMachine::post(event_debug_auto());
    else if (sp.force == FORCE_STATE) StateMachine::post(event_debug_state(sp.forced_state));
}
