"""Constants the Daemon and the firmware must agree on, pinned by reading the firmware headers."""
import re
from pathlib import Path

import serial_sender

SRC = Path(__file__).resolve().parents[2] / "src"


def define(header, name):
    text = (SRC / header).read_text(encoding="utf-8")
    m = re.search(rf"^#define\s+{name}\s+(.+?)\s*(?://.*)?$", text, re.M)
    assert m, f"{name} is not defined in {header}"
    return m.group(1)


def test_log_prefix_matches_the_firmware():
    char = define("config/serial_protocol.h", "SERIAL_LOG_PREFIX")
    assert re.fullmatch(r"'(.)'", char)
    assert serial_sender.LOG_PREFIX == char[1].encode()
    assert define("config/serial_protocol.h", "SERIAL_LOG_PREFIX_STR") == f'"{char[1]}"'


def test_the_offline_threshold_is_three_heartbeats():
    offline_ms = int(define("config/config.h", "USB_OFFLINE_MS"))
    assert offline_ms == 3 * serial_sender.HEARTBEAT_S * 1000, (
        "USB_OFFLINE_MS (src/config/config.h) and HEARTBEAT_S (serial_sender.py) change together")


def test_the_rx_buffer_holds_two_longest_lines():
    assert define("config/serial_protocol.h", "SERIAL_RX_BUFFER") == "(2 * SERIAL_LINE_MAX)"
