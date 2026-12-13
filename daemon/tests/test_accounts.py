import os

import accounts


def test_default_is_single_account_on_home_claude():
    accs = accounts.parse_accounts("")
    assert len(accs) == 1
    assert accs[0].config_dir is None
    assert accs[0].projects_dir is None


def test_parse_two_accounts():
    accs = accounts.parse_accounts("Pessoal=~/.claude;Trabalho=~/.claude-work")
    assert [a.label for a in accs] == ["Pessoal", "Trabalho"]
    assert accs[1].config_dir == "~/.claude-work"
    assert accs[1].projects_dir == os.path.join(os.path.expanduser("~/.claude-work"), "projects")


def test_first_account_on_default_dir_keeps_default_behaviour():
    accs = accounts.parse_accounts("Pessoal=~/.claude;Trabalho=~/.claude-work")
    assert accs[0].config_dir is None


def test_windows_drive_paths_survive():
    accs = accounts.parse_accounts(r"A=C:\Users\me\.claude;B=D:\work\.claude")
    assert accs[1].config_dir == r"D:\work\.claude"


def test_capped_at_two():
    assert len(accounts.parse_accounts("A=~/a;B=~/b;C=~/c")) == 2


def test_blank_entries_ignored():
    assert len(accounts.parse_accounts(";A=~/a;;")) == 1


def test_blank_labels_get_a_placeholder():
    accs = accounts.parse_accounts("=~/.claude;B=~/.claude-work")
    assert accounts.display_labels(accs) == ["Acc 1", "B"]


def test_second_account_on_default_dir_is_dropped_with_a_warning(caplog):
    with caplog.at_level("WARNING"):
        accs = accounts.parse_accounts("A=~/.claude;B=~/.claude")
    assert [a.label for a in accs] == ["A"]
    assert "B" in caplog.text


def test_blank_and_default_dirs_count_as_the_same_account():
    assert len(accounts.parse_accounts("A=;B=~/.claude")) == 1


def test_second_account_on_first_custom_dir_is_dropped():
    assert len(accounts.parse_accounts("A=~/w;B=~/w/")) == 1
