#!/usr/bin/env python3
"""
Regenerate the logo on the WiFi setup page.

Usage:
    python assets/converter/portal_logo.py

Draws the mascot above the "Clawdio" wordmark (orange mascot, white wordmark,
transparent background, for the page's black card), writes
assets/generated/portal_logo.png and replaces the base64 data URI in
src/wifi/wifi_provisioning.cpp. Reuses the shapes from boot_logo.py.
Requires Python 3 and Pillow.
"""

import base64
import io
import re
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import boot_logo  # noqa: E402

ROOT = boot_logo.ROOT
PAGE = ROOT / "src" / "wifi" / "wifi_provisioning.cpp"
OUT = ROOT / "assets" / "generated" / "portal_logo.png"
WHITE = (255, 255, 255)


def build_image():
    """Shown at 160 css px wide, so drawn at 2x (320 px) for sharp screens."""
    m = boot_logo.mascot(150)
    wm = boot_logo.wordmark(6, WHITE)
    gap = 22
    img = Image.new("RGBA", (320, m.height + gap + wm.height), (0, 0, 0, 0))
    img.paste(m, ((img.width - m.width) // 2, 0), m)
    img.paste(wm, ((img.width - wm.width) // 2, m.height + gap), wm)
    return img


def main():
    img = build_image()
    OUT.parent.mkdir(parents=True, exist_ok=True)
    buf = io.BytesIO()
    # Two flat colours plus edge blends: a 32-colour palette is visually identical
    # and several times smaller (the page lives in flash on the C3 too).
    img = img.quantize(32, method=Image.Quantize.FASTOCTREE)
    img.save(buf, "PNG", optimize=True)
    OUT.write_bytes(buf.getvalue())
    uri = "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode()

    src = PAGE.read_text(encoding="utf-8")
    new, n = re.subn(r'(<img class="logo" src=")data:image/png;base64,[A-Za-z0-9+/=]+(")',
                     lambda m: m.group(1) + uri + m.group(2), src)
    if n != 1:
        sys.exit(f"expected one logo <img> in {PAGE}, found {n}")
    PAGE.write_text(new, encoding="utf-8", newline="")
    print(f"{OUT} ({img.width}x{img.height}, {len(buf.getvalue())} bytes), page updated")


if __name__ == "__main__":
    main()
