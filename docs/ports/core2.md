# Port plan: Clawdio on M5Stack Core2 v1.3

Destination: the device boots, joins WiFi (including the `ClawdIO-Setup` portal), discovers the daemon, and shows the animations plus the session (5h) and weekly (7d) usage arcs on the Core2's 320x240 screen.

This plan assembles decisions made in the wayfinder map ([#1](https://github.com/3DEngelen/clawdio/issues/1)). It links to each decision ticket instead of restating it, so read the ticket for the detail and its reasoning. Everything else on the Core2 (touch, speaker, IMU, battery, LED bar) is out of scope for v1, as is a two-account view.

## Approach

Add a Core2 PlatformIO env next to the C3 env (`esp32-super-mini`). Keep the C3 env building so an upstream PR stays realistic. No C3 hardware is available here, so C3 is verified compile-only.

| Area | Decision | Ticket |
|---|---|---|
| Library, board, power | `m5stack/M5GFX@^0.3.1` only (no M5Unified). The backend uses M5GFX board autodetect (verified on the test unit, an AXP2101 board: `board=2`, 320x240). An explicit ILI9342 config with PMIC-ID-based power setup stays as a fallback behind `-DCORE2_EXPLICIT_PANEL=1` (see Core2 power below) instead of using `M5.begin()`/`M5.Display`. New `[env:m5stack-core2]`, `board = m5stack-core2`, `default_16MB.csv`, drop C3-only flags. | [Which library, board config and power setup](https://github.com/3DEngelen/clawdio/issues/2) |
| Layout | Variant B (Split) on the full 320x240: 176 px mascot left, session gauge top-right, reset timer, small weekly gauge below, message line along the bottom. Values are starting points; the arcs are not anti-aliased, so judge small-arc sharpness on the device. | [What does the 320x240 layout look like?](https://github.com/3DEngelen/clawdio/issues/5) |
| Display seam | `GC9A01::` becomes a compile-time `Panel` namespace with two backends picked per env by `build_src_filter`. Per-board `board_layout.h` / `board_pins.h` via `-I`. Spec-driven `GaugeRenderer` (`GaugeSpec`). `Panel::init()` (explicit panel config + PMIC power setup) runs in `setup()` before WiFi starts. | [What crosses the display seam](https://github.com/3DEngelen/clawdio/issues/8) |
| Sprites | Checked-in headers. Core2 set in `assets/generated/core2/` at 176 px, C3 stays at 128 px. `build_sprites.py --board core2\|c3` wrapper. Buffers allocated at runtime (display buffers in internal DMA RAM, RLE decode buffer in PSRAM). | [How are Core2 sprites generated](https://github.com/3DEngelen/clawdio/issues/7) |
| Baseline | Upstream does not build as-is: delete `src/src/` and `assets/assets/`, make `src/config/secrets.h` ignored. Then the C3 builds (flash 82%, RAM 43%). | [Does the upstream C3 firmware build cleanly](https://github.com/3DEngelen/clawdio/issues/4) |
| Emulators | Only partly. Compile-only CI for both envs is the backbone. Host-native fake-panel tests and a Wokwi C3 smoke test are optional follow-ups. The daemon path is tested on the real Core2. | [Can both boards be integration-tested in an emulator?](https://github.com/3DEngelen/clawdio/issues/3) |
| Test and CI | Separate `build-firmware.yml`, two-env matrix, size summary. Core2 on-device checklist (below). | [Test checklist and CI plan](https://github.com/3DEngelen/clawdio/issues/9) |
| Two accounts | v1 is fine as planned, with the two constraints below. | [Does the v1 layout and protocol leave room](https://github.com/3DEngelen/clawdio/issues/6) |

Other settled points: toolchain is the PlatformIO IDE VS Code extension; the daemon needs no change for v1 (protocol unchanged); `CORE_NETWORK` / `CORE_RENDER` stay `tskNO_AFFINITY` on Core2 and task pinning is only revisited if the frame rate misses on the device.

## Ordered steps

Each step is sized for one build session. Steps 1 to 3 touch only the C3 side and stay compile-only verified. Don't grow shared code carelessly: the C3 is at 82% flash.

**0. Dev machine prep.** Put `pio` on PATH (`~\.platformio\penv\Scripts`), install the WCH CH9102 USB driver for the Core2, install a real Python 3 plus Pillow (the Store stub doesn't count) for sprite regeneration. Done when `pio --version` and `python -c "import PIL"` work.

**1. Baseline build fix (upstream PR A).**
- Delete `src/src/` and `assets/assets/`. First check `src/src/config/secrets.h` holds no real credentials.
- Add `src/config/secrets.h` to `.gitignore`; CI copies `secrets.example.h` before building. Note the copy step in CONTRIBUTING.
- Add `.github/workflows/build-firmware.yml` (Ubuntu, PlatformIO cache, push/PR touching `src/`, `platformio.ini`, `assets/`, `daemon/`) with the C3 entry only for now.
- Done when: C3 builds clean in CI at about 82% flash / 43% RAM.

**2. Mechanical seam rename (upstream PR B, commit 1).** `git mv gc9a01.h panel.h`, `gc9a01.cpp panel_gc9a01.cpp`, namespace `GC9A01` to `Panel`, move `pins.h` to `src/boards/c3/board_pins.h`, move C3 layout constants to `src/boards/c3/board_layout.h`, add `-I src/boards/c3` and the `build_src_filter` line to the C3 env. No behaviour change. Done when: C3 compiles with flash/RAM identical to step 1.

**3. Seam refactors (upstream PR B, commit 2).** All still C3-only and compile-only.
- Add `Panel::begin_write/end_write` (no-ops on GC9A01) and wrap the bursts in `gauge_renderer`, `text_renderer`, `icons` and the sprite blit.
- Refactor `gauge_renderer` to `GaugeSpec {cx, cy, r_outer, r_inner, start, sweep}`; split `GAUGE_*` into session and weekly sets; add `LAYOUT_HAS_WEEKLY_ARC`, `WEEKLY_BADGE_Y`, `FOCUS_SPRITE_Y` (replaces hardcoded 56).
- Runtime-allocate sprite buffers with a shared helper (`heap_caps_malloc`, plain `malloc` fallback on C3). `SPRITE_WIDTH/HEIGHT` come from the layout header.
- Fix round-display assumptions: `text_renderer` line buffer and clip bounds, WiFi icon, boot logo centered on the screen center instead of `GAUGE_CENTER_X`.
- Done when: C3 still compiles and the size delta is small and explained.

**4. Core2 sprites.** Add `assets/converter/build_sprites.py --board core2|c3` (frame size table 176 / 128). Generate `assets/generated/core2/`. Add `-I assets/generated[/core2]` to each env and make `sprite_data.cpp` include bare names. Done when: the C3 sprite output is byte-identical to before, and the Core2 set exists (about 4 MB binary).

**5. Core2 backend and first boot.** Add `[env:m5stack-core2]`, `src/boards/core2/`, `display/panel_m5gfx.cpp` (explicit `lgfx::Panel_ILI9342` + `Bus_SPI` on VSPI: SCLK 18, MOSI 23, MISO 38, DC 15, CS 5, 40 MHz, invert on; `reset()` no-op; `swap=false`; DMA from internal RAM). Check `main.cpp` starts the display task, or waits for `Panel::init()`, before WiFi; add a `Board::init()` in `setup()` if not. **Done on device**, boot log in `docs/ports/core2-boot.log`. Done when: on the real device the screen lights, a colour fill and the boot logo show, and serial output is captured.

**6. Core2 layout on device.** Wire the two-arc Split layout from the layout ticket, mascot at 176 px, timer, message line, focus mode. Tune on the device: check small-arc sharpness (the weekly arc is r=30, w=6); if too jagged, try anti-aliasing or M5GFX arc primitives behind `GaugeSpec`. Backlight dimming checked (2026-12-12, see Known risks); fades are steppy but acceptable for v1. Done when: every state animation and both arcs look right in the checklist's visuals group.

**7. Full checklist, CI matrix, docs (upstream PR C).** Run the on-device checklist, paste the results and boot serial log into the PR. Add the `m5stack-core2` matrix entry to `build-firmware.yml`. Update README, `docs/architecture.md` and CONTRIBUTING for the new env, the Windows driver and the sprite wrapper. Done when: both envs build in CI and the checklist is fully ticked.

## Upstream contribution split

Three PRs, in order, each from its own branch off the fork's `main`:

| PR | Steps | Notes |
|---|---|---|
| A: baseline build fix | 1 | Reports only "builds on both envs in CI" (C3 only until PR C adds Core2). Small and easy to merge first. |
| B: board seam | 2, 3 | C3 behaviour unchanged. "Compile-only, not tested on hardware; maintainer please smoke-test" plus the C3 checklist subset. |
| C: Core2 support | 4 to 7 | Board + OS block, checklist results, boot log. Protocol unchanged, daemon untouched. |

If maintainers prefer a single PR, B and C can be combined, but keep the commits separate so the mechanical rename stays reviewable.

## Test checklist (Core2 v1.3, run before each Core2 PR)

Each item has an expected result; paste results into the PR. Capture one serial log of the boot sequence as well.

1. **Boot and WiFi**
   - [ ] Boots with saved credentials and joins the network.
   - [ ] First run opens the `ClawdIO-Setup` portal and accepts credentials.
   - [ ] After failed retries, falls back to the portal.
2. **Daemon**
   - [ ] Discovers the daemon over UDP and shows data.
   - [ ] "PC Not Found" appears when no daemon is running.
   - [ ] Reconnects after a daemon restart.
3. **Visuals**
   - [ ] Every state's animation plays (no tearing, acceptable frame rate).
   - [ ] Session and weekly arcs and colours are right at each threshold.
   - [ ] Reset timer and message line are correct.
4. **Behaviour**
   - [ ] Focus mode.
   - [ ] Sleep and dim.
5. **Power**
   - [ ] Clean boot on USB power.
   - [ ] Clean boot on battery.

For repeatable daemon testing, a mock daemon (about 40 lines of Python: HTTP `/api/status` on 52943, UDP responder on 52944) is described in the [emulator research](https://github.com/3DEngelen/clawdio/blob/research/emulator-testing/research/emulator-testing.md).

## Constraints for a later two-account view (v2, not v1 work)

v1 must not block it. Two rules, both from the [two-account ticket](https://github.com/3DEngelen/clawdio/issues/6):

1. Gauge position and size come from the per-board layout header; `gauge_renderer` never hardcodes the single-account right-column positions.
2. Mascot rect and sprite size come from the layout header, not constants baked into the animation engine.

Protocol, `token_data_t`, `state_machine.cpp` and the single-instance animation statics stay unchanged in v1.

## Known risks

- Nothing has been tested on hardware yet. The M5GFX behaviour is from docs and research.
- The classic ESP32 can't DMA from PSRAM or flash, so display buffers must live in internal RAM. Fallback if internal heap is too tight: move the back buffer to PSRAM at the cost of a memcpy.
- Backlight fades are visibly stepped. Checked on the AXP2101 test unit (2026-12-12): M5GFX drives BLDO1 from 2.5 to 3.3 V in 0.1 V steps, so there are only **9 levels** plus off (255 = 3.3 V, `BL_BRIGHTNESS_DIM` 76 = 2.7 V, 1 to 10 = 2.5 V, 0 = rail off). Each level looks distinct and 76 is a clear dim; fades look somewhat steppy. An AXP192 board (DCDC3, 25 mV steps) should have about 32 levels.
- Arcs are not anti-aliased and the weekly arc is small. Judge on the device.
- Every display call must come from a single task.

## Core2 power and display setup (found on the device)

The test unit, sold as a Core2 v1.3, has an **AXP2101** PMIC (chip ID 0x4A) and an INA3221 at I2C 0x40, i.e. Core2 v1.1 power hardware, although M5Stack's v1.3 page lists an AXP192. The earlier reading of chip ID `0x0C` came from a **wedged PMIC**: it ACKed every write but its register file was frozen (even the scratch registers 0x04-0x0B ignored writes), and everything above 0x28 read zero. In that state M5GFX/M5Unified don't recognise the PMIC, so even the factory firmware showed no backlight. **Fix: unplug USB and disconnect the battery for about a minute.** After that the chip read 0x4A and accepted writes again (2026-12-12). The old firmware wrote AXP192 registers 0x12 and 0x28 to this AXP2101 (where they mean something else); that may be what wedged it.

`src/display/panel_m5gfx.cpp` uses M5GFX autodetect by default (`display.init()`, `setBrightness()`); it logs a battery-reset hint if init fails. The fallback built with `-DCORE2_EXPLICIT_PANEL=1` does `Wire.begin(21, 22)`, reads the chip ID at reg 0x03, then writes only that chip's registers:
- AXP2101 (0x4A): ALDO2 at 3.3 V (reg 0x93 = 0x1C, enable reg 0x90 bit 1) for LCD logic and reset. Backlight on BLDO1: voltage reg 0x96 = `(b + 641) >> 5` (2.5 to 3.3 V), enable reg 0x90 bit 4. Verified on the device.
- AXP192 (0x03): LDO2 at 3.3 V (reg 0x28 high nibble, reg 0x12 bit 2) for LCD logic. Backlight on DCDC3: reg 0x27 = `(b >> 3) + 72`, enable reg 0x12 bit 1. Same mapping as M5GFX; untested here.
- Any other ID: no PMIC writes, and a log line suggesting the battery reset.
- The LCD reset is not driven separately; cold start works on this unit.
- Touch, IMU, battery and the rest of the PMIC stay out of scope.
