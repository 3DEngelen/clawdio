"""Starting, stopping and re-targeting the USB sender: the CLI's one-shot startup and the
GUI's SenderRunner. Holds no Qt, so it is testable.

Imports run one way: usb_runner -> usb_settings -> serial_sender.
"""
import threading

import serial_sender
import usb_settings


def parse_usb_args(argv):
    """CLI flags: --usb enables the sender (auto-detecting the port); --usb-port NAME
    enables it on that port, which overrides detection. Returns None when disabled,
    else the port name (serial_sender.AUTO_DETECT, "", to detect). A port name that
    usb_settings.validate rejects (empty, or with whitespace) exits with a message."""
    argv = list(argv)
    name = None
    if "--usb-port" in argv:
        i = argv.index("--usb-port")
        if i + 1 >= len(argv) or argv[i + 1].startswith("--"):
            raise SystemExit("--usb-port needs a port name, e.g. --usb-port COM7")
        name = argv[i + 1]
        settings = usb_settings.UsbSettings(enabled=True, port=name)
        if not name or not usb_settings.validate(settings).ok:
            raise SystemExit(f"--usb-port {name!r} is not a port name: use one token such as "
                             "COM7 or /dev/ttyUSB0 (no spaces, not empty); omit it to auto-detect.")
        return name
    return serial_sender.AUTO_DETECT if "--usb" in argv else None


def start_from_args(argv, start=serial_sender.start_serial_sender):
    """The CLI/daemon startup shared by cli.py and daemon.py: starts the sender when the flags ask
    for it. Returns a description of the target for the startup message, or None when off."""
    port = parse_usb_args(argv)
    if port is None:
        return None
    start(port_name=port or None)
    return port or "auto-detecting the Core2 (CH9102)"


class SenderRunner:
    """Starts, stops and re-targets the sender as USB settings change (the GUI's
    counterpart of the CLI's one-shot start). A lock serialises apply/stop, and stop waits
    for the old thread to finish, so two senders never hold the port at once."""

    def __init__(self, start=serial_sender.start_serial_sender):
        self._start = start
        self._lock = threading.RLock()
        self._handle = None
        self._target = None  # the usb_settings.sender_port() it is running for

    @property
    def running(self):
        return self._handle is not None

    def apply(self, settings):
        """Makes the running sender match `settings` (a usb_settings.UsbSettings)."""
        target = usb_settings.sender_port(settings)
        with self._lock:
            if target == self._target:
                return
            self.stop()
            if target is not None:
                self._handle = self._start(port_name=target or None)
                self._target = target

    def stop(self):
        with self._lock:
            handle, self._handle, self._target = self._handle, None, None
            if handle is not None:
                handle.stop()
