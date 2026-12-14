"""USB sender settings: whether the Daemon pushes status over USB, and to which port.

These are Daemon-side settings, not Device settings: they decide how the Daemon
reaches the Device and never go into the Status payload (ADR 0002 keeps its keys).
Like device_settings, this module owns the rules and imports no GUI toolkit;
storage is any object with `get(key, default)` / `set(key, value)`.

The GUI's choice maps onto the CLI flags: disabled = no flag, enabled with no port
= `--usb` (auto-detect the Core2), enabled with a port = `--usb-port NAME`.
"""
import logging
from dataclasses import dataclass

import device_settings
import serial_sender

log = logging.getLogger(__name__)

_ENABLED_KEY = "usb_enabled"
_PORT_KEY = "usb_port"

# i18n key of the Reason validate() can give (gui/i18n.py has it).
REASON_PORT = "settings.invalid.usb_port"  # params: port


@dataclass(frozen=True)
class UsbSettings:
    enabled: bool = False
    port: str = ""  # "" = auto-detect by the CH9102 USB ID


def defaults():
    return UsbSettings()


def validate(settings):
    """A port name is empty (auto-detect) or one token: COM7, /dev/ttyUSB0."""
    port = settings.port
    if not isinstance(port, str) or port != "".join(port.split()):
        return device_settings.Verdict([device_settings.Reason(REASON_PORT, {"port": port})])
    return device_settings.Verdict([])


def sender_port(settings):
    """What serial_sender wants: None = no sender, "" = auto-detect, else the port name."""
    if not settings.enabled:
        return None
    return settings.port or serial_sender.AUTO_DETECT


def port_choices(ports):
    """Device names to offer in a picker, the Core2 (CH9102) ones first."""
    core2 = [p.device for p in ports if (p.vid, p.pid) == (serial_sender.CH9102_VID, serial_sender.CH9102_PID)]
    other = [p.device for p in ports if p.device not in core2]
    return core2 + other


def _to_bool(val):
    if isinstance(val, str):
        return val.strip().lower() in ("1", "true", "yes", "on")
    return bool(val)


def load(store):
    """USB settings from a storage backend; a stored invalid port falls back to auto-detect."""
    settings = UsbSettings(enabled=_to_bool(store.get(_ENABLED_KEY, False)),
                           port=str(store.get(_PORT_KEY, "") or ""))
    if not validate(settings).ok:
        log.warning("USB settings: invalid stored port %r; using auto-detect.", settings.port)
        settings = UsbSettings(enabled=settings.enabled)
    return settings


def save(store, settings):
    """Stores valid settings; raises device_settings.InvalidSettings (storing nothing) otherwise."""
    verdict = validate(settings)
    if not verdict.ok:
        raise device_settings.InvalidSettings(verdict.reasons)
    store.set(_ENABLED_KEY, bool(settings.enabled))
    store.set(_PORT_KEY, settings.port)
