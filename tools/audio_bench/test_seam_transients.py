import array
import math
import wave

import seam_transients


def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(array.array("h", samples).tobytes())
    w.close()


def _tone(hz, n, rate=48000, amp=5000, phase=0):
    period = rate // hz
    return [int(amp * math.sin(2 * math.pi * ((i + phase) % period) / period))
            for i in range(n)]


def test_a_continuous_seam_does_not_stand_out(tmp_path):
    src = str(tmp_path / "m.wav")
    _write(src, _tone(600, 48000 * 5))
    der = str(tmp_path / "d.wav")
    # A region of whole 10 ms steps on a whole-cycle tone: the seam is continuous
    # by construction, so nothing at the seam may exceed the background.
    _write(der, _tone(600, 48000 * 4))
    peak, background = seam_transients.seam_report(der, [(src, 1000, 3000)])
    assert peak <= background


def test_an_injected_discontinuity_at_a_seam_is_caught(tmp_path):
    src = str(tmp_path / "m.wav")
    _write(src, _tone(600, 48000 * 5))
    body = _tone(600, 48000 * 4)
    # The first seam of a 1000-3000 region is at output sample 144000, not
    # 48000: playback runs file[0:144000] and only then jumps back to 48000.
    # Sample 48000 is the entry INTO the region, where the signal is contiguous
    # and a detector that flagged it would be flagging its own bookkeeping.
    body[144000] = 20000
    der = str(tmp_path / "d.wav")
    _write(der, body)
    peak, background = seam_transients.seam_report(der, [(src, 1000, 3000)])
    assert peak > background * 4


def test_a_discontinuity_away_from_any_seam_is_not_blamed_on_the_seam(tmp_path):
    src = str(tmp_path / "m.wav")
    _write(src, _tone(600, 48000 * 5))
    body = _tone(600, 48000 * 4)
    body[20000] = 20000
    der = str(tmp_path / "d.wav")
    _write(der, body)
    peak, background = seam_transients.seam_report(der, [(src, 1000, 3000)])
    assert peak <= background


def test_members_with_different_regions_contribute_their_own_seams(tmp_path):
    # The seams of two members with different region lengths never coincide, so
    # both sets have to be checked. A defect at one member's seam must be caught
    # even though the other member has no seam there.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, _tone(600, 48000 * 5))
    _write(b, _tone(1000, 48000 * 5))
    body = [x + y for x, y in zip(_tone(600, 48000 * 4), _tone(1000, 48000 * 4))]
    # b's region is 500-1800 ms: 1300 ms span, so its first seam is at
    # 500 ms + 1300 ms = 1800 ms = 86400 samples.
    body[86400] = 25000
    der = str(tmp_path / "d.wav")
    _write(der, body)
    peak, background = seam_transients.seam_report(
        der, [(a, 1000, 3000), (b, 500, 1800)])
    assert peak > background * 4
