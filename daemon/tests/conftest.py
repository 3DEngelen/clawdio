import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

import pytest

import status_payload


@pytest.fixture(autouse=True)
def fresh_status_payload():
    """Every test starts from a fresh Daemon: the process-wide Status payload reset."""
    status_payload.default.reset()
    yield
    status_payload.default.reset()
