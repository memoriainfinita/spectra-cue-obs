"""Where the position marks fall inside a derivation.

locate_marks answers the same question on a loopback recording and reports
milliseconds, because that chain cannot resolve better. This reads the
derivation instead -- what was handed over, before a mixer or a device touched
it -- so the only limit is the analysis window.

Why not the correlator in compare_derived: that one matches tone against tone,
and the material is periodic. Its probe only disambiguates when the turn enters
near a mark, which is true of an exact path and false of the path this bench
exists to compare against. Measured: a true shift of 8160 samples was reported
as 460 with a narrow window and as -14340 with a wide one, the second being
exactly 225 whole periods of the 480 Hz body. Marks are unique features; tone is
not.

Resolution is one millisecond and that is deliberate. Sample-level claims come
from the direct comparison in compare_derived, which needs no correlation at
all; this pieces answers "which part of the file sounded" when that comparison
has already said the answer is "not the one asked for".
"""
import array
import wave

from locate_marks import _goertzel
from make_material import MARK_MS, tone_set

WIN = 480          # 10 ms at 48 kHz: enough to separate 480 from 600 and 400 Hz
STEP = 48          # 1 ms
SILENCE = 200      # peak below this: nothing to report, same guard as locate_marks


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        if w.getnchannels() > 1:
            a = array.array("h", a[::w.getnchannels()])
        return a, w.getframerate()


def mark_starts(path, material_rate, mark):
    """First sample of each run of `mark` ("head" or "tail") in the file."""
    return [s for s, _ in mark_runs(path, material_rate, mark)]


def mark_runs(path, material_rate, mark):
    """(first, last) sample of each run of `mark` ("head" or "tail").

    The duration is what separates two readings of the same seam that shift the
    timestamps identically: a turn entering the region late eats the front of
    the entry mark, while a turn leaving the region early does not touch it.
    Only the length tells them apart.

    Both edges carry the same WIN/2 correction, so the length is unbiased even
    though each edge is only accurate to STEP.
    """
    a, rate = _read(path)
    if not a or max(abs(x) for x in a) < SILENCE:
        return []
    tones = tone_set(material_rate)
    hz = tones[mark]

    # Share of the window that belongs to the mark band, rather than a ratio
    # against a threshold. A threshold fires as soon as the window OVERLAPS the
    # mark, which puts the reported edge up to a whole window early -- measured,
    # the head of the plain material was reported 144 samples before the layout
    # puts it. The share crosses 0.5 when the window straddles the edge half and
    # half, which is WIN/2 before it, and that bias is constant and removable.
    #
    # The share is taken against all three tones, not against the body alone.
    # Against the body alone the head band fired inside the tail mark: a pure
    # 400 Hz tone leaks more into the 600 Hz bin than into the 480 Hz one, so
    # the ratio crossed without any head being there.
    # A run has to last most of a mark to be one. A loop seam is a
    # discontinuity, and a discontinuity has energy in every band: measured on a
    # derivation that jumps from 3048 ms back to 1170, the tail detector fired
    # at the seam as well as at the real mark, seven hits for four turns. A mark
    # lasts MARK_MS; a seam lasts a window.
    floor = rate * MARK_MS // 1000 // 2

    runs = []
    start = None
    for i in range(0, len(a) - WIN, STEP):
        seg = a[i:i + WIN]
        total = sum(_goertzel(seg, rate, v) for v in tones.values())
        share = _goertzel(seg, rate, hz) / total if total > 0 else 0.0
        if share > 0.5:
            if start is None:
                start = i
        elif start is not None:
            runs.append((start, i))
            start = None
    if start is not None:
        runs.append((start, len(a) - WIN))
    return [(s + WIN // 2, e + WIN // 2) for s, e in runs if e - s >= floor]
