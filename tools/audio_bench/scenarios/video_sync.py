# SPDX-License-Identifier: GPL-3.0
"""A video cue's audio: that its pan is applied.

Where it lands in TIME is not measured here, and is not guessed either. Placing
a video cue's audio against an audio cue's needs both members as files the
analyzer can subtract (derivation_origin.locate_mix), and what this clip carries
is AAC at 44100 that OBS resamples on its way in. An extraction of our own would
be a second resampler, and a disagreement between the two would be read as an
offset the product does not have. What would close it: a clip whose audio track
is the bench's own marked material, muxed at the mix rate -- then the marks
place it, the way they place everything else here.

This is the scenario that guards the defect the first task of this plan fixed.
With the new chain a video cue's pan reached nothing at all: the old path read
the source balance and attenuated the opposite channel, and the new one applied
gain only. Nothing but a measurement stops that coming back.

How the pan is read, given a MONO derivation. The tap writes channel 0, the left
one (derivation_tap.h), so the same cue is played twice inside one stretch: once
panned left, once right by the same amount. Panning away from channel 0
attenuates it by that amount and panning towards it changes nothing, so the
ratio between the two passes is the attenuation when the pan is applied and 1
when it is ignored. No stereo instrument is involved.

The pan is strong but not total, and that is not timidity. A hard pan empties
channel 0, and an empty stretch is not a second pass: it cannot be told from a
cue that never sounded, and the two must not share an answer. At 0.8 the second
pass is still there to be measured.

Reading it off a single pass was rejected for the same reason.

The plan offered channel_balance -- left against right on a stereo file -- and it
is not here, because there is no stereo file to read: writing an analyzer for an
instrument this project does not have would be code with no consumer, which is
what the previous task spent its time deleting.
"""
import array
import os
import time
import wave

from bounds import Bound
from scenarios.base import Criterion, Scenario
from suite_show import video_cue

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
CLIP = os.path.join(ROOT, "host", "data", "video", "clip.mp4")

PASS_S = 4.0            # each pass of the clip
GAP_S = 1.5             # silence between the two passes

LEFT = "suite-video-left"
RIGHT = "suite-video-right"
SILENCE = 200
GAP_MS = 400            # a gap has to be at least this long to split on


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        if w.getnchannels() > 1:
            a = array.array("h", a[::w.getnchannels()])
        return a, w.getframerate()


def _rms(seg):
    if not seg:
        return 0.0
    return (sum(float(v) * v for v in seg) / len(seg)) ** 0.5


def split_passes(path, gap_ms=GAP_MS):
    """The two audible stretches, split on the silence between them.

    None when there are not two: one pass, or none. None rather than a pair of
    empty halves, which would divide to something and be believed.
    """
    a, rate = _read(path)
    need = rate * gap_ms // 1000
    runs, start, quiet = [], None, 0
    for i, v in enumerate(a):
        if abs(v) < SILENCE:
            quiet += 1
            if start is not None and quiet >= need:
                runs.append((start, i - quiet + 1))
                start = None
            continue
        quiet = 0
        if start is None:
            start = i
    if start is not None:
        runs.append((start, len(a)))
    if len(runs) < 2:
        return None
    return [a[s:e] for s, e in runs[:2]]


def pass_level_ratio(path):
    """Level of the second pass over the first.

    Near 0 says the pan was applied and emptied the channel the tap writes; near
    1 says it reached nothing. None when the stretch does not carry two passes.
    """
    halves = split_passes(path)
    if halves is None:
        return None
    first = _rms(halves[0])
    if first <= 0.0:
        return None
    return _rms(halves[1]) / first


class VideoSyncScenario(Scenario):
    def __init__(self):
        # Left first, then right by the same amount. Not 1.0: see the note at
        # the top -- a hard pan leaves nothing for the second pass to be.
        self.pan = -0.8
        self.expected_ratio = 1.0 + self.pan     # 0.2 of the first pass
        self._cue = None
        super().__init__(
            name="video",
            buses=["main"],
            criteria=[
                Criterion("video pan applied", self._pan_applied, "main"),
            ],
            bounds={
                # 0,00058 away from the attenuation the pan asks for. A pan
                # that reached nothing -- the defect this exists for -- reads
                # 0,8, so a limit of 0,05 separates the two by a factor of 16.
                "video pan applied": Bound(limit=0.05, direction="max",
                                           origin="s123, undecima tanda, DESKTOP-O01O7CH: 0,00058"),
            })

    # ---- material and cues ----

    def material(self):
        return {"clip": CLIP}

    def pan_points(self, value):
        return [[0, value], [10000, value]]

    def cue_params(self, pan):
        return {"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
                "loop": False, "play_count": 1, "media_in_ms": 0,
                "automation": [{"target": "pan", "points": self.pan_points(pan)}]}

    def cues(self):
        return [video_cue(LEFT, "suite video left", CLIP,
                          self.cue_params(self.pan)),
                video_cue(RIGHT, "suite video right", CLIP,
                          self.cue_params(-self.pan))]

    def fires(self):
        return LEFT

    def build(self, panel):
        cue_id = panel.cmd({"cmd": "add_cue", "type": "video"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
                   "patch": {"name": "suite video", "target": CLIP},
                   "params_patch": self.cue_params(self.pan)})
        self._cue = cue_id
        return cue_id

    def during(self, panel):
        """La segunda pasada, panoramizada al otro lado, dentro del mismo tramo.

        Dos cues y no una editada a media pasada: el criterio lee la razon de
        RMS entre las dos pasadas y no como se pidieron, asi que el editor sale
        entero del camino de lo medido. Diferencia conocida contra el metodo
        viejo: la segunda cue entra en frio donde antes se re-disparaba
        caliente.
        """
        time.sleep(PASS_S)
        panel.cmd({"cmd": "stop_cue", "cue_id": LEFT})
        time.sleep(GAP_S)
        panel.cmd({"cmd": "play_cue", "cue_id": RIGHT})
        time.sleep(PASS_S)

    def duration(self):
        return PASS_S * 2 + GAP_S

    def teardown(self, panel):
        if self._cue:
            panel.cmd({"cmd": "remove_cue", "cue_id": self._cue})
            self._cue = None

    # ---- readings ----

    def _pan_applied(self, cut, text, sc):
        """Distance between the level the second pass kept and the one the pan
        asks for. Zero is a pan applied exactly; 0.8 is a pan that reached
        nothing."""
        ratio = pass_level_ratio(cut)
        return None if ratio is None else abs(ratio - self.expected_ratio)
