"""USB sender settings (daemon-side, not Device settings): rules and storage, no Qt."""
import pytest

import device_settings
import serial_sender
import usb_settings as us
from device_settings import MemoryStore


def test_usb_is_off_with_auto_detect_by_default():
    d = us.defaults()
    assert d.enabled is False and d.port == ""
    assert us.sender_port(d) is None


def test_enabled_without_a_port_means_auto_detect_like_the_cli_flag():
    assert us.sender_port(us.UsbSettings(enabled=True)) == serial_sender.AUTO_DETECT


def test_enabled_with_a_port_names_it_like_usb_port():
    assert us.sender_port(us.UsbSettings(enabled=True, port="COM7")) == "COM7"


def test_disabled_ignores_the_stored_port():
    assert us.sender_port(us.UsbSettings(enabled=False, port="COM7")) is None


@pytest.mark.parametrize("port", ["", "COM7", "/dev/ttyUSB0", "/dev/cu.usbserial-1410"])
def test_plausible_ports_are_valid(port):
    assert us.validate(us.UsbSettings(enabled=True, port=port)).ok


@pytest.mark.parametrize("port", ["COM 7", " COM7", "COM7\n", "a\tb"])
def test_ports_with_whitespace_are_rejected_with_a_translatable_reason(port):
    verdict = us.validate(us.UsbSettings(enabled=True, port=port))
    assert [r.key for r in verdict.reasons] == [us.REASON_PORT]


def test_save_then_load_round_trips():
    store = MemoryStore()
    us.save(store, us.UsbSettings(enabled=True, port="COM7"))
    assert us.load(store) == us.UsbSettings(enabled=True, port="COM7")


def test_invalid_settings_are_not_stored():
    store = MemoryStore()
    with pytest.raises(device_settings.InvalidSettings):
        us.save(store, us.UsbSettings(enabled=True, port="COM 7"))
    assert us.load(store) == us.defaults()


def test_load_accepts_the_strings_a_registry_backed_store_returns():
    store = MemoryStore({"usb_enabled": "true", "usb_port": "COM3"})
    assert us.load(store) == us.UsbSettings(enabled=True, port="COM3")
    assert us.load(MemoryStore({"usb_enabled": "false"})).enabled is False


def test_load_drops_a_stored_invalid_port_to_auto_detect():
    store = MemoryStore({"usb_enabled": True, "usb_port": "COM 7"})
    assert us.load(store) == us.UsbSettings(enabled=True, port="")


def test_the_status_payload_is_not_touched_by_usb_settings():
    import status_payload
    before = status_payload.default.snapshot()
    us.save(MemoryStore(), us.UsbSettings(enabled=True, port="COM7"))
    assert status_payload.default.snapshot() == before


def test_port_choices_list_detected_ports_with_the_core2_first():
    ports = [serial_sender.PortInfo("COM1", 0x0403, 0x6001),
             serial_sender.PortInfo("COM7", serial_sender.CH9102_VID, serial_sender.CH9102_PID)]
    assert us.port_choices(ports) == ["COM7", "COM1"]


class FakeStop:
    def __init__(self):
        self.is_set = False

    def set(self):
        self.is_set = True


class FakeStart:
    def __init__(self):
        self.started = []
        self.stops = []

    @property
    def stopped(self):
        return [i + 1 for i, ev in enumerate(self.stops) if ev.is_set]

    def __call__(self, port_name=None, payload=None):
        self.started.append(port_name)
        self.stops.append(FakeStop())
        return object(), self.stops[-1]


def test_runner_starts_the_sender_when_enabled_and_stops_it_when_disabled():
    start = FakeStart()
    runner = serial_sender.SenderRunner(start=start)
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    assert start.started == ["COM7"] and runner.running
    runner.apply(us.UsbSettings(enabled=False, port="COM7"))
    assert start.stopped == [1] and not runner.running


def test_runner_auto_detect_starts_with_no_port_name():
    start = FakeStart()
    serial_sender.SenderRunner(start=start).apply(us.UsbSettings(enabled=True))
    assert start.started == [None]


def test_runner_restarts_only_when_the_port_changes():
    start = FakeStart()
    runner = serial_sender.SenderRunner(start=start)
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    runner.apply(us.UsbSettings(enabled=True, port="COM7"))
    assert start.started == ["COM7"]
    runner.apply(us.UsbSettings(enabled=True, port="COM8"))
    assert start.started == ["COM7", "COM8"] and start.stopped == [1]


def test_runner_stop_is_safe_when_never_started_and_repeatable():
    runner = serial_sender.SenderRunner(start=FakeStart())
    runner.stop()
    runner.apply(us.UsbSettings(enabled=True))
    runner.stop()
    runner.stop()
    assert not runner.running
