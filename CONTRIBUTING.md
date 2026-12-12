# Contributing to ClawdIO

Thanks for considering a contribution! ClawdIO has two independent halves — pick whichever matches what you're changing.

## Firmware (`src/`)

* Toolchain: [PlatformIO](https://platformio.org/), Arduino core for ESP32.
* Copy `src/config/secrets.example.h` to `src/config/secrets.h` (PowerShell: `Copy-Item src/config/secrets.example.h src/config/secrets.h`; CI does this itself) and fill in your own WiFi/daemon settings before building — never commit `secrets.h`.
* Two envs: `esp32-super-mini` (ESP32-C3 + round GC9A01) and `m5stack-core2` (320x240, M5GFX backend). Build/flash one with `pio run -e <env> -t upload`. Logs: `pio device monitor`. CI (`.github/workflows/build-firmware.yml`) compile-checks both and posts flash/RAM per env in the job summary; add new boards to its matrix.
* Per-board constants (screen size, sprite size, gauge and text positions, touch) live in `src/boards/<board>/board_layout.h` and `board_pins.h`. The display backend is chosen per env in `platformio.ini` (`build_src_filter`): `display/panel_gc9a01.cpp` for the C3, `display/panel_m5gfx.cpp` for the Core2.
* The C3 is close to its flash limit (about 82%), so keep shared code lean. Board-specific code (e.g. touch, behind `HAS_TOUCH`) must stay out of the C3 build.
* Core2 on Windows: the USB-serial chip is a WCH CH9102; install the WCH driver if no COM port appears. The port plan and status are in [docs/ports/core2.md](docs/ports/core2.md).
* Keep the display engine's frame budget in mind (target 60+ FPS) — avoid blocking calls in the render/animation path.
* New mascot states go through: `src/state/app_state.h` (enum) → `src/state/state_machine.cpp` (transition logic) → `src/animation/anim_registry.cpp` (animation mapping). Update the state table in [docs/architecture.md](docs/architecture.md) too.

## Daemon / desktop app (`daemon/`)

* Python 3.12+. `pip install -r daemon/requirements.txt`.
* Run the CLI (`python cli.py`) or the GUI (`python gui/app_gui.py`) directly during development.
* The HTTP/UDP protocol (`server.py`, `discovery.py`) is consumed by the firmware — if you change the JSON payload shape or the discovery port, update the firmware side and [daemon/README.md](daemon/README.md) in the same PR.
* Multi-account: up to two accounts via `CLAWDIO_ACCOUNTS="Label=dir;Label2=dir2"` or the GUI Settings page (`daemon/accounts.py`). The payload gains optional `lbl` and a nested `a2` only with two accounts; one account keeps the old payload. Keep it backward-compatible and update `src/api/api_client.cpp`, `daemon/README.md` and the architecture doc together. Daemon tests: `python -m pytest tests` from `daemon/`.
* GUI changes: keep the three modes (Automatic, Gallery, Custom) behaving the same way in both the tray app and the CLI.

## Sprite pipeline (`assets/converter/`)

New expressions/animations start as AI-generated art, then go through `assets/converter/sprite_converter.py` to crop, align, and RLE-compress into a firmware-ready header in `assets/generated/`. Regenerate a board's full set with `python assets/converter/build_sprites.py --board c3|core2` (needs Python 3 and Pillow); the C3 set lives in `assets/generated/` and the Core2 set in `assets/generated/core2/`. See the converter's docstring for the expected input format.

## Pull requests

* Keep PRs focused — firmware and daemon changes in the same PR are fine only when one genuinely depends on the other (e.g. a protocol change).
* Describe what you tested (which board, which OS) — this project spans embedded and desktop, so "works on my machine" needs the machine specified.

## Reporting issues

Open a GitHub issue with steps to reproduce. For firmware bugs, include the board variant and any serial monitor output; for daemon/GUI bugs, include your OS and Python version.
