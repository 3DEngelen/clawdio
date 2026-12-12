import copy

import pytest

import daemon
import server
from accounts import Account


class FakeCollector:
    def __init__(self, result):
        self.result = result

    def fetch_usage(self):
        return self.result


class FakeWatcher:
    def __init__(self, act="idle", det=""):
        self.act, self.det = act, det

    def get_activity(self):
        return self.act

    def get_detail(self):
        return self.det


@pytest.fixture(autouse=True)
def fresh_state():
    snap = copy.deepcopy(server._shared_state["data"])
    a2 = copy.deepcopy(server._shared_state.get("a2"))
    yield
    server._shared_state["data"] = snap
    server._shared_state["a2"] = a2


def status():
    return server.app.test_client().get("/api/status").get_json()


def poller(index, token, result, watcher=None):
    return daemon.AccountPoller(
        Account(label="x"), index, poll_interval=300, watcher=watcher or FakeWatcher(),
        token_fn=lambda: token,
        collector_factory=lambda t: FakeCollector(result),
    )


GOOD = ({"s": 42, "w": 7, "sr": 100, "wr": 5000}, 0)


def test_account_two_success_lands_in_a2_only():
    server.configure_accounts(["A", "B"])
    poller(1, "t", ({"s": 11, "w": 22, "sr": 3, "wr": 4}, 0)).fetch()
    body = status()
    assert body["a2"]["s"] == 11 and body["a2"]["w"] == 22 and body["a2"]["ok"] is True
    assert body.get("s") is None


def test_account_one_still_publishes_flat_fields():
    server.configure_accounts(["A", "B"])
    poller(0, "t", GOOD).fetch()
    body = status()
    assert body["s"] == 42 and body["ok"] is True and body["src"] == "api"
    assert body["a2"]["ok"] is False


def test_account_two_login_required_reports_ok_false_without_touching_one():
    server.configure_accounts(["A", "B"])
    poller(0, "t", GOOD).fetch()
    poller(1, None, GOOD).fetch()
    body = status()
    assert body["ok"] is True and body["s"] == 42
    assert body["a2"]["ok"] is False and body["a2"]["st"] is False


def test_account_two_api_error_goes_stale_after_a_good_fetch():
    server.configure_accounts(["A", "B"])
    p = poller(1, "t", GOOD)
    p.fetch()
    p.collector_factory = lambda t: FakeCollector((None, 60))
    p.fetch()
    a2 = status()["a2"]
    assert a2["st"] is True and a2["ok"] is True and a2["s"] == 42


def test_activity_goes_to_the_right_account():
    server.configure_accounts(["A", "B"])
    p1 = poller(0, "t", GOOD, FakeWatcher("reading", "d1"))
    p2 = poller(1, "t", GOOD, FakeWatcher("building", "d2"))
    p1.push_activity()
    p2.push_activity()
    body = status()
    assert body["act"] == "reading" and body["det"] == "d1"
    assert body["a2"]["act"] == "building"
    assert "det" not in body["a2"]


def test_token_expired_sets_not_ok_for_that_account():
    server.configure_accounts(["A", "B"])
    poller(1, "t", ({"error": "token_expired"}, 0)).fetch()
    assert status()["a2"]["ok"] is False


def test_backoff_makes_account_not_due_until_elapsed():
    server.configure_accounts(["A"])
    p = poller(0, "t", ({"error": "rate_limit", "wait": 200, "s": 100}, 200))
    p.fetch()
    assert not p.due(now=p.last_api_fetch_time + 100)
    assert p.due(now=p.last_api_fetch_time + 201)
