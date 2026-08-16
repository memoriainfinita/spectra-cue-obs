import os, tempfile, wave, array
from make_material import make_material
from expected_loop import expected_concat
from locate_marks import locate


def _write(path, samples, rate=48000):
    with wave.open(path, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples.tobytes())


def test_entries_are_found_at_the_expected_seconds():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        rec = os.path.join(d, "r.wav")
        _write(rec, expected_concat(src, 1000, 3000, 4))
        m = locate(rec, 48000)
        assert len(m.entries) == 4
        for got, want in zip(m.entries, [1.0, 3.0, 5.0, 7.0]):
            assert abs(got - want) < 0.02, f"entrada en {got}, esperada {want}"


def test_interval_is_the_region_length_and_does_not_drift():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        rec = os.path.join(d, "r.wav")
        _write(rec, expected_concat(src, 1000, 3000, 5))
        m = locate(rec, 48000)
        for iv in m.interval_ms:
            assert abs(iv - 2000.0) < 20.0, f"intervalo {iv} ms"


def test_a_recording_with_no_marks_reports_none_instead_of_guessing():
    # A muted take, or one pointed at the wrong device, must not produce
    # confident numbers: s104 lost a take to exactly that and read zero clicks
    # as success.
    with tempfile.TemporaryDirectory() as d:
        rec = os.path.join(d, "r.wav")
        _write(rec, array.array("h", [0] * 48000 * 4))
        m = locate(rec, 48000)
        assert m.entries == []
        assert m.interval_ms == []
