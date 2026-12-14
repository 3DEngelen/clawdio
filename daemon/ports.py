"""The Daemon's network ports, defined once. Everything else imports these.

The firmware example config (src/config/secrets.example.h), its discovery
constant (src/api/api_client.cpp) and the docs repeat the numbers; they are
listed in docs/architecture.md under "Port definitions".
"""

import os

DEFAULT_PORT = 52943
DISCOVERY_PORT = 52944


def configured_port():
    """HTTP port: the CLAWDIO_PORT environment override, else DEFAULT_PORT."""
    return int(os.environ.get("CLAWDIO_PORT", DEFAULT_PORT))
