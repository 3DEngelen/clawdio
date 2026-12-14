import time
from datetime import datetime, timezone

import pytest

import status_payload
import usage_sources as us
from fetch_outcome import FetchOutcome as O
from usage_sources import OAuthUsageSource, UsageSourceSelector, parse_oauth_usage

NOW = 1_800_000_000.0


def iso(minutes):
    return datetime.fromtimestamp(NOW + minutes * 60, timezone.utc).isoformat().replace("+00:00", "Z")


HEALTHY = {
    "five_hour": {"utilization": 41.6, "resets_at": iso(90)},
    "seven_day": {"utilization": 12.0, "resets_at": iso(5000)},
    "extra_usage": None,
    "limits": [],
}


def test_parse_healthy():
    assert parse_oauth_usage(HEALTHY, now=NOW) == {"s": 42, "w": 12, "sr": 90, "wr": 5000}


def test_parse_five_hour_null_is_no_window():
    body = dict(HEALTHY, five_hour=None)
    out = parse_oauth_usage(body, now=NOW)
    assert out["sr"] == -1 and out["s"] == 0 and out["w"] == 12


def test_parse_resets_at_null_is_no_window_not_zero():
    body = dict(HEALTHY, five_hour={"utilization": 0, "resets_at": None})
    assert parse_oauth_usage(body, now=NOW)["sr"] == -1


@pytest.mark.parametrize("body", [{}, {"five_hour": None}, {"five_hour": {}, "seven_day": None},
                                  {"five_hour": 3, "seven_day": None}])
def test_parse_schema_change_raises(body):
    with pytest.raises(us.SchemaError):
        parse_oauth_usage(body, now=NOW)


class Resp:
    def __init__(self, status=200, body=None, headers=None):
        self.status_code, self._body, self.headers = status, body, headers or {}
        self.text = ""

    def json(self):
        if self._body is None:
            raise ValueError("no json")
        return self._body


def patch_get(monkeypatch, resp, calls=None):
    def fake_get(url, headers=None, timeout=None, **kw):
        if calls is not None:
            calls.append((url, headers))
        if isinstance(resp, Exception):
            raise resp
        return resp
    monkeypatch.setattr(us.requests, "get", fake_get)


def test_oauth_source_request_shape_and_data(monkeypatch):
    calls = []
    patch_get(monkeypatch, Resp(200, HEALTHY), calls)
    out = OAuthUsageSource("tok").fetch()
    url, headers = calls[0]
    assert url == us.USAGE_URL and headers["anthropic-beta"] == "oauth-2025-04-20"
    assert not headers["User-Agent"].startswith("claude-code")
    assert out.kind == "ok" and out.source == "oauth" and set(out.reading) == {"s", "w", "sr", "wr"}


def test_oauth_401_is_token_expired_without_refresh(monkeypatch):
    calls = []
    patch_get(monkeypatch, Resp(401), calls)
    assert OAuthUsageSource("tok").fetch().kind == "expired"
    assert [c[0] for c in calls] == [us.USAGE_URL]  # nothing else was called


class Msg:
    calls = 0

    def __init__(self, token):
        pass

    def fetch(self):
        Msg.calls += 1
        return O.ok({"s": 5, "w": 6, "sr": 7, "wr": 8}, "msg")


GOOD_PRIMARY = O.ok({"s": 1, "w": 2, "sr": 3, "wr": 4}, "oauth")


class Primary:
    outcome, calls, schema_sample = GOOD_PRIMARY, 0, None

    def __init__(self, token):
        self.schema_sample = Primary.schema_sample

    def fetch(self):
        Primary.calls += 1
        return Primary.outcome


def hard(cls="auth_403"):
    return O.unreachable(cls, 60)


def soft():
    return O.unreachable("network", 60)


@pytest.fixture(autouse=True)
def reset():
    Msg.calls = Primary.calls = 0
    Primary.outcome, Primary.schema_sample = GOOD_PRIMARY, None


