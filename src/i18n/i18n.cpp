#include "i18n.h"
#include "../state/app_state.h"

// CLAWDIO_LANGS is a list of X(code) tokens set in platformio.ini, e.g.
//   -DCLAWDIO_LANGS="X(pt) X(nl)"
// English is implicit. Each X(code) needs a src/i18n/lang_<code>.cpp that
// defines i18n_lookup_<code>(). Language files that are not listed are never
// referenced, so the linker drops their tables.
#ifndef CLAWDIO_LANGS
#define CLAWDIO_LANGS
#endif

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
