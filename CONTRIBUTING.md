# Contributing to ClawdIO

Thanks for considering a contribution! ClawdIO has two independent halves — pick whichever matches what you're changing.

Before you start, read two things:

* [GLOSSARY.md](GLOSSARY.md): the project's domain terms (Account, Session window, Status payload…). Use them in code, docs and PRs, and add a term there when you introduce a new concept.
* [docs/adr/](docs/adr/): Architecture Decision Records, which explain why the design is the way it is. Don't reverse one without writing a new ADR that replaces it.

## Firmware (`src/`)

* Toolchain: [PlatformIO](https://platformio.org/), Arduino core for ESP32.
* Copy `src/config/secrets.example.h` to `src/config/secrets.h` (PowerShell: `Copy-Item src/config/secrets.example.h src/config/secrets.h`; CI does this itself) and fill in your own WiFi/daemon settings before building — never commit `secrets.h`.
* Two envs: `esp32-super-mini` (ESP32-C3 + round GC9A01) and `m5stack-core2` (320x240, M5GFX backend). Build/flash one with `pio run -e <env> -t upload`. Logs: `pio device monitor`. CI (`.github/workflows/build-firmware.yml`) compile-checks both and posts flash/RAM per env in the job summary. The matrix is generated from `platformio.ini` (`.github/scripts/pio_envs.py`), so a new `[env:...]` section gets a CI job with no workflow edit.
* Per-board constants (screen size, sprite size, gauge and text positions, touch) live in `src/boards/<board>/board_layout.h` and `board_pins.h`. The display backend is chosen per env in `platformio.ini` (`build_src_filter`): `display/panel_gc9a01.cpp` for the C3, `display/panel_m5gfx.cpp` for the Core2.
* The C3 is close to its flash limit (about 82%), so keep shared code lean. Board-specific code (e.g. touch, behind `HAS_TOUCH`) must stay out of the C3 build.
* Releases: pushing a `v*` tag runs `.github/workflows/release-firmware.yml` (merged `clawdio-core2.bin` on the release, web flasher in `web-flasher/` on GitHub Pages; the image is built from `secrets.example.h`).
* Core2 on Windows: the USB-serial chip is a WCH CH9102; install the WCH driver if no COM port appears. The port plan and status are in [docs/ports/core2.md](docs/ports/core2.md).
* Changing how a Board's screen looks: the display baseline test fails until you regenerate the goldens on purpose with `UPDATE_GOLDEN=1 bash tests/run_host_tests.sh` and review the changed files in `tests/golden/display/<board>/` (a layout change should change only its own Board's files).  The Core2 hero layout is `src/display/hero_layout.cpp` with its geometry in `src/boards/core2/board_layout.h`.
* Keep the display engine's frame budget in mind (target 60+ FPS) — avoid blocking calls in the render/animation path.
* New mascot states go through: `src/state/app_state.h` (enum) → `src/state/state_transition.cpp` (the pure transition rules; add the host test in `tests/state_machine_test.cpp`) and, if it changes what is drawn, `src/state/state_machine.cpp` (focus/gauge chrome) → `src/animation/anim_registry.cpp` (animation mapping). If the Daemon's control panel can force the state, add its key to `status_state_from_key` in `src/api/status_payload.cpp` too. Update the state table in [docs/architecture.md](docs/architecture.md) too.
* A new input that reaches the state machine from another task (a touch gesture, a payload field, a setting) is an event, never a direct write: add a kind to `src/state/inbox.h` (and a builder), decide whether it coalesces or must queue (the overflow rule is in that header), apply it in `StateMachine::tick` in `src/state/state_machine.cpp`, and add the scenario to `tests/state_machine_test.cpp`. The threading rules are in `src/state/state_machine.h`.
* Languages are compile-time tables in `src/i18n/`: `lang_en.cpp` is the master key list (the enum of string ids is generated from it) and the fallback; `lang_pt.cpp`, `lang_nl.cpp` hold translations, and a key you omit falls back to English. Strings must be ASCII only (the on-device font has no accents: "Nao", not the accented form). Which languages a board compiles is the `-DCLAWDIO_LANG_<CODE>` flags in `platformio.ini` (English is always in; the C3 sets only `CLAWDIO_LANG_PT` to protect flash, the Core2 also `CLAWDIO_LANG_NL`; no parentheses in flags, `sh` on Linux CI rejects them). **To add a language** (say `de`): copy `src/i18n/lang_nl.cpp` to `lang_de.cpp` and translate (keep the `I18N_LANG_BEGIN(de)`/`END(de)` code), then add a `CLAWDIO_LANG_DE` block next to the PT/NL ones in `src/i18n/i18n.cpp` and the `-DCLAWDIO_LANG_DE` flag in the envs that should have it. The setup portal toggle, NVS preference and on-device cycle pick it up by themselves; also add a `de` entry to every key in `daemon/gui/i18n.py` and to `SUPPORTED_LANGUAGES` there (the daemon tests fail until every key has it). New on-screen text: add a `STR(KEY, "...")` line to `lang_en.cpp` (rotating messages use consecutive keys) and show it with `I18n::tr(S_KEY)`; never hard-code display text. Lookup logic is host-tested: `g++ -std=c++17 -I src/i18n tests/i18n_core_test.cpp && ./a.out`.

