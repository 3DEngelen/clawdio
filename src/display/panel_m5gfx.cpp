#include "panel.h"
#include "../config/config.h"
#include "../utils/debug.h"

#include <M5GFX.h>

// =============================================================
// M5GFX Panel backend — M5Stack Core2
//
// Default: M5GFX board autodetect, which identifies the PMIC (AXP192 or
// AXP2101) and the panel (ILI9342C/E) and drives power, reset and backlight.
// Units sold as "Core2 v1.3" can carry the AXP2101.
//
// Fallback (-DCORE2_EXPLICIT_PANEL=1): explicit ILI9342 config with power rails
// and backlight driven over I2C; the PMIC is identified by its chip ID
// (reg 0x03) and only its own registers are written:
//   AXP192  (0x03): LDO2 = LCD power, DCDC3 = backlight
//   AXP2101 (0x4A): ALDO2 = LCD power/reset, BLDO1 = backlight
// Any other ID (e.g. a wedged PMIC returning 0x0C) gets no writes at all.
//
// Draw calls must come from the single display task (init runs earlier, in
// setup()). In the explicit config the PMIC and touch I2C access is serialised
// by a bus lock, so backlight changes are safe from other tasks too.
// =============================================================

#ifndef CORE2_EXPLICIT_PANEL
#define CORE2_EXPLICIT_PANEL 0
#endif

#if CORE2_EXPLICIT_PANEL
#include "lgfx/v1/panel/Panel_ILI9342.hpp"
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {

// Wire is shared by the PMIC (backlight, init) and the touch controller, and
// is not safe across tasks. Every transaction holds this lock. Recursive so a
// read-modify-write sequence can hold it across its own pmic_read/pmic_write.
SemaphoreHandle_t i2c_mutex() {
    static SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex();
    return m;
}

struct I2cLock {
    SemaphoreHandle_t m;
    I2cLock() : m(i2c_mutex()) { xSemaphoreTakeRecursive(m, portMAX_DELAY); }
    ~I2cLock() { xSemaphoreGiveRecursive(m); }
    I2cLock(const I2cLock &) = delete;
    I2cLock &operator=(const I2cLock &) = delete;
};

constexpr uint8_t PMIC_ADDR = 0x34;
constexpr uint8_t PMIC_ID_AXP192  = 0x03;
constexpr uint8_t PMIC_ID_AXP2101 = 0x4A;

// AXP192
constexpr uint8_t AXP192_POWER_OUT  = 0x12;  // bit1 = DCDC3 (backlight), bit2 = LDO2 (LCD)
constexpr uint8_t AXP192_DCDC3_VOLT = 0x27;  // 0.7 V + 25 mV/step
constexpr uint8_t AXP192_LDO23_VOLT = 0x28;  // high nibble = LDO2, 1.8 V + 100 mV/step

// AXP2101
constexpr uint8_t AXP2101_LDO_ON    = 0x90;  // bit1 = ALDO2 (LCD), bit4 = BLDO1 (backlight)
constexpr uint8_t AXP2101_ALDO2_VOLT = 0x93; // 0.5 V + 100 mV/step
constexpr uint8_t AXP2101_BLDO1_VOLT = 0x96; // 0.5 V + 100 mV/step

uint8_t pmic_id = 0;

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
    I2cLock lock;
    Wire.beginTransmission(PMIC_ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((int)PMIC_ADDR, 1);
    return Wire.available() ? Wire.read() : 0;
}

void pmic_write(uint8_t reg, uint8_t val) {
    I2cLock lock;
    Wire.beginTransmission(PMIC_ADDR);
    Wire.write(reg);
    Wire.write(val);
    Wire.endTransmission();
}

}  // namespace

void Panel::init() {
    LOG_DISP("Initializing M5GFX display (explicit config)...");

    Wire.begin(21, 22, 400000);
    pmic_id = pmic_read(0x03);
    LOG_DISP("PMIC id=0x%02X", pmic_id);
    if (pmic_id == PMIC_ID_AXP192) {
        // LDO2 on at 3.3 V: LCD logic
        pmic_write(AXP192_LDO23_VOLT, (pmic_read(AXP192_LDO23_VOLT) & 0x0F) | 0xF0);
        pmic_write(AXP192_POWER_OUT, pmic_read(AXP192_POWER_OUT) | 0x04);
    } else if (pmic_id == PMIC_ID_AXP2101) {
        // ALDO2 on at 3.3 V: LCD logic (also holds the LCD out of reset)
        pmic_write(AXP2101_ALDO2_VOLT, 0x1C);
        pmic_write(AXP2101_LDO_ON, pmic_read(AXP2101_LDO_ON) | 0x02);
    } else {
        LOG_DISP("Unknown PMIC id, leaving power rails untouched (try removing the battery)");
    }
    delay(20);

    bool ok = display.init();
    display.setColorDepth(16);
    display.fillScreen(COLOR_BLACK);
    set_backlight(BL_BRIGHTNESS_FULL);

    LOG_DISP("M5GFX init=%d size=%dx%d", (int)ok, (int)display.width(), (int)display.height());
}

