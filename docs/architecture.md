# Architecture

ClawdIO is a physical desk companion (mascot) based on the ESP32-C3 Super Mini microcontroller paired with a 1.28" round GC9A01 display. Its purpose is to reflect the status, activity, and token/API usage of an AI assistant (Claude) through expressive animations and hardware indicators.

---

## 1. Components

### Hardware
* **Microcontroller:** ESP32-C3 Super Mini (32-bit RISC-V).
* **Display:** GC9A01 TFT LCD, 1.28" (240×240 px, SPI interface).
* **Connectivity:** built-in WiFi for communication with the local network.

### Alternative board: M5Stack Core2 v1.3
* ESP32 with PSRAM, 320x240 ILI9342C display driven through M5GFX (autodetect by default; an explicit panel config is the fallback behind `-DCORE2_EXPLICIT_PANEL=1`), FT6336 touch. PlatformIO env `m5stack-core2`; the C3 env is `esp32-super-mini`.
* The display is a compile-time `Panel` seam with two backends (`display/panel_gc9a01.cpp`, `display/panel_m5gfx.cpp`) chosen per env, with per-board layout and pin headers in `src/boards/<board>/`. The Core2 uses 176 px sprites (`assets/generated/core2/`), the C3 128 px (`assets/generated/`); regenerate with `python assets/converter/build_sprites.py --board c3|core2`.
* Display refactor (spec #64): `src/display/view_model.h` defines the plain view model (numbers and flags, never a display string for a number; zero-initialised means Unknown usage) that the compositor (`display_engine.cpp`) keeps and hands to each Board layout today (inside a `layout_frame_t`); the state machine fills it and publishes it as the snapshot (see the State machine bullet below), including Focus mode, usage visibility and the gauge mode. `tests/host/` holds an in-memory Panel and host stand-ins so the real display engine renders on a PC; `tests/display_baseline_test.cpp` compares each scenario with the golden renders in `tests/golden/display/<board>/` (regenerate on purpose with `UPDATE_GOLDEN=1 bash tests/run_host_tests.sh`). The baselines record today's behaviour, including the `unknown` scenario drawing the "0%" (round) / "100% left" (hero) placeholder, which contradicts ADR 0004 (Unknown must never be drawn as a number); it is pinned by independent assertions and changes only as a deliberate golden update. `display_baseline_test --dirty` checks that a layer repaints only when its inputs change and that an incremental render equals a full redraw; one finding of it: a gauge redraw dirties the timer, weekly and notification layers because the ring's black gap overlaps them.
* Core2 hero layout (ticket #77): `src/display/hero_layout.cpp` draws the gauge, percentage, timer, weekly, Header strip and notification layers from the view model (no C3 code in it; it compiles to nothing where `HAS_HERO_LAYOUT` is 0). Its geometry is the `hero_layout_t` struct (`HERO_ONE`, `HERO_STRIP`) in `src/boards/core2/board_layout.h`. The state machine copies the Header strip contents into `view.header` under the Accounts lock in the logic task; drawing takes no lock and the layout never reaches for Accounts (a host test step greps for it). The note-wrapping logic is the pure `src/display/text_wrap.h`, tested in `tests/text_wrap_test.cpp`.
* C3 round layout (ticket #78): `src/display/round_layout.cpp` draws the same layers for the 240x240 round panel from the view model (it compiles to nothing where `HAS_HERO_LAYOUT` is 1). Its offsets and clear-rect sizes are the `round_layout_t` struct (`ROUND_LAYOUT`) in `src/boards/c3/board_layout.h`. Both layouts expose the same interface (`draw`, `gauge_fill`, `has_header_strip`, `content_dy`, `weekly_shows_reset`, `focus_clears_background`, `draw_boot_logo`) and take the same `layout_frame_t` (`layout_frame.h`); each `board_layout.h` names its module with `#define BOARD_LAYOUT`, and `display_engine.cpp` reads it as `namespace Layout = BOARD_LAYOUT`. The compositor therefore has no per-Board `#if` (a host test step greps for it) and never touches Accounts for a layout without a Header strip. `layout_interface.h` (`LAYOUT_INTERFACE_CHECK`, invoked at the end of each layout header) fails the build if a layout's function signatures differ; which layers a layout paints is checked at run time by the `--dirty` test. Adding a Board means adding a layout module and one `BOARD_LAYOUT` line (see the recipe in CONTRIBUTING.md). Firmware files are also compiled with `-std=gnu++11 -Wall -Wextra` by the host test script (Arduino-ESP32 core 2.x default).
* State machine (spec #66). Threading rules (who posts, who applies, who reads) are written once, in the header of `src/state/state_machine.h`; the queue's side is in `src/state/inbox.h`.
  * **Rules and shell.** The transition rules are the pure `src/state/state_transition.{h,cpp}` (`transition_evaluate` from (state, inputs, clock, random source) to (next state, requests as data); `transition_enter` for the bookkeeping and animation plan of a new state; the Celebration trigger `transition_weekly_reset_seen`, the error-to-Activity rule `transition_reading_activity` and `transition_missing_error`). They have no Arduino or FreeRTOS includes and are host-tested in `tests/state_transition_test.cpp`. `src/state/state_machine.cpp` is the shell: it reads its private `machine_data_t` into the rules' inputs, applies the result to the engines and keeps the Focus mode and gauge chrome. The one behaviour change against the pre-refactor code is ADR 0004: with Unknown usage (not valid, not stale, 0) no Threshold or COOL decision is made.
  * **One inbox, one writer.** Other tasks never write state: `StateMachine::post(event)` (any task) copies a plain-data `event_t` into the bounded, static `Inbox`, and only the logic task applies events, in `tick(now)` / `apply_pending(now)`. The logic task drains the inbox every `INBOX_POLL_MS` (50 ms) and evaluates transitions every `LOGIC_TICK_MS` (500 ms); the tick schedule advances by the fixed period (`logic_next_tick`, `src/state/logic_cadence.h`), so a late wake-up does not stretch it. Events: the parsed Status payload (latest wins; `_apply_status` writes the Account slots, binds the displayed one and feeds the snapshot), touch swipe (FIFO, `SWIPE_CAPACITY` 8), the debug state override, `EVENT_WAKE` (touch), `EVENT_LINK_FAILURE` (API task; a newer payload discards a pending failure, never the reverse), `EVENT_WIFI` (WiFi task) and `EVENT_NOTIFY` (a message for the Notification line, one slot per priority so a boot narration and a link message posted between two polls both arrive). Overflow rule: every kind except swipes has its own slot, so none can evict a swipe; when the swipe queue is full the newest swipe is rejected (`post` returns false, `dropped_swipes()` counts it, the touch task logs it). The lock is a two-function-pointer seam (`inbox_lock_t`): firmware supplies a FreeRTOS critical section (`inbox_lock_freertos.cpp`, one static `portMUX_TYPE`, no heap), host tests a counting lock, so the shell compiles on a PC against the real `accounts.cpp` (FreeRTOS shim in `tests/host/shim/freertos/`). The same lock guards the snapshot publish and read, one struct copy long.
  * **Data ownership.** There is no global app data. The machine's data is private to `state_machine.cpp` (`StateMachine::test_data()` is the tests' way in), the UI language is `I18n::set_lang/get_lang` (one packed 16-bit word) and the WiFi status is owned by `WiFiManager`. `Accounts` keeps its recursive mutex, taken only by the logic task, and holds the slots only; the display task takes no Accounts lock (touch reads the account count from the engine's last snapshot).
  * **The Notification line has one owner**, `NotificationLine` (`src/state/notification_line.{h,cpp}`, pure): one slot per priority, lowest first NARRATION (the messenger's canned lines), DETAIL (what Claude is doing), NOTICE (the displayed Account's stale/login/health problem), LINK (Daemon unreachable, "Searching PC", "PC not found"). The highest non-empty slot shows, so colliding messages resolve by priority and the line changes only when the winner does. A message may carry a duration and then ends by itself in `tick()`; the API task's link messages carry `NOTIF_LINK_MS` (4 s, the time the old messenger rotation took to overwrite them) and a successful payload or discovery clears LINK at once. The messenger and the API task no longer call the display engine.
  * **The snapshot.** The machine keeps a working `display_view_t` and publishes it at the end of every logic-task entry point, with a sequence number, only when the picture differs (`display_view_equal`, field by field, so padding and bytes after a string's NUL never cause a publish). `StateMachine::read_snapshot()` is the display task's only read. The snapshot carries the usage numbers, the notification and Detail text, the Header strip (copied from Accounts in the logic task; the compositor derives the pulsing dot from `hidden_attention` and the clock), Focus mode and its text, whether the usage block shows, the gauge mode (with `gauge_seq`: each request restarts that mode's animation), the backlight target and the WiFi icon (NEEDS_SETUP shows the connecting icon). `DisplayEngine::apply(view)` diffs it against the last one and marks layers dirty; the engine's per-field setters are file-local, and `tests/run_host_tests.sh` greps that nothing outside calls them, that no global app data exists and that the engine and layouts do not reach for `Accounts` or `StateMachine`.
  * **Memory.** All static. On the host `display_view_t` is about 144 bytes and exists three times (engine copy, working copy, published copy), `NotificationLine` about 196, `machine_data_t` about 144, `event_t` about 204; `tests/state_machine_test.cpp` prints them. The exact riscv32 numbers, the logic task's stack use and the critical-section duration are not measured on the host (CI map and a Device).
  * **Tests.** `tests/state_machine_test.cpp` pins every state's transitions and Threshold crossings through the shell's public interface against recording engine stubs (`tests/host/state_stubs.cpp`), plus event scenarios (payload, swipe, debug override, Celebration, error codes, Stale and Login required messages, link message timing, snapshot consistency); `tests/inbox_test.cpp` (coalescing, order, overflow, lock balance), `tests/notification_line_test.cpp` (priority, timing, wrap), `tests/logic_cadence_test.cpp`. Not host-testable (Arduino/FreeRTOS headers; CI firmware build, and a Device for the concurrency): `inbox_lock_freertos.cpp`, `logic_task.cpp`, `display_task.cpp`, `api_client.cpp`, `touch_input.cpp`, `wifi_manager.cpp`, `wifi_task.cpp`, `contextual_messenger.cpp`, `main.cpp`.
* On Windows the Core2's USB-serial chip needs the WCH CH9102 driver.
* Status: compiles in CI; a boot log from a real unit is in `docs/ports/core2-boot.log`. The on-device checklist in [ports/core2.md](ports/core2.md) is not yet complete.

### Firmware
* **Framework:** PlatformIO + Arduino Core for ESP32.
* **Display engine:** built from scratch with double-buffering and a dirty-region compositor to keep performance high (60+ FPS). Renders the gauge, RLE sprites, text, and status indicators.
* **Animation engine:** manages sprites (128×128), using real-time RLE decompression straight from flash memory.
* **State machine:** reactive architecture driven by API events and token metrics.

---

## 2. UI/UX

* **Boot animation:** custom logo (ANTHRIVE) with fade-in/fade-out transition on startup.
* **Token gauge:** a progressive arc around the screen, shifting green → yellow → red as LLM usage quota approaches the limit.
* **Usage metrics:** current consumption percentage (e.g. 20%) and a countdown timer to the next quota reset.
* **Focus mode:** an intelligent UI system that detects errors, WiFi issues, or a pending connection. In these scenarios the UI hides the usage gauge and secondary text, expanding focus to just the mascot at the center with vivid status alerts (e.g. "CONNECTING...", "API ERROR").
* **Smart bounding box on sprites:** the firmware is fed by AI-generated images that go through a Python processing pipeline which mathematically crops around the character's center of gravity, removing white borders, AI-generation grid lines, and size jitter — keeping animations pixel-perfect and aligned.

---

## 3. State machine and expressions

The system has exactly **20 unique states**, each mapped to a specific animation (with entry transitions) and screen brightness level. Based on `src/state/app_state.cpp`:

| State (`app_state_t`) | Main animation | Entry animation | Brightness | Trigger |
| :--- | :--- | :--- | :--- | :--- |
| **`STATE_BOOT`** | `ANIM_IDLE` | - | Max | Hardware initialization. |
| **`STATE_CONNECTING_WIFI`** | `ANIM_THINKING` | - | Max | Attempting to connect to the network. (Triggers Focus mode.) |
| **`STATE_WIFI_FAILED`** | `ANIM_SAD` | - | Max | Connection failed or no network (offline). (Triggers Focus mode.) |
| **`STATE_IDLE`** | `ANIM_IDLE` | - | Max | Default state, no activity, usage is normal. |
| **`STATE_THINKING`** | `ANIM_THINKING` | - | Max | Local API reports `thinking` activity (AI reasoning). |
| **`STATE_READING`** | `ANIM_READING` | - | Max | Local API reports `reading` activity (reading long files). |
| **`STATE_WORKING`** | `ANIM_WORKING` | - | Max | Local API reports `writing` activity (generating text/code). |
| **`STATE_COMPILING`** | `ANIM_COMPILING` | - | Max | Local API reports `building` activity (compiling/testing). |
| **`STATE_ANSWER_FINISHED`** | `ANIM_HAPPY_EYES` | `ANIM_SURPRISED` | Max | Activity switched to `done` (AI finished responding). It's surprised, then happy-eyed for 3s. |
| **`STATE_LOW_TOKENS`** | `ANIM_LOW_TOKENS` | - | Max | Token quota reaches the warning threshold. Cautious posture. |
| **`STATE_SAD`** | `ANIM_SAD` | - | Max | Token quota running low. The mascot gets sad. |
| **`STATE_ENDING`** | `ANIM_ENDING` | - | Max | Token quota reaches critical level. |
| **`STATE_OVERLOADED`** | `ANIM_OVERLOADED` | - | Max | Quota reached or exceeded 100%. Mascot is overloaded. |
| **`STATE_ERROR`** | `ANIM_ERROR` | - | Max | API returned an error (`activity = error`) or the JSON payload is malformed. |
| **`STATE_YAWNING`** | `ANIM_YAWNING` | - | Max | Auto-triggered after a few minutes with no new activity. |
| **`STATE_SLEEPING`** | `ANIM_SLEEPING` | - | **Dimmed** | Triggered after yawning if inactivity continues. Screen dims to save power. |
| **`STATE_CELEBRATION`** | `ANIM_CELEBRATION` | `ANIM_JUMPING_JOY` | Max | Triggered on a weekly quota reset. Jumps for joy, then celebrates. |
| **`STATE_LOVE`** | `ANIM_LOVE` | - | Max | Triggered on the **first message of the day** (`first_message_today` flag). Shows hearts. |
| **`STATE_HAPPY`** | `ANIM_HAPPY` | - | Max | Post-celebration happy condition. |
| **`STATE_COOL`** | `ANIM_COOL` | - | Max | Easter egg: happens randomly when the user has plenty of free quota left. Puts on sunglasses. |

---

## 4. Backend integration

* **Local daemon (Python):** runs a local server that queries the LLM service/platform to extract usage data. See [daemon/README.md](../daemon/README.md).
* **JSON protocol:** the ESP32 board continuously polls the local API and receives a lightweight JSON payload:
  * `s` and `w`: session and weekly usage (%)
  * `sr` and `wr`: session and weekly reset countdown (minutes)
  * `act`: current activity
  * `lang`: 2-char UI language code, `en` (default), `pt` or `nl`. The device picks its on-screen text from it; a code the firmware was not built with falls back to English, and so does any string a language does not translate. The same code is stored in the device (NVS) when chosen in the WiFi setup page.
  * `src` and `hs` (optional, ignored by old firmware): which usage source delivered the reading (`"oauth"` = the usage endpoint, `"msg"` = the 1-token message-header fallback; `"jsonl_estimate"` for a local estimate) and its health: `"ok"`, `"deg"` (primary endpoint failing, fallback working) or `"down"` (nothing working; the cause is the existing `err`: `token_expired`, `rate_limit`, `no_token`, `api_error`). The daemon retries the primary at every poll, so it returns to `"ok"` on its own. A response whose `five_hour`/`seven_day` fields are missing or retyped counts as a failure (`schema_changed`), never as 0 %. `a2` carries `hs` too.
  * **Optional second account** (backward-compatible): with two accounts configured, the flat fields above are account 1 and gain an optional `lbl` (label, max 8 characters). Account 2 is a nested object `a2` with `lbl`, `s`, `sr`, `w`, `wr`, `act`, `ok`, `st`, `hs`. With one account the payload is unchanged (no `lbl`, no `a2`). A second account that is logged out or missing reports `ok:false` inside `a2` and never affects account 1. `a2` carries no error code, so the firmware reads `ok:false, st:false` as login required and `ok:false, st:true` as "no data yet" (the daemon's initial `a2`). The daemon always sends every configured account; which one is displayed is decided on the device. Firmware that ignores `a2` (the C3, old builds) keeps working.
* **Accounts and touch (Core2).** The device shows one account at a time. With two accounts a header strip (label, page dots, a dot for the hidden account) appears; a horizontal swipe of at least 40 px (`TOUCH_SWIPE_MIN_PX`) or a tap on the header strip (`HEADER_STRIP_H`, 40 px) swaps the displayed account. Touch is ignored in focus mode and with one account; a touch while the device is yawning or sleeping wakes it. The C3 has no touch (`HAS_TOUCH` unset) and ignores `a2`. Daemon-side configuration: [daemon/README.md](../daemon/README.md).
* **Transports (Core2).** The same Status payload reaches the Device over one of two transports, chosen per Device (`src/config/transport.h`, stored in NVS next to the language; WiFi is the default and the C3 is always WiFi).
  * **WiFi:** UDP discovery, then the Device polls `/api/status` (above).
  * **USB serial:** the Daemon pushes the payload (`daemon/serial_sender.py`, pyserial) as one compact JSON line, `\n`-terminated, on every change plus a **5 s heartbeat** (`HEARTBEAT_S`). The line is the snapshot the HTTP endpoint serves, so there is no schema change (ADR 0002) and the firmware parses it with the same Status payload parser. The link is one-way. The port is found by the CH9102 USB ID or named explicitly (the name wins), opened with DTR and RTS low so the board is not reset, and re-opened after a short backoff when a write fails or the cable is replugged. The firmware logs on the same port and starts every log line with `#` (`SERIAL_LOG_PREFIX`, `serial_protocol.h`; `LOG_PREFIX` in the Daemon); each side ignores the other's `#` lines. Unprefixed output (ESP-IDF and ROM boot messages) is not under the firmware's control and is dropped by the receiver as malformed.
  * **Both live:** if both are active the most recent valid payload wins; there is no priority.
  * **The setting:** the WiFi/USB choice is a Device setting changed in the WiFi setup portal ("use USB instead" button); it takes effect after the restart the portal triggers. In USB mode the WiFi task and discovery/HTTP polling do not start, so the connecting and failed states are never entered, and there is no NTP time sync. The button is only reachable while the portal is up (WiFi unconfigured or failed), so to return to WiFi from USB mode (no portal) hold a finger on the screen during the boot logo.
  * **Offline rule:** `link_is_fresh` (`src/state/link_freshness.h`) is a pure function of the time since the last valid line and `USB_OFFLINE_MS` (15 s). When it says no, the Device shows its offline message ("NO DATA") and recovers on its own when valid lines resume. The 15 s threshold is three heartbeats, so one or two lost lines do not flicker the screen.
  * **Daemon side:** `--usb` / `--usb-port NAME` on the CLI, or the GUI's USB transport setting (`daemon/usb_settings.py`; stored in the Daemon's own settings, not sent to the Device and not a payload key). Setup and caveats: [daemon/README.md](../daemon/README.md).
* The ESP32 deserializes the payload and feeds those events into the state machine to evaluate the next behavior.
* **Port definitions.** The daemon defines the ports once, in `daemon/ports.py` (`DEFAULT_PORT` 52943, `DISCOVERY_PORT` 52944; `CLAWDIO_PORT` overrides the HTTP port). Everything else in `daemon/` imports them. The unavoidable repeats, to update together on a port change: `src/config/secrets.example.h` (`API_ENDPOINT`), `src/api/api_client.cpp` (`DISCOVERY_PORT`), [daemon/README.md](../daemon/README.md), and the mentions in `docs/ports/core2.md`.
* **Default Thresholds.** The defaults (warning 50, low 80, critical 95) live in `daemon/device_settings.py`, `src/config/config.h` and `tests/fixtures/settings/default_thresholds.json`. Two tests pin them together: `daemon/tests/test_default_thresholds.py` (daemon vs fixture) and `tests/default_thresholds_test.cpp` (config.h vs fixture). Change all three together.

---

## 5. Installable app (ClawdIO Desktop)

The Python daemon originally only ran from a terminal (`cli.py`), which is fine for technical use but adds friction for anyone who just wants to plug the mascot in and leave it running. To lower that barrier, the project has a second front-end for the same daemon: a desktop GUI called **ClawdIO**, aimed at making the daemon accessible to non-technical users, without a terminal, manual `pip install`, or command-line knowledge.

### GUI structure

The interface is built with **PyQt6** (`daemon/gui/app_gui.py`) and runs as a system tray app, with a dark theme, mirroring the same three modes already present in the CLI:

| Mode | Behavior |
| :--- | :--- |
| **Automatic** | Real usage: watches the local Claude Code JSONL file and periodically polls the Anthropic API. This is the default mode, started automatically when the app opens. |
| **Gallery** | Lets you browse and manually send any of the 22 mascot expressions to the device, for testing/demos. |
| **Custom** | Locks a single fixed expression, or builds a timed loop cycling through several chosen expressions. |

Closing the window minimizes the app to the system tray instead of terminating the process — the daemon (HTTP server + UDP discovery) keeps running in the background. The app also accepts a `--minimized` flag, used to open silently already minimized in the tray, without showing the main window.

### Distribution

The app is distributed as a **Windows installer** (packaged with PyInstaller and Inno Setup), published as a **GitHub Release** asset. The installer runs per-user (no admin permission required), installs to `%LOCALAPPDATA%\Programs\ClawdIO`, creates a Start Menu shortcut, and offers — checked by default — the "Start with Windows" option, which registers the app to open minimized alongside the OS. The installer build is automated via GitHub Actions, triggered on version tags, removing the need to build the package manually for each release.
