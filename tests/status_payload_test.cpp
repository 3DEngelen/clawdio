// Host test for the Status payload parser. No framework, no hardware. Needs ArduinoJson's
// single-header release (v7, same major as platformio.ini), not committed; CI fetches it:
//   g++ -std=c++17 -Wall -I src/api -I <dir holding ArduinoJson.h> tests/status_payload_test.cpp \
//       src/api/status_payload.cpp -o status_payload_test && ./status_payload_test [fixture dir]
// Fixtures are tests/fixtures/status/*.json: what the Daemon really sends, one file per scenario.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "status_payload.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static std::string g_dir = "tests/fixtures/status";

static std::string slurp(const std::string &name) {
    std::ifstream f(g_dir + "/" + name + ".json", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static bool parse(const std::string &json, status_payload_t &out) {
    return parse_status_payload(json.data(), json.size(), out);
}

static bool fixture(const char *name, status_payload_t &out) {
    std::string j = slurp(name);
    if (j.empty()) { std::printf("FAIL: fixture %s missing or empty in %s\n", name, g_dir.c_str()); failures++; return false; }
    bool ok = parse(j, out);
    if (!ok) { std::printf("FAIL: fixture %s did not parse\n", name); failures++; }
    return ok;
}

static void test_fixtures() {
    status_payload_t p;

    // A fresh Daemon has no reading: usage fields are null, so they are absent, never 0 (ADR 0004).
    if (fixture("fresh_daemon_no_reading", p)) {
        const status_account_t &a = p.account[0];
        CHECK(!a.has_s && !a.has_w);
        CHECK(a.has_sr && a.sr == 0 && a.has_wr && a.wr == 0);
        CHECK(a.has_ok && !a.ok);
        CHECK(a.has_st && a.st);
        CHECK(a.has_pi && a.pi == 60);
        CHECK(a.has_act && a.act == ACTIVITY_IDLE);
        CHECK(!a.has_err && !a.has_hs && !a.has_lbl);
        CHECK(!p.has_a2);
        CHECK(p.has_src && std::strcmp(p.src, "jsonl") == 0);
        // Device settings are unset: the Device keeps its own language and Thresholds.
        CHECK(!p.has_lang && !p.has_twp && !p.has_tlp && !p.has_tcp);
        CHECK(p.has_det && p.det[0] == '\0');
        CHECK(p.force == FORCE_NONE);
    }

    if (fixture("one_account_good_reading", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_s && a.s == 42 && a.has_w && a.w == 7);
        CHECK(a.has_sr && a.sr == 100 && a.has_wr && a.wr == 5000);
        CHECK(a.has_ok && a.ok && a.has_st && !a.st);
        CHECK(a.has_pi && a.pi == 300);
        CHECK(a.has_hs && std::strcmp(a.hs, "ok") == 0);
        CHECK(a.has_act && a.act == ACTIVITY_READING);
        CHECK(!a.has_err && !a.has_lbl);
        CHECK(!p.has_a2);
        CHECK(p.has_src && std::strcmp(p.src, "oauth") == 0);
        CHECK(p.has_det && std::strcmp(p.det, "Reading main.py") == 0);
    }

    // Settings unset: no lang/Thresholds and no Mode override in the document.
    if (fixture("settings_unset", p)) {
        CHECK(!p.has_lang && !p.has_twp && !p.has_tlp && !p.has_tcp);
        CHECK(p.force == FORCE_NONE);
        CHECK(p.account[0].has_s && p.account[0].s == 42);
    }

    // Settings set: language and all three Thresholds present.
    if (fixture("settings_set", p)) {
        CHECK(p.has_lang && std::strcmp(p.lang, "pt") == 0);
        CHECK(p.has_twp && p.twp == 40 && p.has_tlp && p.tlp == 70 && p.has_tcp && p.tcp == 90);
        CHECK(p.force == FORCE_NONE);
    }

    // Mode override set: a forced Expression state; released: back to Automatic.
    if (fixture("mode_override_set", p)) {
        CHECK(p.force == FORCE_STATE && p.forced_state == STATE_SAD);
        CHECK(!p.has_lang);
    }
    if (fixture("mode_override_released", p)) {
        CHECK(p.force == FORCE_AUTO);
    }

    if (fixture("two_accounts", p)) {
        CHECK(p.has_a2);
        const status_account_t &a = p.account[0], &b = p.account[1];
        CHECK(a.has_lbl && std::strcmp(a.lbl, "Personal") == 0);
        CHECK(a.has_s && a.s == 42 && a.has_w && a.w == 7 && a.act == ACTIVITY_THINKING);
        CHECK(b.has_lbl && std::strcmp(b.lbl, "Work") == 0);
        CHECK(b.has_s && b.s == 81 && b.has_w && b.w == 63);
        CHECK(b.has_sr && b.sr == 12 && b.has_wr && b.wr == 900);
        CHECK(b.has_ok && b.ok && b.has_st && !b.st);
        CHECK(b.has_hs && std::strcmp(b.hs, "ok") == 0);
        CHECK(b.has_act && b.act == ACTIVITY_WRITING);
        CHECK(!b.has_err);
    }

    // Token expired: not ok, no reading, error code; the err field is read verbatim.
    if (fixture("token_expired_login_required", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_ok && !a.ok && a.has_st && !a.st);
        CHECK(!a.has_s && !a.has_w);
        CHECK(a.has_err && std::strcmp(a.err, "token_expired") == 0);
        CHECK(a.has_hs && std::strcmp(a.hs, "down") == 0);
        CHECK(a.has_act && a.act == ACTIVITY_IDLE);   // Activity from errors is the client's call
    }

    // No token, but a Local estimate: usage present, source says so, still not ok.
    if (fixture("no_token_local_estimate", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_ok && !a.ok);
        CHECK(a.has_s && a.s == 37 && a.has_w && a.w == 12);
        CHECK(a.has_err && std::strcmp(a.err, "no_token") == 0);
        // The firmware's source field is 8 bytes (as before the parser), so the name is cut.
        CHECK(p.has_src && std::strcmp(p.src, "jsonl_e") == 0);
    }

    // Usage source unreachable after a good reading: the last reading stays, flagged Stale.
    if (fixture("source_unreachable_stale", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_ok && a.ok && a.has_st && a.st);
        CHECK(a.has_s && a.s == 42 && a.has_w && a.w == 7);
        CHECK(!a.has_err);
    }

    // Rate limited (HTTP 429): the last reading stays valid, err says why, no internal keys.
    if (fixture("rate_limited", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_ok && a.ok && a.has_st && !a.st);
        CHECK(a.has_s && a.s == 42 && a.has_w && a.w == 7);
        CHECK(a.has_err && std::strcmp(a.err, "rate_limit") == 0);
    }

    // Recovered after the limit: err is gone and the document is the plain good reading.
    if (fixture("rate_limited_then_recovered", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_ok && a.ok && a.has_s && a.s == 42);
        CHECK(!a.has_err);
    }

    // The Daemon clamps a negative Reset countdown to 0 before sending.
    if (fixture("negative_reset_clamped", p)) {
        const status_account_t &a = p.account[0];
        CHECK(a.has_sr && a.sr == 0 && a.has_wr && a.wr == 0);
        CHECK(a.has_s && a.s == 42);
    }
}

static void test_malformed() {
    status_payload_t p;
    CHECK(!parse("", p));
    CHECK(!parse("not json", p));
    CHECK(!parse("{\"s\":4", p));          // truncated
    CHECK(!parse("[1,2,3]", p));           // valid JSON, not an object
    CHECK(!parse("42", p));
    CHECK(!parse("null", p));
    CHECK(!parse_status_payload(nullptr, 0, p));

    // On failure nothing looks like a reading.
    CHECK(!p.account[0].has_s && !p.account[0].has_w && !p.has_a2);
}

static void test_partial() {
    status_payload_t p;

    CHECK(parse("{}", p));
    CHECK(!p.account[0].has_s && !p.account[0].has_w && !p.account[0].has_ok);
    CHECK(!p.account[0].has_act && p.account[0].act == ACTIVITY_IDLE);
    CHECK(!p.has_a2 && !p.has_src && !p.has_lang && !p.has_det && p.force == FORCE_NONE);

    // Only some fields: those are read, the rest stay absent.
    CHECK(parse("{\"s\":55,\"ok\":true}", p));
    CHECK(p.account[0].has_s && p.account[0].s == 55);
    CHECK(p.account[0].has_ok && p.account[0].ok);
    CHECK(!p.account[0].has_w && !p.account[0].has_sr && !p.account[0].has_st);

    // A partial a2 carries only what it has.
    CHECK(parse("{\"a2\":{\"w\":9}}", p));
    CHECK(p.has_a2 && p.account[1].has_w && p.account[1].w == 9 && !p.account[1].has_s);
    CHECK(!p.account[0].has_w);

    // a2 that is not an object is no second Account.
    CHECK(parse("{\"a2\":5}", p));
    CHECK(!p.has_a2);

    // Negative reset: "no window", read as 0 and flagged present.
    CHECK(parse("{\"sr\":-5}", p));
    CHECK(p.account[0].has_sr && p.account[0].sr == 0);

    // Unknown fields are ignored (ADR 0002).
    CHECK(parse("{\"s\":1,\"future_field\":{\"x\":1}}", p));
    CHECK(p.account[0].has_s && p.account[0].s == 1);
}

// Unknown usage is never 0% (ADR 0004): null, missing, wrongly typed or out-of-range usage
// is "absent", so the client keeps its old value or "--" instead of showing 0.
static void test_unknown_usage_is_never_zero() {
    status_payload_t p;
    const char *bad[] = {
        "{\"s\":null,\"w\":null}",
        "{\"s\":\"42\",\"w\":\"7\"}",
        "{\"s\":true,\"w\":false}",
        "{\"s\":[1],\"w\":{}}",
        "{\"s\":-1,\"w\":-1}",
        "{\"s\":999,\"w\":1000}",
        "{\"s\":4.5e9,\"w\":1e30}",
        "{}",
    };
    for (const char *j : bad) {
        CHECK(parse(j, p));
        CHECK(!p.account[0].has_s);
        CHECK(!p.account[0].has_w);
        CHECK(p.account[0].s == 0 && p.account[0].w == 0);   // never a "reading"; has_ is what counts
    }
    // Same for the second Account.
    CHECK(parse("{\"a2\":{\"s\":null,\"w\":\"x\"}}", p));
    CHECK(p.has_a2 && !p.account[1].has_s && !p.account[1].has_w);

    // And a genuine 0% is still a reading.
    CHECK(parse("{\"s\":0,\"w\":0}", p));
    CHECK(p.account[0].has_s && p.account[0].s == 0 && p.account[0].has_w && p.account[0].w == 0);
}

static void test_unknown_keys() {
    status_payload_t p;

    CHECK(parse("{\"act\":\"juggling\"}", p));
    CHECK(p.account[0].has_act && p.account[0].act == ACTIVITY_IDLE);
    CHECK(parse("{\"act\":42}", p));
    CHECK(!p.account[0].has_act && p.account[0].act == ACTIVITY_IDLE);

    CHECK(status_activity_from_key("thinking") == ACTIVITY_THINKING);
    CHECK(status_activity_from_key("reading") == ACTIVITY_READING);
    CHECK(status_activity_from_key("writing") == ACTIVITY_WRITING);
    CHECK(status_activity_from_key("building") == ACTIVITY_BUILDING);
    CHECK(status_activity_from_key("done") == ACTIVITY_DONE);
    CHECK(status_activity_from_key("idle") == ACTIVITY_IDLE);
    CHECK(status_activity_from_key("") == ACTIVITY_IDLE);

    // Forced state: unknown key forces nothing; "auto" hands back; a known key forces it.
    CHECK(parse("{\"dbg_state\":\"no_such_state\"}", p));
    CHECK(p.force == FORCE_NONE);
    CHECK(parse("{\"dbg_state\":7}", p));
    CHECK(p.force == FORCE_NONE);
    CHECK(parse("{\"dbg_state\":\"auto\"}", p));
    CHECK(p.force == FORCE_AUTO);
    CHECK(parse("{\"dbg_state\":\"low_tokens\"}", p));
    CHECK(p.force == FORCE_STATE && p.forced_state == STATE_LOW_TOKENS);
    CHECK(parse("{\"dbg_state\":\"cool\"}", p));
    CHECK(p.force == FORCE_STATE && p.forced_state == STATE_COOL);
    CHECK(status_state_from_key("boot") == STATE_BOOT);
    CHECK(status_state_from_key("rate_limited") == STATE_RATE_LIMITED);
    CHECK(status_state_from_key("login_required") == STATE_LOGIN_REQUIRED);
    CHECK(status_state_from_key("Boot") == STATE_COUNT);
    CHECK(status_state_from_key("") == STATE_COUNT);

    // Forced state parsing never touches the usage fields.
    CHECK(!p.account[0].has_s);
}

static void test_string_truncation() {
    status_payload_t p;
    CHECK(parse("{\"lbl\":\"ABCDEFGHIJKL\",\"lang\":\"portuguese\",\"err\":\"abcdefghijklmnopqrstuvwxyz0123\","
                "\"hs\":\"toolong\",\"src\":\"averyverylongsource\"}", p));
    CHECK(std::strcmp(p.account[0].lbl, "ABCDEFGH") == 0);
    CHECK(std::strcmp(p.lang, "po") == 0);
    CHECK(std::strlen(p.account[0].err) == STATUS_ERR_LEN - 1);
    CHECK(std::strcmp(p.account[0].hs, "tool") == 0);
    CHECK(std::strcmp(p.src, "averyve") == 0);
}

int main(int argc, char **argv) {
    if (argc > 1) g_dir = argv[1];
    test_fixtures();
    test_malformed();
    test_partial();
    test_unknown_usage_is_never_zero();
    test_unknown_keys();
    test_string_truncation();
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("status_payload_test: all passed\n");
    return 0;
}
