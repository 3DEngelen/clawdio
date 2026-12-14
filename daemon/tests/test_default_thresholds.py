"""The Daemon's default Thresholds must equal the shared fixture, which the firmware
host test (tests/default_thresholds_test.cpp) checks against config.h too."""
import json
import pathlib

import device_settings

FIXTURE = (pathlib.Path(__file__).resolve().parents[2]
           / "tests" / "fixtures" / "settings" / "default_thresholds.json")


def test_daemon_default_thresholds_match_shared_fixture():
    want = json.loads(FIXTURE.read_text(encoding="utf-8"))
    got = {
        "warning": device_settings.DEFAULT_WARNING_PCT,
        "low": device_settings.DEFAULT_LOW_PCT,
        "critical": device_settings.DEFAULT_CRITICAL_PCT,
    }
    assert got == want