def selector(mode="auto", clock=lambda: NOW):
    return UsageSourceSelector(mode, clock=clock, primary_cls=Primary, message_cls=Msg)


def test_auto_healthy_primary_makes_no_message_request():
    out = selector().fetch("t")
    assert out.reading["s"] == 1 and Msg.calls == 0


def test_auto_hard_failure_falls_back_and_probes_primary_every_poll():
    Primary.outcome = hard()
    sel = selector()
    out = sel.fetch("t")
    assert out.reading == {"s": 5, "w": 6, "sr": 7, "wr": 8} and out.source == "msg"
    sel.fetch("t")
    assert Primary.calls == 2 and Msg.calls == 2   # recovery probe = primary retried each poll


def test_auto_returns_to_primary_on_its_own_after_recovery():
    Primary.outcome = hard()
    sel = selector()
    sel.fetch("t")
    assert sel.health.state == "degraded"
    Primary.outcome = O.ok({"s": 9, "w": 9, "sr": 9, "wr": 9}, "oauth")
    assert sel.fetch("t").reading["s"] == 9
    assert sel.health.state == "ok" and sel.health.source == "oauth"


def test_auto_token_expired_and_rate_limit_do_not_fall_back():
    Primary.outcome = O.expired(60)
    assert selector().fetch("t").kind == "expired"
    assert Msg.calls == 0


def test_message_mode_never_touches_primary():
    selector("message").fetch("t")
    assert Primary.calls == 0 and Msg.calls == 1


def test_oauth_mode_never_falls_back():
    Primary.outcome = hard()
    assert selector("oauth").fetch("t").kind == "unreachable"
    assert Msg.calls == 0


def test_env_flag_and_default(monkeypatch):
    monkeypatch.setenv("CLAWDIO_USAGE_SOURCE", "message")
    assert UsageSourceSelector().mode == "message"
    monkeypatch.setenv("CLAWDIO_USAGE_SOURCE", "bogus")
    assert UsageSourceSelector().mode == "auto"
    monkeypatch.delenv("CLAWDIO_USAGE_SOURCE")
    assert UsageSourceSelector().mode == "auto"


def test_poller_default_sources_fall_back_and_publish_same_shape(monkeypatch):
    import daemon
    from accounts import Account
    from test_poller import FakeWatcher

    status_payload.default.configure_accounts(["A"])
    patch_get(monkeypatch, Resp(404))
    p = daemon.AccountPoller(Account(label="x"), 0, 300, FakeWatcher(last_prompt_at=time.time() - 30),
                             token_fn=lambda: "t")
    p.usage_source.message_cls = Msg
    assert p.fetch() is True
    body = status_payload.default.snapshot()
    assert (body["s"], body["w"], body["sr"], body["wr"], body["src"], body["hs"]) == (5, 6, 7, 8, "msg", "deg")


# --- source health (#30) ---------------------------------------------------

def test_healthy_primary_is_ok_oauth():
    sel = selector()
    sel.fetch("t")
    h = sel.health
    assert (h.state, h.source, h.failures, h.last_failure_class) == ("ok", "oauth", 0, None)
    assert h.last_success == NOW


@pytest.mark.parametrize("cls", ["auth_403", "not_found", "schema_changed", "network"])
def test_primary_failure_with_working_fallback_is_degraded(cls):
    Primary.outcome = hard(cls)
    sel = selector()
    sel.soft_fallback_after = 1  # "network" is a soft failure; fall back at once
    assert sel.fetch("t").reading["s"] == 5
    h = sel.health
    assert (h.state, h.source, h.last_failure_class) == ("degraded", "msg", cls)
    assert h.failures == 1
    sel.fetch("t")
    assert sel.health.failures == 2


def test_message_mode_is_ok_not_degraded():
    sel = selector("message")
    sel.fetch("t")
    assert (sel.health.state, sel.health.source) == ("ok", "msg")


