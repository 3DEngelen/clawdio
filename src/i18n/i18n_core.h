#pragma once
// Pure language lookup logic: no Arduino, no globals, host-testable
// (tests/i18n_core_test.cpp). A language is a code plus a lookup function that
// returns nullptr for ids it does not translate. langs[0] must be English: it
// is the default and the fallback for every missing key.
#include <stdint.h>
#include <string.h>

typedef const char* (*i18n_lookup_fn)(uint8_t id);

typedef struct {
    const char*    code;    // 2-char code, e.g. "en"
    i18n_lookup_fn lookup;
} i18n_lang_t;

inline int i18n_index(const i18n_lang_t* langs, int n, const char* code) {
    if (!code) return -1;
    for (int i = 0; i < n; i++) {
        if (strcmp(langs[i].code, code) == 0) return i;
    }
    return -1;
}

inline bool i18n_supported(const i18n_lang_t* langs, int n, const char* code) {
    return i18n_index(langs, n, code) >= 0;
}

// Own-language text, else English, else "" (never nullptr).
inline const char* i18n_text(const i18n_lang_t* langs, int n, const char* code, uint8_t id) {
    int i = i18n_index(langs, n, code);
    if (i > 0) {
        const char* s = langs[i].lookup(id);
        if (s) return s;
    }
    const char* s = langs[0].lookup(id);
    return s ? s : "";
}

// Next compiled-in language after `code`, wrapping; unknown code -> English.
inline const char* i18n_next(const i18n_lang_t* langs, int n, const char* code) {
    int i = i18n_index(langs, n, code);
    if (i < 0) return langs[0].code;
    return langs[(i + 1) % n].code;
}

// `code` if compiled in, else English.
inline const char* i18n_normalize(const i18n_lang_t* langs, int n, const char* code) {
    int i = i18n_index(langs, n, code);
    return langs[i < 0 ? 0 : i].code;
}
