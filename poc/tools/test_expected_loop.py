import os, tempfile, array, wave
from make_material import make_material
from expected_loop import expected_concat, entry_offsets


def _src(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    return a


def test_length_is_lead_in_plus_n_regions():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.wav")
        make_material(p, 48000, "wav")
        out = expected_concat(p, 1000, 3000, 3)
        assert len(out) == 48000 * 1 + 48000 * 2 * 3


def test_each_loop_starts_with_the_head_mark():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.wav")
        make_material(p, 48000, "wav")
        out = expected_concat(p, 1000, 3000, 3)
        for off in entry_offsets(1000, 3000, 3, 48000):
            assert abs(out[off]) < 64, f"la vuelta en {off} no arranca en cruce por cero"


def test_the_seam_joins_the_last_region_sample_to_the_first():
    # The invariant that matters: the sample before a seam is the last sample of
    # the region and the one after it is the first. Asserting that both are near
    # zero would only restate that the tones cross zero at segment borders, and
    # would pass on a concatenation that joined the wrong places.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.wav")
        make_material(p, 48000, "wav")
        src = _src(p)
        out = expected_concat(p, 1000, 3000, 2)
        off = entry_offsets(1000, 3000, 2, 48000)[1]
        assert out[off - 1] == src[144000 - 1]   # last sample of the region
        assert out[off] == src[48000]            # first sample of the region
