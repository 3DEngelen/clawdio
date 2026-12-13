import copy

import pytest

import server


@pytest.fixture(autouse=True)
def fresh_state():
    """Each test starts from the module's pristine shared state."""
    snapshot = copy.deepcopy(server._shared_state["data"])
    a2_snapshot = copy.deepcopy(server._shared_state.get("a2"))
    yield
    server._shared_state["data"] = snapshot
    server._shared_state["a2"] = a2_snapshot


def status():
    return server.app.test_client().get("/api/status").get_json()


def test_single_account_payload_has_no_a2_or_lbl():
    server.configure_accounts([])
    body = status()
    assert "a2" not in body
    assert "lbl" not in body


def test_one_configured_account_is_identical_to_unconfigured():
    server.configure_accounts([])
    before = status()
    server.configure_accounts(["Pessoal"])
    assert status() == before


def test_two_accounts_add_lbl_and_a2():
    server.configure_accounts(["Pessoal", "Trabalho"])
    server.update_state({"s": 10, "sr": 20, "w": 30, "wr": 40, "act": "reading", "ok": True, "st": False})
    server.update_state(
        {"s": 50, "sr": 60, "w": 70, "wr": 80, "act": "writing", "ok": True, "st": False},
        account=2,
    )
    body = status()
    assert body["lbl"] == "Pessoal"
    assert (body["s"], body["w"], body["act"]) == (10, 30, "reading")
    assert body["a2"] == {
        "lbl": "Trabalho", "s": 50, "sr": 60, "w": 70, "wr": 80,
        "act": "writing", "ok": True, "st": False,
    }


def test_labels_truncated_to_eight_chars_on_the_wire():
    server.configure_accounts(["ABCDEFGHIJKL", "Trabalho-longo"])
    body = status()
    assert body["lbl"] == "ABCDEFGH"
    assert body["a2"]["lbl"] == "Trabalho"


def test_a2_only_carries_its_own_fields():
    server.configure_accounts(["A", "B"])
    server.update_state({"ok": False, "err": "no_token", "det": "x", "src": "api"}, account=2)
    assert set(status()["a2"]) <= {"lbl", "s", "sr", "w", "wr", "act", "ok", "st", "hs", "err", "pi"}


def test_a2_failure_does_not_touch_account_one():
    server.configure_accounts(["A", "B"])
    server.update_state({"s": 12, "ok": True, "st": False})
    server.update_state({"ok": False, "st": False}, account=2)
    body = status()
    assert body["ok"] is True and body["s"] == 12
    assert body["a2"]["ok"] is False


def test_a2_starts_not_ok_until_first_fetch():
    server.configure_accounts(["A", "B"])
    assert status()["a2"]["ok"] is False


def test_removing_second_account_drops_a2():
    server.configure_accounts(["A", "B"])
    server.configure_accounts(["A"])
    body = status()
    assert "a2" not in body and "lbl" not in body


def test_more_than_two_accounts_are_capped():
    server.configure_accounts(["A", "B", "C"])
    assert status()["a2"]["lbl"] == "B"


def test_negative_reset_minutes_go_out_as_zero_for_both_accounts():
    server.configure_accounts(["Pessoal", "Trabalho"])
    server.update_state({"sr": -1, "wr": -1})
    server.update_state({"sr": -1, "wr": 90}, account=2)
    body = status()
    assert (body["sr"], body["wr"]) == (0, 0)
    assert (body["a2"]["sr"], body["a2"]["wr"]) == (0, 90)


def test_a2_error_code_and_poll_interval_reach_the_wire():
    server.configure_accounts(["A", "B"])
    server.update_state({"ok": True, "st": False, "err": "rate_limit", "pi": 600}, account=2)
    a2 = status()["a2"]
    assert a2["err"] == "rate_limit" and a2["pi"] == 600
    server.update_state({"err": None}, account=2)
    assert "err" not in status()["a2"]
