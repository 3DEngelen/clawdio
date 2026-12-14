"""Usage sources for one account: the sessionless OAuth usage endpoint first,
the 1-token message-header probe (collector.ClaudeCollector) as fallback.

The selector is the Usage source the poller sees: `fetch(token)` returns one
FetchOutcome and Source health is updated here, never by the poller. The OAuth
token is never refreshed here.
"""
import json
import logging
import os
import time
from datetime import datetime, timezone

import requests

from collector import CONNECTION_ERROR_WAIT, USER_AGENT, ClaudeCollector, ConnectionWait, clamp
from fetch_outcome import FetchOutcome

USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
SAMPLE_LIMIT = 300           # max chars of the structure sample logged on schema change

# Failure classes recorded in SourceHealth.last_failure_class.
FAILURE_CLASSES = ("auth_403", "not_found", "schema_changed", "rate_limited",
                   "network", "token_expired")


class SchemaError(ValueError):
    pass


def schema_sample(body, limit=SAMPLE_LIMIT):
    """A redacted outline of a response: keys and value types, never values,
    so a log line cannot leak tokens or account data."""
    def outline(v, depth=0):
        if isinstance(v, dict):
            if depth >= 3:
                return "dict"
            return {str(k): outline(x, depth + 1) for k, x in list(v.items())[:12]}
        if isinstance(v, list):
            return [outline(v[0], depth + 1)] if v else []
        return type(v).__name__
    try:
        text = json.dumps(outline(body), sort_keys=True)
    except (TypeError, ValueError):
        text = type(body).__name__
    return text[:limit]


class SourceHealth:
    """Per-account health of the usage source: ok / degraded / down."""

    def __init__(self, clock=time.time, tag=""):
        self.clock, self.tag = clock, tag
        self.state = None            # None until the first fetch
        self.source = None           # "oauth" | "msg" (the one that last delivered)
        self.last_success = None
        self.failures = 0            # consecutive failed fetches of the primary / of everything
        self.last_failure_class = None

    def _set(self, state):
        if state != self.state:
            cause = f" ({self.last_failure_class})" if self.last_failure_class and state != "ok" else ""
            logging.info(f"{self.tag}Usage source health: {self.state or 'unknown'} -> {state}"
                         f" [source={self.source or '-'}]{cause}")
            self.state = state

    def success(self, source, degraded):
        self.source = source
        self.last_success = self.clock()
        if not degraded:
            self.failures, self.last_failure_class = 0, None
        self._set("degraded" if degraded else "ok")

    def failure(self, failure_class, down):
        self.failures += 1
        self.last_failure_class = failure_class
        if down:
            self._set("down")

    @property
    def hs(self):
        """Wire value for /api/status."""
        return {"ok": "ok", "degraded": "deg", "down": "down"}.get(self.state)


def _percent(window):
    util = window.get("utilization")
    if isinstance(util, bool) or not isinstance(util, (int, float)):
        raise SchemaError("utilization missing or not a number")
    return int(round(clamp(float(util), 0.0, 100.0)))


def _minutes(resets_at, now):
    """Minutes until reset, -1 when no window is running (never a fake 0)."""
    if not resets_at:
        return -1
    try:
        when = datetime.fromisoformat(str(resets_at).replace("Z", "+00:00"))
    except ValueError:
        raise SchemaError("resets_at is not ISO-8601")
    if when.tzinfo is None:
        when = when.replace(tzinfo=timezone.utc)
    return int(round(max(0.0, (when.timestamp() - now) / 60.0)))


def parse_oauth_usage(body, now=None):
    now = time.time() if now is None else now
    if not isinstance(body, dict) or "five_hour" not in body or "seven_day" not in body:
        raise SchemaError("five_hour/seven_day missing")
    out = {}
    for key, util_k, reset_k in (("five_hour", "s", "sr"), ("seven_day", "w", "wr")):
        window = body[key]
        if window is None:  # account has no such window
            out[util_k], out[reset_k] = 0, -1
        elif isinstance(window, dict):
            out[util_k] = _percent(window)
            out[reset_k] = _minutes(window.get("resets_at"), now)
        else:
            raise SchemaError(f"{key} has unexpected type")
    return out


class OAuthUsageSource:
    def __init__(self, token):
        self.headers = {
            "Authorization": f"Bearer {token}",
            "anthropic-beta": "oauth-2025-04-20",
            "User-Agent": USER_AGENT,
        }
        self.last_failure = None  # "hard" (403/404/schema), "soft", or None
        self.last_failure_class = None  # one of FAILURE_CLASSES, or None
        self.schema_sample = None

    def __repr__(self):
        return "OAuthUsageSource(token=<redacted>)"

    def _fail(self, kind, failure_class):
        self.last_failure, self.last_failure_class = kind, failure_class

    def fetch_usage(self):
        self.last_failure = self.last_failure_class = self.schema_sample = None
        try:
            resp = requests.get(USAGE_URL, headers=self.headers, timeout=20)
        except Exception as e:
            logging.error(f"Usage endpoint request failed: {type(e).__name__}")
            self._fail("soft", "network")
            return None, CONNECTION_ERROR_WAIT
        if resp.status_code == 401:
            logging.error("Token expired (401). Please run 'claude login'.")
            return {"error": "token_expired"}, 60
        if resp.status_code == 429:
            wait = 60
            try:
                wait = float(resp.headers.get("retry-after", wait))
            except ValueError:
                pass
            logging.warning(f"Usage endpoint rate limited (429). Retry after {wait}s.")
            return {"error": "rate_limit", "wait": wait}, wait
        if resp.status_code in (403, 404):
            logging.warning(f"Usage endpoint unavailable (HTTP {resp.status_code}).")
            self._fail("hard", "auth_403" if resp.status_code == 403 else "not_found")
            return None, 60
        if resp.status_code >= 400:
            logging.warning(f"Usage endpoint HTTP {resp.status_code}.")
            self._fail("soft", "network")
            return None, 60
        body = None
        try:
            body = resp.json()
            return parse_oauth_usage(body), 0
        except (SchemaError, ValueError) as e:
            logging.warning(f"Usage endpoint schema not understood: {e}")
            self.schema_sample = schema_sample(body)
            self._fail("hard", "schema_changed")
            return None, 60


