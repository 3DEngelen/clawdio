import ports


def test_default_port_without_override(monkeypatch):
    monkeypatch.delenv("CLAWDIO_PORT", raising=False)
    assert ports.configured_port() == ports.DEFAULT_PORT == 52943


def test_clawdio_port_override(monkeypatch):
    monkeypatch.setenv("CLAWDIO_PORT", "9000")
    assert ports.configured_port() == 9000


def test_discovery_port_is_separate():
    assert ports.DISCOVERY_PORT == 52944
