# SPDX-License-Identifier: GPL-3.0
"""The instrument against takes whose answer is known by construction.

Not against the product. s121 spent three rounds reading a real take through an
analyzer that returned the least bad of a family of equals, and the numbers went
into the record as a finding about the product. An instrument gets its own
answer first, from a take built to have one.
"""
import array
import os
import wave

import make_material as mm
from av_offset import (FLOOR, QUIET_MS, offsets_from_cut, onsets,
                       paired_offsets, read_mono)

RATE = 48000
AUDIO_MS = mm.AUDIO_ATTACKS_MS
VIDEO_MS = mm.VIDEO_ATTACKS_MS


def synth(audio_start, video_start, length_ms=6000, amp_video=20000):
    """A derivation where the two cues entered at KNOWN output samples.

    amp_video is a knob on purpose: the whole reason this instrument exists is
    that the level a video cue's audio comes back at is unmeasured, and a test
    that only ever feeds it equal levels would not show that it does not care.
    """
    out = array.array("h", [0] * (RATE * length_ms // 1000))
    period = RATE // mm.ATTACK_HZ
    burst = RATE * mm.ATTACK_TONE_MS // 1000
    import math
    for start, at_ms, amp in ((audio_start, AUDIO_MS, 20000),
                              (video_start, VIDEO_MS, amp_video)):
        for ms in at_ms:
            base = start + RATE * ms // 1000
            for i in range(burst):
                if 0 <= base + i < len(out):
                    out[base + i] += int(amp * math.cos(2 * math.pi * (i % period) / period))
    return out


def test_a_take_with_no_offset_reads_zero_twice():
    got = paired_offsets(synth(0, 0), RATE, AUDIO_MS, VIDEO_MS)
    assert got == [0, 0]


def test_a_known_offset_comes_back_exactly():
    # 1024 samples: one block of the engine. That was the size of a lead the
    # anchor was going to gain, and s128 discarded it with a number -- but the
    # resolution is what mattered here, and an instrument that cannot see one
    # block cannot see the class of defect this scenario is for.
    got = paired_offsets(synth(0, 1024), RATE, AUDIO_MS, VIDEO_MS)
    assert got == [1024, 1024]


def test_the_sign_says_who_is_late():
    assert paired_offsets(synth(500, 0), RATE, AUDIO_MS, VIDEO_MS) == [-500, -500]


def test_the_offset_does_not_move_with_the_video_level():
    # The one property that separates this from locate_mix. A member that came
    # back at a fifth of its level still lands where it landed.
    quiet = paired_offsets(synth(0, 700, amp_video=4000), RATE, AUDIO_MS, VIDEO_MS)
    assert quiet == [700, 700]


def test_drift_between_the_two_pairs_is_visible():
    # The second attack of the video material moved on its own: the two pairs
    # must not agree, or a drift would be averaged away into a smaller offset.
    take = synth(0, 0)
    moved = array.array("h", [0] * len(take))
    period = RATE // mm.ATTACK_HZ
    import math
    burst = RATE * mm.ATTACK_TONE_MS // 1000
    for ms in AUDIO_MS:
        base = RATE * ms // 1000
        for i in range(burst):
            moved[base + i] += int(20000 * math.cos(2 * math.pi * (i % period) / period))
    for n, ms in enumerate(VIDEO_MS):
        base = RATE * ms // 1000 + (0 if n == 0 else 960)
        for i in range(burst):
            moved[base + i] += int(20000 * math.cos(2 * math.pi * (i % period) / period))
    assert paired_offsets(moved, RATE, AUDIO_MS, VIDEO_MS) == [0, 960]


def test_a_cue_that_did_not_sound_is_unmeasured_not_zero():
    silent = synth(0, 0)
    for ms in VIDEO_MS:                      # wipe the video cue out entirely
        base = RATE * ms // 1000
        for i in range(RATE * mm.ATTACK_TONE_MS // 1000):
            silent[base + i] = 0
    assert paired_offsets(silent, RATE, AUDIO_MS, VIDEO_MS) is None


def test_an_offset_past_the_trust_window_is_unmeasured():
    # 600 ms of offset pairs each attack with a neighbour. The arithmetic would
    # still produce a number, and that number would be about the wrong events.
    assert paired_offsets(synth(0, RATE * 600 // 1000, length_ms=9000),
                          RATE, AUDIO_MS, VIDEO_MS) is None


def test_a_silent_stretch_is_unmeasured():
    assert paired_offsets(array.array("h", [0] * RATE), RATE, AUDIO_MS, VIDEO_MS) is None


def test_the_tones_own_zero_crossings_are_not_attacks():
    # A continuous 400 Hz burst dips under the floor twice per cycle. If quiet
    # were counted without a minimum, every cycle would read as a new attack.
    # And the step starts AT full amplitude, so the attack is sample 0 and not
    # a sample or two in: that is what makes the reading level-independent.
    period = RATE // mm.ATTACK_HZ
    import math
    tone = array.array("h", [int(20000 * math.cos(2 * math.pi * (i % period) / period))
                             for i in range(RATE)])
    assert onsets(tone, FLOOR, RATE * QUIET_MS // 1000) == [0]


def test_reads_the_real_generated_material_end_to_end(tmp_path):
    # The generator and the analyzer against each other: whatever make_attacks
    # writes is what paired_offsets expects to find, with no constant repeated
    # by hand in two places.
    a = str(tmp_path / "a.wav")
    v = str(tmp_path / "v.wav")
    mm.make_attacks(a, RATE, mm.ATTACK_HZ, 20000, AUDIO_MS,
                    mm.ATTACK_TONE_MS, mm.ATTACK_DURATION_MS)
    mm.make_attacks(v, RATE, mm.ATTACK_HZ, 20000, VIDEO_MS,
                    mm.ATTACK_TONE_MS, mm.ATTACK_DURATION_MS)
    sa, _ = read_mono(a)
    sv, _ = read_mono(v)
    mixed = array.array("h", [sa[i] + sv[i] for i in range(len(sa))])
    cut = str(tmp_path / "cut.wav")
    with wave.open(cut, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(mixed.tobytes())
    assert offsets_from_cut(cut, AUDIO_MS, VIDEO_MS) == [0, 0]
    assert os.path.exists(cut)
