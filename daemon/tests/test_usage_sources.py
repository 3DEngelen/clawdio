import time
from datetime import datetime, timezone

import pytest

import usage_sources as us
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
    data, wait = OAuthUsageSource("tok").fetch_usage()
    url, headers = calls[0]
    assert url == us.USAGE_URL and headers["anthropic-beta"] == "oauth-2025-04-20"
    assert not headers["User-Agent"].startswith("claude-code")
    assert set(data) == {"s", "w", "sr", "wr"} and wait == 0


def test_oauth_401_is_token_expired_without_refresh(monkeypatch):
    calls = []
    patch_get(monkeypatch, Resp(401), calls)
    data, _ = OAuthUsageSource("tok").fetch_usage()
    assert data == {"error": "token_expired"}
    assert [c[0] for c in calls] == [us.USAGE_URL]  # nothing else was called


class Msg:
    calls = 0

    def __init__(self, token):
        pass

    def fetch_usage(self):
        Msg.calls += 1
        return {"s": 5, "w": 6, "sr": 7, "wr": 8}, 0


class Primary:
    result, failure, calls = None, None, 0

    def __init__(self, token):
        self.last_failure = None

    def fetch_usage(self):
        Primary.calls += 1
        self.last_failure = Primary.failure
        return Primary.result, 0


@pytest.fixture(autouse=True)
def reset():
    Msg.calls = Primary.calls = 0
    Primary.result, Primary.failure = ({"s": 1, "w": 2, "sr": 3, "wr": 4}, 0)[0], None


def selector(mode="auto", clock=lambda: NOW):
    return UsageSourceSelector(mode, clock=clock, primary_cls=Primary, message_cls=Msg)


def test_auto_healthy_primary_makes_no_message_request():
    data, _ = selector().make("t").fetch_usage()
    assert data["s"] == 1 and Msg.calls == 0


def test_auto_hard_failure_falls_back_and_skips_primary_next_time():
    Primary.result, Primary.failure = None, "hard"
    sel = selector()
    data, _ = sel.make("t").fetch_usage()
    assert data == {"s": 5, "w": 6, "sr": 7, "wr": 8}
    sel.make("t").fetch_usage()
    assert Primary.calls == 1 and Msg.calls == 2


def test_auto_primary_retried_after_skip_window():
    Primary.result, Primary.failure = None, "hard"
    t = [NOW]
    sel = selector(clock=lambda: t[0])
    sel.make("t").fetch_usage()
    t[0] += us.PRIMARY_RETRY_AFTER + 1
    Primary.result, Primary.failure = {"s": 9, "w": 9, "sr": 9, "wr": 9}, None
    assert sel.make("t").fetch_usage()[0]["s"] == 9


def test_auto_soft_failures_fall_back_each_time_then_skip():
    Primary.result, Primary.failure = None, "soft"
    sel = selector()
    for _ in range(us.TRANSIENT_LIMIT):
        sel.make("t").fetch_usage()
    sel.make("t").fetch_usage()
    assert Primary.calls == us.TRANSIENT_LIMIT and Msg.calls == us.TRANSIENT_LIMIT + 1


def test_auto_token_expired_and_rate_limit_do_not_fall_back():
    Primary.result = {"error": "token_expired"}
    assert selector().make("t").fetch_usage()[0] == {"error": "token_expired"}
    assert Msg.calls == 0


def test_message_mode_never_touches_primary():
    selector("message").make("t").fetch_usage()
    assert Primary.calls == 0 and Msg.calls == 1


def test_oauth_mode_never_falls_back():
    Primary.result, Primary.failure = None, "hard"
    assert selector("oauth").make("t").fetch_usage()[0] is None
    assert Msg.calls == 0


def test_env_flag_and_default(monkeypatch):
    monkeypatch.setenv("CLAWDIO_USAGE_SOURCE", "message")
    assert UsageSourceSelector().mode == "message"
    monkeypatch.setenv("CLAWDIO_USAGE_SOURCE", "bogus")
    assert UsageSourceSelector().mode == "auto"
    monkeypatch.delenv("CLAWDIO_USAGE_SOURCE")
    assert UsageSourceSelector().mode == "auto"


def test_poller_default_sources_fall_back_and_publish_same_shape(monkeypatch):
    import daemon, server
    from accounts import Account
    from test_poller import FakeWatcher

    server.configure_accounts(["A"])
    patch_get(monkeypatch, Resp(404))
    p = daemon.AccountPoller(Account(label="x"), 0, 300, FakeWatcher(last_prompt_at=time.time() - 30),
                             token_fn=lambda: "t")
    p.usage_sources.message_cls = Msg
    assert p.fetch() is True
    body = server.app.test_client().get("/api/status").get_json()
    assert (body["s"], body["w"], body["sr"], body["wr"], body["src"]) == (5, 6, 7, 8, "api")
