#include "panel.h"
#include "../config/config.h"
#include "../utils/debug.h"

#include <M5GFX.h>
#include "lgfx/v1/panel/Panel_ILI9342.hpp"
#include <Wire.h>

// =============================================================
// M5GFX Panel backend — M5Stack Core2 v1.3
//
// Uses an explicit panel config instead of M5GFX board autodetect: the PMIC
// on our v1.3 unit reports chip ID 0x0C (autodetect/fixed-board only accept
// 0x03 or 0x4A) and refuses to start the display. Power rails and backlight
// are driven directly over I2C (AXP192-style registers). All calls must come
// from the single display task (init runs earlier, in setup()).
// =============================================================

namespace {

constexpr uint8_t PMIC_ADDR = 0x34;
constexpr uint8_t REG_POWER_OUT = 0x12;   // bit2 = LDO2 (LCD logic + backlight)
constexpr uint8_t REG_LDO23_VOLT = 0x28;  // high nibble = LDO2 voltage

class LGFX_Core2 : public lgfx::LGFX_Device {
    lgfx::Panel_ILI9342 _panel;
    lgfx::Bus_SPI       _bus;
public:
    LGFX_Core2() {
        {
            auto cfg = _bus.config();
            cfg.spi_host    = VSPI_HOST;
            cfg.spi_mode    = 0;
            cfg.freq_write  = 40000000;
            cfg.freq_read   = 16000000;
            cfg.pin_sclk    = 18;
            cfg.pin_mosi    = 23;
            cfg.pin_miso    = 38;
            cfg.pin_dc      = 15;
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }
        {
            auto cfg = _panel.config();
            cfg.pin_cs       = 5;
            cfg.pin_rst      = -1;   // LCD reset sits behind the PMIC; left as the bootloader state
            cfg.pin_busy     = -1;
            cfg.panel_width  = 320;
            cfg.panel_height = 240;
            cfg.memory_width = 320;
            cfg.memory_height = 240;
            cfg.offset_x = 0;
            cfg.offset_y = 0;
            cfg.readable = false;
            cfg.invert   = true;
            cfg.rgb_order = false;
            cfg.dlen_16bit = false;
            cfg.bus_shared = false;
            _panel.config(cfg);
        }
        setPanel(&_panel);
    }
};

LGFX_Core2 display;

uint8_t pmic_read(uint8_t reg) {
    Wire.beginTransmission(PMIC_ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((int)PMIC_ADDR, 1);
    return Wire.available() ? Wire.read() : 0;
}

void pmic_write(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(PMIC_ADDR);
    Wire.write(reg);
    Wire.write(val);
    Wire.endTransmission();
}

}  // namespace

void Panel::init() {
    LOG_DISP("Initializing M5GFX display...");

    Wire.begin(21, 22, 400000);
    LOG_DISP("PMIC id=0x%02X", pmic_read(0x03));
    // LDO2 on at 3.3 V: LCD logic + backlight
    pmic_write(REG_LDO23_VOLT, (pmic_read(REG_LDO23_VOLT) & 0x0F) | 0xF0);
    pmic_write(REG_POWER_OUT, pmic_read(REG_POWER_OUT) | 0x04);
    delay(20);

    bool ok = display.init();
    display.setColorDepth(16);
    display.fillScreen(COLOR_BLACK);
    set_backlight(BL_BRIGHTNESS_FULL);

    LOG_DISP("M5GFX init=%d size=%dx%d", (int)ok, (int)display.width(), (int)display.height());
}

// The panel is not hardware-reset here (reset line is behind the PMIC).
void Panel::reset() {}

void Panel::begin_write() { display.startWrite(); }
void Panel::end_write()   { display.endWrite(); }

void Panel::set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    display.setAddrWindow(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

// Pixels are native RGB565 uint16_t: no byte swap.
void Panel::push_pixels(const uint16_t *data, uint32_t count) {
    display.writePixels(data, count, false);
}

// Callers pass display buffers from internal DMA-capable RAM (SpriteAlloc).
void Panel::push_pixels_dma(const uint16_t *data, uint32_t count) {
    display.writePixels(data, count, true);
}

void Panel::wait_dma() { display.waitDMA(); }

void Panel::fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    display.fillRect(x, y, w, h, color);
}

void Panel::fill_screen(uint16_t color) { display.fillScreen(color); }

void Panel::draw_pixel(uint16_t x, uint16_t y, uint16_t color) {
    display.drawPixel(x, y, color);
}

// LDO2 voltage sets the backlight level (2.5 V dim .. 3.3 V full); 0 turns it off.
void Panel::set_backlight(uint8_t brightness) {
    uint8_t out = pmic_read(REG_POWER_OUT);
    if (brightness == 0) {
        pmic_write(REG_POWER_OUT, out & ~0x04);
        return;
    }
    uint16_t mv = 2500 + (uint32_t)brightness * 800 / 255;
    pmic_write(REG_LDO23_VOLT, (pmic_read(REG_LDO23_VOLT) & 0x0F) | (uint8_t)(((mv - 1800) / 100) << 4));
    pmic_write(REG_POWER_OUT, out | 0x04);
}
