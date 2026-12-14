#pragma once

// =============================================================
// Remaining-usage view logic (Core2 hero layout) — pure, no hardware
// (host-tested, see tests/usage_view_test.cpp). The gauges and the weekly bar
// show what is LEFT (100 - used), but colours still follow the USED thresholds
// (warning_pct, low_pct) so a nearly empty gauge is red, as on the stock layout.
// =============================================================

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

typedef enum : uint8_t { USAGE_OK = 0, USAGE_WARN, USAGE_LOW } usage_level_t;

inline int usage_clamp_pct(int pct) { return pct < 0 ? 0 : (pct > 100 ? 100 : pct); }

inline int usage_remaining_pct(int used_pct) { return 100 - usage_clamp_pct(used_pct); }

// Width in pixels of the filled part of a horizontal bar showing remaining_pct.
inline int usage_bar_fill_px(int width_px, int remaining_pct) {
    return width_px * usage_clamp_pct(remaining_pct) / 100;
}

inline usage_level_t usage_level(int used_pct, int warning_pct, int low_pct) {
    if (used_pct >= low_pct) return USAGE_LOW;
    if (used_pct >= warning_pct) return USAGE_WARN;
    return USAGE_OK;
}

// A gauge's fill level (0..1) back to the used percent. fill_is_remaining: the
// fill shows what is left, so used = 100 - fill.
inline int usage_used_from_fill(float fill, bool fill_is_remaining) {
    int pct = usage_clamp_pct((int)(fill * 100.0f + 0.5f));
    return fill_is_remaining ? 100 - pct : pct;
}

// "--" when unknown, "4h 05m" under a day, "6d 22h" from a day up.
inline void usage_format_reset(char *out, size_t cap, uint32_t minutes) {
    if (cap == 0) return;
    if (minutes == 0) snprintf(out, cap, "--");
    else if (minutes >= 1440) snprintf(out, cap, "%lud %luh", (unsigned long)(minutes / 1440), (unsigned long)((minutes % 1440) / 60));
    else snprintf(out, cap, "%luh %02lum", (unsigned long)(minutes / 60), (unsigned long)(minutes % 60));
}

// Unknown usage (ADR 0004) is "--", never a number; otherwise as usage_format_pct.
inline void usage_format_pct_known(char *out, size_t cap, bool known, int pct, bool stale);

// "42%", or "~42%" when the reading is stale (old but reused). Clamped to 0..100.
inline void usage_format_pct(char *out, size_t cap, int pct, bool stale) {
    if (cap == 0) return;
    snprintf(out, cap, "%s%d%%", stale ? "~" : "", usage_clamp_pct(pct));
}

inline void usage_format_pct_known(char *out, size_t cap, bool known, int pct, bool stale) {
    if (!known) { if (cap) snprintf(out, cap, "--"); return; }
    usage_format_pct(out, cap, pct, stale);
}
