# Core2 v1.3: library, board config and power setup

Research for [#2](https://github.com/3DEngelen/clawdio/issues/2), part of map #1. Researched 2026-12-12.
Library source was read at M5GFX `504242a` (0.3.1) and M5Unified `fb20bf9` (0.3.1).

## Answer in brief

- **The charting assumption holds.** M5Unified + M5GFX, using only `M5.begin()` and `M5.Display`, drives the Core2 v1.3 screen. Board detection, the PMIC power rails, the LCD reset and the backlight are all handled inside the library. The firmware does not need to touch the PMIC.
- **The question gets the PMIC wrong.** The Core2 **v1.3** has an **AXP192**, not an AXP2101. Only the Core2 **v1.1** has the AXP2101. M5GFX reads the PMIC's ID register and picks the right driver for either chip, so nothing in our code depends on which one is fitted.
- **Minimum versions:** M5GFX >= 0.2.27 is required for the ILI9342E panel, according to M5Stack. **Recommended:** pin `m5stack/M5Unified@^0.3.1` (it pulls in M5GFX >= 0.3.1), because of later fixes for the Core2's ILI9342E (detection in 0.2.30, blank screen after reset in 0.3.1).
- **Board:** `board = m5stack-core2` (ESP32-D0WDQ6-V3, 16 MB flash, 8 MB PSRAM). Use `default_16MB.csv` and **drop** the C3-only flags.
- **The GC9A01:: seam maps almost one-to-one** onto `M5.Display` (`setWindow`, `pushPixels`, `pushPixelsDMA`/`writePixelsDMA`, `waitDMA`, `fillRect`, `fillScreen`, `drawPixel`, `setBrightness(0-255)`). The firmware's big-endian RGB565 buffers go to the panel unconverted when the swap flag is `false` (the default).
- **USB:** CH9102 USB-serial chip. Install the WCH/M5Stack CH9102 VCP driver on Windows. Upload at 921600 baud (M5Stack's own example uses this), with 460800 (the PlatformIO board default) as the fallback.

## Facts

### Hardware (Core2 v1.3, SKU K010-V13)

Source: [docs.m5stack.com/en/core/Core2_v1.3](https://docs.m5stack.com/en/core/Core2_v1.3)

| Item | Value |
|---|---|
| SoC | ESP32-D0WDQ6-V3, dual-core LX6 @ 240 MHz |
| Flash / PSRAM | 16 MB / 8 MB |
| PMU | **AXP192** (product comparison: v1.3 = AXP192, v1.1 = AXP2101, original Core2 = AXP192) |
| IMU | BMI270 (v1.1 and the original Core2 have an MPU6886). Out of scope. |
| LCD | 2.0" 320x240, **ILI9342C or ILI9342E**. The changelog entry dated 2026-08-07 reads "LCD driver changed from ILI9342C to ILI9342E, M5GFX library version >= 0.2.27 is required". |
| USB-TTL | CH9102 |
| LCD pins | SCK G18, MOSI G23, MISO G38, CS G5, DC G15; RST = AXP192 GPIO4; BL = AXP192 DC3; PWR = AXP192 LDO2 |

The SPI bus is shared with the microSD slot (SD CS = G4). The PMIC, the touch controller and the RTC sit on the internal I2C bus, G21 (SDA) / G22 (SCL), at address 0x34 for the PMIC. Sources: [M5GFX board data](https://github.com/m5stack/M5GFX/blob/master/src/board_detect/m5/generated/esp32_d0wdq6_board_data.hpp), and `axp_i2c_*` in [M5GFX.cpp](https://github.com/m5stack/M5GFX/blob/master/src/M5GFX.cpp).

### How M5GFX brings up the Core2 display

The source is [`src/board_detect/m5/`](https://github.com/m5stack/M5GFX/tree/master/src/board_detect/m5) and [`src/M5GFX.cpp`](https://github.com/m5stack/M5GFX/blob/master/src/M5GFX.cpp).

- **PMIC variant detection.** `core_pmic_variants` in `esp32_d0wdq6.inl` reads register 0x03 at I2C address 0x34. The value 0x03 means AXP192 and 0x4A means AXP2101. An AXP2101 sets the `new_pmic` option.
- **AXP192 power-up sequence** (`pmic_ops::power192` in `pmic_ops.hpp`):
  - sets LDO2 to 3.3 V (reg 0x28, high nibble) and enables it (reg 0x12 bit2). LDO2 powers the LCD and the SD card.
  - sets up GPIO4 (regs 0x95/0x94/0x96) and drives it high to release the LCD reset.
- **M5Unified also sets up the Core2 rails** in `Power_Class::begin()` ([Power_Class.inl](https://github.com/m5stack/M5Unified/blob/master/src/utility/Power_Class.inl)): `Axp192.setLDO2(3300)` ("LCD + SD peripheral power supply"), vibration motor (LDO3) off, speaker amp (GPIO2) off, power LED off, charge current 390 mA.
- **AXP2101 (Core2 v1.1) path, for reference:** `power2101` enables ALDO4, DCDC1 and DCDC3. The LCD reset is ALDO2 (reg 0x90 bit1). The backlight is BLDO1 (`Light_M5StackCore2_AXP2101`). This is all selected automatically.
- **Panel class:**
  - `construct_core2()` builds `Panel_M5StackCore2` (ILI9342) or `Panel_M5StackCore2E` (ILI9342E), depending on the panel ID read on the bus.
  - The panel is configured with `pin_cs = 5` and `invert = true`, and its reset is done through the PMIC (`rst_control` writes the PMIC register).
  - Native size is 320x240 (`Panel_ILI9342.hpp`).
- **SPI bus:** `bus_core2 = spi_bus(SPI3_HOST).with_freq(40000000, 16000000)`, so 40 MHz write and 16 MHz read, on VSPI with DMA channel 1 (`esp32_d0wdq6_construct.inl`).
- **Rotation:** since M5GFX/M5Unified **0.3.0**, rotation 0 is the upright landscape orientation on the Core2. It used to be 1, and absolute `setRotation(n)` calls shifted by one. See the [M5GFX 0.3.0 release notes](https://github.com/m5stack/M5GFX/releases/tag/0.3.0).

### Backlight on v1.3 (AXP192 DC3)

`Light_M5StackCore2::setBrightness` in M5GFX.cpp:

```cpp
if (brightness) { brightness = (brightness >> 3) + 72; bitOn(0x34, 0x12, 0x02); } // DC3 enable
else            { bitOff(0x34, 0x12, 0x02); }                                   // DC3 disable
writeRegister8(0x34, 0x27, brightness, 0x80);                                   // DC3 voltage
```

- The AXP192 sets DC3 to 0.7 V + 25 mV x n. Inputs 1-255 therefore map to raw values 72-103, which is about **2.5 V to 3.275 V in 32 steps**. An input of 0 turns DC3 off.
- `M5.Display.setBrightness(uint8_t)` takes the same 0-255 range as `GC9A01::set_backlight()`, so the firmware's value **passes straight through**. `BL_BRIGHTNESS_DIM` = 76 comes out at about 2.73 V.
- The response is not linear: input 1 is already a visibly lit screen (2.5 V), not near-black. Fades get about 32 distinct levels instead of 256.
- Each call is an I2C write on I2C_NUM_1 at 400 kHz, not a PWM duty change. The firmware's fade loops (steps of 3-5 every 15-20 ms) will work. Each step blocks the display task for a short I2C transaction.
- `M5.begin()` saves the brightness, sets it to 0 during init, and restores it afterwards. The default is 127 (`_brightness = 127` in `LGFXBase.hpp`; `begin()` in [M5Unified.hpp](https://github.com/m5stack/M5Unified/blob/master/src/M5Unified.hpp)).

### M5GFX API that matches the GC9A01:: seam

Signatures come from [`src/lgfx/v1/LGFXBase.hpp`](https://github.com/m5stack/M5GFX/blob/master/src/lgfx/v1/LGFXBase.hpp). `M5.Display` is an `M5GFX`, which derives from `LGFX_Device` and `LovyanGFX`.

| GC9A01:: | M5.Display |
|---|---|
| `init()` / `reset()` | done by `M5.begin()`, which runs board detection, power, LCD reset and the init sequence; `reset()` becomes a no-op |
| `set_window(x0,y0,x1,y1)` (inclusive) | `setWindow(xs, ys, xe, ye)`: also inclusive end coordinates, passed straight to `_panel->setWindow`. Must be inside `startWrite()`/`endWrite()`. The alternative `setAddrWindow(x,y,w,h)` takes a width and height. |
| `push_pixels(data, count)` | `pushPixels(const uint16_t* data, int32_t len, bool swap)` (wraps `startWrite` + `writePixels` + `endWrite`) |
| `push_pixels_dma(data, count)` | `pushPixelsDMA(const uint16_t*, int32_t, bool swap)`, or `writePixelsDMA(...)` inside a held `startWrite()` so the transfer stays asynchronous |
| `wait_dma()` | `waitDMA()` (and `dmaBusy()`) |
| `fill_rect` / `fill_screen` / `draw_pixel` | `fillRect(x,y,w,h,color)`, `fillScreen(color)`, `drawPixel(x,y,color)` |
| `set_backlight(0-255)` | `setBrightness(uint8_t)` |
| (transaction) | `startWrite(bool transaction = true)` / `endWrite()`: these nest and are reference counted |

- **Byte order.** `create_pc_fast(const uint16_t* data, bool swap)` treats the buffer as `swap565_t` when `swap == false`. `swap565_t` is RGB565 with the high byte first in memory, which is the panel's wire format, so the data is copied with no conversion. Passing `true` treats it as little-endian `rgb565_t` and swaps each pixel.
  - The firmware's buffers are documented as "big-endian byte order (MSB first)", so it should call `pushPixels(data, len, false)`. The `_swapBytes` default is `false`, so `setSwapBytes(true)` must not be set anywhere.
  - Colors passed to `fillRect`/`fillScreen`/`drawPixel` as a plain `uint16_t` are taken as native RGB565 values. The `COLOR_*` macros in config.h look native (for example `0x3E08` "bright green"), but check this on hardware, especially for the C3 driver's `fill_rect` path.
- **DMA and memory location.** `Bus_SPI.inl` contains `if (!heap_capable_dma(data)) { writeBytes(data, length, dc, false); return; }`. On the classic ESP32, a source in flash (PROGMEM/const) or in PSRAM therefore falls back to a blocking CPU write instead of failing. This is correct but synchronous, and only internal-RAM buffers get a true asynchronous DMA transfer.

### PlatformIO board and toolchain

- **Board** `m5stack-core2` ([platformio/platform-espressif32 boards/m5stack-core2.json](https://github.com/platformio/platform-espressif32/blob/develop/boards/m5stack-core2.json)): `extra_flags: -DARDUINO_M5STACK_Core2 -DBOARD_HAS_PSRAM`, f_cpu 240 MHz, flash 40 MHz DIO, 16 MB, `partitions: default_16MB.csv`, upload speed 460800. The pioarduino fork has the same definition.
- `ARDUINO_M5STACK_Core2` tells M5GFX/M5Unified to treat the Core2 as the most likely board during detection (`hint_board` in M5GFX.cpp, `_default_fallback_board` in M5Unified).
- **`default_16MB.csv`** ([arduino-esp32 tools/partitions](https://github.com/espressif/arduino-esp32/blob/master/tools/partitions/default_16MB.csv)) has two 6.25 MB OTA app slots, 3.4 MB SPIFFS and the NVS used by `Preferences`. The current `huge_app.csv` is laid out for a 4 MB chip (3 MB app) and would leave 12 MB unused.
- **M5Stack's own PlatformIO example** on the product page:
  ```
  platform = espressif32@6.12.0
  board = m5stack-core2
  upload_speed = 921600
  board_build.partitions = default_16MB.csv
  build_flags = -DBOARD_HAS_PSRAM
  lib_deps = M5Unified
  ```
- **Arduino core compatibility.** The library CIs build the classic ESP32 against arduino-esp32 2.0.17 (in [M5GFX ArduinoBuild.yml](https://github.com/m5stack/M5GFX/blob/master/.github/workflows/ArduinoBuild.yml)) and against 3.0.7, 3.2.1, 3.3.13 and 4.0.0 (in [M5Unified ArduinoBuild.yml](https://github.com/m5stack/M5Unified/blob/master/.github/workflows/ArduinoBuild.yml)), plus M5Stack's own board package 3.2.5. Any current PlatformIO `espressif32` release works:
  - 6.12.0: Arduino 2.0.17
  - [8.0.0](https://github.com/platformio/platform-espressif32/releases/tag/v8.0.0): Arduino 3.3.12
  - [9.0.0](https://github.com/platformio/platform-espressif32/releases/tag/v9.0.0): Arduino 4.0.0
- **Library versions:** M5Unified 0.3.1 declares `"M5GFX": ">=0.3.1"` ([library.json](https://github.com/m5stack/M5Unified/blob/master/library.json)). Both were released 2026-11-29. Release notes that bear on the Core2:
  - M5GFX [0.2.27](https://github.com/m5stack/M5GFX/releases/tag/0.2.27): adds ILI9342E support.
  - M5GFX [0.2.30](https://github.com/m5stack/M5GFX/releases/tag/0.2.30): identifies C vs E at detection time.
  - M5GFX [0.2.31](https://github.com/m5stack/M5GFX/releases/tag/0.2.31) and M5Unified [0.2.24](https://github.com/m5stack/M5Unified/releases/tag/0.2.24): fix a weak-USB power-off, but only on the AXP2101 / v1.1.
  - M5GFX [0.3.1](https://github.com/m5stack/M5GFX/releases/tag/0.3.1): fixes "Core2 / Tough: after a reset while the screen was on, the screen could stay blank ... on some ILI9342E panels".

### USB / flashing on Windows

- The USB-serial chip is a CH9102. The Windows driver is at [CH9102_VCP_SER_Windows.exe](https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/drivers/CH9102_VCP_SER_Windows.exe), linked from the product page. If you see "Failed to write to target RAM", reinstall the driver or try another cable or port.
- This is a classic ESP32 with no native USB, so `Serial` is UART0 through the CH9102. The C3 flags `ARDUINO_USB_MODE` / `ARDUINO_USB_CDC_ON_BOOT` do not apply.

## Recommendations

1. Add a second env next to `esp32-super-mini`. Do not modify the existing env.
   ```ini
   [env:m5stack-core2]
   platform = espressif32 @ 8.0.0      ; pin a version (Arduino 3.3.12); 6.12.0 / 9.0.0 also supported by M5
   board = m5stack-core2               ; defines ARDUINO_M5STACK_Core2 and BOARD_HAS_PSRAM
   framework = arduino
   upload_speed = 921600               ; fall back to 460800 if the CH9102 link is flaky
   monitor_speed = 115200
   board_build.partitions = default_16MB.csv
   build_flags =
       -DCORE_DEBUG_LEVEL=3
       -DCLAWDIO_BOARD_CORE2           ; selects the M5GFX-backed display backend
       -Os
       -Wall
   lib_deps =
       bblanchon/ArduinoJson@^7.0.0
       m5stack/M5Unified@^0.3.1        ; pulls in M5GFX >= 0.3.1
   ```
   - Do **not** copy `-DBOARD_HAS_PSRAM=0`. Arduino tests that flag with `#ifdef`, so `=0` still counts as defined, and it would clash with the board's own define.
   - Do not copy the two `ARDUINO_USB_*` flags or `board_build.mcu`/`f_cpu`.
   - Check the platform pin against whatever the C3 env resolves to today. It is unpinned, so it moves with the installed platform.
2. Call `M5.begin(cfg)` once in `setup()`, before any FreeRTOS task starts.
   - Set `cfg.internal_imu = cfg.internal_mic = cfg.internal_spk = false` to stay in scope. `clear_display` and `output_power` can keep their defaults.
   - After that, call only `M5.Display` methods.
3. Implement the seam as a backend selected at compile time, behind the same `GC9A01::` functions or a renamed `Display::` namespace:
   - `set_window`: call `startWrite()` once, then `setWindow`.
   - `push_pixels`: `writePixels(data, n, false)`.
   - `push_pixels_dma`: `writePixelsDMA(data, n, false)`.
   - `wait_dma`: `waitDMA()`.
   - `set_backlight`: `setBrightness(v)`.
   - End the frame with `endWrite()`.
4. Draw the 240x240 round UI in a centered window, x offset 40 on the 320x240 landscape panel at rotation 0 (M5GFX >= 0.3.0). Clear the side bands once.
5. Keep every `M5.Display` call in the display task. LovyanGFX has no locking, so a single owner is required.

## Conflicts with the existing firmware

- **WiFi / WebServer / DNSServer / Preferences:** no conflict found. These are standard arduino-esp32 libraries, and `Preferences` uses the `nvs` partition that `default_16MB.csv` provides. M5Unified does not use WiFi.
  - M5GFX auto-detect caches the detected board in NVS, under namespace `M5GFX` and key `AUTODETECT` (`nvs_open(LIBRARY_NAME, ...)` in M5GFX.cpp).
  - Our firmware uses the namespaces `wifi` and `prefs`, so the two do not collide.
  - Building with `-DBOARD_ID=<board_M5StackCore2>` (M5Unified 0.3.x `fixed_board`) would skip probing and the NVS hint. This is optional.
- **FreeRTOS tasks with `tskNO_AFFINITY`:** fine on the dual-core ESP32, and no core assumption was found in the libraries. The constraint is single ownership of the display (Recommendation 5).
- **Pins:**
  - The firmware's C3 pin map (`pins.h`) does not carry over and must be swapped per board.
  - On the Core2, G18/G23/G38/G5/G15 (LCD) and G21/G22 (internal I2C) are taken.
  - The Arduino `Wire` defaults to G32/G33 (Port A, from [variants/m5stack_core2/pins_arduino.h](https://github.com/espressif/arduino-esp32/blob/master/variants/m5stack_core2/pins_arduino.h)), and the firmware uses no I2C of its own.

## Open risks

- **Wrong board revision assumed.** Any plan or code that pokes AXP2101 registers directly would be wrong on v1.3, which has an AXP192. Leaving all PMIC handling to M5GFX/M5Unified avoids this.
- **ILI9342C vs ILI9342E.** Units shipped from about 2026-08 have the E panel. An M5GFX older than 0.2.27 shows nothing, and anything before 0.3.1 can blank after a reset. Pin `^0.3.1`.
- **PSRAM and DMA.**
  - With `BOARD_HAS_PSRAM`, arduino-esp32 may place large `malloc` blocks (bigger than about 4 KB) in PSRAM.
  - The classic ESP32's SPI DMA cannot read PSRAM, so M5GFX quietly falls back to blocking CPU writes (the `heap_capable_dma` check above).
  - If frame or sprite buffers are allocated dynamically and must stay asynchronous, allocate them with `heap_caps_malloc(..., MALLOC_CAP_DMA)` or keep them static.
  - The logo is pushed from PROGMEM, so it is always CPU-written. That is fine.
- **Backlight resolution.** Only 32 voltage steps, with a floor of about 2.5 V, so fades may look stepped and "dim" is not as dark as on PWM. Tune `BL_BRIGHTNESS_DIM` on hardware.
- **Rotation numbering changed in 0.3.0.** Example code written for M5GFX 0.2.x uses `setRotation(1)` for landscape. On 0.3.x that is `setRotation(0)`.
- **Not verified on hardware.** Everything here comes from source and docs. The C3 env's unpinned platform may also behave differently from the pinned Core2 env.

## Sources

- M5Stack Core2 v1.3 product page: https://docs.m5stack.com/en/core/Core2_v1.3
- M5GFX source (0.3.1, `504242a`): https://github.com/m5stack/M5GFX
  - `src/M5GFX.cpp` (panel and light classes, AXP I2C constants)
  - `src/board_detect/m5/esp32_d0wdq6.inl`, `esp32_d0wdq6_construct.inl`, `pmic_ops.hpp`, `generated/esp32_d0wdq6_board_data.hpp`
  - `src/lgfx/v1/LGFXBase.hpp` (API, swap handling), `src/lgfx/v1/platforms/esp32/Bus_SPI.inl` (DMA fallback), `src/lgfx/v1/panel/Panel_ILI9342.hpp`
  - Releases: https://github.com/m5stack/M5GFX/releases (0.2.27, 0.2.30, 0.2.31, 0.3.0, 0.3.1)
- M5Unified source (0.3.1, `fb20bf9`): https://github.com/m5stack/M5Unified
  - `src/M5Unified.hpp` (`config_t`, `begin`), `src/utility/Power_Class.inl` (Core2 AXP192/AXP2101 setup), `library.json`
  - Releases: https://github.com/m5stack/M5Unified/releases (0.2.24, 0.3.0, 0.3.1)
- PlatformIO board: https://github.com/platformio/platform-espressif32/blob/develop/boards/m5stack-core2.json (and https://github.com/pioarduino/platform-espressif32/blob/main/boards/m5stack-core2.json)
- PlatformIO platform releases: https://github.com/platformio/platform-espressif32/releases
- arduino-esp32 partitions and variant: https://github.com/espressif/arduino-esp32/tree/master/tools/partitions, https://github.com/espressif/arduino-esp32/blob/master/variants/m5stack_core2/pins_arduino.h
