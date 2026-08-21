# SPDX-License-Identifier: GPL-3.0
import array
import wave

from scenarios.load import LoadScenario


def test_it_measures_survival_rather_than_exactness():
    names = {c.name for c in LoadScenario().criteria}
    # No prefetch slack: the plugin reports n/a for a loop held whole, which is
    # every cue here, and a criterion that can never report leaves every batch
    # saying something was not measured.
    assert names == {"dry blocks", "restarts", "bus peak"}


def test_more_cues_do_not_change_how_long_it_runs():
    # The load scenario varies the load, not the length: two batches whose load
    # passes ran for different times would not be comparable.
    assert LoadScenario(cues=4).duration() == LoadScenario(cues=16).duration()


def test_dry_blocks_are_judged_exactly_against_zero():
    assert LoadScenario().bounds["dry blocks"].direction == "exact"


def test_the_peak_is_read_off_the_audio_and_scaled_to_full_scale(tmp_path):
    p = tmp_path / "d.wav"
    with wave.open(str(p), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(48000)
        w.writeframes(array.array("h", [0, 16384, -8192]).tobytes())
    assert LoadScenario()._peak(str(p), "", None) == 0.5


def test_a_silent_stretch_reports_no_peak_rather_than_zero(tmp_path):
    # Zero is a real level. An empty stretch has no level at all, and saying 0
    # would read as a bus that behaved.
    p = tmp_path / "d.wav"
    with wave.open(str(p), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(48000)
        w.writeframes(b"")
    assert LoadScenario()._peak(str(p), "", None) is None
