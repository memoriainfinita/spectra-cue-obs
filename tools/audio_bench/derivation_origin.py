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


def signal_onset(derived_path, step=48, win=480):
    """First sample of the first window carrying signal, to a window's accuracy.

    Only a seed for the search below, which is why a peak threshold is enough
    here and is not enough anywhere else in this file. The members of a mix take
    sit at amplitude 5000 (make_material), well above any dither on a bus that
    is otherwise idle.

    Not a per-member onset: telling members apart by their tone bands looks
    workable and is not. A window straddling a member's start holds only a
    fragment of its tone, and a fragment is spectrally flat -- measured, the
    window at the first member's start satisfied the second member's band too,
    and both members came back as starting together whatever the truth was.
    """
    a, _ = _read(derived_path)
    for i in range(0, len(a) - win, step):
        if max(abs(x) for x in a[i:i + win]) >= SILENCE:
            return i
    return None


def locate_mix(derived_path, members, block=1024, max_blocks=3,
               window=WINDOW, probe_ms=200):
    """Origin and per-member starts for a take of N cues on one bus.

    Two cues fired together go through the engine, and whether they land on the
    same block of the clock is a property of the product, not an assumption the
    bench may make. The first member anchors the timeline and every other member
    is searched over the block grid; the winning combination is then judged by a
    sample-exact comparison over the whole take, which a wrong combination does
    not survive.

    probe_mismatch is what says the fit is real. A combination is only ever
    chosen as the least bad of the grid, so a product that started a cue off a
    block boundary would leave the winner mismatching -- and that is a finding
    to report, not a reason to widen the search until something fits.

    Cost is the grid to the power of the members after the first, so this is for
    the two or three of a mix take and not for a full show.
    """
    derived, rate = _read(derived_path)
    base = signal_onset(derived_path)
    if base is None:
        return None
    probe = rate * probe_ms // 1000

    grid = [k * block for k in range(-max_blocks, max_blocks + 1)]
    combos = [[0]]
    for _ in members[1:]:
        combos = [c + [g] for c in combos for g in grid]

    best = None      # (err, origin, starts)
    for starts in combos:
        expected = expected_mix(members, probe, start_offsets=starts)
        # The anchor is member 0, and member 0 need not be the member that
        # started first: the reach forward carries the whole grid so a take
        # where a later member came in first is still inside the search.
        for cand in range(max(0, base - window),
                          base + window + max_blocks * block + 1):
            if cand + probe > len(derived):
                continue
            err = sum(abs(derived[cand + k] - expected[k])
                      for k in range(0, probe, 8))
            if best is None or err < best[0]:
                best = (err, cand, starts)
    if best is None:
        return None

    _, origin, starts = best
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
