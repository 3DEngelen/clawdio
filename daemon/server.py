from flask import Flask, jsonify
import status_payload
import logging
import time

app = Flask(__name__)

# The Status payload itself lives in status_payload.py. This module is the HTTP
# face of the Daemon (plus thin wrappers for callers not yet on the typed
# interface), so it keeps only what is about requests.
payload = status_payload.default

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
    return jsonify(payload.snapshot())


# --- thin wrappers over the payload module (kept for current callers) ---------
def configure_accounts(labels):
    payload.configure_accounts(labels)


def get_lang():
    """The device language the daemon is currently configured to send."""
    return payload.language() or "en"


def update_state(new_data, account=1):
    """Merges raw wire keys; None removes a key. Prefer the typed operations on
    `status_payload`."""
    payload.apply_legacy(new_data, account)


def get_state():
    """Copy of the current Status payload, safe to call from any thread."""
    return payload.snapshot()


def start_server(port=52943):
    # Disable flask logging for clean output
    log = logging.getLogger('werkzeug')
    log.setLevel(logging.ERROR)
    
    app.run(host='0.0.0.0', port=port, debug=False, use_reloader=False)
