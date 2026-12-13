import pytest

from gui import autostart


class FakeWinreg:
    """In-memory stand-in for the HKCU Run key."""
    HKEY_CURRENT_USER = "HKCU"
    KEY_SET_VALUE = 2
    KEY_READ = 1
    REG_SZ = 1

    def __init__(self):
        self.values = {}

    def CreateKeyEx(self, root, path, res, access):
        return self

    OpenKey = CreateKeyEx

    def SetValueEx(self, key, name, res, kind, value):
        self.values[name] = value

    def DeleteValue(self, key, name):
        if name not in self.values:
            raise FileNotFoundError
        del self.values[name]

    def QueryValueEx(self, key, name):
        if name not in self.values:
            raise FileNotFoundError
        return self.values[name], self.REG_SZ

    def CloseKey(self, key):
        pass


@pytest.fixture
def reg(monkeypatch):
    fake = FakeWinreg()
    monkeypatch.setattr(autostart, "winreg", fake)
    monkeypatch.setattr(autostart.sys, "frozen", True, raising=False)
    monkeypatch.setattr(autostart.sys, "executable", r"C:\Apps\ClawdIO\ClawdIO.exe")
    return fake


def test_enable_writes_minimized_command_like_the_installer(reg):
    assert autostart.enable() is True
    assert reg.values["ClawdIO"] == '"C:\\Apps\\ClawdIO\\ClawdIO.exe" --minimized'
    assert autostart.is_enabled() is True


def test_disable_removes_the_value_and_is_idempotent(reg):
    autostart.enable()
    assert autostart.disable() is True
    assert "ClawdIO" not in reg.values
    assert autostart.is_enabled() is False
    assert autostart.disable() is True


def test_checkbox_state_follows_registry_not_stored_preference(reg, monkeypatch):
    from gui import settings
    monkeypatch.setattr(settings, "get_start_with_windows", lambda: True)  # stored: on
    assert settings.effective_start_with_windows() is False  # but no Run value
    autostart.enable()
    assert settings.effective_start_with_windows() is True
