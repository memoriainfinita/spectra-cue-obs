# SPDX-License-Identifier: GPL-3.0
"""Many cues at once: whether the engine holds, not whether the samples match.

Under load the question changes. A sample-for-sample comparison would need every
cue's start placed against every other, which is the mix scenario's question at
a size where a single misplacement makes the whole reading meaningless. What is
asked here is survival: did a reader run dry, did libobs restart a source, and
did the sum stay inside full scale.

The load varies; the length does not. Two batches whose load passes ran for
different times would not be comparable, and comparability is the point of a
regression net.

Prefetch slack is NOT among the criteria, and its absence is deliberate. The
plugin reports it per cue, and it reports n/a when the loop was held whole and
never raced the disk -- which is every cue here, because the regions are one to
two and a half seconds and a reader holds thirty. Measured on the eleventh
batch: n/a for all of them. A criterion that can never report is a criterion
that leaves every batch saying "some things were not measured", and the loop
scenario does measure slack, on the take where a reader does stream.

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
from suite_show import audio_cue, group_cue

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
        # El recuento se guarda como `count` y no como `cues`: el metodo cues()
        # lo taparia, y `sc.cues()` levantaria TypeError sobre un entero.
        self.count = cues
        self._group = None
        super().__init__(
            name="load",
            buses=["main"],
            criteria=[
                Criterion("dry blocks", self._dry, "main"),
                Criterion("restarts", self._restarts, "main"),
                Criterion("bus peak", self._peak, "main"),
            ],
            bounds={
                "dry blocks": Bound(limit=0, direction="exact",
                                    origin="s120, novena tanda, box-a"),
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
        return {f"tone {n}": MATERIAL[n % len(MATERIAL)] for n in range(self.count)}

    def cues(self):
        children = []
        for n in range(self.count):
            ls, le = REGIONS_MS[n % len(REGIONS_MS)]
            # La suma de N tonos al unity clipearia sola, y una suma clipeada
            # contestaria al criterio de pico de bus con la aritmetica del
            # escenario. Cada cue va recortada para que la suma quepa por
            # construccion.
            children.append(audio_cue(f"suite-load-{n}", f"load {n}",
                                      MATERIAL[n % len(MATERIAL)],
                                      {"loop": True, "play_count": 0,
                                       "loop_count": 0,
                                       "loop_start_ms": ls, "loop_end_ms": le,
                                       "media_in_ms": 0,
                                       "volume": round(1.0 / self.count, 4)},
                                      pre_wait_ms=0))
        return [group_cue("suite-load", "suite load", children)]

    def fires(self):
        return "suite-load"

    def build(self, panel):
        group_id = panel.cmd({"cmd": "add_cue", "type": "group",
                              "mode": "timeline"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [group_id],
                   "patch": {"name": "suite load"}})
        for n in range(self.count):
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
                                        "volume": round(1.0 / self.count, 4)}})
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

    def _restarts(self, cut, text, sc):
        return read_log_text(text)["restarts"]

    def _peak(self, cut, text, sc):
        with wave.open(cut) as w:
            a = array.array("h")
            a.frombytes(w.readframes(w.getnframes()))
        if not a:
            return None
        return max(abs(v) for v in a) / 32768.0
