# SPDX-License-Identifier: GPL-3.0
import os

import make_material as mm
from scenarios.av_sync import (AUDIO_CUE, AUDIO_MATERIAL, GROUP, VIDEO_CUE,
                               VIDEO_MATERIAL, AvSyncScenario)


def test_the_two_cues_are_children_of_one_timeline_group():
    # Asked to start in the same pass of the engine. Whether they then sound
    # together is the measurement; firing them one after the other over the
    # bridge would put the round trip inside the number.
    cues = AvSyncScenario().cues()
    assert len(cues) == 1
    top = cues[0]
    assert top["id"] == GROUP
    assert top["type"] == "group"
    assert top["group_mode"] == "timeline"
    assert [c["id"] for c in top["children"]] == [AUDIO_CUE, VIDEO_CUE]


def test_one_child_is_audio_and_the_other_video():
    kids = {c["id"]: c for c in AvSyncScenario().cues()[0]["children"]}
    assert kids[AUDIO_CUE]["type"] == "audio"
    assert kids[VIDEO_CUE]["type"] == "video"


def test_neither_child_waits_before_starting():
    # A pre-wait is exactly the quantity being measured. One left at a non-zero
    # default would be read as an offset of the product.
    for c in AvSyncScenario().cues()[0]["children"]:
        assert c["pre_wait_ms"] == 0


def test_both_children_send_to_the_bus_the_criteria_read():
    sc = AvSyncScenario()
    for c in sc.cues()[0]["children"]:
        sends = c["params"]["sends"]
        assert [s["bus"] for s in sends] == ["main"]
        assert sends[0]["level"] == 1.0
    assert [cr.bus for cr in sc.criteria] == ["main", "main"]


def test_neither_child_loops():
    # A second turn would put a second set of attacks in the stretch, and the
    # count check would refuse to read it.
    for c in AvSyncScenario().cues()[0]["children"]:
        assert c["params"]["loop"] is False
        assert c["params"]["play_count"] == 1


def test_the_video_material_is_not_the_shipped_clip():
    # The shipped clip is AAC at 44100, which is the whole reason this could
    # not be measured until now: OBS resamples it on the way in, and AAC adds
    # a priming delay the same size as the offset being looked for.
    assert VIDEO_MATERIAL.endswith(".mkv")
    assert "clip.mp4" not in VIDEO_MATERIAL


def test_the_stretch_lasts_as_long_as_the_material():
    # Shorter and the second pair of attacks never sounds, which reads as an
    # unmeasured criterion rather than as a truncated stretch.
    sc = AvSyncScenario()
    assert sc.duration() >= max(mm.VIDEO_ATTACKS_MS + mm.AUDIO_ATTACKS_MS) / 1000.0
    assert sc.duration() == mm.ATTACK_DURATION_MS / 1000.0


def test_the_offsets_are_judged_on_their_magnitude():
    # Signed quantities that have to stay near zero. Under a "max" bound a
    # large negative offset would pass.
    sc = AvSyncScenario()
    for b in sc.bounds.values():
        assert b.direction == "within"


def test_the_offset_is_allowed_a_block_and_the_drift_is_not():
    # Different questions. "Same block of the engine" is the property that
    # makes a video cue and an audio cue summable, and one block is its width.
    # Drift is not a width at all: both members are drained by the same clock,
    # the same count every block, so anything but zero means an under-run.
    sc = AvSyncScenario()
    assert sc.bounds["av offset samples"].limit == 1024
    assert sc.bounds["av offset drift samples"].limit == 0
    for b in sc.bounds.values():
        assert "s128" in b.origin and "PENDIENTE" not in b.origin


def test_a_stretch_it_cannot_read_comes_back_unmeasured(tmp_path):
    # Not zero. Zero is what a perfectly aligned take looks like.
    import array
    import wave
    p = str(tmp_path / "silent.wav")
    with wave.open(p, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(48000)
        w.writeframes(array.array("h", [0] * 48000).tobytes())
    sc = AvSyncScenario()
    assert sc._offset(p, "", sc) is None
    assert sc._drift(p, "", sc) is None


def test_it_reads_a_synthetic_stretch_with_a_known_offset(tmp_path):
    # End to end through the scenario's own readers, on a stretch built to have
    # one block of offset and no drift.
    import array
    import math
    import wave
    rate, period = 48000, 48000 // mm.ATTACK_HZ
    burst = rate * mm.ATTACK_TONE_MS // 1000
    a = array.array("h", [0] * (rate * 6))
    for start, at_ms in ((0, mm.AUDIO_ATTACKS_MS), (1024, mm.VIDEO_ATTACKS_MS)):
        for ms in at_ms:
            base = start + rate * ms // 1000
            for i in range(burst):
                a[base + i] += int(20000 * math.cos(2 * math.pi * (i % period) / period))
    p = str(tmp_path / "cut.wav")
    with wave.open(p, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(a.tobytes())
    sc = AvSyncScenario()
    assert sc._offset(p, "", sc) == 1024
    assert sc._drift(p, "", sc) == 0


def test_the_material_paths_are_absolute():
    # A take once ran with a broken cue and a silent bus because a material
    # path was relative to somewhere else (s121).
    assert os.path.isabs(AUDIO_MATERIAL)
    assert os.path.isabs(VIDEO_MATERIAL)
