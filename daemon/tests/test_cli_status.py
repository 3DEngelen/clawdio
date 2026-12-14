import device_settings
from cli import device_settings_lines, source_status_lines


def test_nothing_before_first_fetch():
    assert source_status_lines({}) == []


def test_single_account_ok_and_degraded():
    ok = source_status_lines({"src": "oauth", "hs": "ok"})
    assert ok == ["Source: usage endpoint - [green]ok[/green]"]
    deg = source_status_lines({"src": "msg", "hs": "deg"})
    assert "message headers (fallback)" in deg[0] and "degraded" in deg[0]


def test_down_shows_cause():
    line = source_status_lines({"src": "msg", "hs": "down", "err": "token_expired"})[0]
    assert "down" in line and "token_expired" in line


def test_two_accounts_get_labels():
    lines = source_status_lines({"lbl": "Work", "src": "oauth", "hs": "ok",
                                 "a2": {"lbl": "Home", "src": "msg", "hs": "deg"}})
    assert len(lines) == 2 and "Work" in lines[0] and "Home" in lines[1]


def test_cli_prints_device_settings_and_the_shared_verdict():
    lines = device_settings_lines(device_settings.defaults())
    assert "Threshold warning: 50" in lines and lines[-1] == "Valid."
    bad = device_settings_lines(device_settings.DeviceSettings(warning=60, low=50, critical=95))
    assert bad[-1].startswith("Invalid:") and "warning" in bad[-1]
    unset = device_settings_lines(device_settings.DeviceSettings(warning=None))
    assert "Threshold warning: unset (the Device's own default)" in unset
