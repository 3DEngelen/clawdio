"""The Status payload module, driven only through its typed interface.

Each golden fixture (tests/fixtures/status/*.json, shared with the firmware
parser test) is a named scenario: drive the module to it, and the snapshot must
equal the document exactly.
"""
import json
import pathlib

import pytest

import server
import status_payload
from status_payload import API_ERROR, NO_TOKEN, RATE_LIMIT, TOKEN_EXPIRED, StatusPayload

FIXTURES = pathlib.Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "status"


def fixture(name):
    return json.loads((FIXTURES / f"{name}.json").read_text(encoding="utf-8"))


def good_reading(p, account=1, **kw):
    args = dict(session=42, session_reset=100, weekly=7, weekly_reset=5000, source="oauth")
    p.record_reading(account, **{**args, **kw})


# --- golden fixtures -----------------------------------------------------

def test_every_fixture_has_a_scenario_test():
    covered = {"fresh_daemon_no_reading", "one_account_good_reading", "two_accounts",
               "token_expired_login_required", "no_token_local_estimate",
               "source_unreachable_stale", "negative_reset_clamped",
               "rate_limited", "rate_limited_then_recovered",
               "settings_unset", "settings_set",
               "mode_override_set", "mode_override_released"}
    assert {f.stem for f in FIXTURES.glob("*.json")} == covered


def test_fresh_daemon_no_reading():
    assert StatusPayload().snapshot() == fixture("fresh_daemon_no_reading")


def test_one_account_good_reading():
    p = StatusPayload()
    p.set_activity(1, "reading", "Reading main.py")
    good_reading(p)
    p.record_poll(1, 300, health="ok")
    assert p.snapshot() == fixture("one_account_good_reading")


def test_two_accounts():
    p = StatusPayload()
    p.configure_accounts(["Personal", "Work"])
    p.set_activity(1, "thinking", "")
    good_reading(p)
    p.record_poll(1, 300, "ok")
    p.set_activity(2, "writing", "ignored for account 2")
    good_reading(p, 2, session=81, session_reset=12, weekly=63, weekly_reset=900, source="oauth")
    p.record_poll(2, 300, "ok")
    assert p.snapshot() == fixture("two_accounts")


def test_token_expired_login_required():
    p = StatusPayload()
    p.record_failure(1, TOKEN_EXPIRED)
    p.record_poll(1, 780, "down")
    assert p.snapshot() == fixture("token_expired_login_required")


def test_no_token_local_estimate():
    p = StatusPayload()
    p.record_failure(1, NO_TOKEN)
    p.record_estimate(1, session=37, weekly=12, session_reset=-1, weekly_reset=-1)
    p.record_poll(1, 60, "down")
    assert p.snapshot() == fixture("no_token_local_estimate")


def test_source_unreachable_stale_keeps_the_last_reading():
    p = StatusPayload()
    p.set_activity(1, "idle", "")
    good_reading(p)
    p.record_poll(1, 300, "ok")
    p.record_stale(1)
    assert p.snapshot() == fixture("source_unreachable_stale")


def _rate_limited(p):
    good_reading(p)
    p.set_activity(1, "reading", "Reading main.py")
    p.record_poll(1, 300, "ok")
    p.record_failure(1, RATE_LIMIT)
    p.record_poll(1, 600, "ok")


def test_rate_limited():
    p = StatusPayload()
    _rate_limited(p)
    assert p.snapshot() == fixture("rate_limited")


def test_rate_limited_then_recovered_equals_the_good_reading():
    p = StatusPayload()
    _rate_limited(p)
    good_reading(p)
    p.record_poll(1, 300, "ok")
    assert p.snapshot() == fixture("rate_limited_then_recovered")
    assert fixture("rate_limited_then_recovered") == fixture("one_account_good_reading")


def test_negative_reset_countdown_is_clamped():
    p = StatusPayload()
    good_reading(p, session=42, session_reset=-1, weekly=7, weekly_reset=-30)
    p.record_poll(1, 780, "ok")
    assert p.snapshot() == fixture("negative_reset_clamped")


