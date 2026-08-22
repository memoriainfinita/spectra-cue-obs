# SPDX-License-Identifier: GPL-3.0
"""How far the product's audio lands from its own picture, read off a recording.

This is the quantity scenarios/av_sync.py explicitly cannot see. That one reads
the bus derivation, where a video cue's audio and an audio cue's both arrive
through the same sink with the same timestamp -- so anything that moves our
buses in time moves both, and the difference stays where it was. The picture is
not in the derivation at all.

The trick is to put the two in ONE file. make_material.make_flash_clip writes a
clip that is black but for a full-frame flash at each of the instants where its
audio track has an attack, aligned in the file by construction. Play it as a
video cue, record the program, and any distance between flash and attack in the
recording was put there by the product: the picture goes out through an OBS
channel and the audio through our bus, our clock and our timestamp.

Nothing outside the file is trusted. No clock is compared across processes, and
the take needs no synchronisation of its own.

Resolution, and why there are ten events. A flash can only be seen on the frame
that carries it, so one event is quantised to the recording's frame period --
16,7 ms at 60 fps, 33,3 at 30 -- which alone cannot resolve the 21,3 ms a block
of anchor lead is worth. The ten events are spaced so their sub-frame phases
spread across a frame, and the mean of ten quantised readings recovers what a
single one cannot. The quantisation is also BIASED, not just noisy: the first
frame showing the flash is the first one at or after it, so every reading is
late by a uniform draw over one frame period. Half a frame comes back off the
mean, and that is a correction, not a fudge.
"""
import array
import json
import os
import subprocess
import tempfile
import wave
from dataclasses import dataclass

from av_offset import FLOOR, QUIET_MS, onsets

# A frame counts as lit over this share of the range between the darkest and
# brightest frame of the take. Relative rather than absolute: what reaches the
# recording is a composited canvas, and how much of it the clip covers is the
# cue's geometry, not something this analyzer may assume.
LIT = 0.5
# The recording carries the whole session, and the flashes are one clip inside
# it. A run of lit frames closer together than this is one flash, not two.
DARK_FRAMES = 3


@dataclass
class PictureOffset:
    offset_ms: float          # positive: the audio is late against the picture
    per_event_ms: list
    spread_ms: float          # max minus min across the events
    frames: list              # the frame each flash was first seen on
    attacks: list             # the sample each attack was found at
    fps: float
    half_frame_ms: float      # the bias taken off the mean


def probe_fps(path):
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
         "stream=r_frame_rate", "-of", "json", path],
        check=True, capture_output=True, text=True)
    rate = json.loads(out.stdout)["streams"][0]["r_frame_rate"]
    num, den = rate.split("/")
    return float(num) / float(den)


def frame_luma(path):
    """One mean-luma byte per frame.

    Scaling the whole frame to 1x1 IS the mean, computed by ffmpeg instead of
    here: decoding a ten second recording frame by frame in Python would take
    longer than the take that produced it.
    """
    out = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", path, "-vf", "scale=1:1", "-f", "rawvideo",
         "-pix_fmt", "gray", "-"], check=True, capture_output=True)
    return list(out.stdout)


def flash_frames(luma, lit=LIT, dark_frames=DARK_FRAMES):
    """The frame each flash was first seen on.

    Empty when the take has no contrast to speak of -- a recording where the
    clip never became visible looks exactly like one where it was always lit,
    and neither is a flash.
    """
    if not luma:
        return []
    lo, hi = min(luma), max(luma)
    if hi - lo < 32:
        return []
    threshold = lo + (hi - lo) * lit
    out, dark = [], dark_frames
    for i, v in enumerate(luma):
        if v >= threshold:
            if dark >= dark_frames:
                out.append(i)
            dark = 0
        else:
            dark += 1
    return out


def audio_attacks(path, floor=FLOOR, quiet_ms=QUIET_MS):
    """The sample each attack was found at, and the rate they were found in."""
    fd, wav = tempfile.mkstemp(suffix=".wav")
    os.close(fd)
    try:
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", path, "-map", "0:a:0",
                        "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", wav],
                       check=True, capture_output=True)
        with wave.open(wav) as w:
            a = array.array("h")
            a.frombytes(w.readframes(w.getnframes()))
            rate = w.getframerate()
        return onsets(a, floor, rate * quiet_ms // 1000), rate
    finally:
        os.remove(wav)


def picture_offset(path, expect=None):
    """Where the audio landed against the picture, in milliseconds.

    Positive means the audio is LATE: it sounded after the frame that showed it.

    Returns None rather than a number when flashes and attacks do not pair one
    to one. A recording that caught nine of ten flashes would otherwise be
    averaged with an attack list that is off by one from some point on, and the
    answer would be an arithmetic mean of two unrelated series.
    """
    fps = probe_fps(path)
    frames = flash_frames(frame_luma(path))
    at, rate = audio_attacks(path)
    if not frames or len(frames) != len(at):
        return None
    if expect is not None and len(frames) != expect:
        return None
    half = 500.0 / fps
    per = [s * 1000.0 / rate - f * 1000.0 / fps + half for f, s in zip(frames, at)]
    mean = sum(per) / len(per)
    return PictureOffset(offset_ms=mean, per_event_ms=per,
                         spread_ms=max(per) - min(per), frames=frames,
                         attacks=at, fps=fps, half_frame_ms=half)
