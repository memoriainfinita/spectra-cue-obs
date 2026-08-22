# SPDX-License-Identifier: GPL-3.0
"""The picture analyzer against files whose answer is built into them.

The validation that matters is the last one: a clip whose audio has been shifted
by a known number of milliseconds against its own flashes, which is exactly the
shape of the thing being measured. Reading a real take through an unvalidated
analyzer is how s121 put three rounds of wrong numbers into the record.
"""
import shutil
import subprocess

import pytest

import make_material as mm
from av_picture import LIT, flash_frames, frame_luma, picture_offset, probe_fps

ffmpeg = pytest.mark.skipif(shutil.which("ffmpeg") is None, reason="sin ffmpeg")


def _clip(tmp_path, at_ms, shift_ms=0, fps=60, duration_ms=None, name="c"):
    """A clip with flashes at `at_ms` and its audio attacks shifted by
    `shift_ms` against them. shift>0 puts the audio late, which is the sign
    convention picture_offset reports in."""
    duration_ms = duration_ms or (max(at_ms) + 1000)
    wav = str(tmp_path / f"{name}.wav")
    clip = str(tmp_path / f"{name}.mkv")
    mm.make_attacks(wav, 48000, mm.ATTACK_HZ, 20000, [ms + shift_ms for ms in at_ms],
                    mm.FLASH_TONE_MS, duration_ms)
    mm.make_flash_clip(clip, wav, at_ms, tone_ms=mm.FLASH_TONE_MS, fps=fps,
                       size="160x90")
    return clip


def test_flash_frames_needs_contrast_before_it_calls_anything_a_flash():
    # An all-dark take and an all-lit one are the same evidence: none.
    assert flash_frames([10] * 100) == []
    assert flash_frames([250] * 100) == []
    assert flash_frames([]) == []


def test_flash_frames_finds_the_first_lit_frame_of_each_run():
    luma = [0] * 10 + [255] * 5 + [0] * 10 + [255] * 5 + [0] * 10
    assert flash_frames(luma) == [10, 25]


def test_a_flicker_inside_one_flash_is_not_a_second_flash():
    # One dark frame in the middle of a lit run -- a dropped frame, a compressed
    # transition -- must not double the count and shift every later pairing.
    luma = [0] * 10 + [255] * 4 + [0] + [255] * 4 + [0] * 10
    assert flash_frames(luma) == [10]


def test_the_threshold_is_relative_to_the_take():
    # What reaches the recording is a composited canvas, and how much of it the
    # clip covers is the cue's geometry. A fixed absolute threshold would read a
    # small-but-real flash as no flash at all.
    luma = [20] * 10 + [90] * 5 + [20] * 10
    assert flash_frames(luma) == [10]
    assert LIT == 0.5


@ffmpeg
def test_probe_fps_reads_the_rate_off_the_file():
    import tempfile, os
    d = tempfile.mkdtemp()
    try:
        import pathlib
        clip = _clip(pathlib.Path(d), [200, 600], fps=30)
        assert probe_fps(clip) == pytest.approx(30.0)
    finally:
        shutil.rmtree(d, ignore_errors=True)


@ffmpeg
def test_frame_luma_gives_one_byte_per_frame(tmp_path):
    clip = _clip(tmp_path, [200, 600], fps=30, duration_ms=2000)
    luma = frame_luma(clip)
    assert 55 <= len(luma) <= 65          # ~2 s at 30 fps
    assert max(luma) > 200 and min(luma) < 40


@ffmpeg
def test_a_clip_with_audio_and_picture_aligned_reads_near_zero(tmp_path):
    clip = _clip(tmp_path, mm.flash_times_ms(), shift_ms=0,
                 duration_ms=mm.FLASH_DURATION_MS)
    got = picture_offset(clip)
    assert got is not None
    assert len(got.per_event_ms) == mm.FLASH_COUNT
    # Half a frame at 60 fps is 8,3 ms; ten spread phases bring the mean well
    # inside a couple of ms of the truth.
    assert abs(got.offset_ms) < 3.0, got.per_event_ms


@ffmpeg
def test_a_known_audio_delay_comes_back_as_that_delay(tmp_path):
    # 21 ms: one block of the engine, which is the whole quantity in question.
    # If the instrument could not resolve that, it could not be used for this.
    clip = _clip(tmp_path, mm.flash_times_ms(), shift_ms=21,
                 duration_ms=mm.FLASH_DURATION_MS)
    got = picture_offset(clip)
    assert got is not None
    assert got.offset_ms == pytest.approx(21.0, abs=3.0), got.per_event_ms


@ffmpeg
def test_the_sign_says_which_one_is_late(tmp_path):
    clip = _clip(tmp_path, mm.flash_times_ms(), shift_ms=-40,
                 duration_ms=mm.FLASH_DURATION_MS)
    got = picture_offset(clip)
    assert got is not None
    assert got.offset_ms == pytest.approx(-40.0, abs=4.0), got.per_event_ms


@ffmpeg
def test_a_take_that_lost_a_flash_is_unmeasured_not_averaged(tmp_path):
    # Nine flashes against ten attacks pairs every event after the missing one
    # with the wrong partner, and the mean of that is still a number.
    clip = _clip(tmp_path, mm.flash_times_ms(), duration_ms=mm.FLASH_DURATION_MS)
    assert picture_offset(clip, expect=mm.FLASH_COUNT + 1) is None


@ffmpeg
def test_the_spread_across_events_is_reported(tmp_path):
    # A mean with no spread beside it hides a take where one event was read
    # wrong: ten readings a frame apart and ten identical ones average the same.
    clip = _clip(tmp_path, mm.flash_times_ms(), duration_ms=mm.FLASH_DURATION_MS)
    got = picture_offset(clip)
    assert got.spread_ms > 0
    # The spread of a correct take is about one frame period: that is the
    # quantisation the ten phases exist to average out.
    assert got.spread_ms < 2 * 1000.0 / got.fps, got.per_event_ms
