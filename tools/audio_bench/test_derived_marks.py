import os, tempfile, wave, array

from make_material import make_material, expected_layout
from derived_marks import mark_starts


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


def test_a_loop_that_misses_the_entry_mark_reports_it_missed():
    # The shape measured on the product in s107: asked for 1000 -> 3000, played
    # 1170 -> 3048. The entry mark lives at 1000-1100 ms, so a turn entering at
    # 1170 skips it entirely -- and that is the finding, not a broken take. The
    # tail mark at 2900-3000 is crossed by both paths, which is what makes it
    # the instrument that can measure either.
    rate = 48000
    ms = lambda v: rate * v // 1000
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, rate, "wav")
        a = _src(src)
        der = array.array("h", a[0:ms(3048)])          # first pass from the top
        for _ in range(3):
            der.extend(a[ms(1170):ms(3048)])           # the turns, entering late
        path = os.path.join(d, "d.wav")
        _write(path, der)

        heads = mark_starts(path, rate, "head")
        tails = mark_starts(path, rate, "tail")

        # Only the first pass ever touches the entry mark.
        assert len(heads) == 1
        # Every pass crosses the tail, so the turns are still countable.
        assert len(tails) == 4
        gaps = [tails[i + 1] - tails[i] for i in range(len(tails) - 1)]
        assert all(abs(g - (ms(3048) - ms(1170))) <= 48 for g in gaps), gaps


def test_the_marks_of_the_plain_material_are_found_where_the_layout_puts_them():
    # The layout is the contract: head at 1000 ms, tail at 2900 ms. Finding them
    # on the unlooped file is what makes a hit on a real derivation mean
    # anything -- an analyzer that cannot find a mark it wrote itself cannot
    # report its absence as a result.
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "m.wav")
        make_material(src, 48000, "wav")
        layout = expected_layout(48000)
        head_at = [s for s, _, hz in layout if hz == 600][0]
        tail_at = [s for s, _, hz in layout if hz == 400][0]

        heads = mark_starts(src, 48000, "head")
        tails = mark_starts(src, 48000, "tail")

        assert len(heads) == 1
        assert len(tails) == 1
        assert abs(heads[0] - head_at) <= 48    # within one millisecond
        assert abs(tails[0] - tail_at) <= 48
