import array
import wave

import expected_mix


def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(array.array("h", samples).tobytes())
    w.close()


def test_sums_two_members_sample_for_sample(tmp_path):
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [100] * 96000)
    _write(b, [30] * 96000)
    out = expected_mix.expected_mix([(a, 0, 1000), (b, 0, 1000)], 200)
    assert len(out) == 200
    assert set(out) == {130}


def test_quantizes_the_sum_and_not_the_parts(tmp_path):
    # Each member sits below half an LSB in float terms. Quantizing first gives
    # 0+0; summing first crosses the LSB. This is the G5 gap of the spec, made
    # executable.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [0] * 4800)
    _write(b, [0] * 4800)
    out = expected_mix.expected_mix(
        [(a, 0, 100), (b, 0, 100)], 10, float_offsets=[0.4 / 32768, 0.4 / 32768])
    assert list(out) == [0] * 10
    out = expected_mix.expected_mix(
        [(a, 0, 100), (b, 0, 100)], 10, float_offsets=[0.7 / 32768, 0.7 / 32768])
    assert list(out) == [1] * 10


def test_truncates_to_the_requested_length(tmp_path):
    a = str(tmp_path / "a.wav")
    _write(a, [50] * 96000)
    out = expected_mix.expected_mix([(a, 0, 500)], 33)
    assert len(out) == 33


def test_members_with_different_regions_stay_independent(tmp_path):
    # The tanda's whole point: members do not share a region, so the mix is the
    # sum of two sequences whose seams fall in different places.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    # A ramp that stays inside int16, so the sample value names its own index.
    _write(a, [i % 30000 for i in range(96000)])
    _write(b, [0] * 96000)
    out = expected_mix.expected_mix([(a, 0, 1000), (b, 0, 500)], 96000 + 10)
    # a's region is 1000 ms = 48000 samples, so sample 48000 restarts at a[0].
    assert out[47999] == 47999 % 30000
    assert out[48000] == 0
