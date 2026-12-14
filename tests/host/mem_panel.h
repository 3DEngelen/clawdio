#pragma once
// In-memory Panel for host tests: implements the Panel interface (display/panel.h)
// over an RGB565 framebuffer the size of the Board's screen, so a layout can be
// rendered on a PC and checked pixel by pixel. Test-only; never part of a firmware build.
#include <stdint.h>
#include <string>

namespace MemPanel {
    int width();
    int height();
    void clear(uint16_t color = 0);                      // framebuffer only
    uint16_t pixel(int x, int y);                        // RGB565, 0 when off-screen
    uint8_t backlight();
    // Run-length text form used by the golden files: first line "W H", then one
    // line per row of "hhhh*n" runs (hex RGB565, run length).
    std::string to_rle();
    // Binary PPM (P6), for looking at a render in any image viewer.
    std::string to_ppm();
}
