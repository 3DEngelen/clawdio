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
    state = {"lbl": "Home", "ok": True, "hs": "ok", "a2": {"lbl": "Work", "ok": True, "hs": "down"}}
    line = status.tooltip(state, connected=True).split("\n")[2]
    assert "Home" in line and "Work" in line and "down" in line


def test_accounts_line_single_account():
    line = status.tooltip({"hs": "ok"}, connected=True).split("\n")[2]
    assert line


def test_tooltip_translated():
    i18n.registry.set_language("nl")
    assert "verbonden" in status.tooltip({"hs": "ok"}, connected=True).split("\n")[0].lower()


def test_overall_health_is_worst_of_both_accounts():
    state = {"hs": "ok", "a2": {"lbl": "Work", "hs": "down"}}
    assert status.overall_health(state) == "down"
    assert status.overall_health({"hs": "deg", "a2": {"hs": "ok"}}) == "deg"
    assert status.overall_health({"hs": "ok", "a2": {"hs": "ok"}}) == "ok"
    assert status.overall_health({"hs": "ok", "a2": {"lbl": "W"}}) is None
    assert status.overall_health({"hs": "ok"}) == "ok"


def test_tooltip_fits_windows_limit():
    state = {"src": "msg", "hs": "deg", "err": "HTTP 429 rate limited by server",
             "lbl": "Personal", "a2": {"lbl": "Work", "hs": "down"}}
    for lang in ("en", "pt", "nl"):
        i18n.registry.set_language(lang)
        text = status.tooltip(state, connected=True)
        assert len(text) <= status.TOOLTIP_MAX_CHARS
        assert len(text.split("\n")) == 3


# --- per-account login state ---

@pytest.mark.parametrize("acc,expected", [
    ({"ok": True, "st": False, "err": None, "hs": "ok"}, "ok"),
    ({"ok": True, "st": False, "err": "rate_limit"}, "ok"),
    ({"ok": False, "st": False, "err": "token_expired"}, "expired"),
    ({"ok": False, "st": False, "err": "no_token"}, "no_token"),
    ({"ok": True, "st": False, "err": "token_expired"}, "expired"),
    ({"ok": True, "st": True}, "stale"),
    ({"ok": False, "st": False, "err": "api_error"}, "stale"),
    ({"ok": False}, "stale"),
    ({}, "stale"),
])
def test_login_state(acc, expected):
    assert status.login_state(acc) == expected


def test_needs_login_only_for_expired_and_missing():
    assert status.needs_login("expired") and status.needs_login("no_token")
    assert not status.needs_login("ok") and not status.needs_login("stale")


def test_tooltip_names_account_needing_login_other_unaffected():
    state = {"lbl": "Personal", "ok": True, "hs": "ok",
             "a2": {"lbl": "Work", "ok": False, "err": "token_expired", "hs": "down"}}
    line = status.tooltip(state, connected=True).split("\n")[2]
    assert "Personal: ok" in line
    assert "Work: login needed" in line


def test_tooltip_no_token_also_login_needed():
    state = {"lbl": "A", "ok": False, "err": "no_token",
             "a2": {"lbl": "B", "ok": True, "hs": "ok"}}
    line = status.tooltip(state, connected=True).split("\n")[2]
    assert "A: login needed" in line and "B: ok" in line


def test_login_hint_names_config_folder():
    assert "~/.claude" in status.login_hint(None)
    hint = status.login_hint("~/.claude-work")
    assert "claude login" in hint and "~/.claude-work" in hint and "CLAUDE_CONFIG_DIR" in hint


def test_account_line_for_page():
    acc = {"ok": False, "err": "token_expired"}
    text = status.account_login_line(acc, "~/.claude-work")
    assert "login needed" in text and "claude login" in text and "~/.claude-work" in text
    assert status.account_login_line({"ok": True}, "~/.claude-work") == status.login_text("ok")


def test_login_strings_translated():
    for lang in ("pt", "nl"):
        i18n.registry.set_language(lang)
        assert status.login_text("expired") != "login needed"
        assert "claude login" in status.login_hint("~/x")


def test_tooltip_with_login_needed_fits_limit():
    state = {"src": "msg", "hs": "deg", "err": "HTTP 429 rate limited by server",
             "lbl": "Personal", "ok": False,
             "a2": {"lbl": "Workwork", "ok": False, "err": "no_token"}}
    for lang in ("en", "pt", "nl"):
        i18n.registry.set_language(lang)
        assert len(status.tooltip(state, connected=True)) <= status.TOOLTIP_MAX_CHARS


def test_tooltip_keeps_health_when_account_is_not_login_problem():
    state = {"lbl": "A", "ok": True, "hs": "ok",
             "a2": {"lbl": "B", "ok": False, "err": "api_error", "hs": "down"}}
    assert "B: down" in status.tooltip(state, connected=True).split("\n")[2]
