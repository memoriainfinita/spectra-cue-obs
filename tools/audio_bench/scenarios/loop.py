# SPDX-License-Identifier: GPL-3.0
"""One audio cue looping the marked region, read criterion by criterion.

The readings are the ones read_criteria already does for a single take; what is
new here is that each one comes out as a number a bound can judge, instead of a
line of text a person reads.

The origin is located once per stretch and cached: locate scans up to 90 s of
audio and every criterion would otherwise pay for it again.
"""
import os

from bounds import Bound
from compare_derived import compare
from derivation_origin import locate, trim
from derived_marks import mark_runs
from expected_loop import expected_concat
from make_material import LOOP_END_MS, LOOP_START_MS, MARK_MS
from read_criteria import read_log_text, seam_reference
from suite_show import audio_cue
from scenarios.base import Criterion, Scenario
from seam_transients import seam_report

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
MATERIAL = os.path.join(ROOT, "poc", "tools", "material-48000.wav")
PERIOD_MS = LOOP_END_MS - LOOP_START_MS


def _trimmed(cut, source, loops):
    """The stretch, trimmed to where the cue's file position 0 landed.

    Returns (judged, exact) or None when there is no origin to trim from: a mute
    stretch, or one that never entered the region. None rather than 0, because 0
    is a valid origin and would be believed.
    """
    o = locate(cut, source, LOOP_START_MS, LOOP_END_MS)
    if o is None:
        return None
    span = RATE * PERIOD_MS // 1000
    length = RATE * LOOP_START_MS // 1000 + span * loops
    base = os.path.splitext(cut)[0]
    judged, exact = base + "-judged.wav", base + "-exact.wav"
    # One region of margin on the copy the marks are read from: without it the
    # trim cuts through the last turn's tail mark and the analyzer reports it
    # short, which is the trim's doing and would be written down as the path's.
    # The seams are read off a copy cut at exactly what was asked, because a
    # margin puts a seam in the silence that follows and reads the step into it
    # as a transient.
    trim(cut, judged, o.sample, length + span)
    trim(cut, exact, o.sample, length)
    return judged, exact


def period_ms(derived, source, loops=3):
    """Milliseconds between consecutive head marks.

    Judged against a concatenation whose period is known by construction, never
    against its own output: locate_mix passed its own tests and answered
    backwards (s121).
    """
    prepared = _trimmed(derived, source, loops)
    if prepared is None:
        return []
    starts = [s for s, _ in mark_runs(prepared[0], RATE, "head")]
    return [round((b - a) * 1000.0 / RATE, 1) for a, b in zip(starts, starts[1:])]


