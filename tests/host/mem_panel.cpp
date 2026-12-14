#include "mem_panel.h"
#include "panel.h"
#include "../../src/config/config.h"   // SCREEN_WIDTH / SCREEN_HEIGHT of the Board under test

#include <vector>
#include <cstdio>
#include <algorithm>

static std::vector<uint16_t> fb(SCREEN_WIDTH * SCREEN_HEIGHT, 0);
static int wx0 = 0, wy0 = 0, wx1 = SCREEN_WIDTH - 1, wy1 = SCREEN_HEIGHT - 1, cx = 0, cy = 0;
static uint8_t bl = 0;

static void put(int x, int y, uint16_t c) {
    if (x >= 0 && x < SCREEN_WIDTH && y >= 0 && y < SCREEN_HEIGHT) fb[y * SCREEN_WIDTH + x] = c;
}

int MemPanel::width() { return SCREEN_WIDTH; }
int MemPanel::height() { return SCREEN_HEIGHT; }
void MemPanel::clear(uint16_t color) { std::fill(fb.begin(), fb.end(), color); }
uint8_t MemPanel::backlight() { return bl; }
uint16_t MemPanel::pixel(int x, int y) {
    return (x >= 0 && x < SCREEN_WIDTH && y >= 0 && y < SCREEN_HEIGHT) ? fb[y * SCREEN_WIDTH + x] : 0;
}

std::string MemPanel::to_rle() {
    std::string out = std::to_string(SCREEN_WIDTH) + " " + std::to_string(SCREEN_HEIGHT) + "\n";
    char buf[24];
    for (int y = 0; y < SCREEN_HEIGHT; y++) {
        int x = 0;
        while (x < SCREEN_WIDTH) {
            uint16_t c = fb[y * SCREEN_WIDTH + x];
            int n = 1;
            while (x + n < SCREEN_WIDTH && fb[y * SCREEN_WIDTH + x + n] == c) n++;
            std::snprintf(buf, sizeof(buf), "%s%04x*%d", x ? " " : "", c, n);
            out += buf;
            x += n;
        }
        out += "\n";
    }
    return out;
}

std::string MemPanel::to_ppm() {
    std::string out = "P6\n" + std::to_string(SCREEN_WIDTH) + " " + std::to_string(SCREEN_HEIGHT) + "\n255\n";
    for (uint16_t c : fb) {
        out += (char)(((c >> 11) & 0x1F) * 255 / 31);
        out += (char)(((c >> 5) & 0x3F) * 255 / 63);
        out += (char)((c & 0x1F) * 255 / 31);
    }
    return out;
}

// --- Panel interface ---
void Panel::init() {}
void Panel::reset() {}
void Panel::begin_write() {}
void Panel::end_write() {}
void Panel::set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    wx0 = x0; wy0 = y0; wx1 = x1; wy1 = y1; cx = x0; cy = y0;
}
// Pixels are native RGB565, filled row by row inside the window (as M5GFX does).
void Panel::push_pixels(const uint16_t *data, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (cy > wy1) break;
        put(cx, cy, data[i]);
        if (++cx > wx1) { cx = wx0; cy++; }
    }
}
void Panel::push_pixels_dma(const uint16_t *data, uint32_t count) { push_pixels(data, count); }
void Panel::wait_dma() {}
void Panel::fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    for (int yy = y; yy < (int)y + h; yy++)
        for (int xx = x; xx < (int)x + w; xx++) put(xx, yy, color);
}
void Panel::fill_screen(uint16_t color) { MemPanel::clear(color); }
void Panel::draw_pixel(uint16_t x, uint16_t y, uint16_t color) { put(x, y, color); }
void Panel::set_backlight(uint8_t b) { bl = b; }
Panel::touch_read_t Panel::touch_read(int16_t &, int16_t &) { return TOUCH_UP; }
