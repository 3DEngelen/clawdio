import pytest

from jsonl_watcher import _tool_detail


def test_default_language_is_english():
    assert _tool_detail("Read", {"file_path": "/x/main.py"}) == "Reading main.py"


@pytest.mark.parametrize("lang,expected", [
    ("en", "Reading main.py"),
    ("pt", "Lendo main.py"),
    ("nl", "Leest main.py"),
])
def test_read_verb_follows_language(lang, expected):
    assert _tool_detail("Read", {"file_path": "/x/main.py"}, lang) == expected


def test_unknown_language_falls_back_to_english():
    assert _tool_detail("Glob", {}, "xx") == "Finding files"


@pytest.mark.parametrize("lang", ["en", "pt", "nl"])
def test_every_fixed_phrase_is_ascii(lang):
    # The device font only covers ASCII 32-126.
    for name, inp in [("Read", {}), ("Edit", {}), ("Write", {}), ("Bash", {}),
                      ("Grep", {"pattern": "x"}), ("Glob", {}), ("LS", {})]:
        _tool_detail(name, inp, lang).encode("ascii")
