# SPDX-License-Identifier: GPL-3.0
import array
import wave

from make_material import LOOP_START_MS, make_material
from scenarios.envelopes import (EnvelopeScenario, resume_sample, seek_error_ms)
from take_guards import blocks_exactness

RATE = 48000


def _samples(path):
    with wave.open(str(path)) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a


def _write(path, samples):
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())


def test_the_scenario_declares_no_exactness_criterion():
    # Fades move every sample, so a sample-for-sample comparison against the
    # file fails on scale rather than on position. The take is valid; C6 and C7
    # are not readable off it.
    names = {c.name for c in EnvelopeScenario().criteria}
    assert not any(n.startswith("C6") or n.startswith("C7") for n in names)


def test_its_own_cue_params_would_block_exactness():
    # Consistency between what the scenario declares and what it builds: if the
    # guard says these params are fine, the scenario is not testing a fade.
    assert blocks_exactness(EnvelopeScenario().cue_params()) != []


def test_every_criterion_has_a_bound():
    sc = EnvelopeScenario()
    for c in sc.criteria:
        assert c.name in sc.bounds


def test_the_resume_is_found_after_the_gap_the_pause_leaves(tmp_path):
    src = tmp_path / "m.wav"
    make_material(str(src), RATE, "wav")
    a = _samples(src)
    gap = [0] * (RATE * 300 // 1000)
    stretch = tmp_path / "d.wav"
    _write(stretch, list(a[:RATE]) + gap + list(a[:RATE]))
    # Within a few samples: the material comes back at a zero crossing, and what
    # the reader can find is the first audible sample, not the silent one before
    # it. Under a tenth of a millisecond either way.
    assert abs(resume_sample(str(stretch)) - (RATE + len(gap))) <= 5


def test_a_stretch_that_was_never_paused_reports_no_resume(tmp_path):
    # Zero is where a stretch that was never paused would start, so it must not
    # be the answer.
    src = tmp_path / "m.wav"
    make_material(str(src), RATE, "wav")
    stretch = tmp_path / "d.wav"
    _write(stretch, list(_samples(src)))
    assert resume_sample(str(stretch)) is None


def test_a_seek_that_landed_where_it_asked_reads_as_no_error(tmp_path):
    # Built by construction: playback up to 2.5 s, a silent gap, then the file
    # again from 900 ms on. The head mark then falls 100 ms after the resume,
    # which is exactly what a seek to 900 ms should give.
    src = tmp_path / "m.wav"
    make_material(str(src), RATE, "wav")
    a = _samples(src)
    seek_to = 900
    gap = [0] * (RATE * 300 // 1000)
    stretch = tmp_path / "d.wav"
    _write(stretch, list(a[:RATE * 2500 // 1000]) + gap
           + list(a[RATE * seek_to // 1000:]))
    err = seek_error_ms(str(stretch), seek_to_ms=seek_to, mark_ms=LOOP_START_MS)
    assert abs(err) <= 1.0


def test_a_seek_that_landed_late_is_measured_rather_than_absorbed(tmp_path):
    # The same stretch, but playback resumed 50 ms further into the file than
    # the seek asked for.
    src = tmp_path / "m.wav"
    make_material(str(src), RATE, "wav")
    a = _samples(src)
    gap = [0] * (RATE * 300 // 1000)
    stretch = tmp_path / "d.wav"
    _write(stretch, list(a[:RATE * 2500 // 1000]) + gap
           + list(a[RATE * 950 // 1000:]))
    err = seek_error_ms(str(stretch), seek_to_ms=900, mark_ms=LOOP_START_MS)
    assert abs(err + 50.0) <= 1.5
