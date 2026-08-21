# SPDX-License-Identifier: GPL-3.0
"""A region bigger than what one reader holds.

The reader keeps about thirty seconds; this loops thirty-five. Every turn has to
come off the disk while the ring is still serving the audio in front of it,
which is the one case where the prefetch has to win a race it cannot avoid.

It is a defect this project has had: before s121 a region this size dried a
block on every turn, because the wrap moved the head backwards and the ring only
fills forwards. The fix keeps a quarter of a ring's worth of the region's head in
memory and serves the turn from there while the window seeks back.

Read from the log alone. The material is a constant tone with no marks -- the
marked material is five seconds long, so a thirty-five second region cannot come
off it -- and without marks nothing here can speak about position or exactness.
What it does speak about is whether the reader survived, and with how much room.
"""
import os

from bounds import Bound
from read_criteria import read_log_text
from scenarios.base import Criterion, Scenario
from suite_show import audio_cue

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
MATERIAL = os.path.join(ROOT, "poc", "tools", "control-0-400hz.wav")
REGION_MS = (0, 35000)      # past the ring cap of one reader
TURNS = 2


class StreamingScenario(Scenario):
    def __init__(self):
        self._cue = None
        super().__init__(
            name="streaming",
            buses=["main"],
            criteria=[
                Criterion("dry stretches", self._dry, "main"),
                Criterion("prefetch slack ms", self._slack, "main"),
            ],
            bounds={
                "dry stretches": Bound(limit=0, direction="exact",
                                       origin="s121, decima tanda, box-a: 0 en "
                                              "3 vueltas de una region de 35 s"),
                # 492,0 ms of room at its worst, and 484,0 in s121 on a region
                # of the same size. Less than half of it is the limit: what
                # transfers to another machine is the margin, and this is the
                # scenario where a slower disk eats it first.
                "prefetch slack ms": Bound(limit=200.0, direction="min",
                                           origin="s123, undecima tanda, "
                                                  "DESKTOP-O01O7CH: 492,0 ms; "
                                                  "s121 midio 484,0"),
            })

    # ---- material and cues ----

    def material(self):
        return {"tone": MATERIAL}

    def cues(self):
        ls, le = REGION_MS
        return [audio_cue("suite-streaming", "suite streaming", MATERIAL,
                          {"loop": True, "play_count": 0, "loop_count": TURNS,
                           "loop_start_ms": ls, "loop_end_ms": le,
                           "media_in_ms": 0, "volume": 1.0})]

    def fires(self):
        return "suite-streaming"

    def build(self, panel):
        ls, le = REGION_MS
        cue_id = panel.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
                   "patch": {"name": "suite streaming", "target": MATERIAL},
                   "params_patch": {"loop": True, "play_count": 0,
                                    "loop_count": TURNS,
                                    "loop_start_ms": ls, "loop_end_ms": le,
                                    "media_in_ms": 0, "volume": 1.0}})
        self._cue = cue_id
        return cue_id

    def duration(self):
        ls, le = REGION_MS
        return TURNS * (le - ls) / 1000.0

    def teardown(self, panel):
        if self._cue:
            panel.cmd({"cmd": "remove_cue", "cue_id": self._cue})
            self._cue = None

    # ---- readings ----

    def _dry(self, cut, text, sc):
        return read_log_text(text)["dry_lines"]

    def _slack(self, cut, text, sc):
        """The least room the reader had while it depended on the disk.

        This is the scenario where that number means the most: the region does
        not fit, so every turn is a real race. None when nothing reported it,
        which here would itself be a surprise worth looking at.
        """
        slack = read_log_text(text)["slack_ms"]
        return min(slack) if slack else None
