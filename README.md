<div align="center">
  <img src="imgs/product_3.png" alt="Clawdio Banner" width="800"/>

  # Clawdio
  **Your Claude Code Desktop Companion**

  [![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
  [![Platform: ESP32-C3](https://img.shields.io/badge/platform-ESP32--C3-blue)](#hardware)
  [![Made with PlatformIO](https://img.shields.io/badge/firmware-PlatformIO-orange)](https://platformio.org/)
</div>

Bring your desktop to life with **Clawdio**, an open-source animated companion that monitors your **Claude Code** usage in real time.

Powered by an **ESP32 SuperMini C3** with a **GC9A01 round display** (or an **M5Stack Core2**), Clawdio reacts to your coding activity with expressive pixel-art animations, making your token usage fun and easy to monitor at a glance.

Whether you're coding for hours or waiting for your weekly reset, Clawdio always lets you know how your Claude session is doing.

No cloud account, no subscription, no app store. It's a local HTTP server talking to a $5 microcontroller over your own WiFi network.

---

## Features

<div align="center">
  <img src="imgs/product_4.png" alt="Clawdio Features" width="600"/>
</div>

* **24 unique animated expressions** reacting to your Claude Code activity.
* **Real-time usage monitoring**: A progress arc around the screen shows session (5h) and weekly (7d) quota usage.
* **Automatic monitoring mode** and **Custom mode**.
* **Windows desktop companion application** (Runs silently in the system tray; the tooltip shows whether a device is connected, the usage source health and each account's login state).
* **Auto-start with Windows**.
* **Multilingual out of the box**: English (default), Portuguese and Dutch, on the device and in the desktop app. The C3 build ships English and Portuguese only (flash); the Core2 build has all three. Adding a language is one file, see [CONTRIBUTING.md](CONTRIBUTING.md).
* **USB-C powered** (ESP32 SuperMini C3, or M5Stack Core2).
* **Two boards**: the original round-display ESP32-C3 build, and an M5Stack Core2 build on its 320x240 touch screen.
* **Reliable usage numbers**: the daemon reads Claude's usage endpoint as its primary source and falls back to message headers if it fails. Source health (ok, degraded or down) shows in the app and is logged. Polling is window-safe: it never starts a 5h window just to read usage.
* **CLI status line** showing the usage source and its health in the terminal.
* **Optional second Claude account** (Core2): swap between two accounts by touch.
* **Safe local communication** between the PC application and the ESP32 (No cloud needed).
* **Beautiful pixel-art animations** running at 60+ FPS on a custom display engine.
* **Lightweight and easy to install**.
* **Fully Open Source**.

---

## Animated Expressions

Clawdio comes alive with **24 different reactions**, making it feel like a real desktop companion.

<div align="center">
  <img src="imgs/expressions_en.png" alt="Clawdio Expressions Reference Sheet" width="800"/>
</div>

---

## Privacy First

Clawdio communicates **locally** between your computer and the ESP32 over your WiFi/USB.
No external servers are required. No token usage data is uploaded anywhere.

---

## Hardware

<div align="center">
  <img src="imgs/product_1.jpg" alt="Clawdio Hardware" width="400"/>
  <img src="imgs/product_2.jpg" alt="Clawdio Assembly" width="400"/>
</div>

* **ESP32 SuperMini C3** (RISC-V 32-bit, WiFi built-in, USB-C)
* **GC9A01 Round LCD Display** (1.28", 240x240, SPI)
* **USB-C cable** (Power + flashing)
* **3D printed enclosure** (Download from [MakerWorld](https://makerworld.com/pt/models/3124939-clawdio-your-claude-code-companion#profileId-3525778))
* A few short wires (No resistors or level shifters needed, runs straight off 3.3V)

### Alternative board: M5Stack Core2 (v1.3)

The firmware also builds for the M5Stack Core2 (`pio run -e m5stack-core2`). No wiring is needed: the screen, touch and power chip are on the board. It uses a 320x240 layout with the mascot on the left and the session (5h) arc and a weekly (7d) bar along the bottom, both showing what is left, plus a header strip when two accounts are configured (see below). Details and status: [docs/ports/core2.md](docs/ports/core2.md).

Status: the Core2 port is verified on a Core2 v1.3. The full on-device test checklist (boot and WiFi, daemon, visuals, behaviour, power, accounts, touch) is done, see [docs/ports/core2.md](docs/ports/core2.md), and a boot log from the unit is in [docs/ports/core2-boot.log](docs/ports/core2-boot.log). Not tested: the AXP192 board variant (the test unit has an AXP2101 power chip). The C3 build is compile-only for the changes made for the Core2: it builds in CI but has not been re-run on C3 hardware.

**Windows USB driver.** The Core2 uses a WCH CH9102 USB-serial chip. If Windows does not show a COM port when you plug it in, install the WCH CH9102 driver before flashing.

**Two accounts.** The Windows app can serve up to two Claude accounts (a label plus a Claude config folder each; Settings page, or `CLAWDIO_ACCOUNTS` for the CLI, see [daemon/README.md](daemon/README.md)). On the Core2 the screen shows one account at a time. With two accounts a header strip shows the label, page dots and a dot for the other account's activity; swipe horizontally or tap the header strip to swap accounts. With one account there is no strip and touch does not swap. The C3 build ignores the second account.

### Wiring Diagram (ESP32-C3)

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

## Easy Assembly & Installation

### 1. The Hardware
1. **Wire the display** to the ESP32-C3 following the table above.
2. **Flash the firmware** using PlatformIO or web flasher. (You can download the compiled `firmware.bin` from the [Releases](../../releases) page).
3. **Print the enclosure** (files available on [MakerWorld](https://makerworld.com/pt/models/3124939-clawdio-your-claude-code-companion#profileId-3525778)) and seat the components.

<div align="center">
  <img src="imgs/product_5.png" alt="Setup" width="600"/>
</div>

### 2. The Software (Windows)
Clawdio includes an easy-to-install Windows companion application.
1. Download the latest `Clawdio_Installer.exe` from the [Releases](../../releases) page.
2. Run it (no admin rights needed).
3. It starts automatically with Windows and sits in the system tray.

### 3. The WiFi Setup Portal
Clawdio has a self-hosted WiFi setup portal (the page shows the Clawdio logo). When the device has no WiFi credentials, its screen shows numbered steps:
1. **Join WiFi:** `ClawdIO-Setup`. Connect to that network from your phone or PC.
2. **Open browser:** `192.168.4.1`.
3. Pick your home network, enter the password, and you are good to go!

If the device cannot connect with its saved credentials (for example the password changed), it clears them after **3 failed connection attempts** and reopens the portal, so you are never stuck.

---

## For Developers

<div align="center">
  <img src="imgs/product_6.png" alt="Development" width="600"/>
</div>

### Building the Firmware
The firmware is built with [PlatformIO](https://platformio.org/).
```bash
# Build and flash (ESP32-C3)
pio run -e esp32-super-mini -t upload
# Build and flash (M5Stack Core2)
pio run -e m5stack-core2 -t upload
# Watch logs
pio device monitor
```

Copy `src/config/secrets.example.h` to `src/config/secrets.h` first. Both boards are compile-checked in CI (the job summary shows flash and RAM). The Core2 env compiles in English, Portuguese and Dutch; the C3 env English and Portuguese only (see `build_flags` in `platformio.ini`). See [CONTRIBUTING.md](CONTRIBUTING.md).

### Building the Windows Installer
If you want to build the `.exe` yourself instead of downloading from Releases:
```powershell
pwsh installer/build.ps1
```
*(Requires PyInstaller and Inno Setup installed).*

---

## Open Source & Credits

Both the firmware and the Windows application are completely open source. The firmware and desktop application were developed with the assistance of **Claude**, showcasing Claude Code in the creation of its own desktop companion.

Contributions, ideas, bug reports, and feature requests are always welcome!

### Credits
This project was inspired by several amazing community projects.

* **ESP32 SuperMini Holder**: The internal mounting system was designed using the excellent [Slim Case for ESP32-C3 Super Mini](https://makerworld.com/pt/models/1212573-slim-case-for-esp32-c3-super-mini) by **scross01**. Thank you for making this available!
* **Claude Usage Monitoring**: The desktop monitoring logic and GUI base was inspired by the [Claudial](https://github.com/Moge800/Claudial) project by **Moge800**. Special thanks for the inspiration!

---

## Why Clawdio?

<div align="center">
  <img src="imgs/product_7.png" alt="Clawdio Desk" width="800"/>
</div>

Clawdio transforms a simple token monitor into a fun desktop companion with personality.
Instead of checking usage statistics manually, you'll always know how your Claude Code session is doing through expressive animations, making your workspace a little more alive every day.

**Happy printing!**
