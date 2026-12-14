"""USB serial transport: pushes the Status payload to the Device, one JSON line at a time.

The line is exactly what the HTTP endpoint serves (it comes from the same
status_payload snapshot), terminated by "\\n". It is written whenever the payload
changed (so on every poll that moved something) and re-sent every HEARTBEAT_S
otherwise, so the Device can tell a quiet Daemon from a dead link.

The port is found by the CH9102 USB vendor/product ID, or named explicitly (the
name wins). It is opened with DTR and RTS held low, because toggling them resets
the ESP32. A failed write or open closes the port and retries after
RECONNECT_BACKOFF_S, so unplug/replug recovers in a few seconds.

The link is one-way. The Device shares the port for its log output, marking every
log line with LOG_PREFIX; the Daemon ignores those lines.
"""
import json
import logging
import threading
import time
from collections import namedtuple

import serial
import serial.tools.list_ports

import status_payload

# CH9102 USB-serial bridge on the Core2 v1.1+ (WCH).
CH9102_VID = 0x1A86
CH9102_PID = 0x55D4
BAUD_RATE = 115200

# Marks firmware log lines on the shared port. Defined once here; the firmware
# receiver (#87) uses the same character.
LOG_PREFIX = b"#"

HEARTBEAT_S = 5.0
RECONNECT_BACKOFF_S = 2.0
LOOP_INTERVAL_S = 1.0
WRITE_TIMEOUT_S = 2.0

PortInfo = namedtuple("PortInfo", "device vid pid")


def list_serial_ports():
    """The machine's serial ports (the enumeration interface tests replace)."""
    return [PortInfo(p.device, p.vid, p.pid) for p in serial.tools.list_ports.comports()]


class _SerialPort:
    """The little the sender needs from a pyserial port."""

    def __init__(self, ser):
        self._ser = ser

    def write(self, data):
        self._ser.write(data)
        self._ser.flush()

    def read_available(self):
        n = self._ser.in_waiting
        return self._ser.read(n) if n else b""

    def close(self):
        self._ser.close()


def open_serial_port(name):
    """Opens `name` with DTR and RTS low from the start, so the board is not reset."""
    ser = serial.Serial()
    ser.port = name
    ser.baudrate = BAUD_RATE
    ser.timeout = 0
    ser.write_timeout = WRITE_TIMEOUT_S
    ser.dtr = False
    ser.rts = False
    ser.open()
    return _SerialPort(ser)


def encode_line(snapshot):
    """One payload as a newline-terminated line (same compact form Flask serves)."""
    return json.dumps(snapshot, sort_keys=True, separators=(",", ":")).encode("utf-8") + b"\n"


class SerialSender:
    def __init__(self, payload=None, *, list_ports=list_serial_ports, open_port=open_serial_port,
                 clock=time.monotonic, port_name=None):
        self.payload = payload or status_payload.default
        self._list_ports = list_ports
        self._open_port = open_port
        self._clock = clock
        self.port_name = port_name or None
        self._port = None
        self._retry_at = 0.0
        self._last_line = None
        self._last_sent_at = 0.0
        self._rx = b""

    def _find_port(self):
        if self.port_name:
            return self.port_name
        for p in self._list_ports():
            if p.vid == CH9102_VID and p.pid == CH9102_PID:
                return p.device
        return None

    def _drop(self, now, why):
        if self._port is not None:
            logging.warning(f"USB serial: {why}; reconnecting.")
            try:
                self._port.close()
            except Exception:
                pass
        self._port = None
        self._last_line = None  # a fresh port gets the current payload at once
        self._rx = b""
        self._retry_at = now + RECONNECT_BACKOFF_S

    def _connect(self, now):
        if now < self._retry_at:
            return
        try:
            name = self._find_port()
            if name is None:
                self._retry_at = now + RECONNECT_BACKOFF_S
                return
            self._port = self._open_port(name)
            logging.info(f"USB serial: connected on {name}")
        except Exception as e:
            self._retry_at = now + RECONNECT_BACKOFF_S
            logging.debug(f"USB serial: cannot open port: {e}")

    def step(self):
        """One pass: connect if needed, then send if the payload changed or the heartbeat is due."""
        now = self._clock()
        if self._port is None:
            self._connect(now)
            if self._port is None:
                return
        line = encode_line(self.payload.snapshot())
        if line == self._last_line and now - self._last_sent_at < HEARTBEAT_S:
            return
        try:
            self._port.write(line)
        except Exception as e:
            self._drop(now, f"write failed ({e})")
            return
        self._last_line = line
        self._last_sent_at = now

    def read_device_lines(self):
        """Complete lines from the Device that are not log lines (log lines start with LOG_PREFIX)."""
        if self._port is None:
            return []
        try:
            self._rx += self._port.read_available()
        except Exception as e:
            self._drop(self._clock(), f"read failed ({e})")
            return []
        *lines, self._rx = self._rx.split(b"\n")
        return [ln.rstrip(b"\r") for ln in lines if ln.rstrip(b"\r") and not ln.startswith(LOG_PREFIX)]

    def run(self, stop_event):
        while not stop_event.is_set():
            self.step()
            for ln in self.read_device_lines():
                logging.debug(f"USB serial: unexpected device line {ln!r}")
            stop_event.wait(LOOP_INTERVAL_S)
        if self._port is not None:
            self._port.close()
            self._port = None


def start_serial_sender(port_name=None, payload=None):
    """Starts the sender on a daemon thread alongside the HTTP server. Returns (sender, stop_event)."""
    sender = SerialSender(payload, port_name=port_name)
    stop = threading.Event()
    threading.Thread(target=sender.run, args=(stop,), daemon=True, name="clawdio-usb").start()
    return sender, stop


AUTO_DETECT = ""


def parse_usb_args(argv):
    """CLI flags: --usb enables the sender (auto-detecting the port); --usb-port NAME
    enables it on that port, which overrides detection. Returns None when disabled,
    else the port name (AUTO_DETECT, "", to detect)."""
    argv = list(argv)
    name = None
    if "--usb-port" in argv:
        i = argv.index("--usb-port")
        if i + 1 >= len(argv) or argv[i + 1].startswith("--"):
            raise SystemExit("--usb-port needs a port name, e.g. --usb-port COM7")
        name = argv[i + 1]
    if name is not None:
        return name
    return AUTO_DETECT if "--usb" in argv else None


class SenderRunner:
    """Starts, stops and re-targets the sender as USB settings change (the GUI's
    counterpart of the CLI's one-shot start). Holds no Qt, so it is testable."""

    def __init__(self, start=start_serial_sender):
        self._start = start
        self._stop = None
        self._target = None  # the settings.sender_port() it is running for

    @property
    def running(self):
        return self._stop is not None

    def apply(self, settings):
        """Makes the running sender match `settings` (a usb_settings.UsbSettings)."""
        import usb_settings
        target = usb_settings.sender_port(settings)
        if target == self._target:
            return
        self.stop()
        if target is not None:
            _sender, self._stop = self._start(port_name=target or None)
            self._target = target

    def stop(self):
        if self._stop is not None:
            self._stop.set()
        self._stop = None
        self._target = None
