#include "status_payload.h"

#include <string.h>
#include <ArduinoJson.h>

activity_t status_activity_from_key(const char *s) {
    if (strcmp(s, "thinking") == 0) return ACTIVITY_THINKING;
    if (strcmp(s, "reading") == 0)  return ACTIVITY_READING;
    if (strcmp(s, "writing") == 0)  return ACTIVITY_WRITING;
    if (strcmp(s, "building") == 0) return ACTIVITY_BUILDING;
    if (strcmp(s, "done") == 0)     return ACTIVITY_DONE;
    return ACTIVITY_IDLE;
}

app_state_t status_state_from_key(const char *str) {
    if (strcmp(str, "boot") == 0)             return STATE_BOOT;
    if (strcmp(str, "wifi_setup") == 0)       return STATE_WIFI_SETUP;
    if (strcmp(str, "connecting_wifi") == 0)  return STATE_CONNECTING_WIFI;
    if (strcmp(str, "wifi_failed") == 0)      return STATE_WIFI_FAILED;
    if (strcmp(str, "idle") == 0)             return STATE_IDLE;
    if (strcmp(str, "thinking") == 0)         return STATE_THINKING;
    if (strcmp(str, "reading") == 0)          return STATE_READING;
    if (strcmp(str, "working") == 0)          return STATE_WORKING;
    if (strcmp(str, "compiling") == 0)        return STATE_COMPILING;
    if (strcmp(str, "answer_finished") == 0)  return STATE_ANSWER_FINISHED;
    if (strcmp(str, "low_tokens") == 0)       return STATE_LOW_TOKENS;
    if (strcmp(str, "sad") == 0)              return STATE_SAD;
    if (strcmp(str, "ending") == 0)           return STATE_ENDING;
    if (strcmp(str, "overloaded") == 0)       return STATE_OVERLOADED;
    if (strcmp(str, "error") == 0)            return STATE_ERROR;
    if (strcmp(str, "rate_limited") == 0)     return STATE_RATE_LIMITED;
    if (strcmp(str, "login_required") == 0)   return STATE_LOGIN_REQUIRED;
    if (strcmp(str, "sleeping") == 0)         return STATE_SLEEPING;
    if (strcmp(str, "yawning") == 0)          return STATE_YAWNING;
    if (strcmp(str, "celebration") == 0)      return STATE_CELEBRATION;
    if (strcmp(str, "happy") == 0)            return STATE_HAPPY;
    if (strcmp(str, "love") == 0)             return STATE_LOVE;
    if (strcmp(str, "cool") == 0)             return STATE_COOL;
    return STATE_COUNT;
}

// Copies a string field if it is one. Returns whether it was present.
template <size_t N>
static bool read_str(JsonObjectConst o, const char *key, char (&dst)[N]) {
    if (!o[key].is<const char *>()) return false;
    strncpy(dst, o[key].as<const char *>(), N - 1);
    dst[N - 1] = '\0';
    return true;
}

// A reset countdown. A negative value means "no window running": 0, the "--" sentinel.
static bool read_reset(JsonObjectConst o, const char *key, uint32_t &dst) {
    if (o[key].is<uint32_t>()) { dst = o[key].as<uint32_t>(); return true; }
    if (o[key].is<int32_t>())  { dst = 0; return true; }
    return false;
}

static void read_account(JsonObjectConst o, status_account_t &a) {
    a.act = ACTIVITY_IDLE;

    if ((a.has_s = o["s"].is<uint8_t>())) a.s = o["s"].as<uint8_t>();
    if ((a.has_w = o["w"].is<uint8_t>())) a.w = o["w"].as<uint8_t>();
    a.has_sr = read_reset(o, "sr", a.sr);
    a.has_wr = read_reset(o, "wr", a.wr);
    if ((a.has_ok = o["ok"].is<bool>())) a.ok = o["ok"].as<bool>();
    if ((a.has_st = o["st"].is<bool>())) a.st = o["st"].as<bool>();
    if ((a.has_pi = o["pi"].is<uint32_t>())) a.pi = o["pi"].as<uint32_t>();
    a.has_lbl = read_str(o, "lbl", a.lbl);
    a.has_err = read_str(o, "err", a.err);
    a.has_hs  = read_str(o, "hs", a.hs);

    if ((a.has_act = o["act"].is<const char *>())) a.act = status_activity_from_key(o["act"].as<const char *>());
}

bool parse_status_payload(const char *json, size_t len, status_payload_t &out) {
    memset(&out, 0, sizeof(out));
    out.force = FORCE_NONE;
    out.forced_state = STATE_COUNT;

    if (json == nullptr) return false;
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) return false;
    if (!doc.is<JsonObjectConst>()) return false;

    JsonObjectConst root = doc.as<JsonObjectConst>();
    read_account(root, out.account[0]);

    JsonObjectConst a2 = root["a2"].as<JsonObjectConst>();
    if (!a2.isNull()) {
        out.has_a2 = true;
        read_account(a2, out.account[1]);
    }

    if ((out.has_twp = root["twp"].is<uint8_t>())) out.twp = root["twp"].as<uint8_t>();
    if ((out.has_tlp = root["tlp"].is<uint8_t>())) out.tlp = root["tlp"].as<uint8_t>();
    if ((out.has_tcp = root["tcp"].is<uint8_t>())) out.tcp = root["tcp"].as<uint8_t>();
    out.has_src  = read_str(root, "src", out.src);
    out.has_lang = read_str(root, "lang", out.lang);
    out.has_det  = read_str(root, "det", out.det);

    if (root["dbg_state"].is<const char *>()) {
        const char *dbg = root["dbg_state"].as<const char *>();
        if (strcmp(dbg, "auto") == 0) {
            out.force = FORCE_AUTO;
        } else {
            app_state_t s = status_state_from_key(dbg);
            if (s != STATE_COUNT) { out.force = FORCE_STATE; out.forced_state = s; }
        }
    }
    return true;
}
