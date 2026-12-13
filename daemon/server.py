from flask import Flask, jsonify
import threading
import logging
import time

app = Flask(__name__)

# Shared state between background collector thread and flask server.
# "s"/"w" start as None ("no real percentage known yet") rather than 0, so a
# fresh daemon that hasn't had a single successful fetch (or JSONL estimate)
# never reports a fabricated "0% used" - which would misleadingly read as
# "full quota available" instead of "we genuinely don't know yet".
_shared_state = {
    "data": {
        "s": None, "sr": 0,
        "w": None, "wr": 0,
        "pi": 60,
        "ok": False,
        "st": True,
        "act": "idle",
        "det": "",
        "src": "jsonl",
        "lang": "en",
        # Usage-% thresholds that drive LOW_TOKENS/SAD/ENDING on the device
        # (see gui/settings.py for the GUI-configurable defaults they mirror).
        "twp": 50, "tlp": 80, "tcp": 95
    },
    # Optional second account (see configure_accounts). None = single account,
    # which keeps the wire payload byte-for-byte what it was before multi-account.
    "a2": None,
    "lock": threading.Lock()
}

# Wire fields of the nested "a2" object. Everything else the poller knows
# about account 2 (det, src...) stays daemon-side.
A2_FIELDS = ("lbl", "s", "sr", "w", "wr", "act", "ok", "st", "hs", "err", "pi")
MAX_LABEL_LEN = 8
MAX_ACCOUNTS = 2

def _wire_label(label):
    return str(label).strip()[:MAX_LABEL_LEN]

def configure_accounts(labels):
    """Declares which accounts are served. Fewer than 2 labels = today's
    single-account payload (no `lbl`, no `a2`). With 2 or more, account 1's flat
    fields gain `lbl` and account 2 appears as the nested `a2` object. Extra
    accounts beyond MAX_ACCOUNTS are ignored."""
    labels = list(labels)[:MAX_ACCOUNTS]
    with _shared_state["lock"]:
        if len(labels) < 2:
            _shared_state["data"].pop("lbl", None)
            _shared_state["a2"] = None
            return
        _shared_state["data"]["lbl"] = _wire_label(labels[0])
        # A fresh a2 reads as "no data yet": not ok, no percentages.
        _shared_state["a2"] = {
            "lbl": _wire_label(labels[1]),
            "s": None, "sr": 0, "w": None, "wr": 0,
            "act": "idle", "ok": False, "st": True,
        }

def _wire(account):
    """Copy for the wire. A negative reset ("no window running", used daemon-side)
    goes out as 0, the firmware's "--" sentinel; it ignores negative values and
    would keep counting down from the last positive one."""
    out = dict(account)
    for k in ("sr", "wr"):
        if isinstance(out.get(k), (int, float)) and out[k] < 0:
            out[k] = 0
    return out

def _payload():
    body = _wire(_shared_state["data"])
    if _shared_state["a2"] is not None:
        body["a2"] = _wire(_shared_state["a2"])
    return body

# The device polls /api/status about every 5 s; no request for this long
# means it is unplugged or off the network.
DEVICE_CONNECTED_WINDOW_S = 30

# time.monotonic() of the last /api/status request, None until the first one.
_last_device_request = None

def device_connected(now=None):
    """True if the device requested /api/status within DEVICE_CONNECTED_WINDOW_S."""
    last = _last_device_request
    if last is None:
        return False
    if now is None:
        now = time.monotonic()
    return now - last <= DEVICE_CONNECTED_WINDOW_S

@app.route('/api/status', methods=['GET'])
def get_status():
    global _last_device_request
    _last_device_request = time.monotonic()
    with _shared_state["lock"]:
        # Return a copy of the current state
        return jsonify(_payload())

def get_lang():
    """The device language the daemon is currently configured to send."""
    with _shared_state["lock"]:
        return _shared_state["data"].get("lang", "en")


def update_state(new_data, account=1):
    """Merges `new_data` into the shared state. `account=2` targets the nested
    `a2` object (only its wire fields; ignored when no second account is
    configured). None values remove a key, as for account 1."""
    with _shared_state["lock"]:
        if account == 2:
            target = _shared_state["a2"]
            if target is None:
                return
            new_data = {k: v for k, v in new_data.items() if k in A2_FIELDS and k != "lbl"}
        else:
            target = _shared_state["data"]
        for k, v in new_data.items():
            if v is None:
                target.pop(k, None)
            else:
                target[k] = v

def get_state():
    """Shallow copy of the shared state, safe to call from any thread (e.g. a
    GUI's QTimer poll) without reaching into the private _shared_state dict."""
    with _shared_state["lock"]:
        return _payload()

def start_server(port=52943):
    # Disable flask logging for clean output
    log = logging.getLogger('werkzeug')
    log.setLevel(logging.ERROR)
    
    app.run(host='0.0.0.0', port=port, debug=False, use_reloader=False)
