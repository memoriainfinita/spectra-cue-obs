# SPDX-License-Identifier: GPL-3.0
"""Many cues at once: whether the engine holds, not whether the samples match.

Under load the question changes. A sample-for-sample comparison would need every
cue's start placed against every other, which is the mix scenario's question at
a size where a single misplacement makes the whole reading meaningless. What is
asked here is survival: did a reader run dry, how much room did the worst one
have, did libobs restart a source, and did the sum stay inside full scale.

The load varies; the length does not. Two batches whose load passes ran for
different times would not be comparable, and comparability is the point of a
regression net.

The bus peak is read off the derivation and not off the log. The plugin does
write a peak line, but only when the bus is destroyed -- on the way out of the
session, long after every scenario has been read -- so inside a batch that line
does not exist yet.
"""
import array
import os
import wave

from bounds import Bound
from read_criteria import read_log_text
from scenarios.base import Criterion, Scenario

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
# Different lengths on purpose: cues sharing one would put every seam and every
# refill in the same place, which is the easy case.
MATERIAL = [os.path.join(ROOT, "poc", "tools", "member-0-400hz.wav"),
            os.path.join(ROOT, "poc", "tools", "member-1-600hz.wav"),
            os.path.join(ROOT, "poc", "tools", "member-2-1000hz.wav"),
            os.path.join(ROOT, "poc", "tools", "member-3-1500hz.wav")]
REGIONS_MS = [(0, 2000), (0, 1500), (0, 1000), (0, 2500)]
RUN_S = 20.0


class LoadScenario(Scenario):
    def __init__(self, cues=8):
        self.cues = cues
        self._group = None
        super().__init__(
            name="load",
            buses=["main"],
            criteria=[
                Criterion("dry blocks", self._dry, "main"),
                Criterion("prefetch slack ms", self._slack, "main"),
                Criterion("restarts", self._restarts, "main"),
                Criterion("bus peak", self._peak, "main"),
            ],
            bounds={
                "dry blocks": Bound(limit=0, direction="exact",
                                    origin="s120, novena tanda, box-a"),
                "prefetch slack ms": Bound(limit=None, direction="min",
                                           origin="[PENDIENTE]"),
                "restarts": Bound(limit=0, direction="exact",
                                  origin="s120, novena tanda, box-a: cero en toda "
                                         "la sesion"),
                # Full scale, which is what the sink clips at. The margin is what
                # says how much room the show had left.
                "bus peak": Bound(limit=1.0, direction="max",
                                  origin="s120, novena tanda, box-a: 0,6104 con "
                                         "una cue y 0,4326 con tres"),
            })

    # ---- material and cues ----

    def material(self):
        return {f"tone {n}": MATERIAL[n % len(MATERIAL)] for n in range(self.cues)}

    def build(self, panel):
        group_id = panel.cmd({"cmd": "add_cue", "type": "group",
                              "mode": "timeline"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [group_id],
                   "patch": {"name": "suite load"}})
        for n in range(self.cues):
            ls, le = REGIONS_MS[n % len(REGIONS_MS)]
            child = panel.cmd({"cmd": "add_cue", "type": "audio",
                               "location": {"parent_id": group_id}})["data"]["cue_id"]
            panel.cmd({"cmd": "edit_cues", "cue_ids": [child],
                       "patch": {"name": f"load {n}",
                                 "target": MATERIAL[n % len(MATERIAL)],
                                 "pre_wait_ms": 0},
                       # The sum of N tones at unity would clip on its own, and a
                       # clipped sum would answer the bus-peak criterion with the
                       # scenario's own arithmetic. Each cue is trimmed so the
                       # sum stays inside full scale by construction.
                       "params_patch": {"loop": True, "play_count": 0,
                                        "loop_count": 0,
                                        "loop_start_ms": ls, "loop_end_ms": le,
                                        "media_in_ms": 0,
                                        "volume": round(1.0 / self.cues, 4)}})
        self._group = group_id
        return group_id

    def duration(self):
        return RUN_S

    def teardown(self, panel):
        if self._group:
            panel.cmd({"cmd": "remove_cue", "cue_id": self._group})
            self._group = None

    # ---- readings ----

    def _dry(self, cut, text, sc):
        return read_log_text(text)["dry_lines"]

    def _slack(self, cut, text, sc):
        """The worst room any reader had. None when nothing reported it: a loop
        held whole never raced the disk, and 0 there would read as starvation."""
        slack = read_log_text(text)["slack_ms"]
        return min(slack) if slack else None

    def _restarts(self, cut, text, sc):
        return read_log_text(text)["restarts"]

    def _peak(self, cut, text, sc):
        with wave.open(cut) as w:
            a = array.array("h")
            a.frombytes(w.readframes(w.getnframes()))
        if not a:
            return None
        return max(abs(v) for v in a) / 32768.0
