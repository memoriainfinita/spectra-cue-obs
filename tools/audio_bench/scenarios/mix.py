# SPDX-License-Identifier: GPL-3.0
"""N cues under one timeline group, mixed into one bus.

What this asks: whether the sum the bus handed over is the sum of the cues, and
whether children that start in the same pass of the engine land on the same
block. The second one is a defect this project has already had -- a voice became
audible at the end of its own preparation and the children went out in series,
0, +2048, +3072 (s121) -- so it is measured, never assumed.

The material is a constant tone per member, each a different frequency, and the
regions are deliberately of different lengths: members sharing one would put
every seam in the same place, which is the easy case.
"""
import os
import wave

from bounds import Bound
from derivation_origin import locate_mix, trim
from expected_mix import compare_mix
from scenarios.base import Criterion, Scenario
from suite_show import audio_cue, group_cue

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
# Named here rather than imported from the single take: that take is retired at
# the end of this plan, and the suite must not go with it.
MEMBER_MATERIAL = [os.path.join(ROOT, "poc", "tools", "member-0-400hz.wav"),
                   os.path.join(ROOT, "poc", "tools", "member-1-600hz.wav"),
                   os.path.join(ROOT, "poc", "tools", "member-2-1000hz.wav")]
# All inside what one reader holds: this scenario asks whether N cues mix, and a
# member whose region does not fit its ring drags in a second question -- the
# streaming wrap -- that makes neither of them readable.
MEMBER_REGIONS_MS = [(0, 2000), (0, 1500), (0, 1000)]


def _duration_ms(path):
    with wave.open(path) as w:
        return w.getnframes() * 1000 // w.getframerate()


def start_offsets(derived, members, regions=None):
    """Where each member started, in samples after the earliest one.

    With no regions given, each member is taken whole: the synthetic takes this
    is validated against are plain tones with no loop.

    Returns None when nothing could be placed -- a silent stretch. None rather
    than a list of zeros, which is what a perfectly aligned take looks like.
    """
    if regions is None:
        regions = [(0, _duration_ms(p)) for p in members]
    ms = [(p, ls, le) for p, (ls, le) in zip(members, regions)]
    o = locate_mix(derived, ms)
    return None if o is None else o.starts


class MixScenario(Scenario):
    def __init__(self, members=3):
        self.members = members
        self._group = None
        self._starts = {}
        super().__init__(
            name="mix",
            buses=["main"],
            criteria=[
                Criterion("C7 differing samples", self._differing, "main"),
                Criterion("start alignment samples", self._alignment, "main"),
            ],
            bounds={
                "C7 differing samples": Bound(limit=0, direction="exact",
                                              origin="s120, novena tanda, box-a: "
                                                     "3 cues, 0 of 1.920.000"),
                "start alignment samples": Bound(limit=0, direction="exact",
                                                 origin="s121, decima tanda, box-a"),
            })

    # ---- material and cues ----

    def material(self):
        return {f"member {n}": MEMBER_MATERIAL[n] for n in range(self.members)}

    def cues(self):
        """Un grupo timeline arranca a todos sus hijos a la vez, y el pre-wait
        de cada uno es su desfase."""
        children = []
        for n in range(self.members):
            ls, le = MEMBER_REGIONS_MS[n]
            # pre_wait_ms es campo de cue y no param (show_io.cpp). Cero es el
            # default; se declara porque la pregunta del escenario es si los
            # hijos arrancan juntos, y una suposicion que decide la respuesta
            # va a la vista.
            children.append(audio_cue(f"suite-mix-{n}", f"member {n}",
                                      MEMBER_MATERIAL[n],
                                      {"loop": True, "play_count": 0,
                                       "loop_count": self.loops(),
                                       "loop_start_ms": ls, "loop_end_ms": le,
                                       "media_in_ms": 0, "volume": 1.0},
                                      pre_wait_ms=0))
        return [group_cue("suite-mix", "suite mix", children)]

    def fires(self):
        return "suite-mix"

    def build(self, panel):
        """A timeline group starts every child at once and each child's pre-wait
        is its offset, which is the only way through the bridge to fire N cues
        without N round trips between them."""
        group_id = panel.cmd({"cmd": "add_cue", "type": "group",
                              "mode": "timeline"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [group_id],
                   "patch": {"name": "suite mix"}})
        for n in range(self.members):
            ls, le = MEMBER_REGIONS_MS[n]
            # parent_id lives inside `location` (bridge_commands.cpp): at the top
            # level of the body it is read by nobody, and the cue lands at the
            # end of the active list instead of inside the group. Silently.
            child = panel.cmd({"cmd": "add_cue", "type": "audio",
                               "location": {"parent_id": group_id}})["data"]["cue_id"]
            # pre_wait_ms is a cue field and not a param (show_io.cpp), and in a
            # timeline group it is the child's offset. Zero is the default; it is
            # stated because the whole question is whether the children start
            # together, and an assumption that decides the answer belongs in sight.
            panel.cmd({"cmd": "edit_cues", "cue_ids": [child],
                       "patch": {"name": f"member {n}",
                                 "target": MEMBER_MATERIAL[n], "pre_wait_ms": 0},
                       "params_patch": {"loop": True, "play_count": 0,
                                        "loop_count": self.loops(),
                                        "loop_start_ms": ls, "loop_end_ms": le,
                                        "media_in_ms": 0, "volume": 1.0}})
        self._group = group_id
        return group_id

    def loops(self):
        return 5

    def duration(self):
        longest = max(le - ls for ls, le in MEMBER_REGIONS_MS[:self.members])
        return self.loops() * longest / 1000.0

    def teardown(self, panel):
        if self._group:
            # Removing the group takes its children with it.
            panel.cmd({"cmd": "remove_cue", "cue_id": self._group})
            self._group = None

    # ---- readings ----

    def _members(self):
        return [(MEMBER_MATERIAL[n], *MEMBER_REGIONS_MS[n])
                for n in range(self.members)]

    def _origin(self, cut):
        key = (cut, os.path.getmtime(cut))
        if key not in self._starts:
            self._starts[key] = locate_mix(cut, self._members())
        return self._starts[key]

    def judged_samples(self):
        longest = max(le - ls for ls, le in MEMBER_REGIONS_MS[:self.members])
        return RATE * longest * self.loops() // 1000

    def _differing(self, cut, text, sc):
        """How many samples of the sum are not what the members add up to.

        Trimmed to the turns that were asked for before comparing. Without the
        trim the tail after the cues stop is compared against material that
        keeps going, and the whole stretch fails: measured on the first real
        batch, 159.958 differing samples untrimmed against 0 in 480.000
        trimmed, on the same take.
        """
        o = self._origin(cut)
        if o is None:
            return None
        judged = os.path.splitext(cut)[0] + "-judged.wav"
        trim(cut, judged, o.sample, self.judged_samples())
        r = compare_mix(judged, self._members(), start_offsets=o.starts)
        return r.differing

    def _alignment(self, cut, text, sc):
        """The furthest a member started from the earliest one, in samples."""
        o = self._origin(cut)
        if o is None:
            return None
        return max(o.starts)
