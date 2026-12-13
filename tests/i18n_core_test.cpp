// Host test for the language lookup/fallback/cycle logic. No framework, no hardware:
//   g++ -std=c++17 -I src/i18n tests/i18n_core_test.cpp -o i18n_core_test && ./i18n_core_test
#include <cstdio>
#include <cstring>
#include "i18n_core.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

// Fake tables: ids 0 and 1 exist in en; pt lacks id 1; nl has both.
static const char* en_lookup(uint8_t id) { return id == 0 ? "Hello" : id == 1 ? "Bye" : nullptr; }
static const char* pt_lookup(uint8_t id) { return id == 0 ? "Ola" : nullptr; }
static const char* nl_lookup(uint8_t id) { return id == 0 ? "Hallo" : id == 1 ? "Doei" : nullptr; }

static const i18n_lang_t ALL[]  = { {"en", en_lookup}, {"pt", pt_lookup}, {"nl", nl_lookup} };
static const i18n_lang_t ONLY_EN[] = { {"en", en_lookup} };

int main() {
    // text: own language wins
    CHECK(std::strcmp(i18n_text(ALL, 3, "pt", 0), "Ola") == 0);
    CHECK(std::strcmp(i18n_text(ALL, 3, "nl", 1), "Doei") == 0);
    // missing key falls back to English
    CHECK(std::strcmp(i18n_text(ALL, 3, "pt", 1), "Bye") == 0);
    // unknown / empty / garbage code falls back to English
    CHECK(std::strcmp(i18n_text(ALL, 3, "xx", 0), "Hello") == 0);
    CHECK(std::strcmp(i18n_text(ALL, 3, "", 0), "Hello") == 0);
    CHECK(std::strcmp(i18n_text(ALL, 3, "p", 0), "Hello") == 0);
    // language not compiled in behaves like unknown
    CHECK(std::strcmp(i18n_text(ONLY_EN, 1, "pt", 0), "Hello") == 0);
    // key missing everywhere is an empty string, never null
    CHECK(std::strcmp(i18n_text(ALL, 3, "nl", 99), "") == 0);

    // supported
    CHECK(i18n_supported(ALL, 3, "nl"));
    CHECK(i18n_supported(ALL, 3, "en"));
    CHECK(!i18n_supported(ONLY_EN, 1, "nl"));
    CHECK(!i18n_supported(ALL, 3, "NL"));
    CHECK(!i18n_supported(ALL, 3, ""));
    CHECK(!i18n_supported(ALL, 3, nullptr));

    // cycle visits compiled-in languages only, wraps, and recovers from unknown
    CHECK(std::strcmp(i18n_next(ALL, 3, "en"), "pt") == 0);
    CHECK(std::strcmp(i18n_next(ALL, 3, "pt"), "nl") == 0);
    CHECK(std::strcmp(i18n_next(ALL, 3, "nl"), "en") == 0);
    CHECK(std::strcmp(i18n_next(ALL, 3, "zz"), "en") == 0);
    CHECK(std::strcmp(i18n_next(ONLY_EN, 1, "en"), "en") == 0);
    CHECK(std::strcmp(i18n_next(ONLY_EN, 1, "nl"), "en") == 0);

    // normalize: supported code stays, anything else becomes en
    CHECK(std::strcmp(i18n_normalize(ALL, 3, "nl"), "nl") == 0);
    CHECK(std::strcmp(i18n_normalize(ONLY_EN, 1, "nl"), "en") == 0);
    CHECK(std::strcmp(i18n_normalize(ALL, 3, nullptr), "en") == 0);

    if (failures == 0) std::printf("i18n_core_test: all passed\n");
    return failures ? 1 : 0;
}
