import time
import threading
import logging
from dotenv import load_dotenv
import os

import device_settings

from credentials import get_claude_token
from fetch_outcome import DEFAULT_HOLD, EXPIRED, OK, RATE_LIMITED, SKIPPED
from usage_sources import UsageSourceSelector
from polling import PollPolicy
import server
import status_payload
import discovery
import ports
import serial_sender
import sys
from jsonl_watcher import JsonlWatcher
from usage_estimator import UsageEstimator
from accounts import Account, MAX_ACCOUNTS, display_labels, load_accounts

# Setup logging
logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s [%(levelname)s] %(message)s',
    datefmt='%Y-%m-%d %H:%M:%S'
)

def bootstrap(port):
    """Starts the HTTP status server + UDP discovery responder. Safe to call once per process."""
    server_thread = threading.Thread(target=server.start_server, args=(port,), daemon=True)
    server_thread.start()
    discovery.start_discovery_server(http_port=port, discovery_port=ports.DISCOVERY_PORT)

class AccountPoller:
    """Everything the daemon tracks for ONE Claude account: its token, API
    polling/backoff state, usage estimator and local activity watcher. The
    account index (0 = flat payload fields, 1 = nested `a2`) decides where its
    state lands in the shared server state, so one account failing never
    touches the other."""

    def __init__(self, account, index, poll_interval, watcher,
                 token_fn=None, usage_source=None, clock=time.time, poll_config=None,
                 payload=None):
        self.account = account
        self.slot = index + 1  # which Account of the Status payload this feeds
        self.payload = payload or status_payload.default
        self.clock = clock
        self.policy = PollPolicy(poll_config) if poll_config else PollPolicy()
        if poll_interval and not poll_config:
            self.policy.with_active_interval(poll_interval)
        self.watcher = watcher
        self.token_fn = token_fn or (lambda: get_claude_token(account.config_dir))
        # Source state (primary health, fallback skip window) is per account.
        self._tag = f"[{account.label}] " if index > 0 and account.label else ("[acct 2] " if index > 0 else "")
        if usage_source is None:
            usage_source = UsageSourceSelector(tag=self._tag)
            # Window safety: a billed message probe only when it cannot start a 5h window.
            usage_source.message_gate = lambda: self.policy.message_allowed(
                self.clock(), self._last_prompt_at())
        self.usage_source = usage_source
        self.last_api_fetch_time = 0
        self.last_valid_data = None
        self.last_logged_activity = None
        # In-memory only, scoped to this poller -- see usage_estimator.py for
        # why we don't persist calibration across restarts. Calibrated on
        # every clean API success, consulted whenever auth is missing/expired
        # so the UI has *something* better than a frozen/blank gauge while
        # still knowing to prompt for login.
        self.usage_estimator = UsageEstimator(account.projects_dir)

    @property
    def health(self):
        return self.usage_source.health

    def _record_poll(self, now):
        """The next poll interval and, once a fetch has run, the Source health."""
        self.payload.record_poll(self.slot, self._poll_interval_now(now), self.health.hs or None)

    def _record_estimate(self):
        """Records a best-effort jsonl-derived estimate, if (and only if) a usable
        calibration exists for at least one of session/weekly. Never fabricates a
        value -- see UsageEstimator.estimate()."""
        estimate = self.usage_estimator.estimate()
        if estimate:
            self.payload.record_estimate(self.slot, session=estimate.get("s"),
                                         weekly=estimate.get("w"))
            logging.info(f"{self._tag}Using JSONL-derived usage estimate (no valid API token): {estimate}")

    def _last_prompt_at(self):
        return getattr(self.watcher, "last_prompt_at", 0) or 0

    def due(self, now=None):
        now = self.clock() if now is None else now
        return self.policy.due(now, self._last_prompt_at())

    def _poll_interval_now(self, now):
        """Seconds until the next poll is allowed, for the payload's `pi`."""
        return int(max(0, round(self.policy.next_due(now, self._last_prompt_at()) - now)))

    def fetch(self):
        """One poll. Refuses while backing off, so nothing (a manual refresh
        included) can bypass the ladder."""
        if self.policy.in_backoff(self.clock()):
            logging.info(f"{self._tag}In backoff; not polling.")
            return False
        token = self.token_fn()
        if not token:
            logging.error(f"{self._tag}No token found. Please run 'claude login'.")
            self.usage_source.record_expired()
            # Nothing was fetched, so hold briefly (long enough to stop the 1 s
            # tick spinning, short enough to notice a fresh `claude login`).
            now = self.clock()
            self.policy.hold(now, DEFAULT_HOLD)
            self.payload.record_failure(self.slot, status_payload.NO_TOKEN)
            self._record_estimate()
            self._record_poll(now)
            return False

        logging.info(f"{self._tag}Fetching usage from API...")
        outcome = self.usage_source.fetch(token)

        now = self.clock()
        self.last_api_fetch_time = now
        self.policy.record_attempt(now)
        self._apply(outcome, now)
        self._record_poll(now)
        return outcome.kind in (OK, RATE_LIMITED, EXPIRED)

    def _apply(self, outcome, now):
        """The decision table: each FetchOutcome kind -> Poll policy action,
        typed Status payload record, and the Local estimate fallback."""
        kind, reading = outcome.kind, outcome.reading
        if reading or kind in (RATE_LIMITED, EXPIRED):
            # As before: any answer from the source (even a login or rate-limit
            # one without values) counts as data seen, so a later failure is Stale.
            self.last_valid_data = reading or {"kind": kind}

        if kind == OK:
            self.policy.record_success(now, reading)
            self.payload.record_reading(self.slot, **self._values(reading),
                                        source=outcome.source)
            logging.info(f"{self._tag}API Updated: {reading}")
            # A clean fetch is exactly the "real" data point the estimator calibrates against.
            self.usage_estimator.calibrate(reading)
        elif kind == RATE_LIMITED:
            delay = self.policy.record_failure(now, outcome.wait)
            logging.warning(f"{self._tag}API Rate limited. Backing off for {delay}s")
            self.payload.record_reading(self.slot, **self._values(reading or {}))
            self.payload.record_failure(self.slot, status_payload.RATE_LIMIT)
        elif kind == EXPIRED:
            # A 401 costs nothing, so wait only briefly for a re-login.
            self.policy.hold(now, outcome.wait if outcome.wait > 0 else DEFAULT_HOLD)
            self.payload.record_failure(self.slot, status_payload.TOKEN_EXPIRED)
        else:  # UNREACHABLE or SKIPPED: nothing was read
            if kind == SKIPPED:
                # The window-safety gate skipped the billed probe: nothing failed,
                # so wait a moment instead of climbing the backoff ladder.
                self.policy.hold(now, outcome.wait or DEFAULT_HOLD)
            elif outcome.offline:
                # Offline, not rate limited: retry in a minute and do not climb the
                # ladder, so data resumes soon after the network is back.
                self.policy.hold(now, DEFAULT_HOLD)
            else:
                self.policy.record_failure(now, outcome.wait)
            if self.last_valid_data:
                self.payload.record_stale(self.slot)
            else:
                self.payload.record_failure(self.slot, status_payload.API_ERROR)
        if self._wants_estimate(outcome):
            self._record_estimate()

    @staticmethod
    def _wants_estimate(outcome):
        """The one rule for the Local estimate fallback: login is required, or a
        rate limit came back without a session value."""
        if outcome.kind == EXPIRED:
            return True
        return (outcome.kind == RATE_LIMITED
                and not (outcome.reading and "s" in outcome.reading))

    @staticmethod
    def _values(reading):
        return dict(session=reading.get("s"), session_reset=reading.get("sr"),
                    weekly=reading.get("w"), weekly_reset=reading.get("wr"))

    def push_activity(self):
        activity = self.watcher.get_activity()
        if activity != self.last_logged_activity:
            if self.last_logged_activity is not None:
                logging.info(f"{self._tag}Local Activity Changed: {activity}")
            self.last_logged_activity = activity
        self.payload.set_activity(self.slot, activity, self.watcher.get_detail())

    def tick(self):
        self.push_activity()
        if self.due():
            self.fetch()


