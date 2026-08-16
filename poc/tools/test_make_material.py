import wave, os, tempfile, array
from make_material import make_material, expected_layout, tone_set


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
