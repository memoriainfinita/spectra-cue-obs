"""The mix a correct bus must produce, computed from the source files alone.

Sums in float and quantizes once, at the end. Summing already-quantized member
arrays rounds differently from the tap, and E2 would fail with nothing wrong --
the same class of error as the 32767-against-32768 scaling that in s108 moved
98% of samples by one LSB and made an exact loop look inexact.
"""
import array
import wave
from dataclasses import dataclass

from expected_loop import expected_concat

RATE = 48000


@dataclass
class MixReport:
    exact: bool
    compared: int              # output samples judged
    differing: int             # how many of them disagree
    first_mismatch: int = None
    worst: int = 0             # largest absolute disagreement, in int16 steps
    short_members: list = None  # members whose material did not cover the take


def expected_mix(members, length, float_offsets=None):
    """members: list of (path, loop_start_ms, loop_end_ms). Every member starts
    at output sample 0, which is what makes the sum computable a priori -- see
    the spec's 'Fase relativa' section. length is in output samples."""
    acc = [0.0] * length
    for n, (path, ls, le) in enumerate(members):
        span_ms = le - ls
        if span_ms > 0:
            # Enough turns to cover the requested length whatever the region size.
            loops = length * 1000 // (RATE * span_ms) + 2
        else:
            loops = 1
        concat = expected_concat(path, ls, le, loops)
        bump = float_offsets[n] if float_offsets else 0.0
        # A member whose concatenation falls short leaves the tail of the sum
        # made of fewer members, and the comparison then fails on a difference
        # this file invented. covered_by() is how the caller finds that out
        # before believing a mismatch.
        for i in range(min(length, len(concat))):
            acc[i] += concat[i] / 32768.0 + bump
    out = array.array("h")
    for v in acc:
        s = v * 32768.0
        if s > 32767.0:
            s = 32767.0
        if s < -32768.0:
            s = -32768.0
        out.append(int(s))
    return out


def covered_by(member, length):
    """Output samples this member can supply before its material runs out.

    A member with a region supplies for ever; one without stops at the end of
    its file and everything after that is silence that looks like signal.
    """
    path, ls, le = member
    if le > ls:
        return length
    with wave.open(path) as w:
        return min(length, w.getnframes())


def compare_mix(derived_path, members, length=None):
    """E2 in F2: the bus derivation against the sum a correct bus must produce.

    Binary by design. The pull gives every member the same count every block, so
    alignment is a property of the structure and not an agreement between
    clocks: anything other than zero differing samples is a defect in the mixer,
    not drift to be quantified. The magnitude question belongs to F1, and its
    instrument is member_drift.

    The derivation keeps growing while OBS is open, so the comparison runs over
    the prefix both sides have, exactly as compare_derived does.
    """
    with wave.open(derived_path) as w:
        derived = array.array("h")
        derived.frombytes(w.readframes(w.getnframes()))
    if length is None:
        length = len(derived)
    length = min(length, len(derived))

    short = [i for i, m in enumerate(members) if covered_by(m, length) < length]
    expected = expected_mix(members, length)

    first, differing, worst = None, 0, 0
    for i in range(length):
        d = derived[i] - expected[i]
        if d:
            differing += 1
            worst = max(worst, abs(d))
            if first is None:
                first = i
    return MixReport(exact=differing == 0 and not short, compared=length,
                     differing=differing, first_mismatch=first, worst=worst,
                     short_members=short)
