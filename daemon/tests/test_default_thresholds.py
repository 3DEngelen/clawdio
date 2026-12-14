"""The Daemon's default Thresholds must equal the shared fixture, which the firmware
host test (tests/default_thresholds_test.cpp) checks against config.h too."""
import json
import pathlib

from gui import settings

FIXTURE = (pathlib.Path(__file__).resolve().parents[2]
           / "tests" / "fixtures" / "settings" / "default_thresholds.json")


def test_daemon_default_thresholds_match_shared_fixture():
    want = json.loads(FIXTURE.read_text(encoding="utf-8"))
    got = {
        "warning": settings.DEFAULT_TOKEN_WARNING_PCT,
        "low": settings.DEFAULT_TOKEN_LOW_PCT,
        "critical": settings.DEFAULT_TOKEN_CRITICAL_PCT,
    }
    assert got == want
