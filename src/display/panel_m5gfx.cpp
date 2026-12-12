#include "panel.h"
#include "../config/config.h"
#include "../utils/debug.h"

#include <M5Unified.h>

// =============================================================
// M5GFX Panel backend — M5Stack Core2 v1.3
// Only M5.begin() and M5.Display are used. All calls must come from the
// single display task (init runs earlier, in setup()).
// =============================================================

void Panel::init() {
    LOG_DISP("Initializing M5GFX display...");

    auto cfg = M5.config();
    cfg.serial_baudrate = 0;     // main.cpp owns Serial
    cfg.clear_display   = true;
    cfg.output_power    = true;  // display rail via AXP192
    M5.begin(cfg);

    M5.Display.setColorDepth(16);
    M5.Display.fillScreen(COLOR_BLACK);
    set_backlight(BL_BRIGHTNESS_FULL);

    LOG_DISP("M5GFX initialized: %dx%d", (int)M5.Display.width(), (int)M5.Display.height());
}

// The panel is reset by M5.begin().
void Panel::reset() {}

void Panel::begin_write() { M5.Display.startWrite(); }
void Panel::end_write()   { M5.Display.endWrite(); }

void Panel::set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    M5.Display.setAddrWindow(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

// Pixels are native RGB565 uint16_t: no byte swap.
void Panel::push_pixels(const uint16_t *data, uint32_t count) {
    M5.Display.writePixels(data, count, false);
}

// Callers pass display buffers from internal DMA-capable RAM (SpriteAlloc).
void Panel::push_pixels_dma(const uint16_t *data, uint32_t count) {
    M5.Display.writePixels(data, count, true);
}

void Panel::wait_dma() { M5.Display.waitDMA(); }

void Panel::fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    M5.Display.fillRect(x, y, w, h, color);
}

void Panel::fill_screen(uint16_t color) { M5.Display.fillScreen(color); }

void Panel::draw_pixel(uint16_t x, uint16_t y, uint16_t color) {
    M5.Display.drawPixel(x, y, color);
}

void Panel::set_backlight(uint8_t brightness) { M5.Display.setBrightness(brightness); }
