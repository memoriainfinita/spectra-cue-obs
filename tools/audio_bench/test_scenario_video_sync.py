# SPDX-License-Identifier: GPL-3.0
import array
import math
import wave

import pytest

from scenarios.video_sync import (VideoSyncScenario, pass_level_ratio,
                                  split_passes)

RATE = 48000


def _tone(n, amp=1.0):
    return [int(amp * 20000 * math.sin(2 * math.pi * 480 * i / RATE)) for i in range(n)]


def _write(path, samples):
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())


def _two_passes(path, second_amp):
    gap = [0] * RATE
    _write(path, _tone(RATE) + gap + _tone(RATE, amp=second_amp))


def test_a_pan_that_attenuates_the_tapped_channel_reads_the_attenuation(tmp_path):
    # What a working pan of 0.8 gives: the pass panned away from channel 0 keeps
    # a fifth of the level of the one panned towards it.
    p = tmp_path / "d.wav"
    _two_passes(p, 0.2)
    assert pass_level_ratio(str(p)) == pytest.approx(0.2, abs=0.02)


def test_a_pan_hard_enough_to_empty_the_channel_cannot_be_read(tmp_path):
    # Why the scenario does not use a hard pan: an emptied channel is not a
    # second pass, and reads exactly like a cue that never sounded.
    p = tmp_path / "d.wav"
    _two_passes(p, 0.0)
    assert pass_level_ratio(str(p)) is None


def test_a_pan_that_reached_nothing_reads_near_one(tmp_path):
    # The defect this scenario exists for: the same audio in both passes,
    # because the pan was applied to nothing.
    p = tmp_path / "d.wav"
    _two_passes(p, 1.0)
    assert pass_level_ratio(str(p)) == pytest.approx(1.0, abs=0.02)


def test_a_half_pan_lands_between(tmp_path):
    p = tmp_path / "d.wav"
    _two_passes(p, 0.5)
    assert 0.4 < pass_level_ratio(str(p)) < 0.6


def test_a_stretch_with_one_pass_reports_nothing_rather_than_a_ratio(tmp_path):
    # One pass and a silent one divide to 0, which is exactly what a working
    # pan looks like. It must not be the answer.
    p = tmp_path / "d.wav"
    _write(p, _tone(RATE))
    assert split_passes(str(p)) is None
    assert pass_level_ratio(str(p)) is None


def test_a_silent_first_pass_reports_nothing_rather_than_dividing_by_it(tmp_path):
    p = tmp_path / "d.wav"
    _write(p, [0] * RATE + _tone(RATE))
    assert pass_level_ratio(str(p)) is None


def test_the_ratio_the_scenario_expects_matches_the_pan_it_asks_for():
    sc = VideoSyncScenario()
    assert sc.expected_ratio == pytest.approx(1.0 - abs(sc.pan))


def test_it_declares_only_what_it_can_read():
    # Where the audio lands in TIME is not this scenario's question and never
    # was: it needs its own material, because the shipped clip's audio is a
    # continuous tone and this one reads passes, not attacks. It lives in
    # scenarios/av_sync.py.
    assert {c.name for c in VideoSyncScenario().criteria} == {"video pan applied"}


def test_the_scenario_asks_for_a_pan_that_is_not_centred():
    # The defect this scenario exists for: with the new chain, a video cue's pan
    # was applied to nothing. A centred pan would pass either way.
    assert VideoSyncScenario().pan != 0.0


def test_the_two_passes_are_panned_to_opposite_sides():
    sc = VideoSyncScenario()
    first = sc.cue_params(sc.pan)["automation"][0]["points"][0][1]
    second = sc.cue_params(-sc.pan)["automation"][0]["points"][0][1]
    assert first == -second != 0.0
