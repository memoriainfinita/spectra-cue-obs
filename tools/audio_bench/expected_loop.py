"""The sample sequence a correct region loop must produce, computed from the
source file alone.

Independent of the PoC on purpose: if the two disagree, the accusation lands on
the PoC and not on a shared assumption.
"""
import array
import wave


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a, w.getframerate()


def entry_offsets(loop_start_ms, loop_end_ms, loops, rate):
    """Output sample index where each turn of the region begins."""
    lead = rate * loop_start_ms // 1000
    span = rate * (loop_end_ms - loop_start_ms) // 1000
    return [lead + span * n for n in range(loops)]


def expected_concat(path, loop_start_ms, loop_end_ms, loops):
    a, rate = _read(path)
    ls = rate * loop_start_ms // 1000
    le = rate * loop_end_ms // 1000
    out = array.array("h", a[:ls])
    for _ in range(loops):
        out.extend(a[ls:le])
    return out
