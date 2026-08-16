import members_sounding


def test_all_members_delivering_is_valid(tmp_path):
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 48000\n2 48000\n3 48000\n")
    assert members_sounding.check_members(str(p), 4) == []


def test_a_silent_member_is_named(tmp_path):
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 0\n2 48000\n3 48000\n")
    assert members_sounding.check_members(str(p), 4) == [1]


def test_a_missing_member_is_named(tmp_path):
    # A member that never registered writes no line at all, which reads exactly
    # like a member that delivered nothing.
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 48000\n")
    assert members_sounding.check_members(str(p), 4) == [2, 3]


def test_last_line_per_member_wins(tmp_path):
    p = tmp_path / "census.txt"
    p.write_text("0 0\n1 0\n0 48000\n1 48000\n")
    assert members_sounding.check_members(str(p), 2) == []


def test_a_truncated_last_line_does_not_crash(tmp_path):
    # The census is flushed every second while OBS runs, and OBS gets killed
    # rather than closed often enough that the last line can be half written.
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 48000\n0 4")
    assert members_sounding.check_members(str(p), 2) == []
