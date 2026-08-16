import os, tempfile, wave, array
from make_material import make_material
from expected_loop import expected_concat
from compare_derived import compare


def _write(path, samples, rate=48000):
    with wave.open(path, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples.tobytes())


def _src(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    return a


def test_exact_derivation_reports_exact():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        der = os.path.join(d, "d.wav")
        _write(der, expected_concat(src, 1000, 3000, 3))
        r = compare(der, src, 1000, 3000, 3)
        assert r.exact
        assert r.per_loop_offset == [0, 0, 0]


def test_a_shifted_entry_is_reported_per_loop():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        a = _src(src)
        shifted = array.array("h", a[:48000])
        for _ in range(3):
            shifted.extend(a[48000 + 48:144000 + 48])
        der = os.path.join(d, "d.wav")
        _write(der, shifted)
        r = compare(der, src, 1000, 3000, 3)
        assert not r.exact
        assert r.per_loop_offset == [48, 48, 48]


def test_a_shift_larger_than_one_tone_period_is_not_reported_as_an_alias():
    # The material is periodic: the 600 Hz head mark repeats every 80 samples at
    # 48 kHz. A correlator with a short probe of pure tone cannot tell 240 from
    # 240 - 80 - 80 - 80, and an earlier version of this analyzer returned the
    # alias with full confidence. 240 is three whole periods, so it is exactly
    # the shift that a periodicity bug reports as 0.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        a = _src(src)
        shifted = array.array("h", a[:48000])
        for _ in range(3):
            shifted.extend(a[48000 + 240:144000 + 240])
        der = os.path.join(d, "d.wav")
        _write(der, shifted)
        r = compare(der, src, 1000, 3000, 3)
        assert r.per_loop_offset == [240, 240, 240]


def test_a_shift_that_lands_away_from_a_mark_is_beyond_this_correlator():
    # The limit, pinned so nobody reaches for this analyzer to measure the
    # product path. The probe only disambiguates when the turn enters near a
    # mark: the material is periodic, and an entry 170 ms late (8160 samples,
    # the shape measured in s107) lands in plain body tone, where every shift
    # differing by a whole 100-sample period correlates equally well.
    #
    # Widening the window does not help, it gives the alias more room: measured,
    # 460 with the 10 ms window and -14340 with 300 ms, the latter being exactly
    # 225 whole periods away from the truth. derived_marks answers this one, by
    # locating unique features instead of matching tone against tone.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        a = _src(src)
        shifted = array.array("h", a[:48000])
        for _ in range(3):
            shifted.extend(a[48000 + 8160:144000 + 8160])
        der = os.path.join(d, "d.wav")
        _write(der, shifted)
        r = compare(der, src, 1000, 3000, 3, window_ms=300)
        assert not r.exact                       # the mismatch itself is honest
        assert r.per_loop_offset != [8160, 8160, 8160]   # the offset is not


def test_a_longer_derivation_still_reports_exact_over_the_prefix():
    # A real take runs for as long as OBS is open, so the derivation always has
    # more loops than the ones being judged.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        der = os.path.join(d, "d.wav")
        _write(der, expected_concat(src, 1000, 3000, 7))
        r = compare(der, src, 1000, 3000, 3)
        assert r.exact
        assert r.short_by == 0


def test_a_derivation_that_stopped_early_is_reported_short_not_wrong():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        der = os.path.join(d, "d.wav")
        _write(der, expected_concat(src, 1000, 3000, 2))
        r = compare(der, src, 1000, 3000, 5)
        assert not r.exact
        assert r.short_by == 48000 * 2 * 3


def test_a_dropped_block_is_caught_even_though_entries_look_right():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        good = expected_concat(src, 1000, 3000, 3)
        dropped = array.array("h", good[:60000]) + array.array("h", good[61024:])
        der = os.path.join(d, "d.wav")
        _write(der, dropped)
        r = compare(der, src, 1000, 3000, 3)
        assert not r.exact
        assert r.first_mismatch == 60000