def _error_class(data):
    """Failure class of an error-carrying reading, or None for a clean one."""
    err = (data or {}).get("error")
    return {"token_expired": "token_expired", "rate_limit": "rate_limited"}.get(err)


def _outcome(source, data, wait, failure_class):
    """The FetchOutcome for one source's raw (data, wait) result. `failure_class`
    is what to report when nothing usable came back."""
    err = (data or {}).get("error")
    if err == "token_expired":
        return FetchOutcome.expired(wait)
    if err == "rate_limit":
        reading = {k: data[k] for k in ("s", "w", "sr", "wr") if k in data}
        return FetchOutcome.rate_limited(max(wait or 0, data.get("wait") or 0), reading)
    if data is None:
        return FetchOutcome.unreachable(failure_class or "network", wait,
                                        offline=isinstance(wait, ConnectionWait))
    return FetchOutcome.ok(data, source)


class UsageSourceSelector:
    """Per-account source state. `make(token)` is a collector factory."""

    def __init__(self, mode=None, clock=time.time,
                 primary_cls=OAuthUsageSource, message_cls=ClaudeCollector, tag=""):
        mode = (mode or os.environ.get("CLAWDIO_USAGE_SOURCE", "auto")).strip().lower()
        self.mode = mode if mode in ("auto", "oauth", "message") else "auto"
        self.clock = clock
        self.primary_cls, self.message_cls = primary_cls, message_cls
        self.health = SourceHealth(clock, tag)
        # Soft primary failures (network, 5xx) are often transient: only after
        # this many in a row does auto mode spend a billed message probe.
        # Hard ones (403, 404, schema change) fall back at once.
        self.soft_fallback_after = 3
        self._soft_failures = 0
        self.probe_failure_class = None  # why the last message probe returned nothing
        # Returns True when a billed message probe cannot start a 5h window.
        self.message_gate = lambda: True

    def fetch_message(self, token):
        """(data, wait, ran): `ran` is False when the window-safety gate skipped the probe."""
        if not self.message_gate():
            logging.info("Skipping message probe: it could start a 5h window.")
            return None, 60, False
        probe = self.message_cls(token)
        data, wait = probe.fetch_usage()
        self.probe_failure_class = getattr(probe, "last_failure_class", None)
        return data, wait, True

    def make(self, token):
        return _Source(self, token)

    def fetch(self, token):
        """One fetch through the selected mode: a FetchOutcome, health updated."""
        return _Source(self, token).run()[2]

    def record_expired(self):
        """No token at all: Login required, recorded through the same door."""
        self.health.failure("token_expired", down=True)

    # --- health bookkeeping ----------------------------------------------
    def _record(self, source, data, failure_class, primary_class=None):
        """Outcome of one fetch. `primary_class` is set when the primary failed
        and `source` is the fallback that was tried instead."""
        error_class = _error_class(data)
        if data is not None and error_class is None:
            self.health.success(source, degraded=primary_class is not None)
            if primary_class:
                self.health.failure(primary_class, down=False)
            return
        cls = error_class or failure_class or primary_class or "network"
        self.health.failure(cls, down=True)


class _Source:
    """One fetch through the selected mode, recording health as it goes."""

    def __init__(self, sel, token):
        self.sel, self.token = sel, token

    def fetch_usage(self):
        data, wait, _ = self.run()
        return data, wait

    def run(self):
        """(data, wait, outcome): the legacy pair plus the FetchOutcome built from it."""
        sel = self.sel
        if sel.mode == "message":
            data, wait, ran = sel.fetch_message(self.token)
            if ran:
                sel._record("msg", data, sel.probe_failure_class)
                return data, wait, _outcome("msg", data, wait, sel.probe_failure_class)
            return data, wait, FetchOutcome.skipped("message probe could start a 5h window", wait)
        primary = sel.primary_cls(self.token)
        data, wait = primary.fetch_usage()
        failure = getattr(primary, "last_failure", None)
        primary_class = getattr(primary, "last_failure_class", None) or ("network" if failure else None)
        if (primary_class == "schema_changed" and data is None
                and sel.health.last_failure_class != "schema_changed"):
            logging.warning(f"Usage endpoint schema changed; structure sample: "
                            f"{getattr(primary, 'schema_sample', None)}")
        sel._soft_failures = sel._soft_failures + 1 if failure == "soft" else 0
        retry_primary = failure == "soft" and sel._soft_failures < sel.soft_fallback_after
        if data is not None or failure is None or sel.mode == "oauth" or retry_primary:
            sel._record("oauth", data, primary_class)
            return data, wait, _outcome("oauth", data, wait, primary_class)
        logging.info("Falling back to message-header usage source.")
        data, wait, ran = sel.fetch_message(self.token)
        fail_class = sel.probe_failure_class if ran else primary_class
        sel._record("msg", data, fail_class, primary_class=primary_class)
        return data, wait, _outcome("msg", data, wait, fail_class)
