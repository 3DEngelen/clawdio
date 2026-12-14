// Host test: the firmware's compiled-in default Thresholds (src/config/config.h) must equal the
// shared fixture tests/fixtures/settings/default_thresholds.json, which the Daemon test also reads.
//   g++ -std=c++17 -I src/config -I src/boards/core2 tests/default_thresholds_test.cpp && ./a.out [fixture]
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include "config.h"

// The fixture is flat {"key": int}; read one integer without a JSON library.
static int field(const std::string &doc, const char *key) {
    size_t k = doc.find(std::string("\"") + key + "\"");
    if (k == std::string::npos) return -1;
    size_t c = doc.find(':', k);
    return c == std::string::npos ? -1 : std::atoi(doc.c_str() + c + 1);
}

int main(int argc, char **argv) {
    std::string path = argc > 1 ? argv[1] : "tests/fixtures/settings/default_thresholds.json";
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string doc = ss.str();
    if (doc.empty()) { std::printf("FAIL: fixture %s missing or empty\n", path.c_str()); return 1; }

    int failures = 0;
    auto check = [&](const char *key, int firmware) {
        int want = field(doc, key);
        if (want != firmware) {
            std::printf("FAIL: %s firmware=%d fixture=%d\n", key, firmware, want);
            failures++;
        }
    };
    check("warning", TOKEN_WARNING_PCT);
    check("low", TOKEN_LOW_PCT);
    check("critical", TOKEN_CRITICAL_PCT);
    if (failures == 0) std::printf("default thresholds match the fixture\n");
    return failures ? 1 : 0;
}
