#include "i18n.h"
#include "../state/app_state.h"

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

    const char* tr(i18n_id_t id) { return i18n_text(k_langs, k_count, g_app_data.lang, id); }
    const char* tr(const char* code, i18n_id_t id) { return i18n_text(k_langs, k_count, code, id); }
    int count() { return k_count; }
    const char* code_at(int index) { return (index >= 0 && index < k_count) ? k_langs[index].code : k_langs[0].code; }
    bool supported(const char* code) { return i18n_supported(k_langs, k_count, code); }
    const char* normalize(const char* code) { return i18n_normalize(k_langs, k_count, code); }
    const char* next(const char* code) { return i18n_next(k_langs, k_count, code); }

} // namespace I18n