### Adding a Board (display)

1. `src/boards/<board>/board_layout.h` and `board_pins.h`: screen and sprite size, positions, `HAS_HERO_LAYOUT`/`HAS_HEADER_STRIP`/`HAS_TOUCH`, and one line `#define BOARD_LAYOUT <Name>Layout`. Geometry that a layout reads goes into a struct there (see `hero_layout_t`, `round_layout_t`): C++11 has no designated initialisers, so put the field name in a comment next to every value and give "none" values a named macro, never a bare `0`.
2. A layout module `src/display/<name>_layout.h/.cpp` with the same interface as `hero_layout.h` / `round_layout.h` (`draw`, `gauge_fill`, `placeholder_gauge_level`, `has_header_strip`, `content_dy`, `weekly_shows_reset`, `focus_clears_background`, `draw_boot_logo`), drawing from the `layout_frame_t` through `Panel`, with no lock and no Board branch in `display_engine.cpp`. End the header with `LAYOUT_INTERFACE_CHECK(<Name>Layout);` (the build fails if a signature drifts) and compile the body to nothing on the other Boards.
3. A `Panel` backend (`src/display/panel_*.cpp`) and the env in `platformio.ini` (`-I src/boards/<board>`, its `build_src_filter`).
4. Host tests: add the Board to `display_baseline_test` and `firmware_dialect_compile` in `tests/run_host_tests.sh` (include paths as in `platformio.ini`), then record its renders on purpose with `UPDATE_GOLDEN=1 bash tests/run_host_tests.sh` and review `tests/golden/display/<board>/`. Run `bash tests/run_host_tests.sh` for the rest: `display_baseline_test --dirty` (dirty layers, layer set) and the `-std=gnu++11` compile of every display file.

## Daemon / desktop app (`daemon/`)

* Python 3.12+ with [uv](https://docs.astral.sh/uv/); dependencies install on first `uv run` in `daemon/`.
* Run the CLI (`uv run python cli.py`) or the GUI (`uv run python gui/app_gui.py`) directly during development.
* The HTTP/UDP protocol (`server.py` serves the Status payload, `discovery.py`) is consumed by the firmware. A Status payload change touches exactly three places, in the same PR: the Daemon payload module `daemon/status_payload.py`, the firmware parser `src/api/status_payload.cpp`, and the golden fixtures in `tests/fixtures/status/` (the daemon pytest suite and the firmware host test `tests/status_payload_test.cpp` both read them, so a mismatch fails CI). A new field the device must act on or show continues along its route: `status_payload_t` (`src/api/status_payload.h`, filled by the parser) -> the logic task's apply path in `src/state/state_machine.cpp` (`_apply_status` / `_apply_account`, which write the Account slot or the machine's own data) -> `display_view_t` (`src/display/view_model.h`, filled in `_publish` / `_publish_usage`, and added to `display_view_equal` there so a change publishes) -> the Board layouts that draw it; add a case to `tests/state_machine_test.cpp` for the apply step. The API task only parses and posts `event_status`, it never writes state. Also update [daemon/README.md](daemon/README.md) if the payload shape or the discovery port changes.
* Multi-account: up to two accounts via `CLAWDIO_ACCOUNTS="Label=dir;Label2=dir2"` or the GUI Settings page (`daemon/accounts.py`). The payload gains optional `lbl` and a nested `a2` only with two accounts; one account keeps the old payload. Keep it backward-compatible and update `daemon/status_payload.py` (the payload module), `src/api/status_payload.cpp` (the parser) and the golden fixtures in `tests/fixtures/status/` (both test suites read them), `src/api/api_client.cpp`, `daemon/README.md` and the architecture doc together. Daemon tests: `uv run pytest` from `daemon/` (`uv sync --python 3.12` first). GUI text lives in `gui/i18n.py` (en, pt, nl for every key; English is the default); the CLI is English only.
* GUI changes: keep the three modes (Automatic, Gallery, Custom) behaving the same way in both the tray app and the CLI.

## Sprite pipeline (`assets/converter/`)

New expressions/animations start as AI-generated art, then go through `assets/converter/sprite_converter.py` to crop, align, and RLE-compress into a firmware-ready header in `assets/generated/`. Regenerate a board's full set with `python assets/converter/build_sprites.py --board c3|core2` (needs Python 3 and Pillow); the C3 set lives in `assets/generated/` and the Core2 set in `assets/generated/core2/`. See the converter's docstring for the expected input format.

## Pull requests

* Keep PRs focused — firmware and daemon changes in the same PR are fine only when one genuinely depends on the other (e.g. a protocol change).
* Describe what you tested (which board, which OS) — this project spans embedded and desktop, so "works on my machine" needs the machine specified.

## Reporting issues

Open a GitHub issue with steps to reproduce. For firmware bugs, include the board variant and any serial monitor output; for daemon/GUI bugs, include your OS and Python version.
