"""A Usage source test double: replays scripted FetchOutcomes (the last one
repeats) while keeping a real SourceHealth up to date, as the real source does."""
from fetch_outcome import EXPIRED, OK, RATE_LIMITED, UNREACHABLE
from usage_sources import SourceHealth


class FakeUsageSource:
    def __init__(self, script, clock=None):
        self.script = list(script)
        self.health = SourceHealth(clock or (lambda: 0.0))
        self.calls = 0

    def fetch(self, token):
        self.calls += 1
        outcome = self.script.pop(0) if len(self.script) > 1 else self.script[0]
        if outcome.kind == OK:
            self.health.success(outcome.source or "oauth", degraded=False)
        elif outcome.kind in (RATE_LIMITED, EXPIRED, UNREACHABLE):
            self.health.failure(outcome.failure_class, down=True)
        return outcome

    def record_expired(self):
        self.health.failure("token_expired", down=True)
