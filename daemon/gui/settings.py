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

from gui import autostart
from gui.i18n import DEFAULT_LANGUAGE, SUPPORTED_LANGUAGES
from ports import DEFAULT_PORT

ORG_NAME = "Anthrive"
APP_NAME = "ClawdIO"

DEFAULT_POLL_INTERVAL = 300
DEFAULT_MINIMIZE_TO_TRAY = True
DEFAULT_START_WITH_WINDOWS = True
DEFAULT_ACCOUNTS_SPEC = ""  # empty = one account on ~/.claude, as before multi-account

# Usage-% thresholds that drive LOW_TOKENS/SAD/ENDING on the device —
# mirrors src/config/config.h's TOKEN_WARNING_PCT/TOKEN_LOW_PCT/TOKEN_CRITICAL_PCT.
DEFAULT_TOKEN_WARNING_PCT = 50
DEFAULT_TOKEN_LOW_PCT = 80
DEFAULT_TOKEN_CRITICAL_PCT = 95


def _settings():
    return QSettings(ORG_NAME, APP_NAME)


def get_port():
    return int(_settings().value("port", DEFAULT_PORT))


def set_port(port):
    _settings().setValue("port", int(port))


def get_poll_interval():
    return int(_settings().value("poll_interval", DEFAULT_POLL_INTERVAL))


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


# "language" is the GUI's own language. The Device language is separate and
# unset by default ("use the Device's own setting": the Setup portal's choice
# survives). An install that stored a "pt" or "nl" before this setting existed
# keeps sending it, until the user picks something else. A stored "en" does not:
# English is what the old Daemon sent whatever the user chose, so it can't be
# told from "never chose" and would keep overwriting the Setup portal's language.
_DEVICE_LANGUAGE_KEY = "device_language"
DEVICE_OWN_LANGUAGE = "device"  # stored value for "use the Device's own setting"


def get_device_language():
    """The Device language to send, or None to leave it to the Device."""
    store = _settings()
    stored = store.value(_DEVICE_LANGUAGE_KEY, None)
    if stored is None:
        # First read since this setting exists: an install that stored a
        # non-English "language" keeps sending it, any other starts on the
        # Device's own. Frozen now so a later GUI language change can't leak in.
        stored = store.value("language", None)
        if stored not in SUPPORTED_LANGUAGES or stored == DEFAULT_LANGUAGE:
            stored = DEVICE_OWN_LANGUAGE
        store.setValue(_DEVICE_LANGUAGE_KEY, stored)
    return stored if stored in SUPPORTED_LANGUAGES else None


def set_device_language(code):
    """Stores the Device language; None (or an unknown code) = the Device's own."""
    _settings().setValue(_DEVICE_LANGUAGE_KEY,
                         code if code in SUPPORTED_LANGUAGES else DEVICE_OWN_LANGUAGE)


def get_token_warning_pct():
    return int(_settings().value("token_warning_pct", DEFAULT_TOKEN_WARNING_PCT))


def set_token_warning_pct(pct):
    _settings().setValue("token_warning_pct", int(pct))


def get_token_low_pct():
    return int(_settings().value("token_low_pct", DEFAULT_TOKEN_LOW_PCT))


def set_token_low_pct(pct):
    _settings().setValue("token_low_pct", int(pct))


def get_token_critical_pct():
    return int(_settings().value("token_critical_pct", DEFAULT_TOKEN_CRITICAL_PCT))


def set_token_critical_pct(pct):
    _settings().setValue("token_critical_pct", int(pct))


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
