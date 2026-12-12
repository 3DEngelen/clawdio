# Research: can both boards be integration-tested in an emulator?

Ticket: [#3](https://github.com/3DEngelen/clawdio/issues/3) (parent map #1, blocks #9).
Date: 2026-12-12. Researched against primary sources: Wokwi docs and repos, Espressif docs and repos, LovyanGFX/M5GFX repos, PlatformIO docs. Every claim cites its source; anything marked **unverified** has no first-party source and needs a spike before anyone relies on it.

## TL;DR

| Option | ESP32-C3 + GC9A01 (current) | ESP32 + ILI9342C (Core2) | Network/daemon | CI cost |
|---|---|---|---|---|
| **Wokwi** (wokwi-cli + GitHub Action) | **Viable.** C3 SuperMini board exists. No built-in GC9A01 part, so you need a community custom chip (unlicensed, 0 stars) or one you write yourself. | **Partly viable.** No Core2 board. The `ili9342c` display model exists, but only inside built-in boards (CoreS3, S3-BOX). The AXP2101 PMIC is not simulated. | Outgoing internet only in CI (public gateway). Reaching a host daemon needs the **paid** Private Gateway (VS Code, local). UDP broadcast discovery is undocumented, so assume it fails. | Free: 50 sim-min per 30 days, 5 min per session. Pro: 2000 min. |
| **Espressif QEMU** | Boot and serial smoke test only. No WiFi, no GP SPI, no USB-Serial-JTAG. | Boot and serial smoke test only, with the same gaps. | OpenCores Ethernet with user-mode NAT and `hostfwd`. The firmware uses the WiFi API, so this would need a separate network path in the firmware. | Free, self-hosted. |
| **Host-native build** (PlatformIO `native` + fake panel or LovyanGFX/M5GFX `Panel_sdl`) | **Viable** for state machine, layout and rendering logic once there is a seam at `namespace GC9A01`. | **Viable**, and it fits the port: M5GFX ships `Panel_sdl`. | Plain sockets on the host can reach the real or mock daemon directly. | Free, runs on any runner. |
| **Compile-only CI** for both envs | **Viable now**, after fixing the repo layout problem below. | Viable once the Core2 env exists. | n/a | Free. |

**Recommendation for #9:**
1. Add compile-only CI for both envs. It is cheap and catches most regressions, which matters most for the C3 because the user has no C3 hardware.
2. Add Wokwi boot and serial smoke tests for both envs, with a screenshot check on the C3 only if the custom GC9A01 chip proves faithful.
3. Add a host-native test env for the state machine, layout and JSON parsing.
4. Test the daemon path (HTTP + UDP) on the real Core2. Use the Wokwi Private Gateway only if the user buys Hobby or higher.

QEMU adds little beyond what Wokwi already gives.

## 0. A blocker found while checking: the repo does not compile as committed

I compiled `env:esp32-super-mini` in a scratch copy of `HEAD` (76ee482). These are local observations, not cited facts:
- `src/config/secrets.h` is included by `src/api/api_client.cpp` but is not tracked. CI must copy `secrets.example.h` to `secrets.h` (or the firmware must stop requiring it).
- The repo tracks **nested duplicate trees**: `src/src/**` (52 files, including a second `main.cpp`) and `assets/assets/**`. PlatformIO compiles `src/` recursively, so the build fails on `src/src/sprites/sprite_data.cpp: fatal error: ../../assets/generated/sprite_idle.h`. With `src/src` deleted, the build **succeeds**: RAM 42.9% (140,484 B), Flash 82.0% (2,579,718 of 3,145,728 B on `huge_app.csv`).
- Any CI recipe below assumes these are fixed. That belongs in its own ticket, not in this research.

## 1. Wokwi

### 1.1 Chip and board support
- Wokwi simulates ESP32, ESP32-C3, S2, S3, C6 and others. GPIO, UART, **SPI**, **DMA**, LEDC, timers, RNG and **WiFi** are simulated. "USB Serial + JTAG: Serial supported, JTAG not" on the C3. I2C is master-only. Bluetooth is not implemented. Source: https://docs.wokwi.com/guides/esp32
- Board definitions in `wokwi/wokwi-boards` include `aitewinrobot-esp32c3-supermini` (mcu `esp32-c3`, "A common ESP32 dev board by AITEWIN ROBOT"), plus `esp32-c3-devkitm-1`, `xiao-esp32-c3` and `m5stack-core-s3`. There is **no Core2 / Core (classic ESP32) M5Stack board**. Source: https://github.com/wokwi/wokwi-boards/tree/main/boards and https://raw.githubusercontent.com/wokwi/wokwi-boards/main/boards/aitewinrobot-esp32c3-supermini/board.json
- The official hardware list has display parts ILI9341 (with and without touch), SSD1306, SH1107, Nokia 5110, e-paper and others. It has **no GC9A01, ST7789 or ILI9342 standalone part**. Source: https://docs.wokwi.com/getting-started/supported-hardware
- `wokwi-ili9341` is a 240x320 part. RST and backlight pins are "not available in simulation". Orientation is set with `flipHorizontal`, `flipVertical` and `swapXY`. Source: https://docs.wokwi.com/parts/wokwi-ili9341
- **An ILI9342C model exists but only as an embedded board display.** `m5stack-core-s3/board.json` declares `"chip": "ili9342c"` at 320x240 with an `ft6336` touch panel, wired to GPIO37/36/3/35. `esp32-s3-box` and `esp32-s3-box-3` use it too. That board.json declares no AXP2101, AW9523 or other I2C devices. Sources: https://raw.githubusercontent.com/wokwi/wokwi-boards/main/boards/m5stack-core-s3/board.json and the GitHub code search `ili9342c owner:wokwi`.
- Custom boards (`wokwi-custom-board` with your own board.json) are documented only for loading **in the browser editor** ("Load custom board file..."). Loading a local board.json from wokwi-cli or VS Code is **unverified**. Source: https://github.com/wokwi/wokwi-boards#testing-a-custom-board

### 1.2 GC9A01 on Wokwi
- There is no built-in part (see above). The Custom Chips API (beta) has a Framebuffer API for building display chips, and the CLI can screenshot a chip framebuffer with `take-screenshot` / `--screenshot-part`. Sources: https://docs.wokwi.com/chips-api/framebuffer and https://docs.wokwi.com/chips-api/getting-started
- Chips load through `[[chip]] name=… binary='chips/x.chip.wasm'` in `wokwi.toml`, with a matching `.chip.json`. `wokwi-cli chip compile` builds C to WASM. Sources: https://docs.wokwi.com/vscode/project-config and https://github.com/wokwi/wokwi-cli#custom-chip-compilation
- Wokwi's own skill doc says a custom chip with a `display` "covers community display chips (ST7789, GC9A01, …)". Source: https://github.com/wokwi/skills/blob/main/skills/test-lvgl-ui/SKILL.md
- One community chip exists: https://github.com/pglewis/wokwi-gc9a01 ("Release payloads for the GC9A01 display … used by the online Wokwi LCDKit demo"). **It has no license (`license: null`), 0 stars, and is derived from Wokwi projects that "state no license".** Treat it as a reference only, or write our own chip of roughly 200 lines of C (CASET/RASET/RAMWR/MADCTL into the framebuffer).
- **Risk:** Clawdio's driver (`src/display/gc9a01.cpp`, `SPIClass(FSPI)`, blocking writes) sends the full vendor init sequence, including undocumented registers. A custom chip only has to accept and ignore those, but how faithfully the chip handles MADCTL and colour order decides whether screenshots mean anything.

### 1.3 Core2 on Wokwi: what is and isn't possible
- You can build a classic-ESP32 board (`esp32-devkit-c-v4`) with a standalone `wokwi-ili9341` wired to Core2 SPI pins, using `swapXY` for 320x240. The model is ILI9341, not ILI9342C, so default orientation and MADCTL behaviour differ, and the RST and backlight pins do nothing.
- The AXP2101 is not simulated, and the I2C bus would have no device on it. Firmware that probes the PMIC (M5Unified autodetect) would see a missing device, so board autodetection would fail. A sim env therefore needs a **compile-time board override**, for example forcing an explicit LovyanGFX `Panel_ILI9342` config and skipping PMIC init. **Unverified:** M5Unified's behaviour with no PMIC was not tested.
- Built-in boards with the real `ili9342c` model are ESP32-S3 (CoreS3, S3-BOX). They would need an ESP32-S3 build env, which is a different chip from the Core2. That is only useful for UI layout screenshots at 320x240.
- Conclusion: Wokwi can do boot, serial and WiFi smoke tests for the Core2 firmware. A pixel-faithful Core2 screenshot test is not available off the shelf.

### 1.4 WiFi and reaching a daemon
- The simulator provides an open AP, **`Wokwi-GUEST`**, on channel 6. The device gets **10.10.0.2** (public gateway) or **10.13.37.2** (private gateway). TCP and UDP are supported, ICMP/ping is not. Source: https://docs.wokwi.com/guides/esp32-wifi
- **Public gateway** (the default): outgoing connections only, "cannot reach your local network", and traffic is monitored. **Private gateway**: runs on your machine, allows incoming connections, and reaches host services at **`host.wokwi.internal`** (e.g. `http://host.wokwi.internal:1234/`). "The Private Gateway is only available for paying users." Same source.
- The gateway is open source (MIT). It supports `--forward 8080:10.13.37.2:80` and `--forward udp:8888:10.13.37.2:1234`, plus a bridge mode (Linux with root, or Windows with a TAP driver) that puts the device on your LAN. Source: https://github.com/wokwi/wokwigw
- VS Code bundles the private gateway, and `wokwi.toml` supports `[[net.forward]] from="localhost:8180" to="target:80"`. Source: https://docs.wokwi.com/vscode/project-config
- **UDP broadcast** (`255.255.255.255:52944`, which `ApiClient::discover_server()` uses) is not mentioned anywhere in Wokwi or wokwigw docs. In NAT mode the device sits alone on 10.13.37.0/24, so assume the broadcast never reaches the host daemon. Bridge mode might deliver it (**unverified**).
- **Firmware implication:** today discovery is mandatory. `API_ENDPOINT` from `secrets.h` is only logged, not used as a fallback (`src/api/api_client.cpp`). An emulator test of the daemon path therefore needs a small test hook, such as a build flag that seeds the endpoint `http://host.wokwi.internal:52943/api/status` and skips discovery.
- **WiFi credentials:** the firmware reads the SSID from NVS (`Preferences "wifi"`). On a blank flash it starts the `ClawdIO-Setup` SoftAP portal. SoftAP support in Wokwi is not documented, and there would be no simulated client to drive the portal anyway. A test build flag that seeds `Wokwi-GUEST` is needed.
- **CI:** wokwi-cli's README documents no gateway option, so CI runs on the public gateway. A daemon on the GitHub runner is **unreachable** from the sim, short of exposing it publicly (a tunnel), which is not recommended. Source: https://github.com/wokwi/wokwi-cli

### 1.5 CLI, GitHub Action, scenarios, cost
- `wokwi-cli [dir]` reads `wokwi.toml` and needs `WOKWI_CLI_TOKEN` (a `wok_…` token from https://wokwi.com/dashboard/ci). Options include `--timeout` (simulated ms, default 30000), `--expect-text`, `--fail-text`, `--scenario`, `--serial-log-file`, `--screenshot-part`, `--screenshot-time`, plus `--coverage-file` and `--heap-min-free` (ESP-IDF). The CLI is MIT-licensed. Sources: https://docs.wokwi.com/wokwi-ci/cli-usage and https://github.com/wokwi/wokwi-cli
- `wokwi.toml` uses `firmware = '.pio/build/<env>/firmware.bin'` and `elf = '.pio/build/<env>/firmware.elf'`. A plain app `.bin` gets Wokwi's default bootloader and partition table and 4 MB flash. **For a custom partition table you must load a full merged image.** Source: https://docs.wokwi.com/vscode/project-config. Clawdio uses `huge_app.csv` with a 2.58 MB app, so the CI step must run `esptool.py merge_bin` (bootloader + partitions + app).
- Scenario YAML steps: `wait-serial`, `write-serial`, `delay`, `expect-pin`, `set-control`, `take-screenshot` (`part-id`, `save-to`, `compare-with`), and `touch`. Source: https://docs.wokwi.com/wokwi-ci/automation-scenarios. Screenshot comparison is pixel-exact. It exits 1 on mismatch and 42 on timeout. Source: https://github.com/wokwi/skills/blob/main/skills/test-lvgl-ui/SKILL.md
- GitHub Action `wokwi/wokwi-ci-action@v1` takes inputs `token`, `path`, `timeout` (default 10000), `expect_text`, `fail_text`, `scenario`, `serial_log_file` and `args`. Source: https://github.com/wokwi/wokwi-ci-action
- **Cost:** CI simulation minutes per rolling 30 days are Free 50, Hobby 200, Hobby+ 500, Pro 2000. Maximum session length is 5 min on Free and Hobby. Source: https://docs.wokwi.com/wokwi-ci/getting-started. Plans are Community €0, Hobby €7/mo, Hobby+ €12/mo (lists "VS Code integration"), Pro €25/seat/mo. The private IoT gateway comes with Hobby and above. Source: https://wokwi.com/pricing. The VS Code extension needs "Wokwi: Request a new License". Source: https://docs.wokwi.com/vscode/getting-started. Exact free-tier VS Code terms are **unverified**.
- **Budget:** 50 free minutes covers about 25 runs per month of two 60-simulated-second boot tests. Restrict it to `main` pushes or manual dispatch, not every PR push.
- Espressif's own arduino-esp32 runtime tests use Wokwi (`-W`, needs `WOKWI_CLI_TOKEN`) and QEMU (`-Q`), warning "Not all tests are supported by Wokwi and QEMU." Source: https://docs.espressif.com/projects/arduino-esp32/en/latest/contributing.html

## 2. Espressif QEMU fork
- Targets: ESP32, ESP32-S3 and ESP32-C3. Supported: UART, **OpenCores Ethernet** ("not a real hardware peripheral, it is used to have networking in emulated targets"), and a virtual **RGB framebuffer** (for GUI testing). **Wi-Fi is not supported.** Bluetooth, USB, RMT, **GP SPI**, I2C, I2S and the GPIO matrix/IOMUX are all unsupported. "Espressif does not provide support for QEMU." Source: https://github.com/espressif/esp-toolchain-docs/blob/main/qemu/README.md
- On the C3: you need a merged flash image (`esptool.py --chip esp32c3 merge_bin --fill-flash-size 4MB`), then run `qemu-system-riscv32 -nographic -icount 3 -machine esp32c3 -drive file=flash_image.bin,if=mtd,format=raw`. Networking uses `-nic user,model=open_eth[,hostfwd=tcp:127.0.0.1:H-:G]`, TCP/UDP behind NAT. The app must enable `CONFIG_ETH_USE_OPENETH` / `esp_eth_mac_new_openeth`. Source: https://github.com/espressif/esp-toolchain-docs/blob/main/qemu/esp32c3/README.md
- arduino-esp32 docs: "QEMU is only supported for ESP32 and ESP32-C3 targets." Source: https://docs.espressif.com/projects/arduino-esp32/en/latest/contributing.html
- **What this means for Clawdio:**
  - The GC9A01 and ILI9342C drivers use GP SPI, which is unemulated. Draw calls do nothing at best and hang waiting on SPI status bits at worst (**unverified** which).
  - WiFi does not exist, so the WiFi task never connects.
  - On the C3, `ARDUINO_USB_CDC_ON_BOOT=1` sends `Serial` to USB-Serial-JTAG, which is not emulated. A sim env would need CDC off to see logs on UART0.
  - `DBG_INIT` does `while(!Serial)`, which must not block.
  - Net result: QEMU gives at most a "boots and starts tasks" serial check, and Wokwi already does that with fewer caveats. **Not recommended.**

## 3. Host-native build (no emulator)
- PlatformIO `platform = native` builds with the host GCC (MSYS2 on Windows, `build-essential` on Linux) and runs programs with `pio run -t exec`. Source: https://docs.piolabs.com/hardware/platforms/native. There is no Arduino framework on native, so FreeRTOS, WiFi and SPI calls need shims.
- LovyanGFX has a `PlatformIO_SDL` example with `[env:native] platform = native … -lSDL2`, plus `CMake_SDL`, `CMake_FrameBuffer` and `CMake_WASM` host examples. Source: https://github.com/lovyan03/LovyanGFX/tree/master/examples_for_PC and https://raw.githubusercontent.com/lovyan03/LovyanGFX/master/examples_for_PC/PlatformIO_SDL/platformio.ini
- M5GFX ships `src/lgfx/v1/platforms/sdl/Panel_sdl.hpp` and `examples/PlatformIO_SDL` (with `-DM5GFX_SHOW_FRAME` to draw the device bezel). Source: https://github.com/m5stack/M5GFX/tree/master/examples/PlatformIO_SDL. If the Core2 port adopts M5GFX/LovyanGFX, the same rendering code runs in an SDL window on the PC.
- **Seam for Clawdio today:** every pixel goes through `namespace GC9A01 { init, set_window, push_pixels[_dma], fill_rect, fill_screen, draw_pixel, … }` (`src/display/gc9a01.h`), called from `display_engine`, `gauge_renderer`, `icons` and `text_renderer`. A host fake implementing that interface over a `uint16_t[W*H]` buffer, which then dumps to PNG, gives deterministic **screenshot tests for both 240x240 round and 320x240 layouts in CI with no token and no cost**. State machine and JSON parsing (`api_client.cpp` field mapping) can be unit-tested with `pio test -e native` once the parsing is split from `HTTPClient`.
- Limits: this doesn't exercise real timing, FreeRTOS scheduling, the SPI driver, WiFi or NVS. It's a logic and rendering test, not an integration test.

## 4. Mock daemon
- The real daemon serves Flask `GET /api/status` on port **52943** (`daemon/server.py: start_server(port=52943)`) and answers UDP `CLAWDIO_DISCOVER` on **52944** with `CLAWDIO_HERE:<http_port>` (`daemon/discovery.py`). The firmware reads the JSON keys `s, sr, w, wr, pi, ok, st, act, src` (`src/api/api_client.cpp`).
- A mock is about 40 lines of Python's stdlib (`http.server` plus a `socket` UDP responder) that serves scripted fixtures (idle, busy, low tokens, `ok:false`, HTTP 500) chosen by a query or a counter. It's good for the real Core2 on the LAN, the Wokwi private gateway (`host.wokwi.internal:52943`) and host-native tests.
- How each target reaches it:
  - **Real Core2:** UDP broadcast works on a normal LAN.
  - **Wokwi private gateway:** needs the endpoint override hook (§1.4) because broadcast is unverified. The `--forward udp:` option only covers host-to-device traffic.
  - **Wokwi in CI:** unreachable.
  - **QEMU user-net:** the guest can reach the host at QEMU's default gateway address (standard slirp behaviour, not stated in the Espressif doc), but the firmware has no Ethernet path.

## 5. Minimal CI recipe (proposal for #9, not implemented)

```yaml
# .github/workflows/firmware.yml  (sketch)
on: { push: { branches: [main] }, pull_request: {}, workflow_dispatch: {} }
jobs:
  build:
    runs-on: ubuntu-latest
    strategy: { matrix: { env: [esp32-super-mini, m5stack-core2] } }
    steps:
      - uses: actions/checkout@v4
      - uses: actions/setup-python@v5
        with: { python-version: "3.12" }
      - run: pip install platformio
      - run: cp src/config/secrets.example.h src/config/secrets.h   # until secrets.h is optional
      - run: pio run -e ${{ matrix.env }}
      - run: |   # full image, because huge_app.csv is a custom partition table (Wokwi docs)
          B=.pio/build/${{ matrix.env }}
          python -m esptool --chip auto merge_bin -o $B/merged.bin \
            0x0 $B/bootloader.bin 0x8000 $B/partitions.bin 0x10000 $B/firmware.bin
          # (C3 bootloader offset is 0x0; classic ESP32 is 0x1000: set per env)
      - uses: actions/upload-artifact@v4
        with: { name: fw-${{ matrix.env }}, path: .pio/build/${{ matrix.env }}/*.bin }
  wokwi-smoke:            # only on main / manual, to stay within the 50 free minutes
    if: github.event_name != 'pull_request'
    needs: build
    runs-on: ubuntu-latest
    strategy: { matrix: { env: [esp32-super-mini, m5stack-core2] } }
    steps:
      - uses: actions/checkout@v4
      - uses: actions/download-artifact@v4
        with: { name: fw-${{ matrix.env }}, path: .pio/build/${{ matrix.env }} }
      - uses: wokwi/wokwi-ci-action@v1
        with:
          token: ${{ secrets.WOKWI_CLI_TOKEN }}
          path: test/wokwi/${{ matrix.env }}      # wokwi.toml + diagram.json per board
          timeout: 60000
          expect_text: "=== Boot complete ==="  # existing LOG_MAIN line in src/main.cpp
          fail_text: "Guru Meditation"
          serial_log_file: wokwi-${{ matrix.env }}.log
  native:
    runs-on: ubuntu-latest   # host-native fake-panel + logic tests, free
    steps: [ { uses: actions/checkout@v4 }, { run: pip install platformio && pio test -e native } ]
```

The smoke job's serial assertions can stack via a scenario: `=== Boot complete ===`, then a WiFi-connected line (with a `Wokwi-GUEST` seed flag), then `Discovery timeout.` / `PC OFFLINE`. That last line is the expected result in CI, since there is no daemon. On the C3 env, a `take-screenshot` of the custom GC9A01 chip can be added later.

## 6. Verdict per board

**ESP32-C3 + GC9A01 (no hardware):**
- Compile CI is mandatory.
- Wokwi: boot, serial and WiFi smoke tests are **viable**. Screenshots depend on a custom GC9A01 chip that has to be written or vetted (the community one is unlicensed).
- QEMU: serial boot only, and needs USB-CDC off. Not worth it.
- Host-native fake panel: the best route to regression-check rendering, free and deterministic.

**ESP32 + ILI9342C (Core2):**
- Compile CI.
- Wokwi: boot, serial and WiFi smoke tests are viable on a generic ESP32 board. They need a sim build flag that bypasses AXP2101 and M5Unified autodetect. Display fidelity is limited to a stand-in ILI9341 part.
- Host-native with M5GFX `Panel_sdl` is a natural fit.
- The real device covers PMIC, touch, the real panel and the daemon path.

**Daemon integration (HTTP + UDP discovery):**
- Not testable in Wokwi CI (public gateway, no inbound, broadcast undocumented).
- Locally it works only through the paid Private Gateway, plus a firmware endpoint-override hook.
- Practical answer: test it on the real Core2 against the mock daemon, and unit-test the JSON mapping on the host.

## Open questions / spikes (each under an hour)
1. Does wokwi-cli accept a local custom board.json, which would allow a real Core2 board with the `ili9342c` chip on a classic ESP32? Not documented.
2. Does UDP broadcast from the sim reach the host through wokwigw bridge mode?
3. Does M5Unified boot cleanly with no AXP on I2C, or does a sim build need `M5.begin()` replaced with explicit LovyanGFX config?
4. Is the free tier enough for a Wokwi token for this repo (Community plan + 50 CI min)? Does the user want to pay for Hobby to get the private gateway?
