import array
import math
import wave

import member_drift


def _write_tone(path, hz, samples, offset=0, rate=48000, amp=5000):
    period = rate // hz
    a = array.array("h")
    for i in range(samples):
        a.append(int(amp * math.sin(2 * math.pi * ((i + offset) % period) / period)))
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(a.tobytes())
    w.close()


def test_no_displacement_reads_zero(tmp_path):
    p = str(tmp_path / "d.wav")
    _write_tone(p, 600, 48000 * 3)
    out = member_drift.drift(p, [600])
    assert all(abs(off) <= 1 for _, off in out[600])


def test_a_constant_displacement_is_reported(tmp_path):
    p = str(tmp_path / "d.wav")
    # 600 Hz has an 80-sample period; a 20-sample shift is a quarter cycle and
    # unambiguous inside one period.
    _write_tone(p, 600, 48000 * 3, offset=20)
    out = member_drift.drift(p, [600])
    assert all(abs(off - 20) <= 1 for _, off in out[600])


def test_reports_one_entry_per_window(tmp_path):
    p = str(tmp_path / "d.wav")
    _write_tone(p, 1000, 48000 * 5)
    out = member_drift.drift(p, [1000], window_ms=1000)
    assert len(out[1000]) == 5


def test_two_tones_in_one_file_are_read_apart(tmp_path):
    # The measurement always runs on a mix, so a tone must be readable with the
    # other members' tones on top of it. Displacing only one must not move the
    # other's reading.
    rate, n = 48000, 48000 * 3
    a = array.array("h")
    for i in range(n):
        v = 5000 * math.sin(2 * math.pi * ((i + 20) % 80) / 80)     # 600 Hz, +20
        v += 5000 * math.sin(2 * math.pi * (i % 48) / 48)           # 1000 Hz, +0
        a.append(int(v))
    p = str(tmp_path / "mix.wav")
    w = wave.open(p, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(a.tobytes())
    w.close()
    out = member_drift.drift(p, [600, 1000])
    assert all(abs(off - 20) <= 1 for _, off in out[600])
    assert all(abs(off) <= 1 for _, off in out[1000])
