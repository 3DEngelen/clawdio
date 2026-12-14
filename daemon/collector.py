import requests
import time
import logging

from fetch_outcome import DEFAULT_HOLD, FetchOutcome

USER_AGENT = "clawdio-daemon/0.1"

# Suggested retry when a request never reached the server (offline, DNS,
# timeout). The outcome is also marked `offline`, so the poller retries soon
# instead of climbing the backoff ladder.
CONNECTION_ERROR_WAIT = 10
API_URL = "https://api.anthropic.com/v1/messages"
PAYLOAD = {
    "model": "claude-haiku-4-5-20251001",
    "max_tokens": 1,
    "messages": [{"role": "user", "content": "hi"}]
}

def clamp(val, min_val, max_val):
    return max(min_val, min(max_val, val))

class ClaudeCollector:
    def __init__(self, token):
        self.token = token
        self.headers = {
            "anthropic-version": "2023-06-01",
            "anthropic-beta": "oauth-2025-04-20",
            "Content-Type": "application/json",
            "User-Agent": USER_AGENT,
            "Authorization": f"Bearer {self.token}"
        }

    def __repr__(self):
        return "ClaudeCollector(token=<redacted>)"

    def fetch(self):
        """
        Calls Anthropic API and extracts rate limit headers.
        Returns a FetchOutcome; a missing usage header is never a 0% reading.
        """
        try:
            resp = requests.post(API_URL, json=PAYLOAD, headers=self.headers, timeout=20)
            
            wait_sec = DEFAULT_HOLD
            is_429 = (resp.status_code == 429)
            
            if is_429:
                retry_after = resp.headers.get("retry-after")
                if retry_after:
                    try:
                        wait_sec = float(retry_after)
                    except ValueError:
                        pass
                logging.warning(f"Rate limited (429). Retry after {wait_sec}s.")
            elif resp.status_code == 401:
                logging.error("Token expired (401). Please run 'claude login'.")
                return FetchOutcome.expired(DEFAULT_HOLD)
            elif resp.status_code >= 400 and not is_429:
                logging.error(f"HTTP Error {resp.status_code}: {resp.text}")
                return FetchOutcome.unreachable("network", DEFAULT_HOLD)

            # Parse headers
            now = time.time()
            
            def parse_util(val_str):
                """Percent, or None when missing/unparseable: never a fabricated 0."""
                if not val_str:
                    return None
                try:
                    return int(round(clamp(float(val_str), 0.0, 1.0) * 100))
                except ValueError:
                    return None

            def parse_reset(val_str):
                """Minutes to reset, -1 (no window running) when missing: never a fake 0."""
                if not val_str:
                    return -1
                try:
                    return int(round(max(0, (float(val_str) - now) / 60.0)))
                except ValueError:
                    return -1

            s_util_str = resp.headers.get("anthropic-ratelimit-unified-5h-utilization")
            w_util_str = resp.headers.get("anthropic-ratelimit-unified-7d-utilization")
            
            logging.info(f"DEBUG Headers: 5h={s_util_str}, 7d={w_util_str}")
            
            s_pct, w_pct = parse_util(s_util_str), parse_util(w_util_str)
            if s_pct is None or w_pct is None:
                logging.warning("Missing or unreadable rate-limit headers in response.")
                if is_429:
                    reading = None
                    if wait_sec > DEFAULT_HOLD:
                        reading = {"s": 100, "sr": int((wait_sec + 59) // 60)}
                    return FetchOutcome.rate_limited(wait_sec, reading)
                return FetchOutcome.unreachable("schema_changed", DEFAULT_HOLD)
                
            data = {
                "s": s_pct,
                "w": w_pct,
                "sr": parse_reset(resp.headers.get("anthropic-ratelimit-unified-5h-reset")),
                "wr": parse_reset(resp.headers.get("anthropic-ratelimit-unified-7d-reset")),
            }
            
            if is_429:
                # Rate limited because of token usage: report it so the ESP32 shows
                # the Overloaded animation. Otherwise the readings stand as-is.
                logging.info(f"DEBUG Returning 429 Data: {data}")
                if data["s"] >= 100 or data["w"] >= 100:
                    return FetchOutcome.rate_limited(wait_sec, data)
                return FetchOutcome.ok(data, "msg")

            logging.info(f"DEBUG Returning 200 Data: {data}")
            return FetchOutcome.ok(data, "msg")

        except Exception as e:
            logging.error(f"Error fetching usage: {e}")
            return FetchOutcome.unreachable("network", CONNECTION_ERROR_WAIT, offline=True)
