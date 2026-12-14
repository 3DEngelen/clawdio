"""
Thin QSettings wrapper for ClawdIO's GUI preferences. Backed by the
registry on Windows (organization "Anthrive", application "ClawdIO"),
read on startup and written on every change - nothing here is cached
in memory beyond QSettings' own behavior.

start_with_windows is the one setting that isn't "just" a stored
preference: it also drives the actual HKCU Run registry entry through
gui/autostart.py. The persisted value is only updated after the
registry write/delete actually succeeds, so QSettings never disagrees
with reality.
"""

from PyQt6.QtCore import QSettings

import device_settings
import usb_settings
from gui import autostart
from gui.i18n import DEFAULT_LANGUAGE, SUPPORTED_LANGUAGES
from ports import DEFAULT_PORT

ORG_NAME = "Anthrive"
APP_NAME = "ClawdIO"

DEFAULT_MINIMIZE_TO_TRAY = True
DEFAULT_START_WITH_WINDOWS = True
DEFAULT_ACCOUNTS_SPEC = ""  # empty = one account on ~/.claude, as before multi-account

def _settings():
    return QSettings(ORG_NAME, APP_NAME)


def get_port():
    return int(_settings().value("port", DEFAULT_PORT))


def set_port(port):
    _settings().setValue("port", int(port))


def get_poll_interval():
    return int(_settings().value("poll_interval", device_settings.DEFAULT_POLL_INTERVAL))


def set_poll_interval(seconds):
    _settings().setValue("poll_interval", int(seconds))


def get_minimize_to_tray():
    val = _settings().value("minimize_to_tray", DEFAULT_MINIMIZE_TO_TRAY)
    return _to_bool(val)


def set_minimize_to_tray(enabled):
    _settings().setValue("minimize_to_tray", bool(enabled))


def get_start_with_windows():
    """Reflects the *stored* preference. Use autostart.is_enabled() if you
    need to know the live registry state (e.g. to reconcile drift)."""
    val = _settings().value("start_with_windows", DEFAULT_START_WITH_WINDOWS)
    return _to_bool(val)


def effective_start_with_windows():
    """What the Settings checkbox shows: the live Run value, so it stays true
    when the installer task was unticked or the entry was removed elsewhere
    (Task Manager, uninstall). Falls back to the stored preference where the
    registry is unavailable."""
    if autostart.winreg is None:
        return get_start_with_windows()
    live = autostart.is_enabled()
    if live != get_start_with_windows():
        _settings().setValue("start_with_windows", live)  # keep the preference in step
    return live


def set_start_with_windows(enabled):
    """Immediately enables/disables the Windows Run registry entry, and only
    persists the new preference if that registry operation actually succeeded.
    Returns True on success, False if the registry write/delete failed (in
    which case callers should revert any checkbox UI back to its old state)."""
    ok = autostart.enable() if enabled else autostart.disable()
    if ok:
        _settings().setValue("start_with_windows", bool(enabled))
    return ok


def get_language():
    val = _settings().value("language", DEFAULT_LANGUAGE)
    return val if val in SUPPORTED_LANGUAGES else DEFAULT_LANGUAGE


def set_language(code):
    _settings().setValue("language", code if code in SUPPORTED_LANGUAGES else DEFAULT_LANGUAGE)


class _QtStore:
    """QSettings as a Device settings storage backend."""

    def get(self, key, default=None):
        return _settings().value(key, default)

    def set(self, key, value):
        _settings().setValue(key, value)


def load_device_settings():
    """The Device settings (language, Thresholds), validated and repaired by
    device_settings. "language" above is the GUI's own language, separate."""
    return device_settings.load(_QtStore())


def save_device_settings(settings):
    """Stores valid Device settings; raises device_settings.InvalidSettings."""
    device_settings.save(_QtStore(), settings)


def load_usb_settings():
    """The USB sender settings (enabled, port), validated by usb_settings."""
    return usb_settings.load(_QtStore())


def save_usb_settings(settings):
    """Stores valid USB settings; raises device_settings.InvalidSettings."""
    usb_settings.save(_QtStore(), settings)


def _to_bool(val):
    if isinstance(val, bool):
        return val
    if isinstance(val, str):
        return val.strip().lower() in ("1", "true", "yes", "on")
    return bool(val)


# Up to two Claude accounts, stored in the same "Label=dir;Label2=dir2" form as
# the CLAWDIO_ACCOUNTS env var (see accounts.py). Empty = single default account.
def get_accounts_spec():
    return str(_settings().value("accounts", DEFAULT_ACCOUNTS_SPEC))


def set_accounts_spec(spec):
    _settings().setValue("accounts", str(spec))
