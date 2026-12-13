#include "api_client.h"
#include "../config/config.h"
#include "../config/secrets.h"
#include "../state/app_state.h"
#include "../i18n/i18n.h"
#include "../state/state_machine.h"
#include "../state/accounts.h"
#include "../display/display_engine.h"
#include "../utils/debug.h"

#include <HTTPClient.h>
#include <ArduinoJson.h>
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
    DisplayEngine::update_notification(I18n::tr(S_SEARCHING_PC));
    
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
                    DisplayEngine::update_notification("");
                    _udp.stop();
                    return true;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    
    LOG_API("Discovery timeout.");
    DisplayEngine::update_notification(I18n::tr(S_PC_NOT_FOUND));
    _udp.stop();
    return false;
}

void ApiClient::reset_discovery() {
    _dynamic_endpoint = "";
}

static activity_t _activity_from_str(const char *s) {
    if (strcmp(s, "thinking") == 0) return ACTIVITY_THINKING;
    if (strcmp(s, "reading") == 0)  return ACTIVITY_READING;
    if (strcmp(s, "writing") == 0)  return ACTIVITY_WRITING;
    if (strcmp(s, "building") == 0) return ACTIVITY_BUILDING;
    if (strcmp(s, "done") == 0)     return ACTIVITY_DONE;
    return ACTIVITY_IDLE;
}

// Fills one account slot from its JSON object (the flat payload for account 1,
// "a2" for account 2). Fields the object omits keep their last value.
static void _read_account(uint8_t index, JsonObjectConst o) {
    account_t &a = Accounts::slot(index);
    const bool shown = (index == Accounts::displayed());

    if (o["s"].is<uint8_t>()) {
        uint8_t n = o["s"].as<uint8_t>();
        if (shown && a.session_pct >= 20 && n < 10) g_app_data.weekly_reset = true;
        a.session_pct = n;
    }
    if (o["sr"].is<uint32_t>()) a.session_reset_min = o["sr"].as<uint32_t>();
    else if (o["sr"].is<int32_t>()) a.session_reset_min = 0;  // negative = no window: show "--"
    if (o["w"].is<uint8_t>()) {
        uint8_t n = o["w"].as<uint8_t>();
        if (shown && a.weekly_pct >= 20 && n < 10) g_app_data.weekly_reset = true;
        a.weekly_pct = n;
    }
    if (o["wr"].is<uint32_t>()) a.weekly_reset_min = o["wr"].as<uint32_t>();
    else if (o["wr"].is<int32_t>()) a.weekly_reset_min = 0;  // negative = no window: show "--"
    if (o["ok"].is<bool>()) a.valid = o["ok"].as<bool>();
    if (o["st"].is<bool>()) a.stale = o["st"].as<bool>();

    if (o["lbl"].is<const char*>()) {
        strncpy(a.label, o["lbl"].as<const char*>(), sizeof(a.label) - 1);
        a.label[sizeof(a.label) - 1] = '\0';
    }

    // Error code, sent for both accounts. An older daemon sends none for account 2, so a logged-out
    // or missing account (not ok, not merely stale) reads as login required;
    // not ok but stale is just "no data yet".
    a.err[0] = '\0';
    if (o["err"].is<const char*>()) {
        strncpy(a.err, o["err"].as<const char*>(), sizeof(a.err) - 1);
        a.err[sizeof(a.err) - 1] = '\0';
    } else if (index != 0 && !a.valid && !a.stale) {
        strcpy(a.err, "no_token");
    }

    // Usage-source health. Absent from old daemons: the slot keeps "" and
    // nothing about the display changes.
    if (o["pi"].is<uint32_t>()) a.poll_sec = o["pi"].as<uint32_t>();

    if (o["hs"].is<const char*>()) {
        strncpy(a.hs, o["hs"].as<const char*>(), sizeof(a.hs) - 1);
        a.hs[sizeof(a.hs) - 1] = '\0';
    }

    // Priority: Local Activity > Error > Idle
    a.activity = ACTIVITY_IDLE;
    if (o["act"].is<const char*>()) a.activity = _activity_from_str(o["act"].as<const char*>());
    if (a.activity == ACTIVITY_IDLE && a.err[0] != '\0') {
        if (strcmp(a.err, "rate_limit") == 0) {
            a.activity = ACTIVITY_RATE_LIMIT;
        } else if (strcmp(a.err, "token_expired") == 0 || strcmp(a.err, "no_token") == 0) {
            a.activity = ACTIVITY_LOGIN_REQUIRED;
        } else {
            a.activity = ACTIVITY_ERROR;
        }
    }
}

