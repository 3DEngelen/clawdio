"""Window-safe polling policy for ONE account: cadence, backoff ladder and the
rule that monitoring must never start a 5h usage window.

Pure logic, no I/O and no clock of its own: every method takes `now`, so tests
drive it with a fake clock. All tunables live in PollConfig.
"""
from dataclasses import dataclass, replace

WINDOW_SECONDS = 5 * 3600


@dataclass(frozen=True)
class PollConfig:
    backoff_ladder: tuple = (600, 1200, 1800)  # 1800 is the cap
    recent_prompt_interval: int = 180   # shortly after a prompt
    active_interval: int = 300          # 5h window running
    idle_interval: int = 780            # no window running (13 min)
    min_gap: int = 120                  # never poll twice within this
    recent_prompt_secs: int = 300       # how long a prompt counts as "recent"
    message_safe_margin: int = 300      # message probe only if reset is further away


DEFAULT_CONFIG = PollConfig()


class PollPolicy:
    def __init__(self, config=DEFAULT_CONFIG):
        self.config = config
        self.last_poll = None
        self.failures = 0
        self.backoff_until = 0.0
        self.reset_at = None  # absolute time of the last known 5h reset

    def with_active_interval(self, seconds):
        self.config = replace(self.config, active_interval=int(seconds))

    # --- outcomes -------------------------------------------------------
    def record_attempt(self, now):
        self.last_poll = now

    def record_success(self, now, data=None):
        self.failures = 0
        self.backoff_until = 0.0
        sr = (data or {}).get("sr")
        if isinstance(sr, (int, float)):
            # sr < 0 means "no window running": the reset is effectively now,
            # so any later prompt counts as having started a window itself.
            self.reset_at = now + sr * 60 if sr >= 0 else now

    def record_failure(self, now, retry_after=0):
        """Rate limit or error: climb the ladder, honouring a longer retry-after."""
        ladder = self.config.backoff_ladder
        delay = ladder[min(self.failures, len(ladder) - 1)]
        self.failures += 1
        # Capped at one window: a weekly-limit 429 can carry days.
        delay = max(delay, min(retry_after or 0, WINDOW_SECONDS))
        self.backoff_until = max(self.backoff_until, now + delay)
        return delay

    def hold(self, now, seconds):
        """A fixed pause that is not a rate limit (e.g. waiting for re-login)."""
        self.backoff_until = max(self.backoff_until, now + seconds)

    # --- decisions ------------------------------------------------------
    def in_backoff(self, now):
        return now < self.backoff_until

    def _prompt_age(self, now, last_prompt_at):
        return now - last_prompt_at if last_prompt_at else None

    def window_running(self, now, last_prompt_at=0):
        if self.reset_at is not None and self.reset_at > now:
            return True
        age = self._prompt_age(now, last_prompt_at)
        return age is not None and age < WINDOW_SECONDS and (
            self.reset_at is None or last_prompt_at > self.reset_at)

    def interval(self, now, last_prompt_at=0):
        c = self.config
        age = self._prompt_age(now, last_prompt_at)
        if age is not None and age < c.recent_prompt_secs:
            base = c.recent_prompt_interval
        elif self.window_running(now, last_prompt_at):
            base = c.active_interval
        else:
            base = c.idle_interval
        return max(base, c.min_gap)

    def next_due(self, now, last_prompt_at=0):
        if self.last_poll is None:
            return max(now, self.backoff_until)
        return max(self.last_poll + self.interval(now, last_prompt_at), self.backoff_until)

    def due(self, now, last_prompt_at=0):
        return now >= self.next_due(now, last_prompt_at)

    def message_allowed(self, now, last_prompt_at=0):
        """True only if a billed 1-token message cannot start a new 5h window."""
        if self.reset_at is None:
            age = self._prompt_age(now, last_prompt_at)
            return age is not None and age < WINDOW_SECONDS
        if self.reset_at - now > self.config.message_safe_margin:
            return True
        return bool(last_prompt_at) and last_prompt_at > self.reset_at \
            and now - last_prompt_at < WINDOW_SECONDS