def test_nothing_working_is_down_with_cause():
    Primary.outcome = hard("not_found")
    sel = selector()
    sel.message_cls = lambda t: type("M", (), {"fetch": lambda self: O.unreachable("network", 60)})()
    assert sel.fetch("t").kind == "unreachable"
    assert (sel.health.state, sel.health.last_failure_class) == ("down", "not_found")


def test_token_expired_is_down_token_expired():
    Primary.outcome = O.expired(60)
    sel = selector()
    sel.fetch("t")
    assert (sel.health.state, sel.health.last_failure_class) == ("down", "token_expired")


def test_rate_limit_is_down_rate_limited():
    Primary.outcome = O.rate_limited(90)
    sel = selector()
    sel.fetch("t")
    assert (sel.health.state, sel.health.last_failure_class) == ("down", "rate_limited")


def test_gated_message_probe_keeps_primary_cause():
    Primary.outcome = hard("auth_403")
    sel = selector()
    sel.message_gate = lambda: False
    sel.fetch("t")
    assert (sel.health.state, sel.health.last_failure_class) == ("down", "auth_403")


def test_state_changes_are_logged_once(caplog):
    import logging
    caplog.set_level(logging.INFO)
    Primary.outcome = hard()
    sel = selector()
    sel.fetch("t")
    sel.fetch("t")
    changes = [r for r in caplog.records if "Usage source health" in r.getMessage()]
    assert len(changes) == 1 and "degraded" in changes[0].getMessage()


def test_schema_sample_logged_once(caplog):
    import logging
    caplog.set_level(logging.WARNING)
    Primary.outcome = hard("schema_changed")
    Primary.schema_sample = '{"five_hour": "str"}'
    sel = selector()
    sel.fetch("t")
    sel.fetch("t")
    assert sum('{"five_hour": "str"}' in r.getMessage() for r in caplog.records) == 1


def test_schema_sample_has_types_only_never_values():
    body = {"five_hour": {"utilization": "secret-ish", "resets_at": 5}, "token": "abc123"}
    sample = us.schema_sample(body)
    assert "abc123" not in sample and "secret-ish" not in sample and "five_hour" in sample


def test_http_failure_classes(monkeypatch):
    for status, cls in ((403, "auth_403"), (404, "not_found"), (500, "network")):
        patch_get(monkeypatch, Resp(status))
        src = OAuthUsageSource("t")
        out = src.fetch()
        assert (out.kind, out.failure_class) == ("unreachable", cls) and out.reading is None
    patch_get(monkeypatch, Exception("boom"))
    out = OAuthUsageSource("t").fetch()
    assert (out.kind, out.failure_class, out.offline) == ("unreachable", "network", True)


def test_missing_five_hour_is_schema_changed_not_zero(monkeypatch):
    patch_get(monkeypatch, Resp(200, {"seven_day": {"utilization": 3, "resets_at": None}}))
    src = OAuthUsageSource("t")
    out = src.fetch()
    assert (out.kind, out.failure_class) == ("unreachable", "schema_changed")
    assert out.reading is None and src.schema_sample


def test_retyped_utilization_is_schema_changed(monkeypatch):
    body = dict(HEALTHY, five_hour={"utilization": "41", "resets_at": iso(5)})
    patch_get(monkeypatch, Resp(200, body))
    src = OAuthUsageSource("t")
    out = src.fetch()
    assert (out.kind, out.failure_class) == ("unreachable", "schema_changed")


def _poller(index=0, token="t", prompt=True):
    import daemon
    from accounts import Account
    from test_poller import FakeWatcher
    w = FakeWatcher(last_prompt_at=time.time() - 30 if prompt else 0)
    return daemon.AccountPoller(Account(label="x"), index, 300, w, token_fn=lambda: token)


def _status():
    return status_payload.default.snapshot()


