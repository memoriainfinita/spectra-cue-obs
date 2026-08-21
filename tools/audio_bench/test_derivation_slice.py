# SPDX-License-Identifier: GPL-3.0
import array
import wave

from derivation_slice import derivation_path, frames_now, slice_from

RATE = 48000


def _write(path, samples):
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())


def test_a_missing_file_reads_as_zero_rather_than_raising():
    # The tap is created with the bus, so the runner may look before the first
    # block was ever written. Zero is the truthful origin there.
    assert frames_now("no-such-derivation.wav") == 0


def test_frames_now_reads_what_the_header_declares(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, [0] * 1000)
    assert frames_now(str(p)) == 1000


def test_a_slice_starts_where_it_was_asked_to(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, list(range(100, 400)))
    out = slice_from(str(p), 250, str(tmp_path / "s.wav"))
    with wave.open(out) as w:
        got = array.array("h")
        got.frombytes(w.readframes(w.getnframes()))
    assert len(got) == 50
    assert got[0] == 350


def test_a_slice_past_the_end_is_empty_rather_than_the_whole_file(tmp_path):
    # The failure this guards: an origin past the end silently yielding the
    # file from sample 0 would hand the previous scenario's audio to this one
    # and read as a clean measurement.
    p = tmp_path / "d.wav"
    _write(p, [7] * 100)
    out = slice_from(str(p), 500, str(tmp_path / "s.wav"))
    with wave.open(out) as w:
        assert w.getnframes() == 0


def test_the_slice_keeps_the_rate_of_the_source(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, [1] * 10)
    out = slice_from(str(p), 0, str(tmp_path / "s.wav"))
    with wave.open(out) as w:
        assert w.getframerate() == RATE


def test_the_derivation_is_named_after_the_bus_source_not_its_id():
    # The bus the show calls "main" reaches libobs as a source named
    # "Spectra Bus: Main" (bus_manager.cpp), and the tap names its file after
    # THAT. Building the path from the id would look for a file nobody writes,
    # and every criterion would come back unmeasured with no clue why.
    assert derivation_path("d", "Spectra Bus: Main") == "d-Spectra Bus_ Main-0092.wav"


def test_every_character_windows_forbids_is_replaced():
    # A colon opens an alternate data stream, and what stays on disk is a
    # zero-byte file that reads exactly like a tap that never wrote
    # (derivation_tap.h).
    assert derivation_path("d", 'a<b>c:d"e/f\g|h?i*j') == "d-a_b_c_d_e_f_g_h_i_j-5b0a.wav"


def test_two_bus_names_that_differ_only_in_case_get_different_files():
    # Measured in s123: both taps opened one file with "wb" and what was left
    # belonged to neither bus.
    assert derivation_path("b", "FX") == "b-FX-47b3.wav"
    assert derivation_path("b", "fx") == "b-fx-c733.wav"


def test_the_tag_matches_the_literals_the_host_test_pins():
    # The same strings appear in host/tests/test_derivation_tap.cpp. If one side
    # is edited alone, one of the two suites goes red instead of the bench
    # quietly reading a path the product never writes.
    assert derivation_path("base", "Spectra Bus: Main") == "base-Spectra Bus_ Main-0092.wav"
    assert derivation_path("base", "Spectra Bus: FX") == "base-Spectra Bus_ FX-a6c5.wav"
