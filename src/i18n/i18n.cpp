#include "i18n.h"

// platformio.ini sets one -DCLAWDIO_LANG_<CODE> flag per language besides
// English (flags carry no parentheses: sh on Linux CI rejects them). They are
// turned into the X(code) list below. English is implicit. Each language needs
// a src/i18n/lang_<code>.cpp that defines i18n_lookup_<code>(). Languages that
// are not listed are never referenced, so the linker drops their tables.
#ifdef CLAWDIO_LANG_PT
#define CLAWDIO_LANGS_PT X(pt)
#else
#define CLAWDIO_LANGS_PT
#endif
#ifdef CLAWDIO_LANG_NL
#define CLAWDIO_LANGS_NL X(nl)
#else
#define CLAWDIO_LANGS_NL
#endif
#define CLAWDIO_LANGS CLAWDIO_LANGS_PT CLAWDIO_LANGS_NL

#define X(code) const char* i18n_lookup_##code(uint8_t id);
X(en)
CLAWDIO_LANGS
#undef X

#define X(code) { #code, i18n_lookup_##code },
static const i18n_lang_t k_langs[] = {
    X(en)
    CLAWDIO_LANGS
};
#undef X

static const int k_count = sizeof(k_langs) / sizeof(k_langs[0]);

namespace I18n {

    // The current language code, two characters packed in one aligned 16-bit word: the logic task
    // writes it (set_lang), the display task reads it (tr). One word is read or written whole, so
    // a reader never sees half of a new code. Replaces the shared lang string of the old global app data (#82).
    static volatile uint16_t _lang_packed = (uint16_t)('e' | ('n' << 8));

    void set_lang(const char* code) {
        uint16_t p = 0;
        if (code && code[0]) p = (uint16_t)((uint8_t)code[0] | (code[1] ? ((uint8_t)code[1] << 8) : 0));
        _lang_packed = p;
    }
    void get_lang(char out[3]) {
        const uint16_t p = _lang_packed;
        out[0] = (char)(p & 0xFF);
        out[1] = (char)(p >> 8);
        out[2] = '\0';
    }
    const char* tr(i18n_id_t id) { char code[3]; get_lang(code); return i18n_text(k_langs, k_count, code, id); }
    const char* tr(const char* code, i18n_id_t id) { return i18n_text(k_langs, k_count, code, id); }
    int count() { return k_count; }
    const char* code_at(int index) { return (index >= 0 && index < k_count) ? k_langs[index].code : k_langs[0].code; }
    bool supported(const char* code) { return i18n_supported(k_langs, k_count, code); }
    const char* normalize(const char* code) { return i18n_normalize(k_langs, k_count, code); }
    const char* next(const char* code) { return i18n_next(k_langs, k_count, code); }

} // namespace I18n
