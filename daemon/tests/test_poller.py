import pytest

import daemon
import status_payload
from accounts import Account


class FakeCollector:
    def __init__(self, result):
        self.result = result

    def fetch_usage(self):
        return self.result


class FakeWatcher:
    def __init__(self, act="idle", det="", last_prompt_at=0):
        self.act, self.det, self.last_prompt_at = act, det, last_prompt_at

    def get_activity(self):
        return self.act

    def get_detail(self):
        return self.det


def status():
    return status_payload.default.snapshot()


def poller(index, token, result, watcher=None):
    return daemon.AccountPoller(
        Account(label="x"), index, poll_interval=300, watcher=watcher or FakeWatcher(),
        token_fn=lambda: token,
        collector_factory=lambda t: FakeCollector(result),
    )


GOOD = ({"s": 42, "w": 7, "sr": 100, "wr": 5000}, 0)


def test_account_two_success_lands_in_a2_only():
    status_payload.default.configure_accounts(["A", "B"])
    poller(1, "t", ({"s": 11, "w": 22, "sr": 3, "wr": 4}, 0)).fetch()
    body = status()
    assert body["a2"]["s"] == 11 and body["a2"]["w"] == 22 and body["a2"]["ok"] is True
    assert body.get("s") is None


def test_account_one_still_publishes_flat_fields():
    status_payload.default.configure_accounts(["A", "B"])
    poller(0, "t", GOOD).fetch()
    body = status()
    assert body["s"] == 42 and body["ok"] is True and body["src"] == "api"
    assert body["a2"]["ok"] is False


def test_account_two_login_required_reports_ok_false_without_touching_one():
    status_payload.default.configure_accounts(["A", "B"])
    poller(0, "t", GOOD).fetch()
    poller(1, None, GOOD).fetch()
    body = status()
    assert body["ok"] is True and body["s"] == 42
    assert body["a2"]["ok"] is False and body["a2"]["st"] is False


def test_account_two_api_error_goes_stale_after_a_good_fetch():
    status_payload.default.configure_accounts(["A", "B"])
    p = poller(1, "t", GOOD)
    p.fetch()
    p.collector_factory = lambda t: FakeCollector((None, 60))
    p.fetch()
    a2 = status()["a2"]
    assert a2["st"] is True and a2["ok"] is True and a2["s"] == 42


def test_activity_goes_to_the_right_account():
    status_payload.default.configure_accounts(["A", "B"])
    p1 = poller(0, "t", GOOD, FakeWatcher("reading", "d1"))
    p2 = poller(1, "t", GOOD, FakeWatcher("building", "d2"))
    p1.push_activity()
    p2.push_activity()
    body = status()
    assert body["act"] == "reading" and body["det"] == "d1"
    assert body["a2"]["act"] == "building"
    assert "det" not in body["a2"]


def test_token_expired_sets_not_ok_for_that_account():
    status_payload.default.configure_accounts(["A", "B"])
    poller(1, "t", ({"error": "token_expired"}, 0)).fetch()
    assert status()["a2"]["ok"] is False


class Clock:
    def __init__(self, t=1_800_000_000.0):
        self.t = t

    def __call__(self):
        return self.t


def clocked(results, watcher=None, clock=None, factory=None):
    """Poller whose collector returns each of `results` in turn (last repeats)."""
    clock = clock or Clock()
    seq = list(results)
    calls = []

    def collector_factory(t):
        class C:
            def fetch_usage(self_inner):
                calls.append(clock.t)
                return seq.pop(0) if len(seq) > 1 else seq[0]
        return C()

    p = daemon.AccountPoller(
        Account(label="x"), 0, poll_interval=300, watcher=watcher or FakeWatcher(),
        token_fn=lambda: "t", collector_factory=factory or collector_factory, clock=clock)
    return p, clock, calls


FAIL = (None, 60)


def test_failures_follow_ladder_and_fetch_cannot_bypass_it():
    status_payload.default.configure_accounts(["A"])
    p, clock, calls = clocked([FAIL])
    delays = []
    for _ in range(4):
        assert p.fetch() is False
        delays.append(p.policy.backoff_until - clock.t)
        assert p.fetch() is False  # manual refresh inside backoff: no request
        clock.t = p.policy.backoff_until
    assert delays == [600, 1200, 1800, 1800]
    assert len(calls) == 4


def test_retry_after_above_300_is_honoured():
    status_payload.default.configure_accounts(["A"])
    p, clock, calls = clocked([({"error": "rate_limit", "wait": 900, "s": 100}, 900)])
    p.fetch()
    assert not p.due(clock.t + 899)
    assert p.due(clock.t + 901)
    assert p.policy.backoff_until - clock.t == 900


def test_success_clears_backoff():
    status_payload.default.configure_accounts(["A"])
    p, clock, _ = clocked([FAIL, GOOD])
    p.fetch()
    clock.t = p.policy.backoff_until
    assert p.fetch() is True
    assert not p.policy.in_backoff(clock.t) and p.policy.failures == 0


def test_cadence_follows_window_state_and_pi_is_truthful():
    status_payload.default.configure_accounts(["A"])
    p, clock, _ = clocked([({"s": 1, "w": 1, "sr": -1, "wr": 100}, 0)])
    p.fetch()
    assert status()["pi"] == p.policy.config.idle_interval
    p, clock, _ = clocked([({"s": 1, "w": 1, "sr": 120, "wr": 100}, 0)])
    p.fetch()
    assert status()["pi"] == p.policy.config.active_interval


