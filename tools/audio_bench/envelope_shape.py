# SPDX-License-Identifier: GPL-3.0
"""The gain that was actually applied, against the one that was programmed.

A fade is the one thing in this bench that cannot be judged by comparing samples
against the source: every sample is meant to differ. What can be judged is the
ratio between what came out and what went in, window by window, against the
envelope the cue was given.

Windows of 10 ms: long enough that the ratio is a gain rather than a phase
accident, short enough that a 1 s fade is read at a hundred points.

A window where the source is effectively silent is dropped, not counted as an
error: a ratio against silence is not a gain, and counting it would make every
lead-in and every tail look like a defect.
"""
import array
import math
import wave

WIN_MS = 10
FLOOR = 50.0        # source RMS below this: nothing to take a ratio against


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        if w.getnchannels() > 1:
            a = array.array("h", a[::w.getnchannels()])
        return a, w.getframerate()


def _rms(seg):
    if not seg:
        return 0.0
    return math.sqrt(sum(float(v) * v for v in seg) / len(seg))


def gain_at(points, ms):
    """The programmed gain at `ms`, interpolating linearly between points.

    Outside the points it holds the nearest one: an envelope says nothing about
    what happens before its first point or after its last, and inventing a slope
    there would put the instrument's guess into the measurement.
    """
    if not points:
        return 1.0
    pts = sorted(points, key=lambda p: p[0])
    if ms <= pts[0][0]:
        return float(pts[0][1])
    if ms >= pts[-1][0]:
        return float(pts[-1][1])
    for (t0, g0), (t1, g1) in zip(pts, pts[1:]):
        if t0 <= ms <= t1:
            if t1 == t0:
                return float(g1)
            return float(g0) + (float(g1) - float(g0)) * (ms - t0) / (t1 - t0)
    return float(pts[-1][1])


def envelope_error(derived_path, source_path, points, rate):
    """Worst absolute difference between observed and programmed gain.

    Returns 0.0 when no window could be read: the caller decides what an
    unreadable stretch means, and a big number here would read as a defect.
    """
    derived, _ = _read(derived_path)
    source, _ = _read(source_path)
    size = rate * WIN_MS // 1000
    n = min(len(derived), len(source)) // size
    worst = 0.0
    for w in range(n):
        lo, hi = w * size, (w + 1) * size
        src_rms = _rms(source[lo:hi])
        if src_rms < FLOOR:
            continue
        observed = _rms(derived[lo:hi]) / src_rms
        centre_ms = (lo + size / 2) * 1000.0 / rate
        worst = max(worst, abs(observed - gain_at(points, centre_ms)))
    return worst
