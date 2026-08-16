"""Second difference at the seams whose position is known, against everywhere else.

Round 4 counted transients over a whole recording because the seam positions in
a recording were unknown, and A2 could not pass as written until the criterion
became "at the seams" instead of "anywhere" -- a floor of 1-2 clicks per 30 s
made an absolute zero unreachable.

Here every seam index follows from the configured region and the zero start
offset, so the seam is checked directly and the rest of the signal is the
background it is compared against. Members do not share a region, so each one
contributes its own seam positions and a defect at one member's seam is caught
even where no other member has one.
"""
import array
import wave

from expected_loop import entry_offsets


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a, w.getframerate()


def seam_report(path, members, guard=4):
    """members: list of (path, loop_start_ms, loop_end_ms), the same shape
    expected_mix takes. Returns (seam_peak, background_p99) of the absolute
    second difference."""
    a, rate = _read(path)
    n = len(a)
    d2 = [abs(a[i - 1] - 2 * a[i] + a[i + 1]) for i in range(1, n - 1)]

    seam = set()
    for _, ls, le in members:
        if le <= ls:
            continue          # no region, no seam
        span = le - ls
        loops = (n * 1000 // (rate * span)) + 2
        lead = rate * ls // 1000
        for off in entry_offsets(ls, le, loops, rate):
            # entry_offsets gives the start of each turn; the first one is the
            # entry into the region, not a seam.
            if off == lead:
                continue
            for k in range(off - guard, off + guard + 1):
                if 1 <= k < n - 1:
                    seam.add(k - 1)   # d2 is indexed from sample 1

    seam_peak = max((d2[i] for i in seam), default=0)
    rest = sorted(d2[i] for i in range(len(d2)) if i not in seam)
    background = rest[int(len(rest) * 0.99)] if rest else 0
    return seam_peak, background