// The backlight rail voltage sets the level (about 2.5 V dim .. 3.3 V full);
// 0 switches the rail off. Same mapping as M5GFX's Core2 light classes.
void Panel::set_backlight(uint8_t brightness) {
    I2cLock lock;  // read-modify-write of the PMIC rail registers
    if (pmic_id == PMIC_ID_AXP192) {
        uint8_t out = pmic_read(AXP192_POWER_OUT);
        if (brightness == 0) {
            pmic_write(AXP192_POWER_OUT, out & ~0x02);
            return;
        }
        pmic_write(AXP192_DCDC3_VOLT, (uint8_t)((brightness >> 3) + 72));  // 2.5 .. 3.275 V
        pmic_write(AXP192_POWER_OUT, out | 0x02);
    } else if (pmic_id == PMIC_ID_AXP2101) {
        uint8_t on = pmic_read(AXP2101_LDO_ON);
        if (brightness == 0) {
            pmic_write(AXP2101_LDO_ON, on & ~0x10);
            return;
        }
        pmic_write(AXP2101_BLDO1_VOLT, (uint8_t)((brightness + 641) >> 5)); // 2.5 .. 3.3 V
        pmic_write(AXP2101_LDO_ON, on | 0x10);
    }
}

// FT6336 on the shared I2C bus (0x38). Read raw over Wire, on the same bus the
// PMIC uses, instead of a second M5GFX I2C driver on the same pins.
// Registers: 0x02 = touch count, 0x03..0x06 = first point (x/y high nibble, low byte).
Panel::touch_read_t Panel::touch_read(int16_t &x, int16_t &y) {
    constexpr uint8_t FT6336_ADDR = 0x38;
    I2cLock lock;
    Wire.beginTransmission(FT6336_ADDR);
    Wire.write((uint8_t)0x02);
    if (Wire.endTransmission(false) != 0) return TOUCH_READ_ERROR;
    if (Wire.requestFrom((int)FT6336_ADDR, 5) != 5) return TOUCH_READ_ERROR;
    uint8_t n = Wire.read() & 0x0F;
    uint8_t xh = Wire.read(), xl = Wire.read(), yh = Wire.read(), yl = Wire.read();
    if (n == 0 || n > 2) return TOUCH_UP;
    x = (int16_t)(((xh & 0x0F) << 8) | xl);
    y = (int16_t)(((yh & 0x0F) << 8) | yl);
    return TOUCH_DOWN;
}

#else  // M5GFX autodetect

namespace {
M5GFX display;
}  // namespace

void Panel::init() {
    LOG_DISP("Initializing M5GFX display (autodetect)...");

    bool ok = display.init();
    display.setColorDepth(16);
    display.fillScreen(COLOR_BLACK);
    set_backlight(BL_BRIGHTNESS_FULL);

    LOG_DISP("M5GFX init=%d board=%d size=%dx%d", (int)ok, (int)display.getBoard(),
             (int)display.width(), (int)display.height());
    if (!ok || display.width() == 0) {
        LOG_DISP("Autodetect failed: if the PMIC is wedged, unplug USB and disconnect the battery; "
                 "or build with -DCORE2_EXPLICIT_PANEL=1");
    }
}

// M5GFX maps 0..255 onto the PMIC backlight rail; 0 switches it off.
void Panel::set_backlight(uint8_t brightness) { display.setBrightness(brightness); }

// M5GFX autodetect configures the Core2's FT6336 together with the panel.
Panel::touch_read_t Panel::touch_read(int16_t &x, int16_t &y) {
    lgfx::touch_point_t tp;
    if (display.getTouch(&tp) == 0) return TOUCH_UP;
    x = tp.x;
    y = tp.y;
    return TOUCH_DOWN;
}

#endif  // CORE2_EXPLICIT_PANEL

// No separate reset: autodetect resets the panel via the PMIC in init(); the
// explicit config relies on the PMIC power-up state.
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

