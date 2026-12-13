"""The Status payload: the one JSON document the Daemon serves to the Device.

This module owns its state, its lock and every wire key name. Callers hand it
typed facts (a Usage reading, a fetch failure, Activity, Device settings, a Mode
override...) and take a snapshot; nothing else in the Daemon writes wire keys.
The wire rules live here and nowhere else:

* single Account: no `lbl`, no `a2` (ADR 0002, byte-for-byte the old payload);
* two Accounts: account 1's flat fields gain `lbl`, account 2 is the nested
  `a2` object with only the `A2_FIELDS` subset;
* Labels are trimmed to `MAX_LABEL_LEN`, at most `MAX_ACCOUNTS` Accounts;
* a negative Reset countdown goes out as 0, the firmware's "--" sentinel;
* unknown Usage is `None` (JSON null), never 0 (ADR 0004).

`default` is the instance the Daemon process serves. Tests build their own
`StatusPayload()` and drive it through the same interface.
"""
import threading

MAX_LABEL_LEN = 8
MAX_ACCOUNTS = 2

# Wire fields of the nested "a2" object. Everything else the poller knows about
# account 2 (det, src...) stays daemon-side.
_A2_FIELDS = ("lbl", "s", "sr", "w", "wr", "act", "ok", "st", "hs", "err", "pi")

# Device settings defaults. Still sent today (the old server did too); the
# language and Thresholds become "unset unless chosen" in a later ticket.
_DEFAULT_LANGUAGE = "en"
_DEFAULT_THRESHOLDS = (50, 80, 95)
_THRESHOLD_KEYS = ("twp", "tlp", "tcp")

# Failure kinds record_failure() accepts.
RATE_LIMIT = "rate_limit"
TOKEN_EXPIRED = "token_expired"
NO_TOKEN = "no_token"
API_ERROR = "api_error"

# Whether the Account still counts as having a usable reading when it fails.
# A rate limit keeps the (older) percentages valid; the others do not.
_FAILURE_OK = {RATE_LIMIT: True, TOKEN_EXPIRED: False, NO_TOKEN: False, API_ERROR: False}


def _wire_label(label):
    return str(label).strip()[:MAX_LABEL_LEN]


def _fresh_account():
    # "s"/"w" start as None ("no real percentage known yet"), never 0: a daemon
    # that hasn't had one successful fetch must not read as "full quota".
    return {"s": None, "sr": 0, "w": None, "wr": 0, "ok": False, "st": True, "act": "idle"}


