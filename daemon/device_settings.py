"""Device settings: what the Daemon tells the Device to use (language, Thresholds).

This module owns the defaults, the Threshold ordering rule (warning < low <
critical, each inside its range) and the meaning of "unset". It imports no GUI
toolkit: storage is any object with `get(key, default)` / `set(key, value)`
(`MemoryStore` here, a QSettings adapter in gui/settings.py), and the verdict
(`validate`) is the only place the rules live; front-ends just show it.

Unset (None) means "do not send": the Setup portal's language and the
firmware's own Threshold defaults then stand (ADR 0002 keeps the wire keys).
"""
import logging
from dataclasses import dataclass, field, replace

log = logging.getLogger(__name__)

# Languages the Device (and the GUI) support. gui/i18n.py imports this.
SUPPORTED_LANGUAGES = ("en", "pt", "nl")

DEFAULT_POLL_INTERVAL = 300  # seconds

# Usage-% Thresholds driving LOW_TOKENS/SAD/ENDING on the Device. The firmware
# keeps its own copy (src/config/config.h); tests/fixtures/ pins the two together.
DEFAULT_WARNING_PCT = 50
DEFAULT_LOW_PCT = 80
DEFAULT_CRITICAL_PCT = 95

# Allowed range per Threshold (leaves room for the ones above/below it).
THRESHOLD_RANGES = {"warning": (1, 98), "low": (2, 99), "critical": (3, 100)}
_ORDER = ("warning", "low", "critical")

# Stored markers (existing installs wrote "device" for the language).
_LANGUAGE_KEY = "device_language"
_OWN_LANGUAGE = "device"
_UNSET = "unset"
_THRESHOLD_KEYS = {"warning": "token_warning_pct", "low": "token_low_pct",
                   "critical": "token_critical_pct"}


@dataclass(frozen=True)
class DeviceSettings:
    language: str | None = None
    warning: int | None = DEFAULT_WARNING_PCT
    low: int | None = DEFAULT_LOW_PCT
    critical: int | None = DEFAULT_CRITICAL_PCT

    def with_threshold(self, name, value):
        """The result of the user setting one Threshold (None = leave it unset):
        the others move just enough to keep the order, and everything is
        clamped into range."""
        if value is None:
            return replace(self, **{name: None})
        idx = _ORDER.index(name)
        vals = {n: getattr(self, n) for n in _ORDER}
        lo, hi = THRESHOLD_RANGES[name]
        vals[name] = max(lo, min(hi, int(value)))
        for i in range(idx + 1, len(_ORDER)):  # push the ones above up
            n, prev = _ORDER[i], vals[_ORDER[i - 1]]
            if vals[n] is not None and prev is not None and vals[n] <= prev:
                vals[n] = prev + 1
        for i in range(idx - 1, -1, -1):  # push the ones below down
            n, nxt = _ORDER[i], vals[_ORDER[i + 1]]
            if vals[n] is not None and nxt is not None and vals[n] >= nxt:
                vals[n] = nxt - 1
        return replace(self, **vals)

    def reset_thresholds(self):
        return replace(self, warning=DEFAULT_WARNING_PCT, low=DEFAULT_LOW_PCT,
                       critical=DEFAULT_CRITICAL_PCT)


@dataclass(frozen=True)
class Reason:
    """Why settings are invalid: an i18n key plus the values to fill in. The
    params naming a Threshold hold its name ("warning"/"low"/"critical"); each
    front-end words it (GUI: gui/i18n.py, CLI: English)."""
    key: str
    params: dict = field(default_factory=dict)


# i18n keys of the Reasons validate() can give (gui/i18n.py has each).
REASON_LANGUAGE = "settings.invalid.language"  # params: language
REASON_RANGE = "settings.invalid.range"        # params: name, lo, hi
REASON_ORDER = "settings.invalid.order"        # params: a, b (a must be below b)


