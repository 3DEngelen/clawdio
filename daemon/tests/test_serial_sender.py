import json
import threading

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
    """pyserial 3.5 (serialwin32/serialposix) reads _dtr_state/_rts_state once, while opening, and
    writes them to the port; setting dtr/rts before open() only stores them. So the lines must
    be low in that stored state when open() runs, and never be raised afterwards."""
    events = []

    class Ser:
        def __init__(self):
            events.append("new")
            self._dtr_state = self._rts_state = True  # pyserial's defaults

        def __setattr__(self, k, v):
            if k in ("dtr", "rts", "port", "baudrate", "timeout", "write_timeout"):
                events.append((k, v))
                if k in ("dtr", "rts"):
                    object.__setattr__(self, "_" + k + "_state", v)
            object.__setattr__(self, k, v)

        def open(self):
            events.append(("open", self._dtr_state, self._rts_state))

    monkeypatch.setattr(serial_sender.serial, "Serial", Ser)
    serial_sender.open_serial_port("COM7")
    assert events[0] == "new"  # constructed without a port: nothing is opened by the constructor
    assert ("open", False, False) in events  # both lines low in the state open() applies
    open_at = events.index(("open", False, False))
    assert events.index(("dtr", False)) < open_at and events.index(("rts", False)) < open_at
    assert ("dtr", True) not in events and ("rts", True) not in events
    assert open_at == len(events) - 1  # nothing is touched after open()


def test_stopping_the_sender_joins_its_thread_and_closes_the_port():
    system = FakeSystem([CORE2])
    handle = serial_sender.SenderThread(make(system)).start()
    waiter = threading.Event()
    for _ in range(300):
        if system.opened:
            break
        waiter.wait(0.01)
    assert system.opened, "the sender never opened the port"
    assert handle.stop() is True
    assert not handle.thread.is_alive()
    assert system.opened[0].closed


def test_stop_reports_a_thread_that_does_not_exit_in_time(caplog):
    release = threading.Event()

    class Stuck:
        def run(self, stop_event):
            release.wait(5)

    handle = serial_sender.SenderThread(Stuck()).start()
    try:
        assert handle.stop(timeout=0.05) is False
        assert "did not stop" in caplog.text
    finally:
        release.set()
        handle.thread.join(2)


def test_join_timeout_covers_a_blocked_write_and_one_loop_wait():
    assert serial_sender.JOIN_TIMEOUT_S > serial_sender.WRITE_TIMEOUT_S + serial_sender.LOOP_INTERVAL_S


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
