"""FetchOutcome: the one value a Usage source fetch returns.

A closed set of five kinds, so the poller handles each case explicitly and a
new case is a visible change:

  ok           a Usage reading (`reading`: s, w, sr, wr) and the `source` that made it
  rate_limited the source asked us to wait `wait` seconds; `reading` is whatever
               values it still reported (possibly none)
  expired      Login required; `wait` is an optional hold in seconds
  unreachable  nothing usable came back; `failure_class` says why, `wait` is the
               source's suggested retry, `offline` marks a connection error
               (retry soon, do not climb the backoff ladder)
  skipped      no fetch was made (the Message probe was not allowed); nothing failed
"""
from dataclasses import dataclass
from typing import Optional

OK, RATE_LIMITED, EXPIRED, UNREACHABLE, SKIPPED = (
    "ok", "rate_limited", "expired", "unreachable", "skipped")
KINDS = (OK, RATE_LIMITED, EXPIRED, UNREACHABLE, SKIPPED)

# Seconds to hold before the next poll when a fetch gave no better suggestion.
DEFAULT_HOLD = 60


@dataclass(frozen=True)
class FetchOutcome:
    kind: str
    reading: Optional[dict] = None
    source: Optional[str] = None
    wait: float = 0
    failure_class: Optional[str] = None
    offline: bool = False

    def __post_init__(self):
        if self.kind not in KINDS:
            raise ValueError(f"unknown FetchOutcome kind: {self.kind!r}")

    @classmethod
    def ok(cls, reading, source):
        return cls(OK, reading=dict(reading), source=source)

    @classmethod
    def rate_limited(cls, wait, reading=None):
        return cls(RATE_LIMITED, reading=dict(reading) if reading else None,
                   wait=wait, failure_class="rate_limited")

    @classmethod
    def expired(cls, wait=0):
        return cls(EXPIRED, wait=wait, failure_class="token_expired")

    @classmethod
    def unreachable(cls, failure_class="network", wait=DEFAULT_HOLD, offline=False):
        return cls(UNREACHABLE, failure_class=failure_class, wait=wait, offline=offline)

    @classmethod
    def skipped(cls, wait=DEFAULT_HOLD):
        return cls(SKIPPED, wait=wait)
