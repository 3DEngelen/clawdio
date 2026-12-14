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

    mismatched = [k for k, e in i18n.STRINGS.items() if len({frozenset(fields(e[lang])) for lang in LANGUAGES}) != 1]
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


def test_server_leaves_the_language_out_until_one_is_chosen():
    assert "lang" not in server.app.test_client().get("/api/status").get_json()


def test_the_devices_own_setting_removes_a_chosen_language_again():
    from gui.controller import DaemonController as Controller
    Controller.set_language(None, "pt")
    Controller.set_language(None, None)
    assert "lang" not in server.app.test_client().get("/api/status").get_json()


@pytest.mark.parametrize("code", LANGUAGES)
def test_server_sends_the_configured_language(code):
    from gui.controller import DaemonController as Controller
    Controller.set_language(None, code)
    assert server.app.test_client().get("/api/status").get_json()["lang"] == code


# --- Device language: its own setting, "use the Device's own setting" by default

def test_device_language_defaults_to_the_devices_own_setting(fake_settings):
    assert settings.get_device_language() is None


@pytest.mark.parametrize("code", LANGUAGES)
def test_device_language_round_trips_and_can_be_unset(fake_settings, code):
    settings.set_device_language(code)
    assert settings.get_device_language() == code
    settings.set_device_language(None)
    assert settings.get_device_language() is None


def test_unknown_device_language_means_the_devices_own_setting(fake_settings):
    settings.set_device_language("xx")
    assert settings.get_device_language() is None


def test_existing_install_with_a_stored_language_keeps_it_for_the_device(fake_settings):
    fake_settings.values["language"] = "pt"
    assert settings.get_device_language() == "pt"


def test_existing_install_with_a_stored_english_moves_to_the_devices_own_setting(fake_settings):
    # English was what the old Daemon always sent, so a stored "en" can't be told
    # from "never chose": it must not keep overwriting the Setup portal's language.
    fake_settings.values["language"] = "en"
    assert settings.get_device_language() is None
    assert fake_settings.values["device_language"] == settings.DEVICE_OWN_LANGUAGE


def test_choosing_the_devices_own_setting_beats_the_old_stored_language(fake_settings):
    fake_settings.values["language"] = "pt"
    settings.set_device_language(None)
    assert settings.get_device_language() is None


def test_gui_language_change_does_not_set_the_device_language(fake_settings):
    assert settings.get_device_language() is None  # read at startup, as the app does
    settings.set_language("nl")
    assert settings.get_device_language() is None


def test_existing_install_language_is_frozen_on_first_read(fake_settings):
    fake_settings.values["language"] = "pt"
    assert settings.get_device_language() == "pt"
    settings.set_language("nl")
    assert settings.get_device_language() == "pt"
