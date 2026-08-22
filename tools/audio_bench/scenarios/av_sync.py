# SPDX-License-Identifier: GPL-3.0
"""Where a video cue's audio lands against an audio cue's, in samples.

The gap this closes was declared in s123 and stated in scenarios/video_sync.py:
placing the two in time needs both members as something the analyzer can read,
and the clip the project ships carries AAC at 44100 that OBS resamples on the
way in. The material is now built for the question -- see make_material.
make_attacks and make_marked_clip -- and the instrument is av_offset, which
reads attacks over silence and so needs neither an exact sum nor an agreement
about level.

Why it is a scenario of its own rather than another stretch of video_sync: that
one plays the shipped clip, whose audio is a continuous tone, and a continuous
tone reads as an attack. Two questions sharing one cut would leave this one
counting the other's passes.

What the number is FOR. Our buses hand libobs audio with no lead at all: block N
is stamped for the wall time it is rendered at (audio_clock.cpp:35-38), and
libobs adds global buffering whenever a source's oldest unconsumed sample is
older than the window being mixed (obs-audio.c:673-675). That buffering is
monotonic for the session and has been measured at 149 ms. Giving a block of
lead fixes it and costs 21,3 ms of our audio against everything OBS shows. This
scenario is what says whether those 21,3 ms land on top of an offset that is
already there or cancel one -- and afterwards, it is what stops either coming
back unnoticed.

The two cues are children of one timeline group, so they are asked to start in
the same pass of the engine. Whether they then SOUND together is the measurement
and never an assumption: that exact defect has happened here before, with a
group's children going out at 0, +2048 and +3072 (s121).
"""
import os

from av_offset import offsets_from_cut
from bounds import Bound
from make_material import AUDIO_ATTACKS_MS, ATTACK_DURATION_MS, VIDEO_ATTACKS_MS
from scenarios.base import Criterion, Scenario
from suite_show import audio_cue, group_cue, video_cue

RATE = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))
AUDIO_MATERIAL = os.path.join(ROOT, "poc", "tools", "attacks-audio.wav")
VIDEO_MATERIAL = os.path.join(ROOT, "poc", "tools", "attacks-video.mkv")

GROUP = "suite-av"
AUDIO_CUE = "suite-av-audio"
VIDEO_CUE = "suite-av-video"


def _params():
    return {"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
            "loop": False, "play_count": 1, "media_in_ms": 0}


class AvSyncScenario(Scenario):
    def __init__(self):
        self._read = {}
        super().__init__(
            name="av",
            buses=["main"],
            criteria=[
                Criterion("av offset samples", self._offset, "main"),
                Criterion("av offset drift samples", self._drift, "main"),
            ],
            bounds={
                # Both limits are None until the first batch takes them, which
                # leaves the criteria unmeasured (exit 2) with the numbers in
                # the report. That is how every bound in this suite was born; a
                # limit invented before the first reading is a limit nobody can
                # tell demanding from generous.
                "av offset samples":
                    Bound(limit=None, direction="within",
                          origin="[PENDIENTE] primera tanda con material de ataques"),
                "av offset drift samples":
                    Bound(limit=None, direction="within",
                          origin="[PENDIENTE] primera tanda con material de ataques"),
            })

    # ---- material and cues ----

    def cues(self):
        return [group_cue(GROUP, "suite av", [
            audio_cue(AUDIO_CUE, "suite av audio", AUDIO_MATERIAL, _params()),
            video_cue(VIDEO_CUE, "suite av video", VIDEO_MATERIAL, _params()),
        ])]

    def fires(self):
        return GROUP

    def duration(self):
        return ATTACK_DURATION_MS / 1000.0

    # ---- readings ----

    def _offsets(self, cut):
        key = (cut, os.path.getmtime(cut))
        if key not in self._read:
            self._read[key] = offsets_from_cut(cut, AUDIO_ATTACKS_MS, VIDEO_ATTACKS_MS)
        return self._read[key]

    def _offset(self, cut, text, sc):
        """The first pair: the video cue's start minus the audio cue's.

        Positive means the video cue's audio is late. The first pair and not an
        average of the two, because it is the one nearest the fire instant and
        so the one least mixed up with drift -- which the other criterion
        reports on its own.
        """
        got = self._offsets(cut)
        return None if got is None else got[0]

    def _drift(self, cut, text, sc):
        """How much the offset moved over the two seconds between the pairs."""
        got = self._offsets(cut)
        return None if got is None else got[1] - got[0]
