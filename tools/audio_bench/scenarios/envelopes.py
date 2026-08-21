# SPDX-License-Identifier: GPL-3.0
"""A fade and a transport move, on one cue.

Neither exactness criterion is read here, and that is the point: a fade moves
every sample on purpose, so a sample-for-sample comparison against the file
fails on scale rather than on position. What can be judged is the SHAPE of the
gain that came out (envelope_shape) and where playback landed after a seek.

The seek is read off the silence the pause leaves in the derivation. The tap
keeps writing while the cue is paused, so the stretch carries a gap; playback
resumes at the first sample after it, and the head mark of the material then
falls exactly as far from that sample as the seek fell short of the mark. No
wall clock is involved, which is what makes it a reading of the audio rather
than of the harness.
"""
import array
import os
import time
import wave

from bounds import Bound
from derivation_origin import head_origin, trim
from derived_marks import mark_runs
from envelope_shape import envelope_error
from make_material import LOOP_START_MS
from scenarios.base import Criterion, Scenario
from suite_show import audio_cue

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
MATERIAL = os.path.join(ROOT, "poc", "tools", "material-48000.wav")

FADE_END_MS = 2000          # the volume lane runs 0 -> 1 over this
PAUSE_AT_S = 2.5            # into playback, safely past the fade
SEEK_TO_MS = 900            # 100 ms before the head mark of the material
SILENCE = 200               # same guard as the other readers
GAP_MS = 200                # a pause has to leave at least this much silence


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        if w.getnchannels() > 1:
            a = array.array("h", a[::w.getnchannels()])
        return a, w.getframerate()


def resume_sample(path, gap_ms=GAP_MS):
    """First sample after the silence the pause left.

    None when no gap that long is there: the cue was never paused, or the
    stretch is silent throughout. None rather than 0, because 0 is where a
    stretch that was never paused would start and would be believed.

    What it finds is the first AUDIBLE sample, which lands a sample or two after
    the true resume when the material happens to come back at a zero crossing.
    That is under a tenth of a millisecond and well inside the resolution of
    everything read off it.
    """
    a, rate = _read(path)
    need = rate * gap_ms // 1000
    run, seen_audio = 0, False
    for i, v in enumerate(a):
        if abs(v) < SILENCE:
            run += 1
            continue
        if seen_audio and run >= need:
            return i
        seen_audio = True
        run = 0
    return None


def seek_error_ms(path, seek_to_ms=SEEK_TO_MS, mark_ms=LOOP_START_MS):
    """How far the audio after the seek is from where the seek asked for.

    Positive or negative milliseconds; the caller judges the size. None when the
    resume or the mark could not be found.
    """
    at = resume_sample(path)
    if at is None:
        return None
    base = os.path.splitext(path)[0] + "-resumed.wav"
    trim(path, base, at)
    starts = [s for s, _ in mark_runs(base, RATE, "head")]
    if not starts:
        return None
    observed_ms = starts[0] * 1000.0 / RATE
    return observed_ms - (mark_ms - seek_to_ms)


class EnvelopeScenario(Scenario):
    def __init__(self):
        self._cue = None
        super().__init__(
            name="envelopes",
            buses=["main"],
            criteria=[
                Criterion("envelope error", self._envelope, "main"),
                Criterion("seek position error ms", self._seek, "main"),
            ],
            bounds={
                # 0,0049 of gain measured. The limit is well above it: the
                # reading is an RMS ratio over 10 ms windows, and the last
                # window of a fade is read against a gain that moved inside it.
                "envelope error": Bound(limit=0.05, direction="max",
                                        origin="s123, undecima tanda, DESKTOP-O01O7CH: 0,0049"),
                # 1 ms, which IS the resolution of mark_runs: this cannot read
                # better than a step. Five of them is the limit.
                "seek position error ms": Bound(limit=5.0, direction="max",
                                                origin="s123, undecima tanda, DESKTOP-O01O7CH: 1 ms, un paso "
                                                       "de derived_marks"),
            })

    # ---- material and cues ----

    def material(self):
        return {"marked": MATERIAL}

    def points(self):
        return [[0, 0.0], [FADE_END_MS, 1.0]]

    def cue_params(self):
        """What build() sends, so a test can hold the declaration against it."""
        return {"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
                "loop": False, "play_count": 1, "media_in_ms": 0,
                "automation": [{"target": "volume", "points": self.points()}]}

    def cues(self):
        return [audio_cue("suite-envelopes", "suite envelopes", MATERIAL,
                          self.cue_params())]

    def fires(self):
        return "suite-envelopes"

    def build(self, panel):
        cue_id = panel.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        panel.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
                   "patch": {"name": "suite envelopes", "target": MATERIAL},
                   "params_patch": self.cue_params()})
        self._cue = cue_id
        return cue_id

    def during(self, panel):
        """Pause, seek back to just before the head mark, resume."""
        time.sleep(PAUSE_AT_S)
        panel.cmd({"cmd": "pause_cue", "cue_id": self._cue})
        time.sleep(GAP_MS * 2 / 1000.0)
        panel.cmd({"cmd": "seek_cue", "cue_id": self._cue, "position_ms": SEEK_TO_MS})
        panel.cmd({"cmd": "resume_cue", "cue_id": self._cue})

    def duration(self):
        return 8.0

    def teardown(self, panel):
        if self._cue:
            panel.cmd({"cmd": "remove_cue", "cue_id": self._cue})
            self._cue = None

    # ---- readings ----

    def _envelope(self, cut, text, sc):
        """The fade, read against the lane that was programmed.

        The origin comes from the head mark alone, not from the refined fit: the
        fit compares samples against the source, and under a fade every sample
        differs by design.
        """
        o = head_origin(cut, RATE)
        if o is None:
            return None
        judged = os.path.splitext(cut)[0] + "-judged.wav"
        trim(cut, judged, o, RATE * FADE_END_MS // 1000)
        return envelope_error(judged, MATERIAL, self.points(), RATE)

    def _seek(self, cut, text, sc):
        err = seek_error_ms(cut)
        return None if err is None else abs(err)