def test_no_window_and_endpoint_down_sends_no_billed_message():
    from usage_sources import UsageSourceSelector

    class Down:
        def __init__(self, token): pass
        last_failure = "hard"
        def fetch_usage(self): return None, 60

    sent = []

    class Msg:
        def __init__(self, token): sent.append(1)
        def fetch_usage(self): return {"s": 1, "w": 1, "sr": 5, "wr": 5}, 0

    status_payload.default.configure_accounts(["A"])
    clock = Clock()
    p = daemon.AccountPoller(Account(label="x"), 0, 300, FakeWatcher(), token_fn=lambda: "t", clock=clock)
    p.usage_sources.primary_cls, p.usage_sources.message_cls = Down, Msg
    p.fetch()                        # unknown window, no prompt: must stay silent
    clock.t = p.policy.backoff_until
    p.policy.record_success(clock.t, {"sr": -1})  # known: no window running
    p.fetch()
    assert sent == []
    assert status()["ok"] is False   # no data ever -> error, not a fake reading


def test_message_probe_allowed_after_a_prompt():
    class Down:
        def __init__(self, token): pass
        last_failure = "hard"
        def fetch_usage(self): return None, 60

    class Msg:
        def __init__(self, token): pass
        def fetch_usage(self): return {"s": 1, "w": 1, "sr": 5, "wr": 5}, 0

    status_payload.default.configure_accounts(["A"])
    clock = Clock()
    p = daemon.AccountPoller(Account(label="x"), 0, 300, FakeWatcher(last_prompt_at=clock.t - 30),
                             token_fn=lambda: "t", clock=clock)
    p.usage_sources.primary_cls, p.usage_sources.message_cls = Down, Msg
    assert p.fetch() is True


def test_backoff_makes_account_not_due_until_elapsed():
    status_payload.default.configure_accounts(["A"])
    p, clock, _ = clocked([({"error": "rate_limit", "wait": 200, "s": 100}, 200)])
    p.fetch()
    assert not p.due(clock.t + 599)
    assert p.due(clock.t + 781)


def test_skipped_message_probe_does_not_climb_the_backoff_ladder():
    status_payload.default.configure_accounts(["A"])
    clock = Clock()
    p = daemon.AccountPoller(Account(label="x"), 0, 300, FakeWatcher(),
                             token_fn=lambda: "t", clock=clock)
    p.usage_sources.mode = "message"
    p.usage_sources.message_gate = lambda: False
    for _ in range(3):
        p.fetch()
        clock.t = p.policy.backoff_until
    assert p.policy.failures == 0
    assert p.policy.backoff_until <= clock.t + 60


def test_account_without_token_is_not_retried_every_tick():
    clock = [1000.0]
    p = daemon.AccountPoller(
        Account(label="x"), 1, poll_interval=300, watcher=FakeWatcher(),
        token_fn=lambda: None, clock=lambda: clock[0],
        collector_factory=lambda t: FakeCollector(GOOD),
    )
    status_payload.default.configure_accounts(["A", "B"])
    assert p.due()
    p.fetch()
    clock[0] += 1
    assert not p.due()  # next 1 s tick must not retry
    clock[0] += 120
    assert p.due()  # but a re-login is picked up within a couple of minutes


def test_stale_publish_clears_a_previous_token_error():
    status_payload.default.configure_accounts(["A"])
    p, clock, _ = clocked([({"error": "token_expired"}, 60), FAIL])
    p.fetch()
    assert status()["err"] == "token_expired"
    clock.t += 4000
    p.fetch()  # transient failure after a good fetch -> stale publish
    body = status()
    assert body["st"] is True and not body.get("err")


def test_connection_errors_retry_soon_without_climbing_the_ladder():
    from collector import CONNECTION_ERROR_WAIT
    status_payload.default.configure_accounts(["A"])
    p, clock, calls = clocked([(None, CONNECTION_ERROR_WAIT)] * 5 + [GOOD])
    for _ in range(5):  # offline for a while
        assert p.fetch() is False
        assert p.policy.backoff_until - clock.t <= 60
        clock.t = p.policy.backoff_until
    assert p.policy.failures == 0
    assert p.fetch() is True  # WiFi back: data resumes at the next retry
    assert len(calls) == 6


def test_real_retry_after_of_ten_seconds_still_climbs_the_ladder():
    status_payload.default.configure_accounts(["A"])
    p, clock, _ = clocked([(None, 10)])  # plain 10, not a connection error
    p.fetch()
    assert p.policy.backoff_until - clock.t == 600 and p.policy.failures == 1


def test_rate_limit_then_success_leaves_no_internal_keys():
    status_payload.default.configure_accounts(["A"])
    p, clock, _ = clocked([({"error": "rate_limit", "wait": 900, "s": 42, "w": 7, "sr": 100, "wr": 5000}, 900),
                           GOOD])
    p.fetch()
    limited = status()
    assert limited["err"] == "rate_limit" and "error" not in limited and "wait" not in limited
    clock.t = p.policy.backoff_until
    assert p.fetch() is True
    body = status()
    assert not {"err", "error", "wait"} & set(body)
    assert body["s"] == 42 and body["ok"] is True


def test_token_expired_does_not_leak_error_key():
    status_payload.default.configure_accounts(["A"])
    p, _, _ = clocked([({"error": "token_expired"}, 60)])
    p.fetch()
    body = status()
    assert body["err"] == "token_expired" and "error" not in body


def test_unknown_usage_is_never_zero_on_any_failure_path():
    for result in [FAIL, ({"error": "token_expired"}, 60), ({"error": "rate_limit", "wait": 5}, 5)]:
        status_payload.default.reset()
        status_payload.default.configure_accounts(["A"])
        p, _, _ = clocked([result])
        p.fetch()
        body = status()
        assert body["s"] is None and body["w"] is None, result


def test_language_is_not_sent_until_set():
    status_payload.default.set_language(None)
    p, _, _ = clocked([GOOD])
    p.fetch()
    p.push_activity()
    assert "lang" not in status()
