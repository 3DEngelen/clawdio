import pytest

import server
from gui import i18n, status


@pytest.fixture(autouse=True)
def reset_request_time():
    server._last_device_request = None
    yield
    server._last_device_request = None


# --- server records the device's last /api/status request ---

def test_no_request_means_not_connected():
    assert server.device_connected(now=1000.0) is False


def test_request_marks_device_connected():
    server.app.test_client().get("/api/status")
    assert server.device_connected() is True


def test_connected_within_30s_not_after():
    server._last_device_request = 100.0
    assert server.device_connected(now=129.9) is True
    assert server.device_connected(now=130.1) is False


# --- dot colour ---

@pytest.mark.parametrize("connected,hs,colour", [
    (False, "ok", "grey"),
    (False, None, "grey"),
    (False, "down", "grey"),
    (True, "ok", "green"),
    (True, "deg", "amber"),
    (True, "down", "amber"),
    (True, None, "amber"),
])
def test_dot_colour(connected, hs, colour):
    assert status.dot_color(connected, hs) == colour


# --- tooltip ---

@pytest.fixture(autouse=True)
def english():
    i18n.registry.set_language("en")
    yield
    i18n.registry.set_language("en")


def test_tooltip_is_three_lines():
    lines = status.tooltip({"src": "oauth", "hs": "ok"}, connected=True).split("\n")
    assert len(lines) == 3
    assert "connected" in lines[0].lower() and "not" not in lines[0].lower()


def test_tooltip_not_connected():
    first = status.tooltip({"src": "oauth", "hs": "ok"}, connected=False).split("\n")[0]
    assert "not connected" in first.lower()


def test_tooltip_source_line_matches_dashboard():
    state = {"src": "oauth", "hs": "deg", "err": "429"}
    line = status.tooltip(state, connected=True).split("\n")[1]
    assert line == status.source_text(state)
    assert "degraded" in line and "(429)" in line


def test_source_text_unknown_health():
    assert "no data yet" in status.source_text({})


def test_accounts_line_lists_both_accounts():
    state = {"lbl": "Home", "hs": "ok", "a2": {"lbl": "Work", "hs": "down"}}
    line = status.tooltip(state, connected=True).split("\n")[2]
    assert "Home" in line and "Work" in line and "down" in line


def test_accounts_line_single_account():
    line = status.tooltip({"hs": "ok"}, connected=True).split("\n")[2]
    assert line


def test_tooltip_translated():
    i18n.registry.set_language("nl")
    assert "verbonden" in status.tooltip({"hs": "ok"}, connected=True).split("\n")[0].lower()