# --- accounts --------------------------------------------------------------

def test_single_account_payload_has_no_a2_or_lbl():
    p = StatusPayload()
    p.configure_accounts([])
    body = p.snapshot()
    assert "a2" not in body and "lbl" not in body


def test_one_configured_account_is_identical_to_unconfigured():
    p = StatusPayload()
    before = p.snapshot()
    p.configure_accounts(["Pessoal"])
    assert p.snapshot() == before


def test_two_accounts_add_lbl_and_a2():
    p = StatusPayload()
    p.configure_accounts(["Pessoal", "Trabalho"])
    p.set_activity(1, "reading")
    good_reading(p, session=10, session_reset=20, weekly=30, weekly_reset=40)
    p.set_activity(2, "writing")
    good_reading(p, 2, session=50, session_reset=60, weekly=70, weekly_reset=80)
    body = p.snapshot()
    assert body["lbl"] == "Pessoal"
    assert (body["s"], body["w"], body["act"]) == (10, 30, "reading")
    assert body["a2"] == {
        "lbl": "Trabalho", "s": 50, "sr": 60, "w": 70, "wr": 80,
        "act": "writing", "ok": True, "st": False,
    }


def test_labels_are_trimmed_to_eight_characters():
    p = StatusPayload()
    p.configure_accounts(["ABCDEFGHIJKL", "Trabalho-longo"])
    body = p.snapshot()
    assert body["lbl"] == "ABCDEFGH" and body["a2"]["lbl"] == "Trabalho"


def test_account_two_only_carries_its_own_fields():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    p.set_activity(2, "idle", "details stay daemon-side")
    p.record_failure(2, NO_TOKEN)
    p.record_estimate(2, session=1)
    assert set(p.snapshot()["a2"]) <= {"lbl", "s", "sr", "w", "wr", "act", "ok", "st", "hs", "err", "pi"}


def test_account_two_failure_does_not_touch_account_one():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    good_reading(p, session=12)
    p.record_failure(2, API_ERROR)
    body = p.snapshot()
    assert body["ok"] is True and body["s"] == 12
    assert body["a2"]["ok"] is False and body["a2"]["err"] == "api_error"


def test_account_two_starts_not_ok_and_unknown():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    a2 = p.snapshot()["a2"]
    assert a2["ok"] is False and a2["s"] is None and a2["w"] is None


def test_removing_the_second_account_drops_a2():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    p.configure_accounts(["A"])
    body = p.snapshot()
    assert "a2" not in body and "lbl" not in body


def test_more_than_two_accounts_are_capped():
    p = StatusPayload()
    p.configure_accounts(["A", "B", "C"])
    assert p.snapshot()["a2"]["lbl"] == "B"


def test_facts_for_account_two_are_ignored_without_a_second_account():
    p = StatusPayload()
    before = p.snapshot()
    good_reading(p, 2)
    assert p.snapshot() == before


def test_negative_resets_go_out_as_zero_for_both_accounts():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    good_reading(p, session_reset=-1, weekly_reset=-1)
    good_reading(p, 2, session_reset=-1, weekly_reset=90)
    body = p.snapshot()
    assert (body["sr"], body["wr"]) == (0, 0)
    assert (body["a2"]["sr"], body["a2"]["wr"]) == (0, 90)


def test_account_two_error_and_poll_interval_reach_the_wire_and_clear():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    good_reading(p, 2)
    p.record_failure(2, RATE_LIMIT)
    p.record_poll(2, 600)
    a2 = p.snapshot()["a2"]
    assert a2["err"] == "rate_limit" and a2["pi"] == 600 and a2["ok"] is True
    good_reading(p, 2)
    assert "err" not in p.snapshot()["a2"]


# --- usage is never fabricated (ADR 0004) -----------------------------------

def test_unknown_usage_is_never_zero():
    p = StatusPayload()
    p.record_failure(1, API_ERROR)
    p.record_estimate(1)  # nothing known
    body = p.snapshot()
    assert body["s"] is None and body["w"] is None


