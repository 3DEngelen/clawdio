# Port plan: Clawdio on M5Stack Core2 v1.3

Destination: the device boots, joins WiFi (including the `ClawdIO-Setup` portal), discovers the daemon, and shows the animations plus the session (5h) arc and weekly (7d) bar (both showing what is left) on the Core2's 320x240 screen.

This plan assembles decisions made in the wayfinder map ([#1](https://github.com/3DEngelen/clawdio/issues/1)). It links to each decision ticket instead of restating it, so read the ticket for the detail and its reasoning. Revised 2026-12-12 after device testing: the screen shows **one account at a time**, and a second Claude account can be swapped in by touch (swipe or header tap). Touch is therefore in scope, for account switching and wake only. The rest of the Core2 (speaker, IMU, battery, LED bar) is out of scope for v1. See "Accounts and touch" below.

## Approach

Add a Core2 PlatformIO env next to the C3 env (`esp32-super-mini`). Keep the C3 env building so an upstream PR stays realistic. No C3 hardware is available here, so C3 is verified compile-only.

| Area | Decision | Ticket |
|---|---|---|
| Library, board, power | `m5stack/M5GFX@^0.3.1` only (no M5Unified). The backend uses M5GFX board autodetect (verified on the test unit, an AXP2101 board: `board=2`, 320x240). An explicit ILI9342 config with PMIC-ID-based power setup stays as a fallback behind `-DCORE2_EXPLICIT_PANEL=1` (see Core2 power below) instead of using `M5.begin()`/`M5.Display`. New `[env:m5stack-core2]`, `board = m5stack-core2`, `default_16MB.csv`, drop C3-only flags. | [Which library, board config and power setup](https://github.com/3DEngelen/clawdio/issues/2) |
| Layout | Hero + bottom bar (chosen from the layout prototypes) on the full 320x240: 176 px mascot left at (8,17); session arc top-right (centre 250,72, r 60/48) with the big "NN% left", "SESSION 5H" and its reset timer; the weekly limit as a full-width bar (8,210, 304x12) with "WEEK NN% left" and its reset time above it; message line under the bar. Both gauges show what is LEFT and are coloured by what is used (warning, low). With the header strip (2 accounts) the bottom bar does not fit under the 176 px mascot, so the weekly limit becomes a compact block in the right column under the arc (arc centre y 100, bar 192,191 120x8) and the message sits under a divider at y 223. All values are in `src/boards/core2/board_layout.h`; the strip values are marked TODO(device). Values are starting points; the arcs are not anti-aliased, so judge small-arc sharpness on the device. | [What does the 320x240 layout look like?](https://github.com/3DEngelen/clawdio/issues/5) |
| Display seam | `GC9A01::` becomes a compile-time `Panel` namespace with two backends picked per env by `build_src_filter`. Per-board `board_layout.h` / `board_pins.h` via `-I`. Spec-driven `GaugeRenderer` (`GaugeSpec`). `Panel::init()` (explicit panel config + PMIC power setup) runs in `setup()` before WiFi starts. | [What crosses the display seam](https://github.com/3DEngelen/clawdio/issues/8) |
| Sprites | Checked-in headers. Core2 set in `assets/generated/core2/` at 176 px, C3 stays at 128 px. `build_sprites.py --board core2\|c3` wrapper. Buffers allocated at runtime (display buffers in internal DMA RAM, RLE decode buffer in PSRAM). | [How are Core2 sprites generated](https://github.com/3DEngelen/clawdio/issues/7) |
| Baseline | Upstream does not build as-is: delete `src/src/` and `assets/assets/`, make `src/config/secrets.h` ignored. Then the C3 builds (flash 82%, RAM 43%). | [Does the upstream C3 firmware build cleanly](https://github.com/3DEngelen/clawdio/issues/4) |
| Emulators | Only partly. Compile-only CI for both envs is the backbone. Host-native fake-panel tests and a Wokwi C3 smoke test are optional follow-ups. The daemon path is tested on the real Core2. | [Can both boards be integration-tested in an emulator?](https://github.com/3DEngelen/clawdio/issues/3) |
| Test and CI | Separate `build-firmware.yml`, two-env matrix, size summary. Core2 on-device checklist (below). | [Test checklist and CI plan](https://github.com/3DEngelen/clawdio/issues/9) |
| Two accounts | Superseded 2026-12-12: the two-account view is now v1 (see "Accounts and touch"). The two layout constraints from the ticket still hold. | [Does the v1 layout and protocol leave room](https://github.com/3DEngelen/clawdio/issues/6), [#22](https://github.com/3DEngelen/clawdio/issues/22), [#23](https://github.com/3DEngelen/clawdio/issues/23), [#24](https://github.com/3DEngelen/clawdio/issues/24) |

Other settled points: toolchain is the PlatformIO IDE VS Code extension; the daemon gains optional multi-account support (flat fields stay account 1, optional `a2` and `lbl` added, backward-compatible); `CORE_NETWORK` / `CORE_RENDER` stay `tskNO_AFFINITY` on Core2 and task pinning is only revisited if the frame rate misses on the device.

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

**6a. Accounts and touch.** In order: multi-account daemon and protocol ([#22](https://github.com/3DEngelen/clawdio/issues/22), no device needed), firmware account model ([#23](https://github.com/3DEngelen/clawdio/issues/23), both envs compile, inert on the C3), Core2 touch input ([#24](https://github.com/3DEngelen/clawdio/issues/24), needs the device). Done when swipe and header tap swap the displayed account on the device and the C3 size is unchanged.

**6. Core2 layout on device** ([#19](https://github.com/3DEngelen/clawdio/issues/19)). Wire the Hero + bottom bar layout for **one account** on the full screen, mascot at 176 px (160 if the header strip needs the room), timer, message line, focus mode (with `FOCUS_SPRITE_X` so the mascot is centred), plus the header strip (label, page dots, hidden-account dot) when 2 or more accounts exist. Tune on the device: check small-arc sharpness (the session arc ring is 12 px wide); if too jagged, try anti-aliasing or M5GFX arc primitives behind `GaugeSpec`. Backlight dimming checked (2026-12-12, see Known risks); fades are steppy but acceptable for v1. Done when: every state animation and the arc and weekly bar look right in the checklist's visuals group.

**7. Full checklist, CI matrix, docs (upstream PR C).** Run the on-device checklist, paste the results and boot serial log into the PR. Add the `m5stack-core2` matrix entry to `build-firmware.yml`. Update README, `docs/architecture.md` and CONTRIBUTING for the new env, the Windows driver and the sprite wrapper. Done when: both envs build in CI and the checklist is fully ticked.

## Upstream contribution split

Three PRs, in order, each from its own branch off the fork's `main`:

| PR | Steps | Notes |
|---|---|---|
| A: baseline build fix | 1 | Reports only "builds on both envs in CI" (C3 only until PR C adds Core2). Small and easy to merge first. |
| B: board seam | 2, 3 | C3 behaviour unchanged. "Compile-only, not tested on hardware; maintainer please smoke-test" plus the C3 checklist subset. |
| C: Core2 support | 4 to 7 | Board + OS block, checklist results, boot log. The protocol gains optional `a2`/`lbl` (backward-compatible) and the daemon changes (step 6a); consider splitting that into its own PR, since CONTRIBUTING requires protocol changes to update both sides. |

If maintainers prefer a single PR, B and C can be combined, but keep the commits separate so the mechanical rename stays reviewable.

## Test checklist (Core2 v1.3, run before each Core2 PR)

Each item has an expected result; paste results into the PR. Capture one serial log of the boot sequence as well.

1. **Boot and WiFi**
   - [x] Boots with saved credentials and joins the network. Joined from credentials saved through the portal (compiled-in SSID replaced by a placeholder), then rebooted.
   - [x] First run opens the `ClawdIO-Setup` portal and accepts credentials.
   - [x] After failed retries, falls back to the portal.
2. **Daemon**
   - [x] Discovers the daemon over UDP and shows data.
   - [x] "PC Not Found" appears when no daemon is running.
   - [x] Reconnects after a daemon restart.
3. **Visuals**
   - [x] Every state's animation plays (no tearing, acceptable frame rate).
   - [x] Session arc, weekly bar and colours are right at each threshold.
   - [x] Reset timer and message line are correct.
4. **Behaviour**
   - [x] Focus mode. Verified through the sleeping "Zzz" screen (centred mascot, no strip, clean edges).
   - [x] Sleep and dim. Slept 5 min after going idle, backlight dimmed.
5. **Power**
   - [x] Clean boot on USB power.
   - [x] Clean boot on battery.
6. **Accounts**
   - [x] One account configured: plain Hero + bottom bar layout, no header strip, dots or label, swipes ignored.
   - [x] Two accounts: header strip shows label and page dots; the mascot, gauges and timer follow the displayed account.
   - [x] The hidden-account dot pulses while the other account is working or at a limit.
   - [x] Account 2 with no data, stale or login-required shows that state for account 2 only; account 1 is unaffected.
   - [x] Device sleeps only when both accounts are idle and wakes on activity from either. Woke within 10 s when only the hidden account became active. Not separately tested: active hidden account blocking the sleep.
7. **Touch**
   - [x] Horizontal swipe (about 40 px or more) swaps the displayed account.
   - [x] Tap on the header strip swaps it; a tap elsewhere does not.
   - [x] Touch wakes the sleeping screen and does not also swap.
   - [x] Touch is ignored in focus mode and with one account. One account ignores swipes and header taps (verified on device). Focus mode is covered by the unit tests; on device, a touch on the sleeping screen only wakes.

8. **USB transport** (not yet run on a device; the Daemon side is `--usb` or the GUI's USB transport setting)
   - [ ] No WiFi configured: the setup portal opens, "use USB instead" saves and restarts, and the Device shows data from the Daemon with no WiFi connecting or failed screen.
   - [ ] Unplug and replug the cable with the Daemon running: the Device goes offline, then shows live data again within a few seconds of replug, with no restart of either side.
   - [ ] Opening the port (starting the Daemon or its USB setting) does not reset the board: no reboot, the screen keeps its state (DTR/RTS stay low; pyserial applies them low once at open, but whether the Windows or Linux driver glitches them first can only be seen on the board).
   - [ ] Two accounts: both are delivered over USB; swipe and header tap swap the displayed account, and `a2` updates.
   - [ ] Stop the Daemon (or unplug): after about 15 s the offline message ("NO DATA") appears on screen; start it again and it recovers on its own.
   - [ ] Switching back to WiFi: hold a finger on the screen during the boot logo; the Device boots in WiFi mode and finds the daemon over UDP/HTTP.
   - [ ] GUI: tick/untick "Send status over USB" and change the port: the sender starts, retargets and stops as set, the choice survives a GUI restart, and the CH9102 ID matches in auto-detect (confirm VID 0x1A86 / PID 0x55D4 in Device Manager; else use the explicit port).
   - [ ] WiFi mode unchanged: with the transport on WiFi (and the Daemon's USB setting off), items 1 to 7 still behave as before.

For repeatable daemon testing, a mock daemon (about 40 lines of Python: HTTP `/api/status` on 52943, UDP responder on 52944) is described in the [emulator research](https://github.com/3DEngelen/clawdio/blob/research/emulator-testing/research/emulator-testing.md).

## Accounts and touch (v1, revised 2026-12-12)

Decided in a grilling session after device testing (see the revision note in [#1](https://github.com/3DEngelen/clawdio/issues/1)). The original two layout rules from the [two-account ticket](https://github.com/3DEngelen/clawdio/issues/6) still hold: gauge position and size, and mascot rect and sprite size, come from the per-board layout header.

- **Screen.** One account at a time on the full 320x240. The arc and the bottom bar are that account's session and weekly limits, shown as what is left. With 2 or more accounts a header strip (about 40 px) shows the label (up to 8 characters), two page dots, and a dot that pulses while the *other* account is working or at a limit. With one account there is no strip and the layout is the plain Hero + bottom bar layout. Arc colours stay reserved for usage thresholds; no per-account colour or swap animation in v1.
- **Daemon and protocol.** Up to 2 accounts, each a label plus a Claude config directory, with its own token, JSONL watcher, estimator and activity. The first defaults to `~/.claude`. Flat fields stay account 1 (plus optional `lbl`); account 2 is an optional nested `a2` (`lbl, s, sr, w, wr, act, ok, st`). One account gives today's payload; old firmware and the C3 ignore `a2`. The device decides what is displayed.
- **Firmware.** `token_data_t` and the state machine stay single-instance. The displayed account's data is rebound into the state machine's own data on a swap, so the mascot and states follow the displayed account. Boot shows account 1; the choice is not persisted. Sleep only when both accounts are idle; activity on either wakes the device without changing the displayed account. Per-account problems (no data, stale, login required) show for that account only; WiFi and "PC Not Found" override both.
- **Touch (Core2 only).** FT6336 via M5GFX, behind `HAS_TOUCH` in the board layout header, polled in the render task. Swipe (>= about 40 px horizontal) or a tap on the header strip swaps accounts, only with 2 or more accounts and outside focus mode. Any touch during sleep wakes the screen and is consumed. The C3 has no touch, so its code and size are unchanged.
- **Tickets.** [#22](https://github.com/3DEngelen/clawdio/issues/22) daemon and protocol, [#23](https://github.com/3DEngelen/clawdio/issues/23) firmware account model, [#24](https://github.com/3DEngelen/clawdio/issues/24) touch input, [#19](https://github.com/3DEngelen/clawdio/issues/19) layout, [#20](https://github.com/3DEngelen/clawdio/issues/20) checklist and docs.

## Known risks

- Checklist run on a Core2 v1.3 test unit (2026-12-13), all items ticked. Not tested: the AXP192 board variant, active hidden account blocking sleep.
- The classic ESP32 can't DMA from PSRAM or flash, so display buffers must live in internal RAM. Fallback if internal heap is too tight: move the back buffer to PSRAM at the cost of a memcpy.
- Backlight fades are visibly stepped. Checked on the AXP2101 test unit (2026-12-12): M5GFX drives BLDO1 from 2.5 to 3.3 V in 0.1 V steps, so there are only **9 levels** plus off (255 = 3.3 V, `BL_BRIGHTNESS_DIM` 76 = 2.7 V, 1 to 10 = 2.5 V, 0 = rail off). Each level looks distinct and 76 is a clear dim; fades look somewhat steppy. An AXP192 board (DCDC3, 25 mV steps) should have about 32 levels.
- Arcs are not anti-aliased; judged acceptable on the device (2026-12-13), as was the 2-account strip layout.
- Every display call must come from a single task.

## Core2 power and display setup (found on the device)

The test unit, sold as a Core2 v1.3, has an **AXP2101** PMIC (chip ID 0x4A) and an INA3221 at I2C 0x40, i.e. Core2 v1.1 power hardware, although M5Stack's v1.3 page lists an AXP192. The earlier reading of chip ID `0x0C` came from a **wedged PMIC**: it ACKed every write but its register file was frozen (even the scratch registers 0x04-0x0B ignored writes), and everything above 0x28 read zero. In that state M5GFX/M5Unified don't recognise the PMIC, so even the factory firmware showed no backlight. **Fix: unplug USB and disconnect the battery for about a minute.** After that the chip read 0x4A and accepted writes again (2026-12-12). The old firmware wrote AXP192 registers 0x12 and 0x28 to this AXP2101 (where they mean something else); that may be what wedged it.

`src/display/panel_m5gfx.cpp` uses M5GFX autodetect by default (`display.init()`, `setBrightness()`); it logs a battery-reset hint if init fails. The fallback built with `-DCORE2_EXPLICIT_PANEL=1` does `Wire.begin(21, 22)`, reads the chip ID at reg 0x03, then writes only that chip's registers:
- AXP2101 (0x4A): ALDO2 at 3.3 V (reg 0x93 = 0x1C, enable reg 0x90 bit 1) for LCD logic and reset. Backlight on BLDO1: voltage reg 0x96 = `(b + 641) >> 5` (2.5 to 3.3 V), enable reg 0x90 bit 4. Verified on the device.
- AXP192 (0x03): LDO2 at 3.3 V (reg 0x28 high nibble, reg 0x12 bit 2) for LCD logic. Backlight on DCDC3: reg 0x27 = `(b >> 3) + 72`, enable reg 0x12 bit 1. Same mapping as M5GFX; untested here.
- Any other ID: no PMIC writes, and a log line suggesting the battery reset.
- The LCD reset is not driven separately; cold start works on this unit.
- IMU, battery and the rest of the PMIC stay out of scope. Touch is in scope for account switching and wake only (see "Accounts and touch"); watch for I2C sharing with the PMIC when this fallback owns the bus.

## Hardware notes cross-checked from Clawdmeter

These come from the [Clawdmeter](https://github.com/HermannBjorgvin/Clawdmeter) Core2 port notes (commit `83c5b79`, summarised in [research-clawdmeter.md](../research-clawdmeter.md)). **None of it is measured on our unit** unless marked; their only hardware test was a Core2 v1.1 (AXP2101), which matches our unit's power chip. Treat each line as unverified until we see it ourselves.

- **Panel variant (unverified).** Core2 units ship with an ILI9342C or, on later units, an ILI9342E. The E has a different command set. Arduino_GFX's stock `Arduino_ILI9342` init sends no gamma and leaves the E washed out; M5GFX carries the right init lists for both, which is why we use M5GFX autodetect. The `CORE2_EXPLICIT_PANEL=1` fallback inherits the same C/E caveat. Source: [Clawdmeter Core2 board notes](https://github.com/HermannBjorgvin/Clawdmeter/blob/83c5b79/firmware/src/boards/m5stack_core2/CLAUDE.md) L5-13, [PR #293](https://github.com/HermannBjorgvin/Clawdmeter/pull/293), [PR #302](https://github.com/HermannBjorgvin/Clawdmeter/pull/302).
- **AXP2101 charging bits (unverified).** Charging is STATUS2 (reg 0x01) bits 6:5 == `01`. Bits 7:5 read 2-3 while discharging, so testing only bit 7 or `>= 1` shows a false charging bolt. Relevant only if we ever show battery state (out of scope for v1). Source: [Clawdmeter Core2 board notes](https://github.com/HermannBjorgvin/Clawdmeter/blob/83c5b79/firmware/src/boards/m5stack_core2/CLAUDE.md) L5-13, [PR #293](https://github.com/HermannBjorgvin/Clawdmeter/pull/293), [PR #302](https://github.com/HermannBjorgvin/Clawdmeter/pull/302).
- **CH9102 upload speed (unverified).** Clawdmeter uses `upload_speed = 460800` because the CH9102 USB bridge (v1.1) is "flaky at 921600" ([platformio.ini](https://github.com/HermannBjorgvin/Clawdmeter/blob/83c5b79/firmware/platformio.ini) L1739-1741). Ours is 921600 and has worked so far. **If an upload fails with "chip stopped responding" or a stuck-at-N% flash, drop `upload_speed` for `m5stack-core2` to 460800 before suspecting anything else.** The v1.0 bridge is a CP2104.
- **Speaker (unverified, out of scope for v1).** NS4168 I2S amp, no codec (BCLK 12, WS 0, DOUT 2); the amp enable is a power-chip line. Clawdmeter renders its chime at 22.05 kHz because 44.1 kHz took about 10 s at idle task priority, and applies a soft attack/release envelope because the small speaker clicks on hard edges. Source: [Clawdmeter Core2 board notes](https://github.com/HermannBjorgvin/Clawdmeter/blob/83c5b79/firmware/src/boards/m5stack_core2/CLAUDE.md) L5-13, [PR #293](https://github.com/HermannBjorgvin/Clawdmeter/pull/293), [PR #302](https://github.com/HermannBjorgvin/Clawdmeter/pull/302).
- **FT6336 touch (unverified).** The FT6336U covers the panel plus a strip below it (y >= 240) with three printed circles. Classify a touch by where it **starts**, not where it ends. A held touch should tolerate a few failed reads (they allow 5, about 75 ms) before counting as released. Read touch from one task only: concurrent readers consume each other's events. Source: [Clawdmeter firmware/CLAUDE.md](https://github.com/HermannBjorgvin/Clawdmeter/blob/83c5b79/firmware/CLAUDE.md) L107-111.
