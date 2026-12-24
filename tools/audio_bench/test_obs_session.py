# SPDX-License-Identifier: GPL-3.0
import obs_session
from obs_session import bridge_ready, clear_stale_sentinels


def test_the_marker_line_means_the_bridge_is_up():
    assert bridge_ready("07:00:26.000: spectra: bridge on 4470\n")


def test_a_log_without_the_marker_is_not_ready():
    # Waiting on a fixed sleep instead was tried and lost a take: the scene
    # collection load is what brings the bridge up and it takes no constant
    # time.
    assert not bridge_ready("07:00:24.329: CPU Name: whatever\n")


def test_a_partial_marker_does_not_count():
    assert not bridge_ready("07:00:26.000: spectra: bridge\n")


def test_a_stale_sentinel_is_cleared(tmp_path):
    (tmp_path / "run_1f2e").write_text("")
    assert clear_stale_sentinels(str(tmp_path)) == ["run_1f2e"]
    assert list(tmp_path.iterdir()) == []


def test_only_run_files_are_touched(tmp_path):
    (tmp_path / "run_1f2e").write_text("")
    (tmp_path / "keep.txt").write_text("x")
    assert clear_stale_sentinels(str(tmp_path)) == ["run_1f2e"]
    assert [p.name for p in tmp_path.iterdir()] == ["keep.txt"]


def test_no_sentinel_directory_is_not_an_error(tmp_path):
    assert clear_stale_sentinels(str(tmp_path / "absent")) == []


def test_a_crash_on_the_way_out_is_recorded(monkeypatch):
    monkeypatch.setattr(obs_session, "unclean_exits", [])
    obs_session.note_exit(0)
    assert obs_session.unclean_exits == []
    obs_session.note_exit(0xC0000005)
    assert obs_session.unclean_exits == [0xC0000005]
