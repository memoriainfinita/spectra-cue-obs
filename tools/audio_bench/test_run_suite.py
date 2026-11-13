# SPDX-License-Identifier: GPL-3.0
import os
import time

from run_suite import bus_paths, dll_is_current, obs_version, stamp


def test_a_dll_newer_than_every_source_is_current(tmp_path):
    src = tmp_path / "src"
    src.mkdir()
    (src / "a.cpp").write_text("x")
    dll = tmp_path / "spectra-cue-obs.dll"
    dll.write_text("y")
    os.utime(dll, (time.time() + 10, time.time() + 10))
    assert dll_is_current(str(dll), [str(src)])


def test_a_dll_older_than_a_source_is_not(tmp_path):
    # A stale binary lies with exactly the confidence of a fresh one. In s121
    # it cost three rounds of measuring.
    src = tmp_path / "src"
    src.mkdir()
    dll = tmp_path / "spectra-cue-obs.dll"
    dll.write_text("y")
    later = time.time() + 10
    (src / "a.cpp").write_text("x")
    os.utime(src / "a.cpp", (later, later))
    assert not dll_is_current(str(dll), [str(src)])


def test_a_missing_dll_is_not_current(tmp_path):
    assert not dll_is_current(str(tmp_path / "nope.dll"), [str(tmp_path)])


def test_only_source_files_count(tmp_path):
    # A touched .md or a build artefact must not fail the check: it would train
    # everyone to ignore it.
    src = tmp_path / "src"
    src.mkdir()
    dll = tmp_path / "spectra-cue-obs.dll"
    dll.write_text("y")
    later = time.time() + 10
    (src / "notes.md").write_text("x")
    os.utime(src / "notes.md", (later, later))
    assert dll_is_current(str(dll), [str(src)])


def test_a_stamp_has_millisecond_resolution():
    s = stamp(0.0)
    assert len(s) == len("00:00:00.000")
    assert s[2] == ":" and s[8] == "."


def test_the_obs_version_is_read_off_the_log_rather_than_assumed():
    # The exact line OBS writes, from the log of 2026-08-20 07:00:24. Reading
    # it matters more than it looks: state.md recorded 32.2.1 and that machine
    # was already running 32.2.2, and two batches on different builds are not
    # the same measurement.
    log = ("07:00:24.330: Windows Version: 10.0 Build 19045\n"
           "07:00:24.903: OBS 32.2.2 (64-bit, windows)\n")
    assert obs_version(log) == "32.2.2"


def test_an_unknown_version_says_so_rather_than_guessing():
    assert obs_version("07:00:24.330: nothing useful here\n") == "unknown"


def test_a_bus_id_maps_to_the_file_its_source_name_produces():
    # The gap this closes: reading the derivation of the bus called "main"
    # means opening "<base>-Spectra Bus_ Main.wav". Building the path from the
    # id opens nothing, and every criterion comes back unmeasured.
    snap = {"buses": [{"id": "main", "name": "Main"}, {"id": "fx", "name": "FX"}]}
    got = bus_paths(snap, "d")
    assert got["main"] == "d-Spectra Bus_ Main-0092.wav"
    assert got["fx"] == "d-Spectra Bus_ FX-a6c5.wav"


def test_a_bus_is_reachable_by_its_name_too(snapshot_alias=None):
    # add_bus mints its own id (bridge_commands.cpp), so a scenario that needs a
    # second bus cannot name its id in advance. The name is the only handle it
    # has, and looking one up by name must not come back empty.
    snap = {"buses": [{"id": "b7f31a02", "name": "FX"}]}
    got = bus_paths(snap, "d")
    assert got["FX"] == got["b7f31a02"] == "d-Spectra Bus_ FX-a6c5.wav"


def test_a_snapshot_with_no_buses_maps_nothing_rather_than_guessing():
    assert bus_paths({}, "d") == {}


def test_two_buses_that_differ_only_in_case_no_longer_share_a_file():
    # They did, and it cost a criterion: "FX" and "fx" are one file on Windows,
    # both taps opened it with "wb", and the empty bus wrote silence over the one
    # that sounded. The name tag is what separates them now.
    from run_suite import colliding_paths
    snap = {"buses": [{"id": "a1", "name": "FX"}, {"id": "b2", "name": "fx"}]}
    paths = bus_paths(snap, "d")
    assert paths["a1"] != paths["b2"]
    assert colliding_paths(paths) == set()


def test_a_shared_file_is_still_reported_rather_than_read():
    # The detector stays even though the naming no longer produces a collision:
    # it is what stands between a clobbered file and a criterion that believes
    # it, and the next thing that shares a path will not be case.
    from run_suite import colliding_paths
    assert colliding_paths({"a1": "d-Bus.wav", "b2": "d-bus.wav"}) ==         {"d-Bus.wav", "d-bus.wav"}


def test_buses_with_distinct_names_collide_with_nothing():
    from run_suite import colliding_paths
    snap = {"buses": [{"id": "main", "name": "Main"}, {"id": "a1", "name": "FX"}]}
    assert colliding_paths(bus_paths(snap, "d")) == set()