def test_forced_403_end_to_end_keeps_readings_flowing(monkeypatch):
    status_payload.default.configure_accounts(["A"])
    patch_get(monkeypatch, Resp(403))
    p = _poller()
    p.usage_source.message_cls = Msg
    p.fetch()
    body = _status()
    assert body["s"] == 5 and body["hs"] == "deg" and body["src"] == "msg"


def test_poller_down_publishes_hs_down(monkeypatch):
    status_payload.default.configure_accounts(["A"])
    patch_get(monkeypatch, Resp(401))
    _poller().fetch()
    body = _status()
    assert body["hs"] == "down" and body["err"] == "token_expired"


def test_poller_no_token_is_down():
    status_payload.default.configure_accounts(["A", "B"])
    p = _poller(1, token=None)
    p.fetch()
    assert _status()["a2"]["hs"] == "down"
    assert p.usage_source.health.last_failure_class == "token_expired"


def test_single_soft_failure_does_not_fall_back_yet():
    Primary.outcome = soft()
    sel = selector()
    assert sel.fetch("t").kind == "unreachable"
    assert Msg.calls == 0


def test_repeated_soft_failures_fall_back_and_a_success_resets_the_count():
    Primary.outcome = soft()
    sel = selector()
    for _ in range(sel.soft_fallback_after - 1):
        sel.fetch("t")
    Primary.outcome = GOOD_PRIMARY
    sel.fetch("t")                      # success: count restarts
    Primary.outcome = soft()
    for _ in range(sel.soft_fallback_after - 1):
        sel.fetch("t")
    assert Msg.calls == 0
    assert sel.fetch("t").reading == {"s": 5, "w": 6, "sr": 7, "wr": 8}


def test_message_mode_skipped_probe_is_not_a_health_failure():
    sel = selector("message")
    sel.message_gate = lambda: False
    assert sel.fetch("t").kind == "skipped" and sel.health.state is None
    assert Msg.calls == 0
    sel.message_gate = lambda: True
    assert sel.fetch("t").kind == "ok"


# --- fetch outcomes (#72) --------------------------------------------------

def test_fetch_returns_ok_outcome_and_updates_health():
    out = selector().fetch("t")
    assert (out.kind, out.source, out.reading["s"]) == ("ok", "oauth", 1)
    assert selector().health.state is None


def test_fetch_maps_each_failure_to_one_outcome():
    Primary.outcome = hard("schema_changed")
    sel = selector("oauth")
    out = sel.fetch("t")
    assert (out.kind, out.failure_class) == ("unreachable", "schema_changed")
    assert sel.health.last_failure_class == "schema_changed"
    Primary.outcome = O.expired(60)
    assert sel.fetch("t").kind == "expired"
    Primary.outcome = O.rate_limited(90)
    out = sel.fetch("t")
    assert (out.kind, out.wait) == ("rate_limited", 90)


def test_fetch_message_mode_gate_closed_is_skipped_outcome():
    sel = selector("message")
    sel.message_gate = lambda: False
    assert sel.fetch("t").kind == "skipped" and sel.health.state is None


# --- no fabricated zeros, no probe that could start a window (#73) ---------

import collector  # noqa: E402

RESET = str(NOW + 3600)
FULL_HEADERS = {
    "anthropic-ratelimit-unified-5h-utilization": "0.25",
    "anthropic-ratelimit-unified-7d-utilization": "0.5",
    "anthropic-ratelimit-unified-5h-reset": RESET,
    "anthropic-ratelimit-unified-7d-reset": RESET,
}


def patch_post(monkeypatch, resp, calls=None):
    def fake_post(url, json=None, headers=None, timeout=None, **kw):
        if calls is not None:
            calls.append(url)
        return resp
    monkeypatch.setattr(collector.requests, "post", fake_post)


def message_selector():
    return UsageSourceSelector("message", clock=lambda: NOW)


