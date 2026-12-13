<div align="center">
  <img src="imgs/product_3.png" alt="Clawdio Banner" width="800"/>

  # Clawdio for M5Stack Core2
  **Your Claude Code Desktop Companion**

  [![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
  [![Platform: M5Stack Core2](https://img.shields.io/badge/platform-M5Stack%20Core2-blue)](#hardware)
  [![Made with PlatformIO](https://img.shields.io/badge/firmware-PlatformIO-orange)](https://platformio.org/)
</div>

Bring your desktop to life with **Clawdio**, an open-source animated companion that monitors your **Claude Code** usage in real time.

This fork is built around the **M5Stack Core2**: a ready-made device with a 320x240 touch screen, so there is **nothing to wire, solder or print**. Flash it from your browser, set up its WiFi from your phone, and Clawdio reacts to your coding activity with expressive pixel-art animations and shows how much of your session (5h) and weekly (7d) quota is left.

No cloud account, no subscription, no app store. It's a local HTTP server talking to a microcontroller over your own WiFi network.

> **Credits.** Clawdio was created by [cegware](https://github.com/cegware/clawdio) for an ESP32-C3 with a round display. All the mascot art, the display engine and the original idea come from that project, and this fork would not exist without it. This fork focuses on the Core2 (easier to build and install) and adds the Core2 port, two accounts, touch, more languages, a more robust usage daemon and a self-installing Windows app. The original C3 build still works, see [Original C3 build](#original-c3-build).

---

## Quick start

You need an **M5Stack Core2 (v1.3)**, a USB-C data cable and a Windows PC.

1. **Flash the firmware.** Open the **[web flasher](https://3dengelen.github.io/clawdio/)** in Chrome or Edge, plug in the Core2, click *Install*. No tools needed. (See [Flashing](#flashing) for other ways.)
2. **Set up WiFi.** The Core2 shows the steps: join the WiFi `ClawdIO-Setup`, open `192.168.4.1`, pick your network.
3. **Install the Windows app.** Download `ClawdIOSetup-*.exe` from the [Releases](../../releases) page and run it (no admin rights). It starts with Windows and sits in the system tray. The Core2 finds it on your network by itself.
4. Make sure Claude Code is logged in on the PC (`claude login`). Done.

---

## Features

<div align="center">
  <img src="imgs/product_4.png" alt="Clawdio Features" width="600"/>
</div>

* **24 unique animated expressions** reacting to your Claude Code activity.
* **Real-time usage monitoring**: a session (5h) arc and a weekly (7d) bar show what is left.
* **Two Claude accounts**: swap between them by swiping or tapping the header strip.
* **Reliable usage numbers**: the daemon reads Claude's usage endpoint as its primary source and falls back to message headers if it fails. Source health (ok, degraded or down) shows in the app and is logged. Polling is window-safe: it never starts a 5h window just to read usage.
* **CLI status line** showing the usage source and its health in the terminal.
* **Windows tray app**: runs silently, starts with Windows. The tooltip shows whether a device is connected, the usage source health and each account's login state.
* **Automatic monitoring mode**, a gallery of all expressions and a custom mode.
* **Multilingual**: English (default), Portuguese and Dutch, on the device and in the desktop app. Adding a language is one file, see [CONTRIBUTING.md](CONTRIBUTING.md).
* **Safe local communication** between the PC and the device (no cloud).
* **Beautiful pixel-art animations** on a custom display engine.
* **Fully open source.**

---

## Animated Expressions

Clawdio comes alive with **24 different reactions**, making it feel like a real desktop companion.

<div align="center">
  <img src="imgs/expressions_en.png" alt="Clawdio Expressions Reference Sheet" width="800"/>
</div>

---

## Privacy First

Clawdio communicates **locally** between your computer and the device over your WiFi.
No external servers are required. No token usage data is uploaded anywhere.

---

## Hardware

* **M5Stack Core2 v1.3** (ESP32, 320x240 touch screen, USB-C). Screen, touch and power chip are on the board, so no wiring is needed.
* **USB-C data cable** (power and flashing).

The layout shows the mascot on the left, the session (5h) arc and a weekly (7d) bar along the bottom, both showing what is left, plus a header strip when two accounts are configured. Details and test status: [docs/ports/core2.md](docs/ports/core2.md).

Status: the port is verified on a Core2 v1.3. The full on-device test checklist (boot and WiFi, daemon, visuals, behaviour, power, accounts, touch) is done, and a boot log from the unit is in [docs/ports/core2-boot.log](docs/ports/core2-boot.log). Not tested: the AXP192 board variant (the test unit has an AXP2101 power chip).

**Windows USB driver.** The Core2 uses a WCH CH9102 USB-serial chip. If Windows does not show a COM port when you plug it in, install the WCH CH9102 driver before flashing.

**Two accounts.** The Windows app can serve up to two Claude accounts (a label plus a Claude config folder each; Settings page, or `CLAWDIO_ACCOUNTS` for the CLI, see [daemon/README.md](daemon/README.md)). The screen shows one account at a time. With two accounts a header strip shows the label, page dots and a dot for the other account's activity; swipe horizontally or tap the header strip to swap accounts. With one account there is no strip and touch does not swap.

---

## Installation

### 1. Flashing

**Web flasher (easiest).** Open **https://3dengelen.github.io/clawdio/** in Chrome or Edge, plug in the Core2, click *Install* and pick its serial port. Flashing erases the saved WiFi, so you set it up again afterwards.

**Manual image.** Every [release](../../releases) has a single `clawdio-core2.bin`. Flash it at offset 0 with [esptool](https://github.com/espressif/esptool):
```bash
esptool.py --chip esp32 --baud 460800 write_flash 0x0 clawdio-core2.bin
```

**Build it yourself.** See [For Developers](#for-developers).

### 2. The WiFi Setup Portal
Clawdio has a self-hosted WiFi setup portal (the page shows the Clawdio logo). When the device has no WiFi credentials, its screen shows numbered steps:
1. **Join WiFi:** `ClawdIO-Setup`. Connect to that network from your phone or PC.
2. **Open browser:** `192.168.4.1`.
3. Pick your home network, enter the password, and you are good to go!

If the device cannot connect with its saved credentials (for example the password changed), it clears them after **3 failed connection attempts** and reopens the portal, so you are never stuck.

### 3. The Software (Windows)
Clawdio includes an easy-to-install Windows companion application.
1. Download the latest `ClawdIOSetup-*.exe` from the [Releases](../../releases) page.
2. Run it (no admin rights needed).
3. It starts automatically with Windows and sits in the system tray.

Without the Windows app you can run the daemon from a terminal: `uv run python cli.py` in `daemon/`. Usage source, polling and accounts are configured with environment variables, see [daemon/README.md](daemon/README.md).

---

## For Developers

<div align="center">
  <img src="imgs/product_6.png" alt="Development" width="600"/>
</div>

### Building the Firmware
The firmware is built with [PlatformIO](https://platformio.org/).
```bash
# Build and flash (M5Stack Core2)
pio run -e m5stack-core2 -t upload
# Watch logs
pio device monitor
```

Copy `src/config/secrets.example.h` to `src/config/secrets.h` first. Leave the placeholder WiFi name in place and the device starts in the setup portal. Both boards are compile-checked in CI (the job summary shows flash and RAM). The Core2 env compiles in English, Portuguese and Dutch; the C3 env English and Portuguese only (see `build_flags` in `platformio.ini`). See [CONTRIBUTING.md](CONTRIBUTING.md).

### Releases and the web flasher
Pushing a `v*` tag runs `.github/workflows/release-firmware.yml`. It builds the Core2 firmware from `secrets.example.h`, merges it into `clawdio-core2.bin`, attaches that to the release and publishes the web flasher (`web-flasher/`) to GitHub Pages. One-time setup: in the repo settings, set Pages > Source to **GitHub Actions**. The workflow can also be started by hand to refresh the flasher.

### Building the Windows Installer
If you want to build the `.exe` yourself instead of downloading from Releases:
```powershell
pwsh installer/build.ps1
```
*(Requires PyInstaller and Inno Setup installed).*

---

## Original C3 build

The firmware still builds for the original hardware: an **ESP32 SuperMini C3** with a **GC9A01 round display** (1.28", 240x240, SPI), a few short wires (no resistors or level shifters, 3.3V), and a 3D printed enclosure from [MakerWorld](https://makerworld.com/pt/models/3124939-clawdio-your-claude-code-companion#profileId-3525778). It shows the single-account round layout, English and Portuguese only. The C3 build is compile-only for the changes made for the Core2: it builds in CI but has not been re-run on C3 hardware. Build and flash it with `pio run -e esp32-super-mini -t upload`; there is no web flasher image for it.

<div align="center">
  <img src="imgs/product_1.jpg" alt="Clawdio C3 hardware" width="400"/>
  <img src="imgs/product_2.jpg" alt="Clawdio C3 assembly" width="400"/>
</div>

| GC9A01 pin | ESP32-C3 pin | Type |
|---|---|---|
| VDD | 3.3V | Power |
| GND | GND | Ground |
| SCL | GPIO 4 | SPI clock |
| SDA | GPIO 5 | SPI data (MOSI) |
| CS | GPIO 6 | Control |
| DC | GPIO 7 | Control |
| RST | GPIO 10 | Control |

---

## Open Source & Credits

Both the firmware and the Windows application are completely open source. The firmware and desktop application were developed with the assistance of **Claude**, showcasing Claude Code in the creation of its own desktop companion.

Contributions, ideas, bug reports, and feature requests are always welcome!

### Credits
* **Clawdio** was created by [cegware](https://github.com/cegware/clawdio). The mascot, animations and display engine are theirs. Thank you!
* **ESP32 SuperMini Holder**: the C3 enclosure's mounting system uses the [Slim Case for ESP32-C3 Super Mini](https://makerworld.com/pt/models/1212573-slim-case-for-esp32-c3-super-mini) by **scross01**.
* **Claude Usage Monitoring**: the desktop monitoring logic and GUI base was inspired by the [Claudial](https://github.com/Moge800/Claudial) project by **Moge800**.

---

<div align="center">
  <img src="imgs/product_7.png" alt="Clawdio Desk" width="800"/>
</div>

Clawdio transforms a simple token monitor into a fun desktop companion with personality. Instead of checking usage statistics manually, you'll always know how your Claude Code session is doing through expressive animations, making your workspace a little more alive every day.
