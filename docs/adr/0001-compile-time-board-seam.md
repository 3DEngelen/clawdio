# Boards are chosen at compile time, behind a Panel seam and per-board layout headers

Each **Board** is a separate PlatformIO env. The env picks a display backend (`build_src_filter`) and puts that Board's `board_layout.h` and `board_pins.h` on the include path. Features such as touch, the header strip and the hero layout are switched with compile-time flags. We chose this over runtime board detection and over one shared 240×240 layout. The upstream ESP32-C3 build has to stay byte-for-byte unaffected so the port can go upstream as small PRs. The two boards also differ in panel driver, touch, sprite size (128 vs 176 px) and screen shape, so neither image needs the other's code.

## Consequences

- The C3 env is verified only by compiling: nobody on this fork has C3 hardware. Every change that touches shared code must keep `esp32-super-mini` building in CI.
- Layout geometry belongs in `src/boards/<board>/`, not in shared display code.