bool ApiClient::fetch_status() {
    if (g_app_data.wifi_status != APP_WIFI_CONNECTED) {
        Accounts::set_link_ok(false);
        return false;
    }
    
    if (_dynamic_endpoint.length() == 0) {
        if (!discover_server()) {
            strncpy(g_app_data.last_error, I18n::tr(S_PC_OFFLINE), sizeof(g_app_data.last_error));
            g_app_data.activity = ACTIVITY_ERROR;
            Accounts::set_link_ok(false);
            return false;
        }
    }
    
    _http.begin(_dynamic_endpoint);
    _http.setTimeout(API_TIMEOUT_MS);
    
    int httpCode = _http.GET();
    
    if (httpCode != HTTP_CODE_OK) {
        LOG_API("HTTP error: %d", httpCode);
        _http.end();
        g_app_data.tokens.valid = false;
        strncpy(g_app_data.last_error, I18n::tr(S_DAEMON_OFFLINE), sizeof(g_app_data.last_error));
        g_app_data.activity = ACTIVITY_ERROR;
        Accounts::set_link_ok(false);
        DisplayEngine::update_notification(I18n::tr(S_DAEMON_OFFLINE));
        return false;
    }
    
    String payload = _http.getString();
    _http.end();
    
    // Parse JSON response
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload);
    
    if (err) {
        LOG_API("JSON parse error: %s", err.c_str());
        g_app_data.activity = ACTIVITY_ERROR;
        Accounts::set_link_ok(false);
        return false;
    }
    
    // Extract fields: {"s":45, "sr":120, "w":28, "wr":7200, "pi":60, "ok":true, "st":false, "act":"idle", "src":"jsonl"}
    // Optional second account: "lbl" on the flat fields (account 1) and a
    // nested "a2" object. No "a2" means one account and nothing else changes.
    JsonObjectConst a2 = doc["a2"].as<JsonObjectConst>();
    // Slots, bind and publish form one step: a touch swap from the display
    // task must not see (or bind) half-updated slots. Held to the end of the
    // function; nothing below blocks.
    Accounts::Guard accounts_guard;
    Accounts::set_count(a2.isNull() ? 1 : 2);
    _read_account(0, doc.as<JsonObjectConst>());
    if (!a2.isNull()) _read_account(1, a2);

    if (doc["pi"].is<uint32_t>()) g_app_data.tokens.poll_interval_sec = doc["pi"].as<uint32_t>();

    // GUI-configurable usage-% thresholds (Settings page). Omitted entirely
    // by payloads that don't set them (e.g. the CLI) - the field just keeps
    // whatever it was (config.h's TOKEN_*_PCT on first boot), same pattern
    // as 'lang' below.
    if (doc["twp"].is<uint8_t>()) g_app_data.tokens.warning_pct = doc["twp"].as<uint8_t>();
    if (doc["tlp"].is<uint8_t>()) g_app_data.tokens.low_pct = doc["tlp"].as<uint8_t>();
    if (doc["tcp"].is<uint8_t>()) g_app_data.tokens.critical_pct = doc["tcp"].as<uint8_t>();
    
    if (doc["src"].is<const char*>()) {
        strncpy(g_app_data.tokens.source, doc["src"].as<const char*>(), sizeof(g_app_data.tokens.source) - 1);
        g_app_data.tokens.source[sizeof(g_app_data.tokens.source) - 1] = '\0';
    } else {
        strcpy(g_app_data.tokens.source, "api");
    }

    // 'lang': UI language (e.g. "en", "pt", "nl"; unknown codes fall back to English) for on-screen text. Omitted payloads
    // (e.g. from the CLI, which has no language concept) leave the current
    // value untouched rather than resetting to the default — a single
    // dropped/malformed packet shouldn't flip the language back.
    if (doc["lang"].is<const char*>()) {
        strncpy(g_app_data.lang, doc["lang"].as<const char*>(), sizeof(g_app_data.lang) - 1);
        g_app_data.lang[sizeof(g_app_data.lang) - 1] = '\0';
    }

    if (doc["det"].is<const char*>()) {
        strncpy(g_app_data.activity_detail, doc["det"].as<const char*>(), sizeof(g_app_data.activity_detail) - 1);
        g_app_data.activity_detail[sizeof(g_app_data.activity_detail) - 1] = '\0';
    } else {
        g_app_data.activity_detail[0] = '\0';
    }

    // Rebind the displayed account into g_app_data (tokens, activity, error),
    // then show it. 'det' belongs to account 1 and is cleared by bind() when
    // account 2 is displayed.
    Accounts::set_link_ok(true);
    Accounts::bind();
    Accounts::publish();

    g_app_data.tokens.fresh = true;
    g_app_data.last_api_update_ms = millis();

    LOG_API("Status: 5h=%d%% (reset %luh %02lum), 7d=%d%%",
            g_app_data.tokens.session_pct,
            g_app_data.tokens.session_reset_min / 60, g_app_data.tokens.session_reset_min % 60,
            g_app_data.tokens.weekly_pct);

    // Control-panel debug override: force any single state on screen
    // (act/s/w above still get applied normally — this just controls what
    // the state machine + display show). "auto" hands control back.
    if (doc["dbg_state"].is<const char*>()) {
        const char* dbg = doc["dbg_state"].as<const char*>();
        if (strcmp(dbg, "auto") == 0) {
            StateMachine::exit_debug_override();
        } else {
            app_state_t forced = StateMachine::parse_state_key(dbg);
            if (forced != STATE_COUNT) {
                StateMachine::enter_debug_state(forced);
            }
        }
    }

    return true;
}
