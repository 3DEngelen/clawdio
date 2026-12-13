"""Usage sources for one account: the sessionless OAuth usage endpoint first,
the 1-token message-header probe (collector.ClaudeCollector) as fallback.

Every source exposes `fetch_usage() -> (data_dict | None, retry_seconds)`, the
shape AccountPoller already consumes. The OAuth token is never refreshed here.
"""
import logging
import os
import time
from datetime import datetime, timezone

import requests

from collector import USER_AGENT, ClaudeCollector, clamp

USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
PRIMARY_RETRY_AFTER = 3600   # how long a broken primary is skipped
TRANSIENT_LIMIT = 3          # consecutive soft failures before skipping it


class SchemaError(ValueError):
    pass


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

    def __repr__(self):
        return "OAuthUsageSource(token=<redacted>)"

    def fetch_usage(self):
        self.last_failure = None
        try:
            resp = requests.get(USAGE_URL, headers=self.headers, timeout=20)
        except Exception as e:
            logging.error(f"Usage endpoint request failed: {type(e).__name__}")
            self.last_failure = "soft"
            return None, 10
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
            self.last_failure = "hard"
            return None, 60
        if resp.status_code >= 400:
            logging.warning(f"Usage endpoint HTTP {resp.status_code}.")
            self.last_failure = "soft"
            return None, 60
        try:
            return parse_oauth_usage(resp.json()), 0
        except (SchemaError, ValueError) as e:
            logging.warning(f"Usage endpoint schema not understood: {e}")
            self.last_failure = "hard"
            return None, 60


class UsageSourceSelector:
    """Per-account source state. `make(token)` is a collector factory."""

    def __init__(self, mode=None, clock=time.time,
                 primary_cls=OAuthUsageSource, message_cls=ClaudeCollector):
        mode = (mode or os.environ.get("CLAWDIO_USAGE_SOURCE", "auto")).strip().lower()
        self.mode = mode if mode in ("auto", "oauth", "message") else "auto"
        self.clock = clock
        self.primary_cls, self.message_cls = primary_cls, message_cls
        self.primary_skip_until = 0
        self.soft_failures = 0
        # Returns True when a billed message probe cannot start a 5h window.
        self.message_gate = lambda: True

    def fetch_message(self, token):
        if not self.message_gate():
            logging.info("Skipping message probe: it could start a 5h window.")
            return None, 60
        return self.message_cls(token).fetch_usage()

    def make(self, token):
        if self.mode == "message":
            return _MessageSource(self, token)
        if self.mode == "oauth":
            return self.primary_cls(token)
        return _AutoSource(self, token)


class _MessageSource:
    def __init__(self, sel, token):
        self.sel, self.token = sel, token

    def fetch_usage(self):
        return self.sel.fetch_message(self.token)


class _AutoSource:
    def __init__(self, sel, token):
        self.sel, self.token = sel, token

    def fetch_usage(self):
        sel = self.sel
        if sel.clock() >= sel.primary_skip_until:
            primary = sel.primary_cls(self.token)
            data, wait = primary.fetch_usage()
            failure = getattr(primary, "last_failure", None)
            if data is not None or failure is None:
                sel.soft_failures = 0
                return data, wait
            sel.soft_failures += 1
            if failure == "hard" or sel.soft_failures >= TRANSIENT_LIMIT:
                sel.primary_skip_until = sel.clock() + PRIMARY_RETRY_AFTER
                sel.soft_failures = 0
                logging.warning("Usage endpoint failing; using message headers for a while.")
            logging.info("Falling back to message-header usage source.")
        return sel.fetch_message(self.token)
