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

from collector import CONNECTION_ERROR_WAIT, USER_AGENT, ClaudeCollector, clamp
from fetch_outcome import DEFAULT_HOLD, OK, SKIPPED, UNREACHABLE, FetchOutcome

USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
SAMPLE_LIMIT = 300           # max chars of the structure sample logged on schema change

# Failure classes recorded in SourceHealth.last_failure_class.
FAILURE_CLASSES = ("auth_403", "not_found", "schema_changed", "rate_limited",
                   "network", "token_expired")
# Primary failures that make auto mode fall back to the message probe at once;
# the others (network, 5xx) are often transient and retried first.
HARD_FAILURES = ("auth_403", "not_found", "schema_changed")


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
        self.schema_sample = None  # redacted outline of the last unreadable body

    def __repr__(self):
        return "OAuthUsageSource(token=<redacted>)"

    def fetch(self):
        self.schema_sample = None
        try:
            resp = requests.get(USAGE_URL, headers=self.headers, timeout=20)
        except Exception as e:
            logging.error(f"Usage endpoint request failed: {type(e).__name__}")
            return FetchOutcome.unreachable("network", CONNECTION_ERROR_WAIT, offline=True)
        if resp.status_code == 401:
            logging.error("Token expired (401). Please run 'claude login'.")
            return FetchOutcome.expired(DEFAULT_HOLD)
        if resp.status_code == 429:
            wait = DEFAULT_HOLD
            try:
                wait = float(resp.headers.get("retry-after", wait))
            except ValueError:
                pass
            logging.warning(f"Usage endpoint rate limited (429). Retry after {wait}s.")
            return FetchOutcome.rate_limited(wait)
        if resp.status_code in (403, 404):
            logging.warning(f"Usage endpoint unavailable (HTTP {resp.status_code}).")
            return FetchOutcome.unreachable(
                "auth_403" if resp.status_code == 403 else "not_found", DEFAULT_HOLD)
        if resp.status_code >= 400:
            logging.warning(f"Usage endpoint HTTP {resp.status_code}.")
            return FetchOutcome.unreachable("network", DEFAULT_HOLD)
        body = None
        try:
            body = resp.json()
            return FetchOutcome.ok(parse_oauth_usage(body), "oauth")
        except (SchemaError, ValueError) as e:
            logging.warning(f"Usage endpoint schema not understood: {e}")
            self.schema_sample = schema_sample(body)
            return FetchOutcome.unreachable("schema_changed", DEFAULT_HOLD)


class UsageSourceSelector:
    """The Usage source the poller sees, one per account. `fetch(token)` returns
    a FetchOutcome and updates Source health; the poller never does either."""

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
        # Returns True when a billed message probe cannot start a 5h window.
        self.message_gate = lambda: True

    def record_expired(self):
        """No token at all: Login required, recorded through the same door."""
        self.health.failure("token_expired", down=True)

    def _probe(self, token):
        """The Message probe, or a skipped outcome when the gate says it could
        start a 5h window (nothing is requested then)."""
        if not self.message_gate():
            logging.info("Skipping message probe: it could start a 5h window.")
            return FetchOutcome.skipped(DEFAULT_HOLD)
        return self.message_cls(token).fetch()

    def fetch(self, token):
        """One fetch through the selected mode: a FetchOutcome, health updated."""
        if self.mode == "message":
            outcome = self._probe(token)
            if outcome.kind != SKIPPED:
                self._record("msg", outcome)
            return outcome
        primary = self.primary_cls(token)
        outcome = primary.fetch()
        unreachable = outcome.kind == UNREACHABLE
        primary_class = outcome.failure_class if unreachable else None
        if (primary_class == "schema_changed"
                and self.health.last_failure_class != "schema_changed"):
            logging.warning(f"Usage endpoint schema changed; structure sample: "
                            f"{getattr(primary, 'schema_sample', None)}")
        soft = unreachable and primary_class not in HARD_FAILURES
        self._soft_failures = self._soft_failures + 1 if soft else 0
        retry_primary = soft and self._soft_failures < self.soft_fallback_after
        if not unreachable or self.mode == "oauth" or retry_primary:
            self._record("oauth", outcome)
            return outcome
        logging.info("Falling back to message-header usage source.")
        probe = self._probe(token)
        # A skipped probe stays skipped (the poller holds, never climbs the
        # ladder); Source health still carries the primary's cause.
        self._record("msg", probe, primary_class=primary_class)
        return probe

    def _record(self, source, outcome, primary_class=None):
        record_health(self.health, source, outcome, primary_class)


def record_health(health, source, outcome, primary_class=None):
    """Health for one fetch: the one place an outcome becomes Source health.
    `primary_class` is set when the primary failed and `source` is the fallback
    that was tried instead. A skipped fetch is no failure unless the primary
    already failed (then its cause stands)."""
    if outcome.kind == OK:
        health.success(source, degraded=primary_class is not None)
        if primary_class:
            health.failure(primary_class, down=False)
        return
    if outcome.kind == SKIPPED and not primary_class:
        return
    cls = outcome.failure_class
    if primary_class and cls == "network":
        cls = primary_class  # a plain network miss on the fallback keeps the primary's cause
    health.failure(cls or primary_class or "network", down=True)