def test_probe_is_skipped_without_any_request_when_it_could_start_a_window(monkeypatch):
    calls = []
    patch_post(monkeypatch, Resp(200, headers=FULL_HEADERS), calls)
    sel = message_selector()
    sel.message_gate = lambda: False
    out = sel.fetch("t")
    assert out.kind == "skipped" and calls == []
    assert sel.health.state is None


def test_auto_mode_gated_probe_after_primary_failure_makes_no_request(monkeypatch):
    calls = []
    patch_post(monkeypatch, Resp(200, headers=FULL_HEADERS), calls)
    patch_get(monkeypatch, Resp(404))
    sel = UsageSourceSelector("auto", clock=lambda: NOW)
    sel.message_gate = lambda: False
    out = sel.fetch("t")
    assert out.kind == "skipped"  # nothing was tried, so it is not a failure
    assert calls == []
    # ...but Source health still carries the primary's cause.
    assert (sel.health.state, sel.health.last_failure_class) == ("down", "not_found")


def test_auto_mode_gated_probe_holds_the_poller_without_climbing_the_ladder(monkeypatch):
    """Real selector over real (patched) HTTP: a primary 404 plus a gated probe
    held the poller for 60 s per poll and never climbed the backoff ladder."""
    import daemon
    from accounts import Account
    from test_poller import FakeWatcher

    status_payload.default.configure_accounts(["A"])
    calls = []
    patch_post(monkeypatch, Resp(200, headers=FULL_HEADERS), calls)
    patch_get(monkeypatch, Resp(404))
    clock = [NOW]
    p = daemon.AccountPoller(Account(label="x"), 0, 300, FakeWatcher(),
                             token_fn=lambda: "t", clock=lambda: clock[0])
    p.usage_source.message_gate = lambda: False
    for _ in range(4):
        p.fetch()
        assert p.policy.failures == 0
        assert p.policy.backoff_until - clock[0] <= 60
        clock[0] = p.policy.backoff_until
    assert calls == []


@pytest.mark.parametrize("drop", [
    "anthropic-ratelimit-unified-5h-utilization",
    "anthropic-ratelimit-unified-7d-utilization",
])
def test_probe_missing_usage_header_is_schema_changed_not_zero(monkeypatch, drop):
    headers = {k: v for k, v in FULL_HEADERS.items() if k != drop}
    patch_post(monkeypatch, Resp(200, headers=headers))
    sel = message_selector()
    out = sel.fetch("t")
    assert out.kind == "unreachable" and out.failure_class == "schema_changed"
    assert out.reading is None
    assert sel.health.last_failure_class == "schema_changed"


def test_probe_unparseable_usage_header_is_schema_changed_not_zero(monkeypatch):
    headers = dict(FULL_HEADERS)
    headers["anthropic-ratelimit-unified-5h-utilization"] = "n/a"
    patch_post(monkeypatch, Resp(200, headers=headers))
    out = message_selector().fetch("t")
    assert out.kind == "unreachable" and out.failure_class == "schema_changed"


def test_probe_missing_reset_header_is_no_window_not_zero(monkeypatch):
    headers = {k: v for k, v in FULL_HEADERS.items() if not k.endswith("5h-reset")}
    patch_post(monkeypatch, Resp(200, headers=headers))
    out = message_selector().fetch("t")
    assert out.kind == "ok" and out.reading["sr"] == -1 and out.reading["s"] == 25


def test_probe_rate_limit_honours_retry_after_and_offline_is_marked(monkeypatch):
    headers = dict(FULL_HEADERS, **{"retry-after": "120"})
    del headers["anthropic-ratelimit-unified-5h-utilization"]
    patch_post(monkeypatch, Resp(429, headers=headers))
    out = message_selector().fetch("t")
    assert (out.kind, out.wait) == ("rate_limited", 120.0)
    assert out.reading["s"] == 100

    def boom(*a, **k):
        raise OSError("offline")
    monkeypatch.setattr(collector.requests, "post", boom)
    out = message_selector().fetch("t")
    assert (out.kind, out.offline) == ("unreachable", True)
