from flask import Flask, jsonify
import status_payload
from ports import DEFAULT_PORT
import logging
import time

app = Flask(__name__)

# The Status payload itself lives in status_payload.py. This module is the HTTP
# face of the Daemon, so it keeps only what is about requests.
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


def start_server(port=DEFAULT_PORT):
    # Disable flask logging for clean output
    log = logging.getLogger('werkzeug')
    log.setLevel(logging.ERROR)
    
    app.run(host='0.0.0.0', port=port, debug=False, use_reloader=False)
