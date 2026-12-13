// Shared boilerplate for the per-language string files (lang_en.cpp, lang_pt.cpp, ...).
// Intentionally has NO include guard: i18n_ids.h includes lang_en.cpp in
// "keys only" mode to build the id enum, then the normal compile redefines
// the macros for table mode.
#undef STR
#undef I18N_LANG_BEGIN
#undef I18N_LANG_END

#ifdef I18N_KEYS_ONLY
// Pass 1 (from i18n_ids.h): every STR(KEY, "text") line becomes an enum id.
#define STR(key, text) S_##key,
#define I18N_LANG_BEGIN(code)
#define I18N_LANG_END(code)
#elif defined(I18N_DENSE)
// English (the master list): rows are in enum order, so the table is a plain
// pointer array indexed by id (4 bytes per string instead of 8).
#include "i18n_ids.h"
#include "i18n_core.h"
#define STR(key, text) text,
#define I18N_LANG_BEGIN(code) namespace { const char* const k_text[] = {
#define I18N_LANG_END(code) \
    }; } \
    const char* i18n_lookup_##code(uint8_t id) { \
        return id < sizeof(k_text) / sizeof(k_text[0]) ? k_text[id] : nullptr; \
    }
#else
// Pass 2 (the real compile of a sparse language file): STR lines become
// {id, text} rows and the table gets i18n_lookup_<code>().
#include "i18n_ids.h"
#include "i18n_core.h"
#define STR(key, text) { S_##key, text },
#define I18N_LANG_BEGIN(code) \
    namespace { struct entry_t { uint8_t id; const char* text; }; \
    const entry_t k_entries[] = {
#define I18N_LANG_END(code) \
    }; } \
    const char* i18n_lookup_##code(uint8_t id) { \
        for (unsigned i = 0; i < sizeof(k_entries) / sizeof(k_entries[0]); i++) \
            if (k_entries[i].id == id) return k_entries[i].text; \
        return nullptr; \
    }
#endif
