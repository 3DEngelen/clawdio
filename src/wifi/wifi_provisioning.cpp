#include "wifi_provisioning.h"
#include "../utils/debug.h"
#include "../i18n/i18n.h"
#include "../utils/html_escape.h"
#include "../config/config.h"
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
#include "transport_pref.h"
#endif
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <esp_wifi.h>

namespace WifiProvisioning {

    static WebServer _server(80);
    static DNSServer _dns_server;
    static Preferences _prefs;
    static bool _is_running = false;
    static const byte DNS_PORT = 53;

    // Restart is deferred to tick() (see handleSave()) instead of being
    // called synchronously from inside the HTTP handler.
    static bool _restart_pending = false;
    static uint32_t _restart_at_ms = 0;

    static const char* AP_SSID = "ClawdIO-Setup";  // Open network, no password

    // Escapes a string for safe embedding inside a JSON string value —
    // SSIDs are arbitrary user-controlled bytes (quotes, backslashes,
    // control chars all legal in a WiFi SSID) and would otherwise corrupt
    // the /scan response and break the page's JSON.parse().
    static String _json_escape(const String& in) {
        String out;
        out.reserve(in.length() + 8);
        for (size_t i = 0; i < in.length(); i++) {
            char c = in[i];
            switch (c) {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n";  break;
                case '\r': out += "\\r";  break;
                case '\t': out += "\\t";  break;
                default:
                    if ((uint8_t)c < 0x20) {
                        char buf[8];
                        snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out += buf;
                    } else {
                        out += c;
                    }
            }
        }
        return out;
    }

    // Nearby WiFi networks page shows, refreshed periodically by the client.
    static void handleScan() {
        int n = WiFi.scanComplete();
        if (n == WIFI_SCAN_FAILED) {
            WiFi.scanNetworks(true /* async */);
            _server.send(200, "application/json", "[]");
            return;
        }
        if (n == WIFI_SCAN_RUNNING) {
            _server.send(200, "application/json", "[]");
            return;
        }

        String json = "[";
        for (int i = 0; i < n; i++) {
            if (i > 0) json += ",";
            json += "{\"ssid\":\"" + _json_escape(WiFi.SSID(i)) + "\",\"rssi\":" + String(WiFi.RSSI(i)) + "}";
        }
        json += "]";

        WiFi.scanDelete();
        WiFi.scanNetworks(true); // kick off the next round for the next poll
        _server.send(200, "application/json", json);
    }

    static void handleLang() {
        if (_server.hasArg("v")) {
            String v = _server.arg("v");
            if (I18n::supported(v.c_str())) {
                save_lang_pref(v.c_str());
                _server.send(200, "text/plain", "ok");
                return;
            }
        }
        _server.send(400, "text/plain", "bad request");
    }

