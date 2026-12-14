import json

import serial_sender
import status_payload
from serial_sender import SerialSender, PortInfo


class FakePort:
    def __init__(self, name):
        self.name = name
        self.written = []
        self.incoming = b""
        self.closed = False
        self.dtr = None
        self.rts = None
        self.fail_writes = False

    def write(self, data):
        if self.fail_writes:
            raise OSError("device disappeared")
        self.written.append(data)

    def read_available(self):
        data, self.incoming = self.incoming, b""
        return data

    def close(self):
        self.closed = True


class FakeSystem:
    """Stands in for the machine's serial ports and the clock."""

    def __init__(self, ports=()):
        self.ports = list(ports)  # PortInfo
        self.opened = []
        self.open_fails = False
        self.now = 1000.0
        self.created = {}

    def list_ports(self):
        return list(self.ports)

    def open_port(self, name):
        if self.open_fails or name not in [p.device for p in self.ports]:
            raise OSError("cannot open " + name)
        port = FakePort(name)
        self.opened.append(port)
        return port

    def clock(self):
        return self.now


CORE2 = PortInfo("COM7", 0x1A86, 0x55D4)
OTHER = PortInfo("COM3", 0x0403, 0x6001)


def make(system, payload=None, port_name=None):
    return SerialSender(payload or status_payload.StatusPayload(),
                        list_ports=system.list_ports, open_port=system.open_port,
                        clock=system.clock, port_name=port_name)


def test_writes_payload_as_one_newline_terminated_line():
    system = FakeSystem([CORE2])
    payload = status_payload.StatusPayload()
    payload.record_reading(1, session=42, weekly=7)
    sender = make(system, payload)
    sender.step()
    (line,) = system.opened[0].written
    assert line.endswith(b"\n") and line.count(b"\n") == 1
    assert json.loads(line) == payload.snapshot()


def test_line_is_byte_identical_to_http_body():
    import server
    system = FakeSystem([CORE2])
    sender = make(system, server.payload)
    server.payload.record_reading(1, session=10, weekly=20)
    sender.step()
    body = server.app.test_client().get("/api/status").data
    assert system.opened[0].written[0] == body


def test_resends_on_change_and_otherwise_only_at_heartbeat():
    system = FakeSystem([CORE2])
    payload = status_payload.StatusPayload()
    sender = make(system, payload)
    sender.step()
    port = system.opened[0]
    system.now += 1
    sender.step()
    assert len(port.written) == 1  # nothing changed, heartbeat not due
    payload.record_reading(1, session=50)
    system.now += 1
    sender.step()
    assert len(port.written) == 2  # changed: sent on the poll
    system.now += serial_sender.HEARTBEAT_S
    sender.step()
    assert len(port.written) == 3  # heartbeat


def test_autodetects_by_vid_pid():
    system = FakeSystem([OTHER, CORE2])
    make(system).step()
    assert [p.name for p in system.opened] == ["COM7"]


def test_no_matching_port_opens_nothing():
    system = FakeSystem([OTHER])
    make(system).step()
    assert system.opened == []


def test_explicit_port_overrides_detection():
    system = FakeSystem([OTHER, CORE2])
    make(system, port_name="COM3").step()
    assert [p.name for p in system.opened] == ["COM3"]


def test_real_opener_holds_dtr_rts_low_before_opening(monkeypatch):
    events = []

    class Ser:
        def __init__(self):
            events.append("new")
            self._dtr = self._rts = True

        def __setattr__(self, k, v):
            if k in ("dtr", "rts", "port", "baudrate", "timeout", "write_timeout"):
                events.append((k, v))
            object.__setattr__(self, k, v)

        def open(self):
            events.append("open")

    monkeypatch.setattr(serial_sender.serial, "Serial", Ser)
    serial_sender.open_serial_port("COM7")
    assert events.index(("dtr", False)) < events.index("open")
    assert events.index(("rts", False)) < events.index("open")


def test_reconnects_after_write_failure_with_backoff():
    system = FakeSystem([CORE2])
    payload = status_payload.StatusPayload()
    sender = make(system, payload)
    sender.step()
    first = system.opened[0]
    first.fail_writes = True
    payload.record_reading(1, session=1)
    system.now += 1
    sender.step()
    assert first.closed
    system.now += 0.1
    sender.step()
    assert len(system.opened) == 1  # still backing off
    system.now += serial_sender.RECONNECT_BACKOFF_S
    sender.step()
    assert len(system.opened) == 2
    assert system.opened[1].written  # resent the current payload on the new port


def test_reconnects_when_port_disappears_and_returns():
    system = FakeSystem([CORE2])
    sender = make(system)
    sender.step()
    system.ports = []  # unplugged
    system.opened[0].fail_writes = True
    system.now += serial_sender.HEARTBEAT_S
    sender.step()
    system.now += serial_sender.RECONNECT_BACKOFF_S
    sender.step()  # still gone
    assert len(system.opened) == 1
    system.ports = [CORE2]  # replugged
    system.now += serial_sender.RECONNECT_BACKOFF_S
    sender.step()
    assert len(system.opened) == 2 and system.opened[1].written


def test_open_failure_retries_after_backoff():
    system = FakeSystem([CORE2])
    system.open_fails = True
    sender = make(system)
    sender.step()
    system.open_fails = False
    sender.step()
    assert system.opened == []
    system.now += serial_sender.RECONNECT_BACKOFF_S
    sender.step()
    assert len(system.opened) == 1


def test_log_prefixed_device_lines_are_ignored():
    system = FakeSystem([CORE2])
    sender = make(system)
    sender.step()
    system.opened[0].incoming = b"#boot ok\n#wifi skipped\npartial"
    assert sender.read_device_lines() == []
    system.opened[0].incoming = b" line\n"
    assert sender.read_device_lines() == [b"partial line"]


def test_log_prefix_is_a_single_hash():
    assert serial_sender.LOG_PREFIX == b"#"


def test_cli_flags():
    assert serial_sender.parse_usb_args([]) is None
    assert serial_sender.parse_usb_args(["--usb"]) == serial_sender.AUTO_DETECT
    assert serial_sender.parse_usb_args(["--usb-port", "COM9"]) == "COM9"
    assert serial_sender.parse_usb_args(["--usb", "--usb-port", "COM9"]) == "COM9"
    assert serial_sender.parse_usb_args(["--settings"]) is None