def test_a_reading_without_a_value_leaves_it_unknown():
    p = StatusPayload()
    p.record_reading(1, session=30)
    body = p.snapshot()
    assert body["s"] == 30 and body["w"] is None


def test_unknown_failure_kind_is_rejected():
    with pytest.raises(ValueError):
        StatusPayload().record_failure(1, "nope")


# --- Device settings and Mode override fixtures --------------------------------

def _one_account_reading(p):
    p.set_activity(1, "reading", "Reading main.py")
    good_reading(p)
    p.record_poll(1, 300, health="ok")


def test_settings_unset():
    p = StatusPayload()
    _one_account_reading(p)
    assert p.snapshot() == fixture("settings_unset")
    assert not {"lang", "twp", "tlp", "tcp", "dbg_state"} & set(p.snapshot())


def test_settings_set():
    p = StatusPayload()
    _one_account_reading(p)
    p.set_language("pt")
    p.set_thresholds(40, 70, 90)
    assert p.snapshot() == fixture("settings_set")


def test_mode_override_set():
    p = StatusPayload()
    _one_account_reading(p)
    p.set_mode_override("sad")
    assert p.snapshot() == fixture("mode_override_set")


def test_mode_override_released():
    p = StatusPayload()
    _one_account_reading(p)
    p.set_mode_override("sad")
    p.clear_mode_override()
    assert p.snapshot() == fixture("mode_override_released")


def test_language_and_thresholds_are_unset_by_default():
    body = StatusPayload().snapshot()
    assert not {"lang", "twp", "tlp", "tcp"} & set(body)


# --- device-wide facts --------------------------------------------------------

def test_language_can_be_set_and_unset():
    p = StatusPayload()
    p.set_language("pt")
    assert p.snapshot()["lang"] == "pt" and p.language() == "pt"
    p.set_language(None)
    assert "lang" not in p.snapshot() and p.language() is None


def test_thresholds_can_be_set_and_unset():
    p = StatusPayload()
    p.set_thresholds(40, 70, 90)
    body = p.snapshot()
    assert (body["twp"], body["tlp"], body["tcp"]) == (40, 70, 90)
    p.set_thresholds(None, None, None)
    assert not {"twp", "tlp", "tcp"} & set(p.snapshot())


def test_each_threshold_can_be_unset_on_its_own():
    p = StatusPayload()
    p.set_thresholds(40, None, 90)
    body = p.snapshot()
    assert (body["twp"], body["tcp"]) == (40, 90) and "tlp" not in body


def test_mode_override_is_forced_and_released():
    p = StatusPayload()
    assert "dbg_state" not in p.snapshot()
    p.set_mode_override("sad")
    assert p.snapshot()["dbg_state"] == "sad"
    p.clear_mode_override()
    assert p.snapshot()["dbg_state"] == "auto"


def test_snapshot_is_a_copy():
    p = StatusPayload()
    p.configure_accounts(["A", "B"])
    p.snapshot()["a2"]["s"] = 99
    p.snapshot()["s"] = 99
    body = p.snapshot()
    assert body["s"] is None and body["a2"]["s"] is None


# --- the HTTP endpoint is a thin view of the default payload ----------------

def test_endpoint_serves_the_snapshot():
    status_payload.default.record_reading(1, session=12, weekly=3)
    got = server.app.test_client().get("/api/status").get_json()
    assert got == status_payload.default.snapshot()
    assert got["s"] == 12


def test_legacy_wrappers_delegate_to_the_module():
    server.configure_accounts(["A", "B"])
    server.update_state({"s": 9})
    server.update_state({"s": 8, "det": "x"}, account=2)
    assert status_payload.default.snapshot()["s"] == 9
    assert status_payload.default.snapshot()["a2"]["s"] == 8
    assert "det" not in status_payload.default.snapshot()["a2"]
    assert server.get_state() == status_payload.default.snapshot()
    assert server.get_lang() == "en"  # unset language reads as English for the watcher