@dataclass(frozen=True)
class Verdict:
    reasons: list

    @property
    def ok(self):
        return not self.reasons


class InvalidSettings(ValueError):
    def __init__(self, reasons):
        super().__init__("; ".join(r.key for r in reasons))
        self.reasons = reasons


def defaults():
    return DeviceSettings()


def validate(settings):
    """The verdict on a settings value: ok, or the reasons it is invalid."""
    reasons = []
    if settings.language is not None and settings.language not in SUPPORTED_LANGUAGES:
        reasons.append(Reason(REASON_LANGUAGE, {"language": settings.language}))
    for name in _ORDER:
        v = getattr(settings, name)
        lo, hi = THRESHOLD_RANGES[name]
        if v is not None and not (isinstance(v, int) and lo <= v <= hi):
            reasons.append(Reason(REASON_RANGE, {"name": name, "lo": lo, "hi": hi}))
    if not reasons:
        given = [(n, getattr(settings, n)) for n in _ORDER if getattr(settings, n) is not None]
        for (a, av), (b, bv) in zip(given, given[1:]):
            if av >= bv:
                reasons.append(Reason(REASON_ORDER, {"a": a, "b": b}))
    return Verdict(reasons)


class MemoryStore:
    """Plain in-memory storage backend (tests, and the shape of any backend)."""

    def __init__(self, data=None):
        self._d = dict(data or {})

    def get(self, key, default=None):
        return self._d.get(key, default)

    def set(self, key, value):
        self._d[key] = value


def _load_language(store):
    stored = store.get(_LANGUAGE_KEY, None)
    if stored is None:
        # First read since this key exists: an install that stored a non-English
        # GUI "language" keeps sending it; English can't be told from "never
        # chose" (the old Daemon always sent it), so it stays unset. Frozen now so
        # a later GUI language change can't leak in.
        legacy = store.get("language", None)
        stored = legacy if legacy in SUPPORTED_LANGUAGES and legacy != "en" else _OWN_LANGUAGE
        store.set(_LANGUAGE_KEY, stored)
    if stored == _OWN_LANGUAGE:
        return None
    if stored in SUPPORTED_LANGUAGES:
        return stored
    log.warning("Device settings: unknown stored language %r, using the Device's own.", stored)
    return None


def _load_thresholds(store):
    vals = {}
    for name, key in _THRESHOLD_KEYS.items():
        raw = store.get(key, None)
        if raw is None:
            vals[name] = getattr(defaults(), name)
        elif raw == _UNSET:
            vals[name] = None
        else:
            try:
                vals[name] = int(raw)
            except (TypeError, ValueError):
                vals[name] = raw  # left for validate to reject
    return vals


def load(store):
    """Device settings from a storage backend. Invalid stored Thresholds are
    reset to the defaults (all three, since the order is a joint rule) and an
    unknown language to unset, each logged."""
    settings = DeviceSettings(language=_load_language(store), **_load_thresholds(store))
    verdict = validate(settings)
    if not verdict.ok:
        log.warning("Device settings: invalid stored values (%s); resetting Thresholds to defaults.",
                    " ".join(f"{r.key} {r.params}" for r in verdict.reasons))
        settings = settings.reset_thresholds()
    return settings


def save(store, settings):
    """Stores valid settings; raises InvalidSettings (storing nothing) otherwise."""
    verdict = validate(settings)
    if not verdict.ok:
        raise InvalidSettings(verdict.reasons)
    store.set(_LANGUAGE_KEY, settings.language or _OWN_LANGUAGE)
    for name, key in _THRESHOLD_KEYS.items():
        v = getattr(settings, name)
        store.set(key, _UNSET if v is None else v)


def apply(payload, settings):
    """Hands the settings to the Status payload module; unset ones are omitted there."""
    payload.set_language(settings.language)
    payload.set_thresholds(settings.warning, settings.low, settings.critical)