class LoopScenario(Scenario):
    def __init__(self, loops=5):
        self.loops = loops
        self._cue = None
        self._prepared = {}
        super().__init__(
            name="loop",
            buses=["main"],
            criteria=[
                Criterion("C1 marks short", self._marks_short, "main"),
                Criterion("C2 period drift ms", self._period_drift, "main"),
                Criterion("C3 seam peak", self._seam_peak, "main"),
                Criterion("C6 not exact", self._not_exact, "main"),
                Criterion("dry stretches", self._dry, "main"),
                Criterion("prefetch slack ms", self._slack, "main"),
            ],
            bounds={
                "C1 marks short": Bound(limit=0, direction="exact",
                                        origin="s120, novena tanda, box-a"),
                # The plan wrote this as "period at most 2000.5 ms". That reads
                # 1963 -- what the old path gave in s114 -- as a pass, because it
                # is under the limit. What has to stay small is the DISTANCE from
                # the asked period, in either direction.
                #
                # One millisecond, not the half the plan asked for: mark_runs
                # steps 48 samples and says so, and a concatenation exact by
                # construction already reads one step out on its first period.
                # A bound under the instrument's own resolution fails on the
                # instrument, which is the kind of red nobody can act on.
                "C2 period drift ms": Bound(limit=1.0, direction="max",
                                            origin="s120 novena tanda + the 1 ms "
                                                   "step of derived_marks"),
                # 523, the same peak a concatenation correct by construction
                # gives (s120). Zero is not reachable: the seam joins two marks
                # at a zero crossing with different slopes. The limit is the
                # reference with room, not the measurement.
                "C3 seam peak": Bound(limit=700, direction="max",
                                      origin="s123, undecima tanda, DESKTOP-O01O7CH: 523, igual que la "
                                             "referencia correcta de s120"),
                "C6 not exact": Bound(limit=0, direction="exact",
                                      origin="s120, novena tanda, box-a"),
                "dry stretches": Bound(limit=0, direction="exact",
                                       origin="s120, novena tanda, box-a"),
                # 994,7 ms of room at its worst, and 978,7 in s120. Half of it
                # is the limit: what transfers to another machine is the margin,
                # and a slower disk eats margin before it starves a reader.
                "prefetch slack ms": Bound(limit=400.0, direction="min",
                                           origin="s123, undecima tanda, DESKTOP-O01O7CH: 994,7 ms; "
                                                  "s120 midio 978,7"),
            })

    # ---- material and cues ----

    def material(self):
        return {"marked": MATERIAL}

    def cues(self):
        return [audio_cue("suite-loop", "suite loop", MATERIAL,
                          {"loop": True, "play_count": 0,
                           "loop_count": self.loops,
                           "loop_start_ms": LOOP_START_MS,
                           "loop_end_ms": LOOP_END_MS,
                           "media_in_ms": 0, "volume": 1.0})]

    def fires(self):
        return "suite-loop"

    def build(self, panel):
        cue_id = panel.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
                   "patch": {"name": "suite loop", "target": MATERIAL},
                   "params_patch": {"loop": True, "play_count": 0,
                                    "loop_count": self.loops,
                                    "loop_start_ms": LOOP_START_MS,
                                    "loop_end_ms": LOOP_END_MS,
                                    "media_in_ms": 0, "volume": 1.0}})
        self._cue = cue_id
        return cue_id

    def duration(self):
        return LOOP_END_MS / 1000.0 + self.loops * (PERIOD_MS / 1000.0)

    def teardown(self, panel):
        if self._cue:
            panel.cmd({"cmd": "remove_cue", "cue_id": self._cue})
            self._cue = None

    # ---- readings ----

    def _cuts(self, cut):
        key = (cut, os.path.getmtime(cut))
        if key not in self._prepared:
            self._prepared[key] = _trimmed(cut, MATERIAL, self.loops)
        return self._prepared[key]

    def _marks_short(self, cut, text, sc):
        """How many marks came up short. Zero is the pass; a count says how bad."""
        prepared = self._cuts(cut)
        if prepared is None:
            return None
        judged = prepared[0]
        short = 0
        for kind in ("head", "tail"):
            for s, e in mark_runs(judged, RATE, kind):
                if (e - s) * 1000.0 / RATE < MARK_MS - 2:
                    short += 1
        return short

    def _period_drift(self, cut, text, sc):
        """The worst distance from the asked period, in either direction."""
        periods = period_ms(cut, MATERIAL, self.loops)
        if not periods:
            return None
        return max(abs(p - PERIOD_MS) for p in periods)

    def _seam_peak(self, cut, text, sc):
        prepared = self._cuts(cut)
        if prepared is None:
            return None
        peak, _ = seam_report(prepared[1], [(MATERIAL, LOOP_START_MS, LOOP_END_MS)])
        return peak

    def _not_exact(self, cut, text, sc):
        """0 when the stretch matches the concatenation sample for sample."""
        prepared = self._cuts(cut)
        if prepared is None:
            return None
        r = compare(prepared[0], MATERIAL, LOOP_START_MS, LOOP_END_MS, self.loops)
        return 0 if r.exact else 1

    def _dry(self, cut, text, sc):
        return read_log_text(text)["dry_lines"]

    def _slack(self, cut, text, sc):
        """The worst room the reader had. None when nothing reported it: a loop
        held whole never raced the disk, and reporting 0 there would read as a
        starving reader."""
        slack = read_log_text(text)["slack_ms"]
        return min(slack) if slack else None


# Named so the reference reading is reachable from a batch that wants to print
# it: a correct concatenation of this material gives peak 523 over background
# 118 (s120), which is what "zero transients" has to be read against.
def seam_reference_peak(loops, out_path):
    members = [(MATERIAL, LOOP_START_MS, LOOP_END_MS)]
    peak, background = seam_reference(
        expected_concat(MATERIAL, LOOP_START_MS, LOOP_END_MS, loops),
        members, out_path)
    return peak, background
