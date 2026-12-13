#pragma once
// Compile-time multilanguage support. Languages are chosen per board with the
// CLAWDIO_LANG_<CODE> build flags in platformio.ini (English is always compiled in
// and is the default and the fallback for missing keys).
#include "i18n_ids.h"
#include "i18n_core.h"

namespace I18n {

    // Text for the language in g_app_data.lang (falls back to English).
    const char* tr(i18n_id_t id);

    // Text for an explicit language code.
    const char* tr(const char* code, i18n_id_t id);

    // Compiled-in languages, English first.
    int         count();
    const char* code_at(int index);

    bool        supported(const char* code);
    const char* normalize(const char* code);   // unsupported -> "en"
    const char* next(const char* code);        // cycle through compiled-in languages

} // namespace I18n
