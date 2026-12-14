"""The USB sender's lifecycle (SenderRunner, CLI startup), tested with fakes: no thread, no port."""
import threading

import pytest

import serial_sender
import usb_runner
import usb_settings as us


class FakeHandle:
    def __init__(self, log, port):
        self.log, self.port = log, port
        self.stopped = False

    def stop(self):
        self.stopped = True
        self.log.append(("stop", self.port))


class FakeStart:
    def __init__(self):
        self.started = []
        self.handles = []
        self.log = []

    @property
    def stopped(self):
        return [i + 1 for i, h in enumerate(self.handles) if h.stopped]

    def __call__(self, port_name=None, payload=None):
        self.started.append(port_name)
        self.log.append(("start", port_name))
        self.handles.append(FakeHandle(self.log, port_name))
        return self.handles[-1]


def test_runner_starts_the_sender_when_enabled_and_stops_it_when_disabled():
    start = FakeStart()
    runner = usb_runner.SenderRunner(start=start)
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    assert start.started == ["COM7"] and runner.running
    runner.apply(us.UsbSettings(enabled=False, port="COM7"))
    assert start.stopped == [1] and not runner.running


def test_runner_auto_detect_starts_with_no_port_name():
    start = FakeStart()
    usb_runner.SenderRunner(start=start).apply(us.UsbSettings(enabled=True))
    assert start.started == [None]


def test_runner_restarts_only_when_the_port_changes():
    start = FakeStart()
    runner = usb_runner.SenderRunner(start=start)
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    assert start.started == ["COM7"]
    runner.apply(us.UsbSettings(enabled=True, port="COM8"))
    assert start.started == ["COM7", "COM8"] and start.stopped == [1]


def test_retarget_stops_the_old_sender_before_the_new_one_starts():
    start = FakeStart()
    runner = usb_runner.SenderRunner(start=start)
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    runner.apply(us.UsbSettings(enabled=True, port="COM8"))
    assert start.log == [("start", "COM7"), ("stop", "COM7"), ("start", "COM8")]


def test_runner_stop_is_safe_when_never_started_and_repeatable():
    runner = usb_runner.SenderRunner(start=FakeStart())
    runner.stop()
    runner.apply(us.UsbSettings(enabled=True))
    runner.stop()
    runner.stop()
    assert not runner.running


def test_concurrent_applies_never_run_two_senders_at_once():
    live, peak = [], [0]
    gate = threading.Lock()

    class Handle:
        def stop(self):
            with gate:
                live.pop()

    def start(port_name=None, payload=None):
        with gate:
            live.append(1)
            peak[0] = max(peak[0], len(live))
        return Handle()

    runner = usb_runner.SenderRunner(start=start)
    threads = [threading.Thread(target=runner.apply, args=(us.UsbSettings(enabled=True, port=f"COM{i}"),))
               for i in range(1, 9)]
    [t.start() for t in threads]
    [t.join() for t in threads]
    runner.stop()
    assert peak[0] == 1 and live == []


def test_cli_flags():
    assert usb_runner.parse_usb_args([]) is None
    assert usb_runner.parse_usb_args(["--usb"]) == serial_sender.AUTO_DETECT
    assert usb_runner.parse_usb_args(["--usb-port", "COM9"]) == "COM9"
    assert usb_runner.parse_usb_args(["--usb", "--usb-port", "COM9"]) == "COM9"
    assert usb_runner.parse_usb_args(["--settings"]) is None


@pytest.mark.parametrize("argv", [
    ["--usb-port"],
    ["--usb-port", "--usb"],
    ["--usb-port", ""],           # an explicit empty name is not "auto-detect"
    ["--usb-port", " COM7"],
    ["--usb-port", "COM 7"],
    ["--usb-port", "COM7\t"],
])
def test_cli_rejects_a_bad_port_with_a_message(argv):
    with pytest.raises(SystemExit) as e:
        usb_runner.parse_usb_args(argv)
    assert "--usb-port" in str(e.value)


def test_start_from_args_returns_a_description_and_starts_the_sender():
    start = FakeStart()
    assert usb_runner.start_from_args(["--settings"], start=start) is None
    assert start.started == []
    desc = usb_runner.start_from_args(["--usb"], start=start)
    assert start.started == [None] and "auto" in desc.lower()
    desc = usb_runner.start_from_args(["--usb-port", "COM7"], start=start)
    assert start.started == [None, "COM7"] and "COM7" in desc
