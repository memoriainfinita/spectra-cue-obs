import wave, os, tempfile, array
# Aliased: the module and one of its functions share a name, so a plain
# "import make_material" after the "from" import would be the function.
import make_material as mm
from make_material import make_material, make_plain, make_burst, expected_layout, tone_set


def read_samples(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    return a


def test_tones_are_whole_cycle_at_both_rates():
    for rate in (44100, 48000):
        for hz in tone_set(rate).values():
            assert rate % hz == 0, f"{hz} Hz no es ciclo entero a {rate}"


def test_layout_marks_are_inside_the_region():
    for rate in (44100, 48000):
        segs = expected_layout(rate)
        head = [s for s in segs if s[2] == tone_set(rate)["head"]]
        assert len(head) == 1
        start, end, _ = head[0]
        assert start == rate * 1000 // 1000
        assert end == start + rate * 100 // 1000


def test_written_wav_has_the_expected_zero_crossings_at_segment_borders():
    for rate in (44100, 48000):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "m.wav")
            make_material(p, rate, "wav")
            # Closed explicitly: on Windows an open reader keeps a lock and the
            # TemporaryDirectory teardown fails with PermissionError, which
            # looks like a product failure and is not one.
            with wave.open(p) as w:
                assert w.getframerate() == rate
                assert w.getnframes() == rate * 5000 // 1000
                a = array.array("h")
                a.frombytes(w.readframes(w.getnframes()))
            for start, _, _ in expected_layout(rate):
                assert abs(a[start]) < 64, f"frontera en {start} no cruza por cero"


def test_plain_material_is_one_constant_tone():
    # A2 counts transients with a second-difference detector. A frequency change
    # at the seam breaks it even when the splice is perfect: measured in s109,
    # 23 transients on marked material against 0 on plain, same mechanism.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "plain.wav")
        make_plain(p, 48000, 20000)
        a = read_samples(p)
        assert len(a) == 240000
        period = 48000 // 480
        for i in range(1000, 200000, 997):
            assert a[i] == a[i + period]        # exactly periodic, no marks


def test_burst_material_starts_in_true_silence():
    # B3 locates an attack. A continuous tone has none: the first sample over a
    # threshold depends on the threshold, not on the instant.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "burst.wav")
        make_burst(p, 48000, silence_ms=500, tone_ms=1500, amplitude=20000)
        a = read_samples(p)
        assert set(a[:48000 * 500 // 1000]) == {0}
        assert max(a[48000 * 500 // 1000:]) > 19000


def test_the_quiet_plain_keeps_the_amplitude_that_was_measured_with():
    # 8000, measured on the file s109 recorded the second-device replica with.
    # That is -12.3 dBFS of full scale, which is what "-12 dBFS" meant there --
    # not 12 dB under the other material, which would be 5024 and would make
    # this generator produce a file that is not the one already measured.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "quiet.wav")
        make_plain(p, 48000, 8000)
        assert max(read_samples(p)) == 8000


def test_member_tones_are_whole_cycles_at_48k():
    for hz in mm.MEMBER_TONES:
        assert 48000 % hz == 0
        # A region in whole 10 ms steps must be a whole number of cycles.
        assert 480 % (48000 // hz) == 0


def test_member_tones_are_not_harmonics_of_each_other():
    for a in mm.MEMBER_TONES:
        for b in mm.MEMBER_TONES:
            if a != b:
                assert max(a, b) % min(a, b) != 0


def test_make_member_writes_requested_amplitude_and_length(tmp_path):
    p = str(tmp_path / "m.wav")
    mm.make_member(p, 48000, 600, 5000, 2000)
    with wave.open(p) as w:
        assert w.getframerate() == 48000
        assert w.getnchannels() == 1
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    assert len(a) == 96000
    assert max(a) == 5000
    assert a[0] == 0          # starts at a zero crossing
