# ClawdIO Daemon

The daemon is the piece of software that connects Claude Code (running on your PC) to the physical ESP32 mascot. It runs locally, reads your Claude session's activity and token usage, and exposes all of that through a small HTTP server that the ESP32 polls continuously to decide which animation/expression to show on the display.

In short, the daemon does three things:

* **Collects** — watches the local Claude Code activity JSONL file (`jsonl_watcher.py`) and, optionally, queries the Anthropic API (`collector.py`) to get real session/weekly token usage.
* **Serves** — keeps that state in one place (`status_payload.py`) and exposes it over HTTP (`server.py`) at `/api/status`, in the lightweight JSON format the ESP32 firmware expects.
* **Announces itself** — responds to a UDP discovery broadcast (`discovery.py`) so the ESP32 can find the daemon's IP on the local network automatically, with no manual configuration.

---

## How to run it

There are two ways to use the daemon day to day. For normal use, the first is recommended.

### 1. ClawdIO Desktop (recommended for most users)

A dark-themed system tray app called **ClawdIO** that replaces the terminal for everyday use.

1. Download the latest installer from the project's [GitHub Releases](../../releases) page.
2. Run the installer (`ClawdIOSetup.exe` or similar). It installs per-user, doesn't require admin rights, and installs to `%LOCALAPPDATA%\Programs\ClawdIO`.
3. During install, leave "Start with Windows" checked (checked by default) so ClawdIO comes up minimized every time you boot your PC.
4. Done — ClawdIO sits in the system tray, running in Automatic mode (real usage: local JSONL + Anthropic API polling) as soon as it opens. Click the tray icon to open the window and switch modes (Gallery, Custom) at any time. Closing the window minimizes to the tray instead of exiting the process.

### 2. Terminal CLI (Rich)

The original text-mode interface is still available for anyone who prefers a terminal, or is on a dev machine where they'd rather not install anything:

```
run_cli.bat
```

or, manually:

```
uv run python cli.py
```

The CLI has the same three modes as ClawdIO Desktop (Automatic, Gallery, Custom), navigable from a terminal menu.

### USB serial (no network)

Core2 only. When the Device cannot reach the Daemon over WiFi, the Daemon can push the same Status payload over USB (`serial_sender.py`): one JSON line, `\n`-terminated, on every change plus a 5 s heartbeat. It runs alongside the HTTP server and discovery.

```
uv run python cli.py --usb                 # auto-detect the Core2 (CH9102, VID 0x1A86 / PID 0x55D4)
uv run python cli.py --usb-port COM7       # explicit port; overrides detection
```

The port is opened with DTR/RTS low so the board is not reset, and re-opened with a short backoff after an unplug. Device lines starting with `#` are firmware logs and are ignored.

**In the GUI:** Settings, "USB transport". Tick "Send status over USB" and leave the port on "Auto-detect", or pick/type a port such as `COM7` (Refresh re-lists the ports). The choice is saved and applied at once (the sender starts, restarts or stops); it is the same as the CLI flags: unticked = no flag, ticked = `--usb`, ticked with a port = `--usb-port`. These are Daemon settings only; they are not sent to the Device.

**On the device:** pick "use USB instead" in the WiFi setup portal (the Device restarts into USB mode). WiFi stays the default and keeps working unchanged.

**Requirements and caveats**

