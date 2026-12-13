#pragma once
// String ids. English (lang_en.cpp) is the master key list: every STR(KEY, ...)
// line there becomes S_KEY. Other languages may omit keys; those fall back to
// English at lookup time.
#include <stdint.h>

enum i18n_id_t : uint8_t {
#define I18N_KEYS_ONLY
#include "lang_en.cpp"
#undef I18N_KEYS_ONLY
    S__COUNT
};

static_assert(S__COUNT < 255, "string ids must fit in uint8_t");
