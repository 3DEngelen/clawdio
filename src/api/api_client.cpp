#include "api_client.h"
#include "status_payload.h"
#include "../config/config.h"
#include "../config/secrets.h"
#include "../state/app_state.h"
#include "../i18n/i18n.h"
#include "../state/state_machine.h"
#include "../state/accounts.h"
#include "../display/display_engine.h"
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

static void _copy_str(char *dst, size_t n, const char *src) {
    strncpy(dst, src, n - 1);
    dst[n - 1] = '\0';
}

// Writes one parsed account's raw readings into its slot. Fields the payload omits keep
// their last value. What the reading means (Activity for an error code, Celebration on a
// Weekly window reset) is the state machine's: on_account_reading().
static void _apply_account(uint8_t index, const status_account_t &p) {
    account_t &a = Accounts::slot(index);
    const uint8_t prev_session = a.session_pct, prev_weekly = a.weekly_pct;

    if (p.has_s) a.session_pct = p.s;
    if (p.has_sr) a.session_reset_min = p.sr;
    if (p.has_w) a.weekly_pct = p.w;
    if (p.has_wr) a.weekly_reset_min = p.wr;
    if (p.has_ok) a.valid = p.ok;
    if (p.has_st) a.stale = p.st;
    if (p.has_lbl) _copy_str(a.label, sizeof(a.label), p.lbl);

    a.err[0] = '\0';
    if (p.has_err) _copy_str(a.err, sizeof(a.err), p.err);

    // Usage-source health. Absent from old daemons: the slot keeps "" and
    // nothing about the display changes.
    if (p.has_pi) a.poll_sec = p.pi;
    if (p.has_hs) _copy_str(a.hs, sizeof(a.hs), p.hs);

    a.activity = p.act;
    StateMachine::on_account_reading(index, index == Accounts::displayed(), a, prev_session, prev_weekly, p.has_err);
}

bool ApiClient::fetch_status() {
    if (g_app_data.wifi_status != APP_WIFI_CONNECTED) {
        Accounts::set_link_ok(false);
        return false;
    }
    
    if (_dynamic_endpoint.length() == 0) {
        if (!discover_server()) {
            StateMachine::on_link_failure(I18n::tr(S_PC_OFFLINE), false);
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
        StateMachine::on_link_failure(I18n::tr(S_DAEMON_OFFLINE), true);
        Accounts::set_link_ok(false);
        DisplayEngine::update_notification(I18n::tr(S_DAEMON_OFFLINE));
        return false;
    }
    
    String payload = _http.getString();
    _http.end();
    
    // Parse JSON response
    status_payload_t sp;
    if (!parse_status_payload(payload.c_str(), payload.length(), sp)) {
        LOG_API("Status payload is not a JSON object");
        StateMachine::on_link_failure(nullptr, false);
        Accounts::set_link_ok(false);
        return false;
    }

    // Slots, bind and publish form one step: a touch swap from the display
    // task must not see (or bind) half-updated slots. Held to the end of the
    // function; nothing below blocks.
    Accounts::Guard accounts_guard;
    Accounts::set_count(sp.has_a2 ? 2 : 1);
    _apply_account(0, sp.account[0]);
    if (sp.has_a2) _apply_account(1, sp.account[1]);

    if (sp.account[0].has_pi) g_app_data.tokens.poll_interval_sec = sp.account[0].pi;

    // GUI-configurable usage-% thresholds (Settings page). Omitted entirely
    // by payloads that don't set them (e.g. the CLI) - the field just keeps
    // whatever it was (config.h's TOKEN_*_PCT on first boot), same pattern
    // as 'lang' below.
    if (sp.has_twp) g_app_data.tokens.warning_pct = sp.twp;
    if (sp.has_tlp) g_app_data.tokens.low_pct = sp.tlp;
    if (sp.has_tcp) g_app_data.tokens.critical_pct = sp.tcp;

    if (sp.has_src) _copy_str(g_app_data.tokens.source, sizeof(g_app_data.tokens.source), sp.src);
    else            strcpy(g_app_data.tokens.source, "api");

    // 'lang': UI language (e.g. "en", "pt", "nl"; unknown codes fall back to English) for on-screen text. Omitted payloads
    // (e.g. from the CLI, which has no language concept) leave the current
    // value untouched rather than resetting to the default — a single
    // dropped/malformed packet shouldn't flip the language back.
    if (sp.has_lang) _copy_str(g_app_data.lang, sizeof(g_app_data.lang), sp.lang);

    if (sp.has_det) _copy_str(g_app_data.activity_detail, sizeof(g_app_data.activity_detail), sp.det);
    else            g_app_data.activity_detail[0] = '\0';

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
    if (sp.force == FORCE_AUTO)       StateMachine::exit_debug_override();
    else if (sp.force == FORCE_STATE) StateMachine::enter_debug_state(sp.forced_state);

    return true;
}
