# SPDX-License-Identifier: GPL-3.0
"""Where the cue's first sample sits inside a derivation of the PRODUCT.

The bench's sample-exact analyzers -- compare_derived, seam_transients,
compare_mix -- all index from sample 0, because in the PoC the tap was the
source and the two origins were the same sample. In the product the tap is
created with the BUS (real_obs_backend.cpp), so it starts writing when the show
opens and keeps writing until OBS closes: the cue's audio sits somewhere in the
middle, surrounded by a near-silence that is not exactly zero. Running those
analyzers on it measures the wrong window and reports the answer with full
confidence.

Why not "the first non-zero sample": that was tried in s119 and discarded. The
tap records the whole bus, so the first non-zero sample falls in background
noise and every window built from it is misaligned.

For a single cue the origin comes from the head mark, which is a unique feature
at a known file position, and is then refined against the expected prefix. For a
take of N cues the material carries no marks, so the origin and the members'
relative starts are searched together and judged by an exact comparison.

Either way the refinement is a fit and is reported as one: the shift and the
residual mismatch travel with the origin, because a fit whose size is not
published is indistinguishable from a measurement.
"""
import array
import os
import wave
from dataclasses import dataclass

from derived_marks import mark_runs
from expected_loop import expected_concat
from expected_mix import expected_mix
from make_material import LOOP_START_MS

# The refinement never looks further than this from the mark-derived origin.
# Wide enough for the analyzer's own STEP (48 samples) and for a block of slack
# (1024), narrow enough that it cannot walk onto another period of the body
# tone: 480 Hz at 48 kHz is 100 samples, so an unbounded search would find an
# alias exactly as convincing as the truth.
WINDOW = 2400          # 50 ms

# Compared over the lead-in and the entry into the region, and no further. Both
# paths agree there -- the defect the old path has is at the way OUT of the
# region -- so the origin is decided on signal that is not itself in question.
PROBE_MS = 1500

# The mark is looked for in the first stretch of the derivation and no further.
# The tap keeps writing for as long as OBS is open -- a take whose OBS lingered
# left 17 MB of mostly silence -- and scanning all of it for a mark that the
# harness fires within the first few seconds costs minutes per take. Only the
# search is bounded; the derivation itself is read whole.
SEARCH_MS = 90000


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        if w.getnchannels() > 1:
            a = array.array("h", a[::w.getnchannels()])
        return a, w.getframerate()


@dataclass
class Origin:
    sample: int              # output sample where the cue's file position 0 lands
    from_mark: int           # what the head mark alone said
    shift: int               # sample - from_mark, the size of the fit
    probe_mismatch: int      # differing samples over the probe at the chosen origin


def head_origin(derived_path, material_rate, loop_start_ms=LOOP_START_MS):
    """Output sample of the cue's file position 0, from the head mark alone.

    None when there is no head mark to read: a mute take, or a take whose first
    turn never entered the region. None rather than 0, because 0 is a valid
    origin and would be believed.
    """
    runs = mark_runs(derived_path, material_rate, "head")
    if not runs:
        return None
    return runs[0][0] - material_rate * loop_start_ms // 1000


