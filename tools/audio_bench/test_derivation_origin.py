import array
import os
import random
import tempfile
import wave

from compare_derived import compare
from derivation_origin import head_origin, locate, trim
from expected_loop import expected_concat
from make_material import LOOP_END_MS, LOOP_START_MS, make_material

RATE = 48000


def _write(path, samples, rate=RATE):
    with wave.open(path, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples.tobytes())


def _product_derivation(path, source, lead_samples, loops, noise=6):
    """What the product's tap writes: bus silence, then the cue, then more bus.

    The silence carries noise on purpose. Zero-padding would make "the first
    non-zero sample" work, and that is the very reading this module exists to
    replace.
    """
    rnd = random.Random(7)
    pad = lambda n: array.array("h", [rnd.randint(-noise, noise) for _ in range(n)])
    a = pad(lead_samples)
    a.extend(expected_concat(source, LOOP_START_MS, LOOP_END_MS, loops))
    a.extend(pad(RATE))
    _write(path, a)
    return a


def test_the_origin_is_found_under_a_lead_of_bus_silence():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, RATE, "wav")
        der = os.path.join(d, "derive.wav")
        lead = 137_000            # not a round number of blocks or seconds
        _product_derivation(der, src, lead, loops=3)

        o = locate(der, src, LOOP_START_MS, LOOP_END_MS)
        assert o.sample == lead
        assert o.probe_mismatch == 0
        # The mark alone lands within the analyzer's own resolution, and the fit
        # that follows is what makes the origin exact. The bound is derived_marks'
        # half window (WIN//2 = 240), not its STEP: the edge is where the band
        # share crosses 0.5, and that crossing is quantized by the window, not by
        # the step. Measured here: 88 samples, 1,8 ms.
        #
        # This guards that the mark was read off the head band at all. A shift
        # near the search WINDOW would mean it was read off something else and
        # the fit walked to a neighbouring period of the body tone.
        assert abs(o.shift) <= 240


def test_a_mute_take_reports_no_origin_rather_than_zero():
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, RATE, "wav")
        der = os.path.join(d, "derive.wav")
        _write(der, array.array("h", [0] * (RATE * 3)))

        assert head_origin(der, RATE) is None
        assert locate(der, src, LOOP_START_MS, LOOP_END_MS) is None


def test_the_trimmed_derivation_is_what_compare_derived_judges_exact():
    # The whole point: untrimmed, the same take reads as wrong from sample 0.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, RATE, "wav")
        der = os.path.join(d, "derive.wav")
        lead = 90_000
        _product_derivation(der, src, lead, loops=4)

        assert compare(der, src, LOOP_START_MS, LOOP_END_MS, 4).exact is False

        o = locate(der, src, LOOP_START_MS, LOOP_END_MS)
        cut = os.path.join(d, "trimmed.wav")
        n = trim(der, cut, o.sample)
        assert n > 0
        assert compare(cut, src, LOOP_START_MS, LOOP_END_MS, 4).exact is True


def test_a_take_that_leaves_the_region_early_still_locates_its_origin():
    # The old path's defect is at the way OUT of the region, and the probe stops
    # before it on purpose. If the origin moved with the defect, the two paths
    # would be compared from different places and the comparison would be about
    # the alignment rather than the audio.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, RATE, "wav")
        with wave.open(src) as w:
            whole = array.array("h")
            whole.frombytes(w.readframes(w.getnframes()))

        ls = RATE * LOOP_START_MS // 1000
        le = RATE * LOOP_END_MS // 1000
        short = le - RATE * 38 // 1000        # the 38 ms of s114
        a = array.array("h", [3] * 50_000)
        a.extend(whole[:ls])
        for _ in range(3):
            a.extend(whole[ls:short])
        der = os.path.join(d, "derive.wav")
        _write(der, a)

        o = locate(der, src, LOOP_START_MS, LOOP_END_MS)
        assert o.sample == 50_000
        assert o.probe_mismatch == 0


def _member(path, hz, amplitude=5000, duration_ms=30000):
    from make_material import make_member
    make_member(path, RATE, hz, amplitude, duration_ms)


def test_a_mix_take_locates_its_origin_and_reports_equal_starts():
    from derivation_origin import locate_mix
    from expected_mix import expected_mix as mix
    with tempfile.TemporaryDirectory() as d:
        a = os.path.join(d, "m0.wav")
        b = os.path.join(d, "m1.wav")
        _member(a, 400)
        _member(b, 600)
        members = [(a, 0, 2000), (b, 0, 3000)]
        lead = 61_000
        body = mix(members, RATE * 6, start_offsets=[0, 0])
        der = os.path.join(d, "derive.wav")
        _write(der, array.array("h", [0] * lead + list(body)))

        o = locate_mix(der, members)
        assert o.sample == lead
        assert o.starts == [0, 0]
        assert o.probe_mismatch == 0


def test_a_member_starting_a_block_late_is_measured_not_absorbed():
    # The failure this exists to keep separate from a mixer defect: one cue
    # landing on the next block of the clock.
    from derivation_origin import locate_mix
    from expected_mix import compare_mix
    from expected_mix import expected_mix as mix
    with tempfile.TemporaryDirectory() as d:
        a = os.path.join(d, "m0.wav")
        b = os.path.join(d, "m1.wav")
        _member(a, 400)
        _member(b, 600)
        members = [(a, 0, 2000), (b, 0, 3000)]
        lead = 20_000
        body = mix(members, RATE * 6, start_offsets=[0, 1024])
        der = os.path.join(d, "derive.wav")
        _write(der, array.array("h", [0] * lead + list(body)))

        o = locate_mix(der, members)
        assert o.sample == lead
        assert o.starts == [0, 1024]
        assert o.probe_mismatch == 0

        cut = os.path.join(d, "trimmed.wav")
        trim(der, cut, o.sample, RATE * 5)
        assert compare_mix(cut, members, start_offsets=o.starts).exact
