# SPDX-License-Identifier: GPL-3.0
"""One cue into two buses, each with its own trim.

What this asks: whether each bus received what its send says it should, and
whether a second bus receives anything at all -- the routing table is the piece
the whole mix hangs off, and a send that silently goes nowhere looks like a
quiet show rather than like a defect.

The levels are read upstream of the bus source's own volume: the tap sits where
the clock hands the mix over, and libobs applies the bus source's volume and
mute after that. So the numbers here answer for the SENDS, and a bus fader left
anywhere would not move them. The buses are therefore left at unity, and saying
so is cheaper than measuring something the derivation cannot see.

No exactness criterion: a trim other than unity moves every sample by design.
"""
import os

from bounds import Bound
from derivation_origin import head_origin, trim
from envelope_shape import envelope_error
from make_material import LOOP_START_MS
from scenarios.base import Criterion, Scenario
from suite_show import audio_cue

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
MATERIAL = os.path.join(ROOT, "poc", "tools", "material-48000.wav")

# El id del bus tal como lo declara el show de la suite. Antes era el NOMBRE
# ("FX") porque el bus lo creaba add_bus acunando su propio id, y habia que
# resolverlo contra el snapshot. Ahora lo declara el show.
FX_BUS = "fx"
SENDS = {"main": 1.0, FX_BUS: 0.5}
JUDGED_MS = 2000        # from the origin on; the material is 5 s long


class RoutingScenario(Scenario):
    def __init__(self):
        self._cue = None
        super().__init__(
            name="routing",
            buses=["main", FX_BUS],
            criteria=[
                Criterion("main send level error",
                          lambda cut, text, sc: sc.level_error(cut, "main"), "main"),
                Criterion("fx send level error",
                          lambda cut, text, sc: sc.level_error(cut, FX_BUS), FX_BUS),
            ],
            bounds={
                # 0,0087 and 0,0043 of level measured. A send that reached
                # nothing reads as its whole trim -- 1.0 and 0.5 -- so anything
                # under a tenth is decisively "the send arrived".
                "main send level error": Bound(limit=0.05, direction="max",
                                               origin="s123, undecima tanda, DESKTOP-O01O7CH: 0,0087"),
                "fx send level error": Bound(limit=0.05, direction="max",
                                             origin="s123, undecima tanda, DESKTOP-O01O7CH: 0,0043"),
            })

    # ---- material and cues ----

    def material(self):
        return {"marked": MATERIAL}

    def cue_params(self):
        return {"volume": 1.0,
                "sends": [{"bus": bus, "level": level}
                          for bus, level in SENDS.items()],
                "loop": False, "play_count": 1, "media_in_ms": 0}

    def cues(self):
        return [audio_cue("suite-routing", "suite routing", MATERIAL,
                          self.cue_params())]

    def fires(self):
        return "suite-routing"

    def build(self, panel):
        # A send names the bus by id, and the second bus was created by add_bus,
        # which mints its own. Resolve off the snapshot, by id or by name and
        # case-insensitively: the show calls the first bus "main" and names its
        # source "Main".
        handles = {}
        for b in panel.snap().get("buses", []):
            handles[b["id"].lower()] = b["id"]
            handles.setdefault(b["name"].lower(), b["id"])
        sends = [{"bus": handles.get(bus.lower(), bus), "level": level}
                 for bus, level in SENDS.items()]
        cue_id = panel.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        params = dict(self.cue_params())
        params["sends"] = sends
        panel.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
                   "patch": {"name": "suite routing", "target": MATERIAL},
                   "params_patch": params})
        self._cue = cue_id
        return cue_id

    def duration(self):
        return 5.0

    def teardown(self, panel):
        if self._cue:
            panel.cmd({"cmd": "remove_cue", "cue_id": self._cue})
            self._cue = None

    # ---- readings ----

    def level_error(self, cut, bus):
        """How far the level on this bus is from the trim its send declares.

        The origin comes from the head mark alone: under a trim the samples do
        not match the source, so the refined fit has nothing to fit against.
        """
        o = head_origin(cut, RATE, LOOP_START_MS)
        if o is None:
            return None
        judged = os.path.splitext(cut)[0] + f"-{bus}-judged.wav"
        trim(cut, judged, o, RATE * JUDGED_MS // 1000)
        return envelope_error(judged, MATERIAL, [[0, SENDS[bus]]], RATE)
