"""Account list for the daemon: up to two Claude accounts, each a short label
plus a Claude config directory (CLAUDE_CONFIG_DIR style)."""

import logging
import os
from dataclasses import dataclass
from typing import Optional

log = logging.getLogger(__name__)

MAX_ACCOUNTS = 2
DEFAULT_CONFIG_DIR = os.path.join("~", ".claude")


@dataclass(frozen=True)
class Account:
    label: str = ""
    # None = the standard locations used before multi-account existed.
    config_dir: Optional[str] = None

    @property
    def projects_dir(self):
        """Where this account's JSONL transcripts live; None = watcher/estimator default."""
        if not self.config_dir:
            return None
        return os.path.join(os.path.expanduser(self.config_dir), "projects")


def _is_default_dir(path):
    return os.path.normpath(os.path.expanduser(path)) == os.path.normpath(
        os.path.expanduser(DEFAULT_CONFIG_DIR)
    )


def make_account(label, config_dir):
    """The first account pointing at ~/.claude is stored as "default" so it
    keeps reading every location it did before."""
    config_dir = (config_dir or "").strip()
    if not config_dir or _is_default_dir(config_dir):
        config_dir = None
    return Account(label=(label or "").strip(), config_dir=config_dir)


def _same_dir(a, b):
    def key(acc):
        d = acc.config_dir or DEFAULT_CONFIG_DIR
        return os.path.normcase(os.path.normpath(os.path.expanduser(d)))
    return key(a) == key(b)


def parse_accounts(spec):
    """Parses 'Label=dir;Label2=dir2' (CLAWDIO_ACCOUNTS). Empty spec = a single
    default account, i.e. exactly today's behaviour. Capped at MAX_ACCOUNTS."""
    accs = []
    for entry in (spec or "").split(";"):
        entry = entry.strip()
        if not entry:
            continue
        label, _, path = entry.partition("=")
        acc = make_account(label, path)
        if any(_same_dir(acc, other) for other in accs):
            log.warning("Account %r resolves to the same config dir as an earlier "
                        "account; ignoring it", acc.label or entry)
            continue
        accs.append(acc)
    if not accs:
        return [Account()]
    return accs[:MAX_ACCOUNTS]


def load_accounts(env=None):
    env = os.environ if env is None else env
    return parse_accounts(env.get("CLAWDIO_ACCOUNTS", ""))


def display_labels(accs):
    """Labels as sent to the device; blank ones fall back to 'Acc N'."""
    return [a.label or f"Acc {i + 1}" for i, a in enumerate(accs)]
