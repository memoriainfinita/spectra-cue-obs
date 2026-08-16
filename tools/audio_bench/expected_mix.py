"""The mix a correct bus must produce, computed from the source files alone.

Sums in float and quantizes once, at the end. Summing already-quantized member
arrays rounds differently from the tap, and E2 would fail with nothing wrong --
the same class of error as the 32767-against-32768 scaling that in s108 moved
98% of samples by one LSB and made an exact loop look inexact.
"""
import array

from expected_loop import expected_concat

RATE = 48000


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