    static const char* _html_page = R"=====(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>ClawdIO Setup</title>
    <style>
        :root { --bg: #000; --card: #0c0c0c; --accent: #fff; --accent-dim: #bbb; --text: #fff; --text-dim: #888; --border: #2a2a2a; }
        * { box-sizing: border-box; }
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background: var(--bg); color: var(--text); display: flex; flex-direction: column; align-items: center; justify-content: center; min-height: 100vh; margin: 0; padding: 24px 12px; }
        .container { background: var(--card); padding: 28px; border-radius: 16px; box-shadow: 0 0 0 1px var(--border); width: 100%; max-width: 340px; border: 1px solid var(--border); }
        .logo { display: block; width: 160px; margin: 0 auto 12px; }
        h2 { text-align: center; color: var(--text); margin: 0 0 4px; font-size: 20px; }
        .subtitle { text-align: center; color: var(--text-dim); font-size: 13px; margin: 0 0 18px; }
        .lang-toggle { display: flex; justify-content: center; gap: 6px; margin-bottom: 18px; }
        .lang-btn { background: transparent; border: 1px solid var(--border); color: var(--text-dim); padding: 5px 14px; border-radius: 20px; font-size: 12px; font-weight: 600; cursor: pointer; }
        .lang-btn.active { background: var(--accent); color: #000; border-color: var(--accent); }
        label { font-weight: 600; font-size: 13px; margin-bottom: 6px; display: block; color: var(--text-dim); }
        input[type="text"], input[type="password"] { width: 100%; padding: 12px; margin-bottom: 16px; border: 1px solid var(--border); border-radius: 8px; box-sizing: border-box; font-size: 15px; background: #000; color: var(--text); }
        input::placeholder { color: #555; }
        button[type="submit"] { width: 100%; background: var(--accent); color: #000; border: none; padding: 14px; font-size: 15px; border-radius: 8px; cursor: pointer; font-weight: bold; transition: background 0.2s; }
        button[type="submit"]:hover { background: var(--accent-dim); }
        .networks { max-height: 160px; overflow-y: auto; border: 1px solid var(--border); border-radius: 8px; margin-bottom: 16px; }
        .net-item { display: flex; align-items: center; justify-content: space-between; gap: 10px; padding: 10px 12px; cursor: pointer; border-bottom: 1px solid var(--border); font-size: 14px; }
        .net-item:last-child { border-bottom: none; }
        .net-item:hover { background: #1a1a1a; }
        .net-name { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
        .net-bar { width: 34px; height: 6px; background: #2a2a2a; border-radius: 3px; flex-shrink: 0; overflow: hidden; }
        .net-bar i { display: block; height: 100%; background: var(--accent); }
        .scanning { padding: 14px; text-align: center; color: var(--text-dim); font-size: 13px; }
        .rescan { text-align: right; margin: -10px 0 14px; }
        .rescan a { color: var(--text-dim); font-size: 12px; cursor: pointer; text-decoration: underline; }
    </style>
</head>
<body>
    <div class="container">
        <img class="logo" src="data:image/png;base64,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" alt="Clawdio">
        <h2 data-i18n="title"></h2>
        <p class="subtitle" data-i18n="subtitle"></p>

        <div class="lang-toggle" id="lang-toggle"></div>

        <label data-i18n="networks"></label>
        <div class="networks" id="networks">
            <div class="scanning" data-i18n="scanning"></div>
        </div>
        <div class="rescan"><a onclick="pollNetworks()" data-i18n="rescan"></a></div>

        <form action="/save" method="POST">
            <label for="ssid" data-i18n="ssid_label"></label>
            <input type="text" id="ssid" name="ssid" required data-i18n-placeholder="ssid_placeholder">

            <label for="pass" data-i18n="pass_label"></label>
            <input type="password" id="pass" name="pass" data-i18n-placeholder="pass_placeholder">

            <button type="submit" data-i18n="submit"></button>
        </form>
    </div>

    <script>
)=====";

    // Second half of the page; the I18N/LANGS/SAVED constants are generated
    // between the two halves from the compiled-in language tables.
    static const char* _html_tail = R"=====(
        function pickLang() {
            if (SAVED) return SAVED;
            var n = (navigator.language || "en").toLowerCase().slice(0, 2);
            return I18N[n] ? n : "en";
        }
        let currentLang = pickLang();
        let lastNetworks = [];

        function applyLang(lang) {
            currentLang = lang;
            document.querySelectorAll("[data-i18n]").forEach(function (el) {
                el.textContent = I18N[lang][el.getAttribute("data-i18n")];
            });
            document.querySelectorAll("[data-i18n-placeholder]").forEach(function (el) {
                el.placeholder = I18N[lang][el.getAttribute("data-i18n-placeholder")];
            });
            LANGS.forEach(function (c) {
                document.getElementById("btn-" + c).classList.toggle("active", c === lang);
            });
            document.documentElement.lang = lang;
            fetch("/lang?v=" + lang).catch(function () {});
        }

        function signalPct(rssi) {
            var pct = Math.round(((rssi + 90) / 60) * 100);
            return Math.max(6, Math.min(100, pct));
        }

        function renderNetworks(list) {
            var el = document.getElementById("networks");
            if (!list.length) {
                el.innerHTML = '<div class="scanning">' + I18N[currentLang].scanning + '</div>';
                return;
            }
            list.sort(function (a, b) { return b.rssi - a.rssi; });
            el.innerHTML = "";
            list.forEach(function (net) {
                var item = document.createElement("div");
                item.className = "net-item";
                var name = document.createElement("span");
                name.className = "net-name";
                name.textContent = net.ssid;
                var bar = document.createElement("span");
                bar.className = "net-bar";
                var fill = document.createElement("i");
                fill.style.width = signalPct(net.rssi) + "%";
                bar.appendChild(fill);
                item.appendChild(name);
                item.appendChild(bar);
                item.onclick = function () { document.getElementById("ssid").value = net.ssid; };
                el.appendChild(item);
            });
        }

        function pollNetworks() {
            fetch("/scan").then(function (r) { return r.json(); }).then(function (list) {
                if (list.length) lastNetworks = list;
                renderNetworks(list.length ? list : lastNetworks);
            }).catch(function () {});
        }

        var toggle = document.getElementById("lang-toggle");
        LANGS.forEach(function (c) {
            var b = document.createElement("button");
            b.type = "button";
            b.className = "lang-btn";
            b.id = "btn-" + c;
            b.textContent = c.toUpperCase();
            b.onclick = function () { applyLang(c); };
            toggle.appendChild(b);
        });
        applyLang(currentLang);
        pollNetworks();
        setInterval(pollNetworks, 3000);
    </script>
</body>
</html>
)=====";

    // Escapes text for a double-quoted JS string. Table text is ASCII, so only
    // backslash and quote need care.
    static void _js_escape_into(String& out, const char* s) {
        for (; *s; s++) {
            if (*s == '"' || *s == '\\') out += '\\';
            out += *s;
        }
    }

    // Builds `const I18N = {...}; const LANGS = [...]; const SAVED = "..";`
    // from the compiled-in languages (English first), so the portal's toggle
    // and dictionary always match what the firmware was built with.
    static String _build_i18n_js() {
        struct { const char* key; i18n_id_t id; } keys[] = {
            { "title", S_P_TITLE }, { "subtitle", S_P_SUBTITLE },
            { "networks", S_P_NETWORKS }, { "scanning", S_P_SCANNING }, { "rescan", S_P_RESCAN },
            { "ssid_label", S_P_SSID_LABEL }, { "ssid_placeholder", S_P_SSID_PH },
            { "pass_label", S_P_PASS_LABEL }, { "pass_placeholder", S_P_PASS_PH },
            { "submit", S_P_SUBMIT },
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
            { "usb_btn", S_P_USB_BTN },
#endif
        };
        String js = "        const I18N = {";
        String langs = "        const LANGS = [";
        for (int l = 0; l < I18n::count(); l++) {
            const char* code = I18n::code_at(l);
            js += l ? ",\"" : "\"";
            js += code;
            js += "\":{";
            for (unsigned k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                js += k ? ",\"" : "\"";
                js += keys[k].key;
                js += "\":\"";
                _js_escape_into(js, I18n::tr(code, keys[k].id));
                js += '"';
            }
            js += '}';
            langs += l ? ",\"" : "\"";
            langs += code;
            langs += '"';
        }
        js += "};\n";
        langs += "];\n";

        // A saved device language (if still compiled in) wins over the browser's.
        char saved[3] = "";
        if (!get_lang_pref(saved, sizeof(saved)) || !I18n::supported(saved)) saved[0] = '\0';
        String out = js + langs + "        const SAVED = \"" + saved + "\";\n";
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
        // Core2 only: a second way out of WiFi setup, "use USB instead". Added to the page here
        // (the C3 page and portal have no trace of it); applyLang() below translates it.
        out += "        document.querySelector('.container').insertAdjacentHTML('beforeend', "
               "'<form action=\"/transport\" method=\"POST\" style=\"margin-top:14px\">"
               "<input type=\"hidden\" name=\"v\" value=\"usb\">"
               "<button type=\"submit\" data-i18n=\"usb_btn\" "
               "style=\"background:transparent;color:#bbb;border:1px solid #2a2a2a\"></button></form>');\n";
#endif
        return out;
    }

    static void handleRoot() {
        _server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        _server.send(200, "text/html", "");
        _server.sendContent(_html_page);
        _server.sendContent(_build_i18n_js());
        _server.sendContent(_html_tail);
        _server.sendContent("");
    }

    static void handleSave() {
        if (_server.hasArg("ssid")) {
            String ssid = _server.arg("ssid");
            String pass = _server.hasArg("pass") ? _server.arg("pass") : "";

            save_credentials(ssid.c_str(), pass.c_str());

            char saved[3] = "en";
            get_lang_pref(saved, sizeof(saved));
            const char* lang = I18n::normalize(saved);

            String title = I18n::tr(lang, S_P_SAVED_TITLE);
            String body = String("<p>") + I18n::tr(lang, S_P_SAVED_PRE) + "<b>" + html_escape(ssid) + "</b>" +
                          I18n::tr(lang, S_P_SAVED_POST) + "</p><p>" + I18n::tr(lang, S_P_SAVED_CLOSE) + "</p>";

            String success_html =
                "<html><head><meta name='viewport' content='width=device-width, initial-scale=1.0'>"
                "<style>body{font-family:sans-serif;text-align:center;padding:40px 24px;background:#000;color:#fff;}"
                "h2{color:#fff;}</style></head><body><h2>" + title + "</h2>" + body + "</body></html>";
            _server.send(200, "text/html", success_html);

            // Don't call ESP.restart() synchronously here — this handler runs
            // nested inside _server.handleClient(), and restarting while a
            // background WiFi.scanNetworks() (used by the network picker) is
            // still in flight is a known ESP32 AP+STA hang: the response
            // never fully flushes and the device just sits there instead of
            // rebooting. Cancel the scan, drop back to plain AP (no more STA
            // scanning needed once we're about to reboot), and let tick()
            // fire the actual restart on a later loop iteration once we're
            // safely back outside the WebServer's own call stack.
            WiFi.scanDelete();
            WiFi.mode(WIFI_AP);
            _restart_pending = true;
            _restart_at_ms = millis() + 1500;
        } else {
            _server.send(400, "text/plain", "Missing SSID");
        }
    }

#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
    // "Use USB instead": saves the transport and restarts, like saving WiFi credentials does.
    // The Device then boots without the WiFi task and waits for the Daemon's lines on the cable.
    static void handleTransport() {
        if (!_server.hasArg("v")) {
            _server.send(400, "text/plain", "bad request");
            return;
        }
        TransportPref::save(transport_from_name(_server.arg("v").c_str()));

        char saved[3] = "en";
        get_lang_pref(saved, sizeof(saved));
        const char* lang = I18n::normalize(saved);
        String page =
            "<html><head><meta name='viewport' content='width=device-width, initial-scale=1.0'>"
            "<style>body{font-family:sans-serif;text-align:center;padding:40px 24px;background:#000;color:#fff;}"
            "h2{color:#fff;}</style></head><body><h2>" + String(I18n::tr(lang, S_P_USB_SAVED_TITLE)) +
            "</h2><p>" + I18n::tr(lang, S_P_USB_SAVED_BODY) + "</p></body></html>";
        _server.send(200, "text/html", page);

        // Same deferred restart as handleSave(): not from inside the HTTP handler.
        WiFi.scanDelete();
        WiFi.mode(WIFI_AP);
        _restart_pending = true;
        _restart_at_ms = millis() + 1500;
    }
#endif

    static void handleNotFound() {
        // Redirect to root for captive portal
        _server.sendHeader("Location", String("http://") + _server.client().localIP().toString(), true);
        _server.send(302, "text/plain", "");
    }

    void start() {
        if (_is_running) return;

        LOG_WIFI("Starting AP Mode: %s", AP_SSID);

        // AP+STA (not plain AP) so the station radio can scan for nearby
        // networks — powers the setup page's network picker — while the
        // softAP keeps serving the portal at the same time.
        WiFi.mode(WIFI_AP_STA);
        WiFi.softAP(AP_SSID);  // Open network — no password, zero setup friction
        WiFi.scanNetworks(true /* async */);

        delay(500); // Give AP some time to stabilize

        IPAddress IP = WiFi.softAPIP();
        LOG_WIFI("AP IP address: %s", IP.toString().c_str());

        // Setup DNS Server for Captive Portal
        _dns_server.start(DNS_PORT, "*", IP);

        // Setup Web Server
        _server.on("/", handleRoot);
        _server.on("/save", handleSave);
        _server.on("/scan", handleScan);
        _server.on("/lang", handleLang);
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
        _server.on("/transport", handleTransport);
#endif
        _server.onNotFound(handleNotFound); // Catch-all for captive portal
        _server.begin();

        _is_running = true;
        LOG_WIFI("Provisioning server started");
    }

    void stop() {
        if (!_is_running) return;
        _server.stop();
        _dns_server.stop();
        WiFi.scanDelete();
        WiFi.softAPdisconnect(true);
        _is_running = false;
        LOG_WIFI("Provisioning server stopped");
    }

    void tick() {
        if (_is_running) {
            _dns_server.processNextRequest();
            _server.handleClient();
        }
        if (_restart_pending && (int32_t)(millis() - _restart_at_ms) >= 0) {
            LOG_WIFI("Restarting to apply the new setup...");
            ESP.restart();
        }
    }

    bool has_credentials() {
        _prefs.begin("wifi", true); // Read-only
        bool has_ssid = _prefs.isKey("ssid");
        _prefs.end();
        return has_ssid;
    }

    bool get_credentials(char* ssid, size_t ssid_len, char* password, size_t pass_len) {
        _prefs.begin("wifi", true); // Read-only
        if (!_prefs.isKey("ssid")) {
            _prefs.end();
            return false;
        }

        String s = _prefs.getString("ssid", "");
        String p = _prefs.getString("pass", "");
        _prefs.end();

        if (s.length() == 0) return false;

        strncpy(ssid, s.c_str(), ssid_len - 1);
        ssid[ssid_len - 1] = '\0';

        strncpy(password, p.c_str(), pass_len - 1);
        password[pass_len - 1] = '\0';

        return true;
    }

    void save_credentials(const char* ssid, const char* password) {
        _prefs.begin("wifi", false); // Read/Write
        _prefs.putString("ssid", ssid);
        _prefs.putString("pass", password);
        _prefs.end();
        LOG_WIFI("Credentials saved to NVS");
    }

    void clear_credentials() {
        _prefs.begin("wifi", false);
        _prefs.remove("ssid");
        _prefs.remove("pass");
        _prefs.end();
        LOG_WIFI("Credentials cleared from NVS");
    }

    // Own NVS namespace ("prefs"), separate from "wifi", so a
    // clear_credentials() (WiFi reset / setup fallback) never touches it.
    bool has_lang_pref() {
        _prefs.begin("prefs", true);
        bool has = _prefs.isKey("lang");
        _prefs.end();
        return has;
    }

    bool get_lang_pref(char* lang, size_t lang_len) {
        _prefs.begin("prefs", true);
        if (!_prefs.isKey("lang")) {
            _prefs.end();
            return false;
        }
        String l = _prefs.getString("lang", "");
        _prefs.end();

        if (l.length() == 0) return false;

        strncpy(lang, l.c_str(), lang_len - 1);
        lang[lang_len - 1] = '\0';
        return true;
    }

    void save_lang_pref(const char* lang) {
        _prefs.begin("prefs", false);
        _prefs.putString("lang", lang);
        _prefs.end();
        LOG_WIFI("Language preference saved to NVS: %s", lang);
    }

} // namespace WifiProvisioning
