// Host test for the word-wrap helper (src/display/text_wrap.h). No framework, no hardware:
//   g++ -std=c++17 -Wall -I src/display tests/text_wrap_test.cpp -o text_wrap_test && ./text_wrap_test
// The helper takes the text width as a function, so a fixed-width stand-in (6 px per
// character per scale step, like the 5x7 font with its gap) replaces the real font.
#include <cstdio>
#include <cstring>
#include "text_wrap.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static uint16_t fake_width(const char *text, uint8_t scale) { return (uint16_t)(strlen(text) * 6 * scale); }

struct Result { bool fits; int n; char lines[WRAP_MAX_LINES][WRAP_LINE_CAP]; };

static Result wrap(const char *text, uint8_t scale, int max_w, int max_lines) {
    Result r;
    r.n = 0;
    r.fits = wrap_text(text, scale, max_w, max_lines, fake_width, r.lines, &r.n);
    return r;
}

int main() {
    // Short text: one line, fits.
    { Result r = wrap("Hello", 1, 100, 2); CHECK(r.fits); CHECK(r.n == 1); CHECK(!strcmp(r.lines[0], "Hello")); }

    // Breaks between words when the next word would pass max_w (10 chars = 60 px).
    { Result r = wrap("aaaa bbbb cccc", 1, 60, 3);
      CHECK(r.fits); CHECK(r.n == 2); CHECK(!strcmp(r.lines[0], "aaaa bbbb")); CHECK(!strcmp(r.lines[1], "cccc")); }

    // The scale counts: the same text at scale 2 needs more lines.
    { Result r = wrap("aaaa bbbb cccc", 2, 60, 3);
      CHECK(r.fits); CHECK(r.n == 3); CHECK(!strcmp(r.lines[0], "aaaa")); CHECK(!strcmp(r.lines[2], "cccc")); }

    // Too much text for max_lines: reports it does not fit, keeps the lines that did.
    { Result r = wrap("aaaa bbbb cccc dddd", 2, 60, 2);
      CHECK(!r.fits); CHECK(r.n == 2); CHECK(!strcmp(r.lines[0], "aaaa")); CHECK(!strcmp(r.lines[1], "bbbb")); }

    // A single word wider than max_w still goes on its own line (never an empty line, never a loop).
    { Result r = wrap("abcdefghijklmnop qq", 1, 30, 3);
      CHECK(r.fits); CHECK(r.n == 2); CHECK(!strcmp(r.lines[0], "abcdefghijklmnop")); CHECK(!strcmp(r.lines[1], "qq")); }

    // Runs of spaces collapse; leading and trailing spaces never make lines.
    { Result r = wrap("  aa   bb  ", 1, 100, 2); CHECK(r.fits); CHECK(r.n == 1); CHECK(!strcmp(r.lines[0], "aa bb")); }

    // Empty text: no lines, fits.
    { Result r = wrap("", 1, 100, 2); CHECK(r.fits); CHECK(r.n == 0); }

    // A word longer than a line buffer is cut to the buffer, not overrun (47 chars + NUL).
    { char longword[80]; memset(longword, 'x', 70); longword[70] = '\0';
      Result r = wrap(longword, 1, 1000, 3);
      CHECK(r.n >= 1); CHECK(strlen(r.lines[0]) == WRAP_LINE_CAP - 1); }

    // Never writes more lines than the caller allows, even if max_lines is larger than the buffer.
    { Result r = wrap("a b c d e f g h", 1, 6, 99); CHECK(r.n <= WRAP_MAX_LINES); }

    if (failures) { std::printf("%d check(s) failed\n", failures); return 1; }
    std::printf("text_wrap_test: all checks passed\n");
    return 0;
}
