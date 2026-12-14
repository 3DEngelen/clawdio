// Host test for the USB serial Status receiver (serial_status.*): raw bytes in, parsed Status
// payloads out. Pure, no Arduino. Needs ArduinoJson (the parser behind it), see run_host_tests.sh.
//   g++ -std=c++17 -Wall -I src/api -I src/config -I <ArduinoJson dir> tests/serial_status_test.cpp \
//       src/api/serial_status.cpp src/api/status_payload.cpp -o serial_status_test && ./serial_status_test [fixture dir]
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "serial_status.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static std::string g_dir = "tests/fixtures/status";

// A fixture is pretty-printed; on the wire it is one line (the daemon sends compact JSON).
static std::string wire(const char *name) {
    std::ifstream f(g_dir + "/" + name + ".json", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string out;
    for (char c : ss.str()) if (c != '\n' && c != '\r') out += c;
    if (out.empty()) { std::printf("FAIL: fixture %s missing\n", name); failures++; }
    return out;
}

struct Rx {
    serial_status_rx_t rx;
    std::vector<status_payload_t> got;
    Rx() { serial_status_rx_init(&rx); }
    static void on(const status_payload_t &p, void *ctx) { static_cast<Rx *>(ctx)->got.push_back(p); }
    size_t feed(const std::string &s) { return serial_status_rx_feed(&rx, s.data(), s.size(), on, this); }
};

static void test_valid_lines() {
    Rx r;
    CHECK(r.feed(wire("one_account_good_reading") + "\n") == 1);
    CHECK(r.got.size() == 1);
    if (r.got.size() == 1) {
        const status_account_t &a = r.got[0].account[0];
        CHECK(a.has_s && a.s == 42 && a.has_w && a.w == 7);
        CHECK(!r.got[0].has_a2);
    }
}

static void test_two_accounts() {
    Rx r;
    r.feed(wire("two_accounts") + "\n");
    CHECK(r.got.size() == 1);
    if (r.got.size() == 1) {
        CHECK(r.got[0].has_a2);
        CHECK(r.got[0].account[1].has_s && r.got[0].account[1].s == 81);
        CHECK(r.got[0].account[0].s == 42);
        CHECK(std::strcmp(r.got[0].src, "oauth") == 0);
    }
}

static void test_partial_reads() {
    Rx r;
    std::string line = wire("two_accounts") + "\n";
    // Every possible split into two reads, then one byte at a time.
    for (size_t cut = 0; cut <= line.size(); ++cut) {
        Rx s;
        s.feed(line.substr(0, cut));
        CHECK(cut == line.size() || s.got.empty());
        s.feed(line.substr(cut));
        CHECK(s.got.size() == 1);
    }
    for (char c : line) r.feed(std::string(1, c));
    CHECK(r.got.size() == 1 && r.got[0].has_a2);
}

static void test_line_endings() {
    Rx r;
    r.feed(wire("one_account_good_reading") + "\r\n");
    CHECK(r.got.size() == 1);
    // CR and LF in separate reads.
    r.feed(wire("one_account_good_reading") + "\r");
    CHECK(r.got.size() == 1);
    r.feed("\n");
    CHECK(r.got.size() == 2);
    // Several lines in one read, mixed endings.
    Rx m;
    CHECK(m.feed(wire("two_accounts") + "\n" + wire("one_account_good_reading") + "\r\n") == 2);
    CHECK(m.got.size() == 2 && m.got[0].has_a2 && !m.got[1].has_a2);
}

static void test_dropped_lines() {
    Rx r;
    r.feed("\n\r\n\n");                      // empty
    r.feed("   \r\n");                       // blank
    r.feed("hello world\n");                 // garbage
    r.feed("{\"s\":42,\"w\":\n");            // truncated JSON
    r.feed("[1,2,3]\n");                     // JSON but not an object
    r.feed("\x01\x02\xff\xfe\n");            // binary noise
    CHECK(r.got.empty());
    // The receiver is still healthy afterwards.
    r.feed(wire("one_account_good_reading") + "\n");
    CHECK(r.got.size() == 1 && r.got[0].account[0].s == 42);
}

static void test_log_prefixed_lines() {
    Rx r;
    r.feed(std::string(1, SERIAL_LOG_PREFIX) + "[    1234][API   ] Discovered server\n");
    // Even a log line that happens to carry a payload is ignored.
    r.feed(std::string(1, SERIAL_LOG_PREFIX) + wire("one_account_good_reading") + "\n");
    CHECK(r.got.empty());
    // A log line interleaved between a payload's reads does not corrupt anything:
    // the log is a whole line of its own, the payload arrives intact.
    r.feed(wire("two_accounts") + "\n#[   2][MAIN  ] x\n" + wire("one_account_good_reading") + "\n");
    CHECK(r.got.size() == 2);
}

static void test_oversized() {
    Rx r;
    // Longer than the limit, in several reads, then a good line: only the good line lands.
    std::string big = "{\"lbl\":\"" + std::string(SERIAL_LINE_MAX * 3, 'x') + "\"}";
    r.feed(big.substr(0, 100));
    r.feed(big.substr(100));
    r.feed("\n");
    CHECK(r.got.empty());
    r.feed(wire("two_accounts") + "\n");
    CHECK(r.got.size() == 1 && r.got[0].has_a2);

    // A valid payload exactly at the limit is accepted; one byte more is dropped.
    Rx e;
    std::string pad = "{\"lbl\":\"";
    std::string tail = "\"}";
    std::string at(pad);
    at.append(SERIAL_LINE_MAX - pad.size() - tail.size(), 'x');
    at += tail;
    CHECK(at.size() == SERIAL_LINE_MAX);
    e.feed(at + "\n");
    CHECK(e.got.size() == 1);
    e.feed(std::string("{\"lbl\":\"") + std::string(SERIAL_LINE_MAX - pad.size() - tail.size() + 1, 'x') + "\"}\n");
    CHECK(e.got.size() == 1);

    // Over-length without any newline for a long time must not wedge the receiver.
    Rx w;
    for (int i = 0; i < 100; ++i) w.feed(std::string(100, 'x'));
    w.feed("\n" + wire("one_account_good_reading") + "\n");
    CHECK(w.got.size() == 1);
}

int main(int argc, char **argv) {
    if (argc > 1) g_dir = argv[1];
    test_valid_lines();
    test_two_accounts();
    test_partial_reads();
    test_line_endings();
    test_dropped_lines();
    test_log_prefixed_lines();
    test_oversized();
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("serial_status_test: all passed\n");
    return 0;
}
