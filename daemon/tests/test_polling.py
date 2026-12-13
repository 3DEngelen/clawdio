import pytest

from polling import WINDOW_SECONDS, PollConfig, PollPolicy

T0 = 1_800_000_000.0
C = PollConfig()


def policy():
    return PollPolicy(C)


def test_backoff_ladder_600_1200_1800_1800():
    p = policy()
    assert [p.record_failure(T0) for _ in range(4)] == [600, 1200, 1800, 1800]


def test_success_clears_the_ladder():
    p = policy()
    p.record_failure(T0)
    p.record_failure(T0)
    p.record_success(T0 + 700, {"sr": 100})
    assert not p.in_backoff(T0 + 701)
    assert p.record_failure(T0 + 800) == 600


def test_retry_after_above_300_is_honoured_and_can_exceed_ladder():
    p = policy()
    assert p.record_failure(T0, retry_after=900) == 900
    assert p.in_backoff(T0 + 899) and not p.in_backoff(T0 + 901)
    assert p.record_failure(T0 + 901, retry_after=5000) == 5000


def test_due_never_inside_backoff_even_if_cadence_elapsed():
    p = policy()
    p.record_attempt(T0)
    p.record_failure(T0)
    assert not p.due(T0 + 599, last_prompt_at=T0 + 590)
    assert p.due(T0 + 781)


def test_cadence_idle_active_and_recent_prompt():
    p = policy()
    p.record_attempt(T0)
    p.record_success(T0, {"sr": -1})
    assert p.interval(T0 + 10) == C.idle_interval            # no window
    p.record_success(T0, {"sr": 120})
    assert p.interval(T0 + 10) == C.active_interval          # window running
    assert p.interval(T0 + 10, last_prompt_at=T0 + 5) == C.recent_prompt_interval


def test_never_within_min_gap_of_previous_poll():
    p = PollPolicy(PollConfig(recent_prompt_interval=10, min_gap=120))
    p.record_attempt(T0)
    assert not p.due(T0 + 119, last_prompt_at=T0 + 100)
    assert p.due(T0 + 121, last_prompt_at=T0 + 100)


def test_idle_machine_polls_far_less_than_288_per_day():
    p = policy()
    polls, now = 0, T0
    while now < T0 + 86400:
        if p.due(now):
            p.record_attempt(now)
            p.record_success(now, {"sr": -1})
            polls += 1
        now += 1
    assert polls < 288 / 2


def test_message_blocked_with_unknown_window_and_no_prompt():
    assert not policy().message_allowed(T0)


def test_message_blocked_when_no_window_and_no_prompt_since():
    p = policy()
    p.record_success(T0, {"sr": -1})
    assert not p.message_allowed(T0 + 600)
    assert not p.message_allowed(T0 + 600, last_prompt_at=T0 - 5)


def test_message_allowed_when_reset_far_away():
    p = policy()
    p.record_success(T0, {"sr": 120})
    assert p.message_allowed(T0 + 60)
    assert p.message_allowed(T0 + 120 * 60 - 301)


def test_message_blocked_near_or_after_reset_without_prompt():
    p = policy()
    p.record_success(T0, {"sr": 120})
    assert not p.message_allowed(T0 + 120 * 60 - 299)
    assert not p.message_allowed(T0 + 120 * 60 + 1000)


def test_message_allowed_after_reset_when_prompt_came_after_it():
    p = policy()
    p.record_success(T0, {"sr": 10})
    after = T0 + 11 * 60
    assert p.message_allowed(after + 100, last_prompt_at=after + 30)


def test_message_allowed_with_unknown_window_after_a_recent_prompt():
    assert policy().message_allowed(T0, last_prompt_at=T0 - 60)


def test_retry_after_is_capped_at_one_window():
    # A weekly-limit 429 can carry a retry-after of days; one odd header must
    # not park the poller for that long.
    p = policy()
    assert p.record_failure(T0, retry_after=6 * 86400) == WINDOW_SECONDS
    assert not p.in_backoff(T0 + WINDOW_SECONDS + 1)