def run_automatic(poll_interval, watcher, stop_event=None, accounts=None):
    """
    Real-usage loop: pushes local activity (from the JSONL watcher) every second
    and polls the real Anthropic API for token usage every `poll_interval` seconds.

    `watcher` is account 1's JSONL watcher. `accounts` (see accounts.py) is the
    optional account list; a second entry gets its own watcher, token, estimator
    and polling state, published as the nested `a2` object. Without it this is
    the original single-account loop.

    Blocks until KeyboardInterrupt when `stop_event` is None (CLI usage). When a
    `threading.Event` is passed (GUI usage), the loop returns as soon as it's set
    instead of relying on a KeyboardInterrupt that a background thread never gets.
    """
    accounts = list(accounts or [Account()])[:MAX_ACCOUNTS]
    status_payload.default.configure_accounts(display_labels(accounts))

    pollers = [AccountPoller(accounts[0], 0, poll_interval, watcher)]
    extra_watchers = []
    try:
        for i, acc in enumerate(accounts[1:], start=1):
            w = JsonlWatcher(acc.projects_dir)
            w.start()
            extra_watchers.append(w)
            pollers.append(AccountPoller(acc, i, poll_interval, w))

        # Try initial fetch
        for p in pollers:
            p.fetch()

        # Main loop updates local state frequently and polls API infrequently
        while stop_event is None or not stop_event.is_set():
            for p in pollers:
                p.tick()

            # Loop at high frequency (1s) to push local activity updates fast.
            # wait() on the stop_event doubles as an interruptible sleep, so a GUI
            # stop request lands within 1s instead of waiting out the full sleep.
            if stop_event is not None:
                stop_event.wait(1)
            else:
                time.sleep(1)
    finally:
        for w in extra_watchers:
            w.stop()

def main():
    load_dotenv()

    # Change default poll interval to 300s (5 min) to prevent 429
    poll_interval = int(os.environ.get("CLAWDIO_POLL_INTERVAL", device_settings.DEFAULT_POLL_INTERVAL))
    port = ports.configured_port()

    logging.info("=== ClawdIO Daemon ===")
    logging.info(f"API Polling interval: {poll_interval}s")
    logging.info(f"Serving on port: {port}")

    bootstrap(port)
    usb = serial_sender.parse_usb_args(sys.argv[1:])
    if usb is not None:
        serial_sender.start_serial_sender(port_name=usb or None)

    # Start JSONL Watcher for real-time local activity detection
    accounts = load_accounts()
    watcher = JsonlWatcher(accounts[0].projects_dir)
    watcher.start()

    run_automatic(poll_interval, watcher, accounts=accounts)

if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        logging.info("Shutting down...")
