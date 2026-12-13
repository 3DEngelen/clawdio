import copy

import pytest

import server
from gui import i18n, settings

LANGUAGES = ("en", "pt", "nl")


def test_every_string_has_en_pt_and_nl():
    incomplete = {
        key: sorted(set(LANGUAGES) - set(entry))
        for key, entry in i18n.STRINGS.items()
        if not set(LANGUAGES) <= set(entry)
    }
    assert incomplete == {}


def test_no_string_is_blank_in_any_language():
    blank = [(k, lang) for k, e in i18n.STRINGS.items() for lang in LANGUAGES if not e[lang].strip()]
    assert blank == []


def test_placeholders_match_across_languages():
    import string

    def fields(text):
        return {f for _, f, _, _ in string.Formatter().parse(text) if f}

    mismatched = [k for k, e in i18n.STRINGS.items() if len({frozenset(fields(e[l])) for l in LANGUAGES}) != 1]
    assert mismatched == []


def test_default_language_is_english():
    assert i18n.DEFAULT_LANGUAGE == "en"
    assert settings.DEFAULT_LANGUAGE == "en"
    assert i18n.registry.current_language == "en"


def test_supported_languages_are_en_pt_nl():
    assert tuple(sorted(i18n.SUPPORTED_LANGUAGES)) == tuple(sorted(LANGUAGES))


def test_tr_uses_the_selected_language_and_unknown_code_means_english():
    try:
        i18n.set_language("nl")
        assert i18n.tr("tray.quit") == "Afsluiten"
        i18n.set_language("pt")
        assert i18n.tr("tray.quit") == "Sair"
        i18n.set_language("xx")
        assert i18n.get_language() == "en"
        assert i18n.tr("tray.quit") == "Quit"
    finally:
        i18n.set_language("en")


def test_tr_falls_back_to_english_when_a_translation_is_missing(monkeypatch):
    monkeypatch.setitem(i18n.STRINGS, "test.only_en", {"en": "Hello"})
    try:
        i18n.set_language("nl")
        assert i18n.tr("test.only_en") == "Hello"
    finally:
        i18n.set_language("en")


class _FakeSettings:
    def __init__(self, stored=None):
        self.values = dict(stored or {})

    def value(self, key, default=None):
        return self.values.get(key, default)

    def setValue(self, key, value):
        self.values[key] = value


@pytest.fixture
def fake_settings(monkeypatch):
    fake = _FakeSettings()
    monkeypatch.setattr(settings, "_settings", lambda: fake)
    return fake


def test_settings_default_is_english(fake_settings):
    assert settings.get_language() == "en"


@pytest.mark.parametrize("code", LANGUAGES)
def test_settings_round_trips_every_supported_language(fake_settings, code):
    settings.set_language(code)
    assert settings.get_language() == code


def test_settings_rejects_unknown_codes(fake_settings):
    settings.set_language("xx")
    assert settings.get_language() == "en"
    fake_settings.values["language"] = "fr"
    assert settings.get_language() == "en"


def test_existing_saved_portuguese_preference_is_kept(fake_settings):
    fake_settings.values["language"] = "pt"
    assert settings.get_language() == "pt"


@pytest.fixture
def fresh_state():
    snapshot = copy.deepcopy(server._shared_state["data"])
    yield
    server._shared_state["data"] = snapshot


def test_server_defaults_to_english(fresh_state):
    assert server.app.test_client().get("/api/status").get_json()["lang"] == "en"


@pytest.mark.parametrize("code", LANGUAGES)
def test_server_sends_the_configured_language(fresh_state, code):
    from gui.controller import DaemonController as Controller
    Controller.set_language(None, code)
    assert server.app.test_client().get("/api/status").get_json()["lang"] == code
