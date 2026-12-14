#pragma once

// =============================================================
// Word wrap for on-screen text — pure, no hardware (host-tested, see
// tests/text_wrap_test.cpp). The text width comes in as a function so the
// real font (TextRenderer::string_width) and a test stand-in both work.
// =============================================================

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define WRAP_LINE_CAP  48   // bytes per line, including the NUL
#define WRAP_MAX_LINES 3    // the most lines any layout asks for

typedef uint16_t (*text_width_fn)(const char *text, uint8_t scale);

// Split `text` into lines of at most max_w px (a single word wider than that still
// gets a line of its own; a word longer than the line buffer is cut). Fills at most
// max_lines (capped at WRAP_MAX_LINES) lines and sets *count. Returns true when all
// of the text fitted. Runs of spaces collapse; no empty lines are produced.
inline bool wrap_text(const char *text, uint8_t scale, int max_w, int max_lines,
                      text_width_fn width, char (*lines)[WRAP_LINE_CAP], int *count) {
    if (max_lines > WRAP_MAX_LINES) max_lines = WRAP_MAX_LINES;
    const char *p = text;
    int rows = 0;
    while (rows < max_lines && *p) {
        char *line = lines[rows];
        size_t len = 0;
        line[0] = '\0';
        while (*p) {
            const char *end = p;
            while (*end && *end != ' ') end++;
            size_t wlen = (size_t)(end - p);
            if (len + (len ? 1 : 0) + wlen >= WRAP_LINE_CAP) { if (len) break; wlen = WRAP_LINE_CAP - 1; }
            char cand[WRAP_LINE_CAP];
            memcpy(cand, line, len);
            size_t n = len;
            if (len) cand[n++] = ' ';
            memcpy(cand + n, p, wlen);
            cand[n + wlen] = '\0';
            if (len && width(cand, scale) > (uint16_t)max_w) break;
            memcpy(line, cand, n + wlen + 1);
            len = n + wlen;
            p = end;
            while (*p == ' ') p++;
        }
        if (line[0]) rows++;
    }
    *count = rows;
    return *p == '\0';
}
