#!/usr/bin/env python3
"""
Regenerate the sprite headers for one board.

Usage:
    python assets/converter/build_sprites.py --board c3|core2

Loops over every expression sheet in imgs/ (expr_<name>.png), runs the
unchanged sprite_converter.py with the board's frame size, and writes
sprite_<name>.h into the board's output directory:

    c3     128 px  ->  assets/generated/
    core2  176 px  ->  assets/generated/core2/

The core2 run also writes logo_clawdio.h, the full-screen boot logo.

Each PlatformIO env adds its directory to the include path, so the firmware
includes the headers by bare name (sprite_idle.h) with no board conditionals.
Requires Python 3 and Pillow.
"""

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONVERTER = Path(__file__).resolve().with_name("sprite_converter.py")
SHEETS_DIR = ROOT / "imgs"

# board -> (frame size in px, output dir). Frame size must match
# SPRITE_WIDTH/HEIGHT in that board's board_layout.h.
BOARDS = {
    "c3": (128, ROOT / "assets" / "generated"),
    "core2": (176, ROOT / "assets" / "generated" / "core2"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--board", required=True, choices=sorted(BOARDS))
    args = parser.parse_args()

    size, out_dir = BOARDS[args.board]
    sheets = sorted(SHEETS_DIR.glob("expr_*.png"))
    if not sheets:
        sys.exit(f"No expr_*.png sheets found in {SHEETS_DIR}")

    for sheet in sheets:
        name = sheet.stem[len("expr_"):]
        print(f"[{args.board}] {name} ({size}x{size})")
        subprocess.run(
            [sys.executable, str(CONVERTER), str(sheet), name,
             "--output-dir", str(out_dir),
             "--frame-width", str(size), "--frame-height", str(size)],
            check=True, stdout=subprocess.DEVNULL,
        )

    print(f"Wrote {len(sheets)} headers to {out_dir}")

    if args.board == "core2":
        # The C3 keeps its Anthrive logo; only Core2 gets the full-screen Clawdio one.
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        from boot_logo import render
        print(f"Wrote {render(out_dir)}")


if __name__ == "__main__":
    main()