def locate(derived_path, source_path, loop_start_ms, loop_end_ms,
           window=WINDOW, probe_ms=PROBE_MS):
    """The origin, refined against the material the cue was playing.

    None when the head mark gives nothing to start from. The caller decides what
    that means; it is not an origin of zero.
    """
    derived, rate = _read(derived_path)
    scan = derived_path
    limit = rate * SEARCH_MS // 1000
    if len(derived) > limit:
        scan = os.path.splitext(derived_path)[0] + "-scan.wav"
        trim(derived_path, scan, 0, limit)
    mark = head_origin(scan, rate, loop_start_ms)
    if mark is None:
        return None

    expected = expected_concat(source_path, loop_start_ms, loop_end_ms, 1)
    probe = min(rate * probe_ms // 1000, len(expected))

    best, best_err = None, None
    for cand in range(mark - window, mark + window + 1):
        if cand < 0 or cand + probe > len(derived):
            continue
        # Sampled every 8: the probe spans 1,5 s and the search spans 4801
        # candidates, and a full comparison of every candidate costs minutes per
        # take. The winner is then judged sample by sample below.
        err = sum(abs(derived[cand + k] - expected[k]) for k in range(0, probe, 8))
        if best_err is None or err < best_err:
            best, best_err = cand, err
    if best is None:
        return None

    mismatch = sum(1 for k in range(probe) if derived[best + k] != expected[k])
    return Origin(sample=best, from_mark=mark, shift=best - mark,
                  probe_mismatch=mismatch)


@dataclass
class MixOrigin:
    sample: int              # output sample where the earliest member starts
    starts: list             # per member, samples after `sample`
    probe_mismatch: int      # differing samples over the probe at the chosen fit


SILENCE = 200          # same guard as locate_marks and derived_marks


PEEL_S = 5             # seconds of each member subtracted from the residual


def _onset(residual, start=0, step=48, win=480):
    """First sample of the first window of `residual` carrying signal.

    A window's accuracy is all this needs: it seeds the fit below, and only the
    fit decides anything. A peak threshold is enough here and is not enough
    anywhere else in this file -- the members sit at amplitude 5000
    (make_material), well above any dither on a bus that is otherwise idle.

    Telling members apart by their tone bands instead looks workable and is not.
    A window straddling a member's start holds only a fragment of its tone, and
    a fragment is spectrally flat: measured in s120, the window at the first
    member's start satisfied the second member's band too, and both came back as
    starting together whatever the truth was. Subtracting a placed member is
    what makes the next onset unambiguous.
    """
    for i in range(start, len(residual) - win, step):
        if max(abs(x) for x in residual[i:i + win]) >= SILENCE:
            return i
    return None


FLOOR = 32             # what the residual holds when nothing is sounding


def _departure(residual, seed):
    """The sample where the residual leaves its floor, from `seed` on.

    This is the next member's file position 0, and it is read rather than
    searched: every member's material starts at an exact zero and rises above
    the floor on its very next sample (make_material.make_member), and peeling
    keeps the residual at its floor until the member enters. What is left below
    is rounding -- the tap sums in float and quantizes once, the concatenations
    subtracted here are already quantized -- plus whatever the bus carries when
    idle.
    """
    i = seed
    while i < len(residual) and abs(residual[i]) <= FLOOR:
        i += 1
    if i >= len(residual):
        return None
    return i - 1


def _refine(residual, concat, at, probe, pre, slack=8):
    """The departure, adjusted against the member's own material.

    Kept to a few samples on purpose. A wide search would walk onto another
    period of the tone and fit it exactly, which is the failure this module
    exists to avoid; the comparison also reaches `pre` samples behind the
    candidate, where the member contributes nothing and the residual is still at
    its floor.
    """
    best, best_err = None, None
    for cand in range(max(pre, at - slack), at + slack + 1):
        if cand + probe > len(residual):
            break
        err = sum(abs(residual[cand + k]) for k in range(-pre, 0))
        err += sum(abs(residual[cand + k] - concat[k]) for k in range(probe))
        if best_err is None or err < best_err:
            best, best_err = cand, err
    return best


def locate_mix(derived_path, members, probe_ms=20, pre_ms=10):
    """Origin and per-member starts for a take of N cues on one bus.

    One member is placed at a time and subtracted from what is left, so each is
    found against a residual that still holds nothing but the members after it.

    Why not a search over the block grid, which is what this did until s121: a
    member's material is a constant pure tone (make_material.make_member), so
    its contribution repeats every period -- 120, 80 and 48 samples for the 400,
    600 and 1000 Hz trio. Whole-period shifts of the starts fit the sum exactly,
    which makes an exact fit no evidence at all, and the grid returned the least
    bad of a family of equals with a mismatch of zero. Measured against a
    synthetic take whose starts were [0, 2048, 3072] by construction, it
    answered [0, -3072, -3072] -- the same numbers it gave for the product's
    take in s120, where they were read as a finding about the product.

    The order the members are placed in is the order they enter, which need not
    be the order of `members`: each onset is offered to every member still
    unplaced and the one that explains it best takes it.
    """
    derived, rate = _read(derived_path)
    probe = rate * probe_ms // 1000
    pre = rate * pre_ms // 1000
    residual = array.array("i", derived)

    # Long enough to subtract over the whole stretch the search walks, not just
    # over the probe: a member placed here has to stay subtracted while the next
    # one is looked for.
    cover = rate * PEEL_S
    concats = []
    for path, ls, le in members:
        span = max(1, rate * (le - ls) // 1000)
        concats.append(expected_concat(path, ls, le, cover // span + 2))

    placed = {}
    seek_from = 0
    while len(placed) < len(members):
        seed = _onset(residual, seek_from)
        if seed is None:
            return None
        at = _departure(residual, seed)
        if at is None:
            return None
        # Which member entered there is decided by its material, and the tones
        # are far enough apart that this is not a close call.
        best = None
        for n in range(len(members)):
            if n in placed:
                continue
            cand = _refine(residual, concats[n], at, probe, pre)
            if cand is None:
                continue
            err = sum(abs(residual[cand + k] - concats[n][k]) for k in range(probe))
            if best is None or err < best[0]:
                best = (err, n, cand)
        if best is None:
            return None
        _, n, at = best
        placed[n] = at
        c = concats[n]
        for k in range(min(len(c), len(residual) - at)):
            residual[at + k] -= c[k]
        # Members that start together leave the residual departing at the same
        # sample, so the next round starts from here and not after it.
        seek_from = max(0, at - pre)

    origin = min(placed.values())
    starts = [placed[n] - origin for n in range(len(members))]
    expected = expected_mix(members, probe, start_offsets=starts)
    mismatch = sum(1 for k in range(probe) if derived[origin + k] != expected[k])
    return MixOrigin(sample=origin, starts=starts, probe_mismatch=mismatch)


def trim(derived_path, out_path, origin, length=None):
    """Write the derivation from `origin` on, so the bench analyzers apply.

    Returns how many samples were written. A separate file rather than an offset
    argument threaded through every analyzer: the analyzers are shared with the
    PoC, where the origin is zero and adding the argument would be dead weight
    in the path that is already right.
    """
    a, rate = _read(derived_path)
    if origin < 0:
        origin = 0
    cut = a[origin:origin + length] if length else a[origin:]
    with wave.open(out_path, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(cut.tobytes())
    return len(cut)
