# SPDX-License-Identifier: GPL-3.0
import array
import math
import wave

from envelope_shape import envelope_error, gain_at

RATE = 48000


def _tone(n, hz=480, amp=1.0):
    return [int(amp * 20000 * math.sin(2 * math.pi * hz * i / RATE)) for i in range(n)]


def _write(path, samples):
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())


def test_a_flat_signal_against_a_flat_envelope_has_no_error(tmp_path):
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    _write(src, _tone(RATE))
    _write(der, _tone(RATE))
    assert envelope_error(str(der), str(src), [[0, 1.0], [1000, 1.0]], RATE) < 0.02


def test_a_signal_at_half_gain_against_a_flat_envelope_shows_it(tmp_path):
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    _write(src, _tone(RATE))
    _write(der, _tone(RATE, amp=0.5))
    assert envelope_error(str(der), str(src), [[0, 1.0], [1000, 1.0]], RATE) > 0.4


def test_a_ramp_the_signal_follows_reads_as_no_error(tmp_path):
    # Built so the answer is known: the derived file IS the source times the
    # ramp, sample by sample.
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    base = _tone(RATE)
    _write(src, base)
    _write(der, [int(v * (i / RATE)) for i, v in enumerate(base)])
    assert envelope_error(str(der), str(src), [[0, 0.0], [1000, 1.0]], RATE) < 0.05


def test_a_ramp_the_signal_runs_backwards_on_is_caught(tmp_path):
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    base = _tone(RATE)
    _write(src, base)
    _write(der, [int(v * (1 - i / RATE)) for i, v in enumerate(base)])
    assert envelope_error(str(der), str(src), [[0, 0.0], [1000, 1.0]], RATE) > 0.5


def test_a_window_of_silence_in_the_source_is_dropped_not_scored(tmp_path):
    # A ratio against silence is not a gain. Counted, every lead-in would read
    # as a defect of the envelope.
    src, der = tmp_path / "s.wav", tmp_path / "d.wav"
    _write(src, [0] * RATE + _tone(RATE))
    _write(der, [0] * RATE + _tone(RATE))
    assert envelope_error(str(der), str(src), [[0, 1.0], [2000, 1.0]], RATE) < 0.02


def test_the_envelope_holds_its_end_points_rather_than_extrapolating():
    assert gain_at([[0, 0.0], [1000, 1.0]], -50) == 0.0
    assert gain_at([[0, 0.0], [1000, 1.0]], 5000) == 1.0
    assert gain_at([[0, 0.0], [1000, 1.0]], 500) == 0.5
