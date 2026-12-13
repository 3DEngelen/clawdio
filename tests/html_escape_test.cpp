// Host test for HTML escaping of user-supplied text (the WiFi SSID on the save page). No framework:
//   g++ -std=c++17 -Wall -I src/utils tests/html_escape_test.cpp -o html_escape_test && ./html_escape_test
#include <cstdio>
#include <string>
#include "html_escape.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main() {
    CHECK(html_escape(std::string("")) == "");
    CHECK(html_escape(std::string("Home WiFi 5G")) == "Home WiFi 5G");
    CHECK(html_escape(std::string("<script>alert(1)</script>")) == "&lt;script&gt;alert(1)&lt;/script&gt;");
    CHECK(html_escape(std::string("a&b")) == "a&amp;b");
    CHECK(html_escape(std::string("\"q\" 'q'")) == "&quot;q&quot; &#39;q&#39;");
    // Already-escaped input is escaped again, never trusted.
    CHECK(html_escape(std::string("&lt;")) == "&amp;lt;");
    // Non-ASCII (UTF-8) bytes pass through untouched.
    CHECK(html_escape(std::string("caf\xC3\xA9")) == "caf\xC3\xA9");

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("html_escape_test OK\n");
    return 0;
}
