"""Per-member displacement over time, read from the bus derivation.

E2 is a binary in F2 and a magnitude in F1: the product's mixer consumes
min(frames, ring.size()), so a member whose producer falls behind is displaced
backwards for good. That displacement belongs to one member, and in a mix the
only thing that identifies a member is its body tone -- so this measures phase
per tone, not samples.

The offset is only unambiguous inside one period of the tone: a 600 Hz tone
repeats every 80 samples, so a reading of 20 could be 20 or 100. Consecutive
windows are compared to unwrap, which works while the displacement moves less
than half a period per window. Beyond that the reading folds, silently -- the
same trap the correlator of compare_derived fell into in s114, reporting 460 for
a real 8160.
"""
import array
import math
import wave


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a, w.getframerate()


def _phase(samples, hz, rate):
    """Phase of this tone in this block, expressed in samples, by a single-bin
    DFT. One bin and not a correlation: the other members' tones sit in their own
    bins, so a mix reads the same as the tone alone."""
    re = im = 0.0
    for i, v in enumerate(samples):
        ang = 2 * math.pi * hz * i / rate
        re += v * math.cos(ang)
        im -= v * math.sin(ang)
    period = rate / hz
    # The +pi/2 is not cosmetic: the bin of a SINE lands a quarter turn behind
    # the bin of a cosine, so without it a member with no displacement reads a
    # quarter period of it. Verified against known offsets of 0, 20, 40 and 60
    # samples on an 80-sample period before this line was written.
    return ((math.atan2(im, re) + math.pi / 2) / (2 * math.pi) * period) % period


def drift(path, tones, window_ms=1000):
    """Returns {hz: [(window_index, offset_samples), ...]}."""
    a, rate = _read(path)
    size = rate * window_ms // 1000
    out = {}
    for hz in tones:
        period = rate // hz
        series = []
        prev = None
        turns = 0
        for w in range(len(a) // size):
            block = a[w * size:(w + 1) * size]
            ph = _phase(block, hz, rate)
            if prev is not None:
                step = ph - prev
                if step > period / 2:
                    turns -= 1
                elif step < -period / 2:
                    turns += 1
            prev = ph
            # Absolute, not relative to the first window. Every member's material
            # starts at phase 0 (make_material.make_member), so the phase IS the
            # displacement -- and subtracting the first window would erase a
            # member that was already displaced when the take began, which is a
            # result and not a baseline.
            series.append((w, round(ph + turns * period)))
        out[hz] = series
    return out
