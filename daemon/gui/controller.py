"""
DaemonController — the ONLY module in daemon/gui/ that imports the flat
daemon-core modules (server, daemon.py, jsonl_watcher.py, expressions.py,
credentials.py). Every other GUI file (main_window.py, tray.py, ...) must
go through this controller instead of importing those modules directly —
that keeps the sys.path bootstrap (needed because those modules aren't a
real package) in exactly one place: app_gui.py, which is guaranteed to run
before this module is imported.

Mirrors daemon/cli.py's behavior 1:1:
  - Automatic mode      -> daemon_core.run_automatic() in a background
                            thread (mirrors cli.run_automatic_mode).
  - Gallery / "fixar"    -> status_payload.default.set_mode_override(expr["state"]) once
                            (mirrors cli._send_expression / fix_single_expression).
  - Custom loop          -> a QTimer cycling through a picked sequence
                            (mirrors cli.configurable_loop, but event-loop
                            driven instead of a sleeping thread).
  - Unlock ("Destravar") -> status_payload.default.clear_mode_override() only.
                            It does NOT touch the automatic-loop thread,
                            exactly like cli._unlock().

Invariant enforced here (same as the CLI's menu structure, which only ever
lets one mode "drive" the shared state at a time): entering gallery mode,
custom mode, or starting a custom loop always stops the automatic-mode
thread first; starting automatic mode always stops the custom loop first.
"""

import threading
import socket

from PyQt6.QtCore import QObject, QTimer, pyqtSignal

from gui import i18n

import device_settings
import serial_sender
import server
import status_payload
import usb_runner
import usb_settings
import daemon as daemon_core
from jsonl_watcher import JsonlWatcher
from accounts import load_accounts, parse_accounts
from expressions import EXPRESSIONS, get_expression
from credentials import get_claude_token

from ports import DEFAULT_PORT


def local_ip():
    """Best-effort LAN IP for display purposes only (mirrors cli.py's _local_ip)."""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"


