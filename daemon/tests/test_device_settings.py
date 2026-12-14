"""Device settings module: defaults, Threshold ordering, unset, load/save. No Qt."""
import logging

import pytest

import device_settings as ds
import status_payload


def test_defaults_are_50_80_95_and_language_unset():
    d = ds.defaults()
    assert (d.warning, d.low, d.critical) == (50, 80, 95)
    assert d.language is None


def test_valid_settings_are_accepted():
    r = ds.validate(ds.DeviceSettings(language="pt", warning=10, low=20, critical=30))
    assert r.ok and r.reasons == []


@pytest.mark.parametrize("w,lo,c", [(80, 80, 95), (90, 80, 95), (50, 95, 95), (50, 96, 95)])
def test_out_of_order_thresholds_are_rejected_with_a_reason(w, lo, c):
    r = ds.validate(ds.DeviceSettings(warning=w, low=lo, critical=c))
    assert not r.ok
    assert r.reasons and all(isinstance(x, ds.Reason) and x.key.startswith("settings.invalid.") for x in r.reasons)


@pytest.mark.parametrize("w,lo,c", [(0, 80, 95), (50, 80, 101), (50, 100, 100)])
def test_out_of_range_thresholds_are_rejected(w, lo, c):
    assert not ds.validate(ds.DeviceSettings(warning=w, low=lo, critical=c)).ok


def test_unset_thresholds_are_skipped_by_the_ordering_rule():
    assert ds.validate(ds.DeviceSettings(warning=None, low=80, critical=None)).ok
    assert not ds.validate(ds.DeviceSettings(warning=None, low=95, critical=90)).ok


def test_unknown_language_is_rejected():
    assert not ds.validate(ds.DeviceSettings(language="xx")).ok


def test_with_threshold_pushes_neighbours_to_keep_order():
    s = ds.defaults().with_threshold("warning", 90)
    assert (s.warning, s.low, s.critical) == (90, 91, 95)
    s = ds.defaults().with_threshold("critical", 40)
    assert (s.warning, s.low, s.critical) == (38, 39, 40)
    assert ds.validate(s).ok


def test_with_threshold_clamps_into_range():
    s = ds.defaults().with_threshold("warning", 100)
    assert ds.validate(s).ok


def test_reset_thresholds_keeps_language():
    s = ds.DeviceSettings(language="nl", warning=1, low=2, critical=3).reset_thresholds()
    assert (s.language, s.warning, s.low, s.critical) == ("nl", 50, 80, 95)


def test_fresh_store_loads_defaults():
    assert ds.load(ds.MemoryStore()) == ds.defaults()


def test_save_then_load_roundtrips_including_unset():
    store = ds.MemoryStore()
    s = ds.DeviceSettings(language="pt", warning=None, low=70, critical=90)
    ds.save(store, s)
    assert ds.load(store) == s


def test_save_refuses_invalid_settings_and_stores_nothing():
    store = ds.MemoryStore()
    with pytest.raises(ds.InvalidSettings):
        ds.save(store, ds.DeviceSettings(warning=90, low=80, critical=95))
    assert ds.load(store) == ds.defaults()


def test_existing_stored_values_carry_over_unchanged():
    # Keys and types exactly as the old Qt wrapper wrote them.
    store = ds.MemoryStore({"token_warning_pct": 40, "token_low_pct": "75",
                            "token_critical_pct": 99, "device_language": "nl"})
    s = ds.load(store)
    assert (s.language, s.warning, s.low, s.critical) == ("nl", 40, 75, 99)


def test_old_device_own_language_marker_means_unset():
    assert ds.load(ds.MemoryStore({"device_language": "device"})).language is None


def test_legacy_gui_language_is_frozen_into_device_language_once():
    store = ds.MemoryStore({"language": "pt"})
    assert ds.load(store).language == "pt"
    store.set("language", "nl")  # a later GUI language change must not leak in
    assert ds.load(store).language == "pt"


def test_legacy_english_gui_language_stays_unset():
    assert ds.load(ds.MemoryStore({"language": "en"})).language is None


@pytest.mark.parametrize("stored", [
    {"token_warning_pct": 90, "token_low_pct": 80, "token_critical_pct": 95},
    {"token_warning_pct": "abc"},
    {"token_critical_pct": 500},
])
def test_invalid_stored_thresholds_reset_to_defaults_and_are_logged(stored, caplog):
    with caplog.at_level(logging.WARNING):
        s = ds.load(ds.MemoryStore(stored))
    assert (s.warning, s.low, s.critical) == (50, 80, 95)
    assert "Device settings" in caplog.text


def test_invalid_stored_language_is_repaired_and_logged(caplog):
    with caplog.at_level(logging.WARNING):
        assert ds.load(ds.MemoryStore({"device_language": "klingon"})).language is None
    assert caplog.text


def test_unset_language_and_thresholds_are_omitted_from_the_payload():
    p = status_payload.StatusPayload()
    ds.apply(p, ds.DeviceSettings(language=None, warning=None, low=None, critical=None))
    snap = p.snapshot()
    for key in ("lang", "twp", "tlp", "tcp"):
        assert key not in snap


def test_set_values_reach_the_payload():
    p = status_payload.StatusPayload()
    ds.apply(p, ds.DeviceSettings(language="pt", warning=10, low=20, critical=30))
    snap = p.snapshot()
    assert (snap["lang"], snap["twp"], snap["tlp"], snap["tcp"]) == ("pt", 10, 20, 30)


def test_poll_interval_default_is_defined_here():
    assert ds.DEFAULT_POLL_INTERVAL == 300


def test_a_threshold_can_be_left_unset_and_set_again():
    s = ds.defaults().with_threshold("low", None)
    assert s.low is None and ds.validate(s).ok
    again = s.with_threshold("low", 70)
    assert again.low == 70 and ds.validate(again).ok


def test_unset_round_trips_through_storage():
    store = ds.MemoryStore()
    ds.save(store, ds.defaults().with_threshold("warning", None))
    assert ds.load(store).warning is None


def test_reasons_carry_keys_and_params_not_english():
    (r,) = ds.validate(ds.DeviceSettings(warning=0, low=80, critical=95)).reasons
    assert r.key == ds.REASON_RANGE and r.params == {"name": "warning", "lo": 1, "hi": 98}
    (r,) = ds.validate(ds.DeviceSettings(warning=60, low=50, critical=95)).reasons
    assert r.key == ds.REASON_ORDER and r.params == {"a": "warning", "b": "low"}