* **Windows driver:** the Core2's USB-serial chip is a WCH CH9102; install the WCH driver or no COM port appears.
* **Endpoint policy:** on a managed laptop, company endpoint/USB policy must allow a CH9102 USB serial device. Check this before relying on USB; if it is blocked, the feature cannot work on that machine.
* **Auto-detect IDs are unverified:** detection matches VID `0x1A86` / PID `0x55D4`, written from memory and not yet confirmed on a real unit. Confirm in Device Manager (the Core2's port, Details, Hardware Ids) and, if they differ or detection finds nothing, use the explicit port (`--usb-port COM7`, or the GUI port field).
* **No NTP in USB mode:** the Device does no WiFi, so it does not sync the time.
* **Getting back to WiFi:** the portal's USB button is only reachable while the setup portal is up (WiFi unconfigured or failed). From USB mode there is no portal: hold a finger on the screen while the boot logo shows to switch back to WiFi.
* **Boot noise:** only `#`-prefixed output is treated as a log. Unprefixed ESP-IDF/ROM boot messages on the port are dropped (and ignored by the Daemon).
* **Offline:** the Device shows its offline message after 15 s without a valid line (the Daemon sends a heartbeat every 5 s) and recovers by itself when lines resume.

---

## Development setup

Install [uv](https://docs.astral.sh/uv/). Inside the `daemon/` folder, `uv run` creates the environment and installs the dependencies on first use. Run either interface directly:

```
uv run python cli.py             # Terminal CLI (Rich)
uv run python cli.py --settings   # print the Device settings and their validity
uv run python gui/app_gui.py     # ClawdIO GUI (PyQt6)
```

### Building the installer yourself

The Windows installer is generated from the repository root:

```
pwsh installer/build.ps1
```

This packages the GUI with PyInstaller and builds the installer with Inno Setup. You need [Inno Setup](https://jrsoftware.org/isdl.php) installed separately on the build machine. The final installer executable is written to `installer/dist/`.

---

## Configuration

The daemon reads the following environment variables (can also use a `.env` file in the `daemon/` folder):

| Variable | Default | Description |
| :--- | :--- | :--- |
| `CLAWDIO_PORT` | `52943` (`daemon/ports.py`) | Port for the local HTTP server (`/api/status`) that the ESP32 polls. |
| `CLAWDIO_POLL_INTERVAL` | `300` (seconds) | Poll interval while a 5h window is running. Idle accounts poll every ~13 min, a prompt speeds it up to 3 min, never within 2 min of the last poll. After a rate limit or failure the daemon waits 10, 20, then 30 min (honouring `retry-after`). The 1-token message probe only runs when it cannot start a 5h window; otherwise the data goes stale. Tunables: `daemon/polling.py`. |
| `CLAWDIO_USAGE_SOURCE` | `auto` | `auto` reads the sessionless `/api/oauth/usage` endpoint and falls back to the 1-token message-header probe if it fails; `oauth` uses only the endpoint; `message` reproduces the old probe-only behaviour. The OAuth token is never refreshed. The GUI shows the active source and its health (`ok`, `degraded`, `down` with the cause); every health change is logged. |

---

## How it works

* **HTTP server** — `/api/status`, on port `52943` (`daemon/ports.py`) by default, is polled repeatedly by the ESP32 and returns a lightweight JSON payload with session/weekly usage (`s`, `w`), time until reset (`sr`, `wr`), current activity (`act`), and a few other fields.
* **UDP discovery** — on port `52944`, the daemon listens for a broadcast (`CLAWDIO_DISCOVER`) sent by the ESP32 and replies with `CLAWDIO_HERE:<port>`, letting the device find the daemon's IP on the local network automatically, with no manual IP configuration needed.
* **Claude Code credentials** — the access token is read directly from Claude Code's own credential files, in this order (`credentials.py`):
  * `~/.claude/.credentials.json`
  * `%LOCALAPPDATA%\Claude\.credentials.json` (Windows)
  * `%APPDATA%\Claude\.credentials.json` (Windows)

  If no token is found, run `claude login` to authenticate Claude Code normally — the daemon reuses that same session.

---

## Two accounts (optional)

The daemon can serve up to two Claude accounts (for example personal and work) in the same payload. Each account is a short label plus a Claude config directory (`CLAUDE_CONFIG_DIR` style) and has its own token (`<dir>/.credentials.json`, with no fallback to other accounts' tokens), JSONL watcher (`<dir>/projects`), usage estimator and activity.

* **GUI:** Settings page, two rows of label + config folder. Leave the second row empty for a single account.
* **CLI / env:** `CLAWDIO_ACCOUNTS="Pessoal=~/.claude;Trabalho=~/.claude-work"` (separate accounts with `;`). Unset means one account on `~/.claude`, exactly as before.

`/api/status` keeps the flat fields (`s, sr, w, wr, act, ok, st, ...`) for account 1 and adds `lbl` (labels are cut to 8 characters). Account 2 is a nested optional object:

```json
{ "s": 12, "sr": 140, "w": 30, "wr": 5000, "act": "idle", "ok": true, "st": false, "lbl": "Pessoal",
  "a2": { "lbl": "Trabalho", "s": 55, "sr": 90, "w": 41, "wr": 3000, "act": "building", "ok": true, "st": false } }
```

With one account the JSON is the same as before (no `lbl`, no `a2`). A logged-out or failing second account shows `"ok": false` in `a2` only. Mock-daemon testing: serve the payload above from `/api/status` to exercise the `a2` case.

**Changing the Status payload.** Three places move together: the payload module (`daemon/status_payload.py`, the only place that knows the wire keys), the firmware parser (`src/api/status_payload.cpp`) and the golden fixtures (`tests/fixtures/status/`). Callers (poller, GUI controller, CLI) pass typed facts to the module and never write keys; the tray and CLI status read the module's `snapshot()`, so they show exactly what the Device gets. Both the daemon tests and the firmware host test check the same fixtures, so drift fails CI.

Tests: `uv run pytest` from this folder.

---

## License

This project is open source. See [`LICENSE`](../LICENSE) in the repository root (MIT).