class DaemonController(QObject):
    """Owns every background engine and is the single source of truth for
    "which mode is currently driving the shared state" in the GUI."""

    MODE_AUTOMATIC = "automatic"
    MODE_GALLERY = "gallery"
    MODE_CUSTOM = "custom"

    # Emitted on every ~1s poll of the payload snapshot.
    stateChanged = pyqtSignal(dict)
    # Emitted whenever the active mode changes (one of MODE_*).
    modeChanged = pyqtSignal(str)
    # Emitted right after an expression is explicitly sent (key, label).
    expressionSent = pyqtSignal(str, str)

    def __init__(self, port=DEFAULT_PORT, poll_interval=device_settings.DEFAULT_POLL_INTERVAL, parent=None):
        super().__init__(parent)
        self.port = port
        self.poll_interval = poll_interval
        self.local_ip = local_ip()

        self._bootstrapped = False
        self.accounts = load_accounts()
        self.watcher = JsonlWatcher(self.accounts[0].projects_dir)

        self._auto_stop_event = None
        self._auto_thread = None
        self._usb = usb_runner.SenderRunner()

        self._custom_loop_timer = QTimer(self)
        self._custom_loop_timer.timeout.connect(self._advance_custom_loop)
        self._custom_loop_sequence = []
        self._custom_loop_index = 0

        self.current_mode = self.MODE_AUTOMATIC

        self._poll_timer = QTimer(self)
        self._poll_timer.setInterval(1000)
        self._poll_timer.timeout.connect(self._poll_state)

    # ------------------------------------------------------------------
    # Lifecycle
    # ------------------------------------------------------------------
    def start(self):
        """Boots the HTTP/UDP servers + JSONL watcher and starts polling.
        Safe to call only once per process (daemon_core.bootstrap's own rule)."""
        if self._bootstrapped:
            return
        daemon_core.bootstrap(self.port)
        self.watcher.start()
        self._poll_timer.start()
        self._bootstrapped = True

    def shutdown(self):
        """Cleanly stops every background engine. Call this before QApplication.quit()."""
        self.stop_automatic_mode()
        self.stop_custom_loop()
        self.set_usb_settings(None)
        self._poll_timer.stop()
        self.watcher.stop()

    # ------------------------------------------------------------------
    # Shared-state polling (feeds the dashboard / tray tooltip)
    # ------------------------------------------------------------------
    def _poll_state(self):
        try:
            state = status_payload.default.snapshot()
            state["device_connected"] = server.device_connected()
        except Exception:
            return
        self.stateChanged.emit(state)

    def get_state(self):
        """One-off synchronous read, e.g. for populating a page on tab-enter."""
        return status_payload.default.snapshot()

    # ------------------------------------------------------------------
    # Expression list (for the gallery / custom pages)
    # ------------------------------------------------------------------
    @staticmethod
    def expressions():
        return EXPRESSIONS

    # ------------------------------------------------------------------
    # Sending / unlocking a single expression
    # ------------------------------------------------------------------
    def send_expression(self, key):
        expr = get_expression(key)
        if not expr:
            return
        status_payload.default.set_mode_override(expr["state"])
        self.expressionSent.emit(expr["key"], expr["label"])

    def unlock(self):
        """Hands control back to the firmware's own state machine (cli.py's _unlock)."""
        status_payload.default.clear_mode_override()

    def set_language(self, code):
        """Sets the Device language in the Status payload (None = "use the Device's
        own setting": left out, so the Setup portal's choice survives). This is
        the Device language only; the GUI's own on-screen language is handled by
        gui.i18n and must never be passed here. The firmware applies `lang` only
        when present, so un-setting it takes effect after the Device restarts."""
        if code not in i18n.SUPPORTED_LANGUAGES:
            code = None  # "use the Device's own setting": left out of the payload
        status_payload.default.set_language(code)

    def set_device_settings(self, settings):
        """Pushes the Device settings into the Status payload; unset ones are
        left out (device_settings.apply)."""
        device_settings.apply(status_payload.default, settings)

    def set_usb_settings(self, settings):
        """Starts, retargets or stops the USB serial sender to match the USB
        settings (None = stop). Daemon-side only: nothing goes into the Status payload."""
        if settings is None:
            self._usb.stop()
        else:
            self._usb.apply(settings)

    @staticmethod
    def list_usb_ports():
        """Serial port names for the settings picker (Core2 first). Only lists; opens nothing."""
        try:
            return usb_settings.port_choices(serial_sender.list_serial_ports())
        except Exception:
            return []

    # ------------------------------------------------------------------
    # Automatic mode
    # ------------------------------------------------------------------
    def is_automatic_running(self):
        return self._auto_thread is not None and self._auto_thread.is_alive()

    def start_automatic_mode(self):
        self.stop_custom_loop()
        self.unlock()
        if not self.is_automatic_running():
            self._auto_stop_event = threading.Event()
            self._auto_thread = threading.Thread(
                target=daemon_core.run_automatic,
                args=(self.poll_interval, self.watcher, self._auto_stop_event, self.accounts),
                daemon=True,
            )
            self._auto_thread.start()
        self.current_mode = self.MODE_AUTOMATIC
        self.modeChanged.emit(self.current_mode)

    def stop_automatic_mode(self):
        if self._auto_stop_event is not None:
            self._auto_stop_event.set()
        if self._auto_thread is not None and self._auto_thread.is_alive():
            self._auto_thread.join(timeout=3)
        self._auto_thread = None
        self._auto_stop_event = None

    def set_accounts(self, spec):
        """Applies a "Label=dir;Label2=dir2" account list (max 2). The account 1
        watcher is rebuilt for its config dir, and automatic mode restarts if it
        was running so tokens, estimators and watchers all follow the change."""
        accounts = parse_accounts(spec)
        if accounts == self.accounts:
            return
        was_running = self.is_automatic_running()
        self.stop_automatic_mode()
        self.accounts = accounts
        if self._bootstrapped:
            self.watcher.stop()
        self.watcher = JsonlWatcher(accounts[0].projects_dir)
        if self._bootstrapped:
            self.watcher.start()
        if was_running:
            self.start_automatic_mode()

    def set_poll_interval(self, seconds):
        """Applied to the next automatic-mode fetch cycle; if automatic mode is
        currently running, restarts it so the new interval takes effect now."""
        self.poll_interval = int(seconds)
        if self.is_automatic_running():
            self.start_automatic_mode()

    # ------------------------------------------------------------------
    # Gallery / custom "pick one" pages — both just stop the other engines
    # and let the page itself call send_expression()/unlock() on demand.
    # ------------------------------------------------------------------
    def enter_gallery_mode(self):
        self.stop_automatic_mode()
        self.stop_custom_loop()
        self.current_mode = self.MODE_GALLERY
        self.modeChanged.emit(self.current_mode)

    def enter_custom_mode(self):
        self.stop_automatic_mode()
        self.stop_custom_loop()
        self.current_mode = self.MODE_CUSTOM
        self.modeChanged.emit(self.current_mode)

    # ------------------------------------------------------------------
    # Custom loop (QTimer-driven; mirrors cli.py's configurable_loop)
    # ------------------------------------------------------------------
    def start_custom_loop(self, keys, interval_seconds):
        sequence = [e for e in (get_expression(k) for k in keys) if e is not None]
        if not sequence:
            return False
        self.stop_automatic_mode()
        self._custom_loop_sequence = sequence
        self._custom_loop_index = 0
        self._custom_loop_timer.setInterval(max(1, int(interval_seconds * 1000)))
        self.send_expression(sequence[0]["key"])
        self._custom_loop_timer.start()
        self.current_mode = self.MODE_CUSTOM
        self.modeChanged.emit(self.current_mode)
        return True

    def _advance_custom_loop(self):
        if not self._custom_loop_sequence:
            return
        self._custom_loop_index = (self._custom_loop_index + 1) % len(self._custom_loop_sequence)
        expr = self._custom_loop_sequence[self._custom_loop_index]
        self.send_expression(expr["key"])

    def is_custom_loop_running(self):
        return self._custom_loop_timer.isActive()

    def stop_custom_loop(self):
        if self._custom_loop_timer.isActive():
            self._custom_loop_timer.stop()
        self._custom_loop_sequence = []
        self._custom_loop_index = 0

    # ------------------------------------------------------------------
    # Misc
    # ------------------------------------------------------------------
    def has_claude_token(self):
        return bool(get_claude_token())
