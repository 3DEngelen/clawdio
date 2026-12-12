import json

import credentials


def write_creds(config_dir, token):
    config_dir.mkdir(parents=True, exist_ok=True)
    (config_dir / ".credentials.json").write_text(
        json.dumps({"claudeAiOauth": {"accessToken": token}}), encoding="utf-8"
    )


def test_token_read_from_given_config_dir(tmp_path):
    work = tmp_path / ".claude-work"
    write_creds(work, "tok-work")
    assert credentials.get_claude_token(str(work)) == "tok-work"


def test_given_config_dir_never_falls_back_to_other_accounts(tmp_path, monkeypatch):
    # Account 2 without credentials must not silently reuse account 1's token.
    home = tmp_path / "home"
    write_creds(home / ".claude", "tok-personal")
    monkeypatch.setenv("USERPROFILE", str(home))
    monkeypatch.setenv("HOME", str(home))
    monkeypatch.delenv("LOCALAPPDATA", raising=False)
    monkeypatch.delenv("APPDATA", raising=False)
    assert credentials.get_claude_token(str(tmp_path / "empty")) is None


def test_default_still_reads_home_claude(tmp_path, monkeypatch):
    home = tmp_path / "home"
    write_creds(home / ".claude", "tok-personal")
    monkeypatch.setenv("USERPROFILE", str(home))
    monkeypatch.setenv("HOME", str(home))
    monkeypatch.delenv("LOCALAPPDATA", raising=False)
    monkeypatch.delenv("APPDATA", raising=False)
    assert credentials.get_claude_token() == "tok-personal"
