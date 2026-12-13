"""Pure helpers for the tray status (device connected, usage source health).
No Qt: the tray and dashboard feed these plain values and render the result."""

from gui import i18n

HEALTH_VALUES = ("ok", "deg", "down")


def health_text(hs):
    return i18n.tr(f"dashboard.health.{hs}") if hs in HEALTH_VALUES else i18n.tr("dashboard.source.unknown")


def source_text(state):
    """'Source: <src> - <health>'. Shared by the dashboard and the tray tooltip."""
    src = state.get("src")
    src_text = i18n.tr(f"dashboard.source.{src}") if src in (
        "oauth", "msg", "jsonl_estimate") else (src or "-")
    hs = state.get("hs")
    health = health_text(hs)
    if hs in ("deg", "down") and state.get("err"):
        health += f" ({state['err']})"
    return i18n.tr("dashboard.source", src=src_text, health=health)


def device_text(connected):
    return i18n.tr("dashboard.device.connected" if connected else "dashboard.device.disconnected")


def login_state(acc):
    """Login state of one account's payload (flat fields or the nested a2):
    'expired' / 'no_token' when the daemon reported that error, 'stale' when
    there is no usable data (stale or none yet), else 'ok'. Derived only from
    the existing ok / st / err fields."""
    err = acc.get("err")
    if err == "token_expired":
        return "expired"
    if err == "no_token":
        return "no_token"
    if acc.get("st") or not acc.get("ok"):
        return "stale"
    return "ok"


def needs_login(state):
    return state in ("expired", "no_token")


def login_text(state):
    key = "login.needed" if needs_login(state) else f"login.{state}"
    return i18n.tr(key)


def login_hint(config_dir):
    """Tells the user how to log in again for the account's config folder."""
    if config_dir:
        return i18n.tr("login.hint.dir", dir=config_dir)
    return i18n.tr("login.hint.default", dir="~/.claude")


def account_login_line(acc, config_dir):
    """Accounts page line: the state, plus the instruction when login is needed."""
    state = login_state(acc)
    text = login_text(state)
    if needs_login(state):
        text += " - " + login_hint(config_dir)
    return text


def _account_status(acc):
    state = login_state(acc)
    return login_text(state) if needs_login(state) else health_text(acc.get("hs"))


def accounts_text(state):
    a2 = state.get("a2")
    if not a2:
        return i18n.tr("tray.accounts.one", health=_account_status(state))
    items = [
        i18n.tr("tray.accounts.item", label=acc.get("lbl", ""), health=_account_status(acc))
        for acc in (state, a2)
    ]
    return i18n.tr("tray.accounts", list=", ".join(items))


# Windows cuts tray tooltips at 127 characters.
TOOLTIP_MAX_CHARS = 127


def tooltip(state, connected):
    lines = [device_text(connected), source_text(state), accounts_text(state)]
    if len("\n".join(lines)) > TOOLTIP_MAX_CHARS:
        # Drop the error detail first (the dashboard still shows it).
        lines[1] = source_text({k: v for k, v in state.items() if k != "err"})
    text = "\n".join(lines)
    if len(text) > TOOLTIP_MAX_CHARS:
        text = text[:TOOLTIP_MAX_CHARS - 1] + "\u2026"
    return text


def overall_health(state):
    """Worst health across account 1 and, if present, account 2. None if unknown."""
    values = [state.get("hs")] + ([state["a2"].get("hs")] if state.get("a2") else [])
    for bad in ("down", "deg"):
        if bad in values:
            return bad
    return "ok" if all(v == "ok" for v in values) else None


def dot_color(connected, hs):
    """grey = no device, green = device and source ok, amber = anything else."""
    if not connected:
        return "grey"
    return "green" if hs == "ok" else "amber"