class StatusPayload:
    def __init__(self):
        self._lock = threading.Lock()
        self.reset()

    def reset(self):
        """Back to a fresh Daemon: no reading, one Account, default settings."""
        with self._lock:
            # Account 1's flat fields, which also carry the Device-wide ones
            # (lang, Thresholds, dbg_state) as the wire has always done.
            self._a1 = {**_fresh_account(), "pi": 60, "det": "", "src": "jsonl",
                        "lang": _DEFAULT_LANGUAGE,
                        **dict(zip(_THRESHOLD_KEYS, _DEFAULT_THRESHOLDS))}
            self._a2 = None

    # --- accounts -----------------------------------------------------------
    def configure_accounts(self, labels):
        """Declares which Accounts are served by their Labels. Fewer than two =
        the single-Account payload; extras beyond MAX_ACCOUNTS are ignored."""
        labels = list(labels)[:MAX_ACCOUNTS]
        with self._lock:
            if len(labels) < 2:
                self._a1.pop("lbl", None)
                self._a2 = None
                return
            self._a1["lbl"] = _wire_label(labels[0])
            # A fresh account 2 reads as "no data yet": not ok, no percentages.
            self._a2 = {**_fresh_account(), "lbl": _wire_label(labels[1])}

    # --- per-Account facts --------------------------------------------------
    def record_reading(self, account, *, session=None, session_reset=None,
                       weekly=None, weekly_reset=None, source=None):
        """A good Usage reading. A value left as None is not touched, so unknown
        Usage stays unknown instead of becoming 0."""
        self._merge(account, {
            **_given(s=session, sr=session_reset, w=weekly, wr=weekly_reset, src=source),
            "ok": True, "st": False, "err": None})

    def record_estimate(self, account, *, session=None, session_reset=None,
                        weekly=None, weekly_reset=None):
        """A Local estimate from the JSONL logs, shown when there is no usable
        reading. Only the values given are recorded."""
        self._merge(account, {
            **_given(s=session, sr=session_reset, w=weekly, wr=weekly_reset),
            "src": "jsonl_estimate"})

    def record_failure(self, account, kind):
        """A fetch that produced no reading: RATE_LIMIT, TOKEN_EXPIRED, NO_TOKEN
        or API_ERROR. Earlier percentages are kept; the Device is told why."""
        if kind not in _FAILURE_OK:
            raise ValueError(f"unknown failure kind: {kind!r}")
        fields = {"ok": _FAILURE_OK[kind], "st": False, "err": kind}
        if kind == TOKEN_EXPIRED:
            fields["error"] = kind  # legacy wart, fixture-pinned; removed with the leak fix
        self._merge(account, fields)

    def record_stale(self, account):
        """The Usage source is unreachable but an earlier reading exists: keep
        showing it, flagged Stale (`st`)."""
        self._merge(account, {"st": True, "ok": True, "err": None})

    def record_poll(self, account, poll_interval, health=None):
        """Seconds until the next poll, and the Source health (`ok`/`deg`/`down`)
        once a fetch has run."""
        self._merge(account, {"pi": poll_interval, **_given(hs=health or None)})

    def set_activity(self, account, activity, detail=None):
        """What the Device's mascot is doing. Detail is only carried for Account 1."""
        self._merge(account, {"act": activity, **_given(det=detail)})

    # --- Device-wide facts --------------------------------------------------
    def set_language(self, code):
        """The Device language; None leaves it out of the payload (unset)."""
        self._merge(1, {"lang": code or None})

    def set_thresholds(self, warning, low, critical):
        """Usage-% Thresholds; None for all three leaves them out (unset)."""
        if warning is None and low is None and critical is None:
            self._merge(1, dict.fromkeys(_THRESHOLD_KEYS))
        else:
            self._merge(1, dict(zip(_THRESHOLD_KEYS, (int(warning), int(low), int(critical)))))

    def set_mode_override(self, state_key):
        """Forces an Expression state on the Device (Gallery/Custom Mode)."""
        self._merge(1, {"dbg_state": state_key})

    def clear_mode_override(self):
        """Back to Automatic: the Device's own state machine takes over."""
        self.set_mode_override("auto")

    def language(self):
        """The Device language currently configured, or None if unset."""
        with self._lock:
            return self._a1.get("lang")

    # --- output -------------------------------------------------------------
    def snapshot(self):
        """The Status payload document, as sent on the wire. A copy."""
        with self._lock:
            body = _wire(self._a1)
            if self._a2 is not None:
                body["a2"] = _wire(self._a2)
            return body

    # --- legacy -------------------------------------------------------------
    def apply_legacy(self, fields, account=1):
        """Merge of raw wire keys, for the old `server.update_state` wrapper
        only. Goes away once every caller passes typed facts."""
        self._merge(account, fields)

    # --- internals ----------------------------------------------------------
    def _merge(self, account, fields):
        """Applies wire fields to an Account. A None value removes the key.
        Account 2 only takes its own subset, and is ignored when no second
        Account is configured."""
        with self._lock:
            if account == 2:
                target = self._a2
                if target is None:
                    return
                fields = {k: v for k, v in fields.items() if k in _A2_FIELDS and k != "lbl"}
            else:
                target = self._a1
            for k, v in fields.items():
                if v is None:
                    target.pop(k, None)
                else:
                    target[k] = v


def _given(**fields):
    """The keyword arguments that were actually given (not None)."""
    return {k: v for k, v in fields.items() if v is not None}


def _wire(account):
    """Copy for the wire. A negative reset ("no window running", used
    daemon-side) goes out as 0, the firmware's "--" sentinel; it ignores
    negative values and would keep counting down from the last positive one."""
    out = dict(account)
    for k in ("sr", "wr"):
        if isinstance(out.get(k), (int, float)) and out[k] < 0:
            out[k] = 0
    return out


default = StatusPayload()
