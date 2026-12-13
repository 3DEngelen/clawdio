import logging

import collector
import usage_sources as us

SECRET = "sk-ant-oat01-SECRETSECRET"


class Resp:
    def __init__(self, status=200, headers=None, body=None):
        self.status_code, self.headers, self._body = status, headers or {}, body
        self.text = ""

    def json(self):
        return self._body


def test_no_request_sends_claude_code_user_agent(monkeypatch):
    seen = []
    monkeypatch.setattr(collector.requests, "post",
                        lambda url, json=None, headers=None, timeout=None: seen.append(headers) or Resp(500))
    monkeypatch.setattr(us.requests, "get",
                        lambda url, headers=None, timeout=None: seen.append(headers) or Resp(500))
    collector.ClaudeCollector(SECRET).fetch_usage()
    us.OAuthUsageSource(SECRET).fetch_usage()
    assert len(seen) == 2
    for h in seen:
        assert h["User-Agent"].startswith("clawdio-daemon/")
        assert "claude-code" not in h["User-Agent"]


def test_token_never_in_logs_or_repr(monkeypatch, caplog):
    def boom(*a, **k):
        raise RuntimeError("connection failed")
    monkeypatch.setattr(collector.requests, "post", boom)
    monkeypatch.setattr(us.requests, "get", boom)
    caplog.set_level(logging.DEBUG)
    c, s = collector.ClaudeCollector(SECRET), us.OAuthUsageSource(SECRET)
    c.fetch_usage()
    s.fetch_usage()
    monkeypatch.setattr(collector.requests, "post", lambda *a, **k: Resp(401))
    monkeypatch.setattr(us.requests, "get", lambda *a, **k: Resp(401))
    c.fetch_usage()
    s.fetch_usage()
    ok = Resp(200, {"anthropic-ratelimit-unified-5h-utilization": "0.4",
                    "anthropic-ratelimit-unified-7d-utilization": "0.1"})
    monkeypatch.setattr(collector.requests, "post", lambda *a, **k: ok)
    c.fetch_usage()
    assert SECRET not in caplog.text
    assert SECRET not in repr(c) + repr(s)
