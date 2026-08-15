# SPDX-License-Identifier: GPL-3.0
# Counts broadband transients (clicks, dropouts) in a recording of a known tone.
#
# Why a detector and not ears: session 104 chased audio clicks for a whole
# session on reports of "seven or so, random". Once the count came from a file
# instead of a listener, a mitigation could be A/B'd in 40 seconds and the
# effect was unambiguous -- 9 and 7 clicks per 30 s became 1, 2 and 2.
#
# How it works. The material must be a pure sine (see make_tone below): the
# second difference x[n]-2x[n-1]+x[n-2] attenuates a 440 Hz tone at 48 kHz by
# ~40 dB while passing a step or a gap untouched, so anything standing well
# above the resulting floor is a click and not the signal. Report the floor
# (median and p95) with every count: a flat floor is what makes the count
# meaningful, and a noisy one means the take was polluted.
#
# Limits, measured in s104:
#   - OBS records AAC by default. That is enough for counting transients (the
#     smallest one found scored 258 against a floor of 27) but not for
#     sample-level work; switch the profile to PCM for that.
#   - The tone must have ramped edges, or its own onset counts as a click.
#   - A detector tuned to a pure tone says nothing about music. Comparing a
#     recording of music against its source file needs alignment, not this.
#
# Usage:
#   python audio_click_meter.py make-tone out.wav [seconds] [rate]
#   python audio_click_meter.py count <recording> [threshold_multiplier]
import math
import struct
import subprocess
import sys
import tempfile
import wave

FREQ = 440.0
AMP = 8000            # -12 dBFS
RAMP_MS = 10.0        # raised-cosine edges: an onset transient is not a click


def make_tone(path, seconds=30.0, rate=48000):
    n = int(seconds * rate)
    ramp = int(RAMP_MS * rate / 1000.0)
    frames = bytearray()
    for i in range(n):
        g = 1.0
        if i < ramp:
            g = 0.5 - 0.5 * math.cos(math.pi * i / ramp)
        elif i >= n - ramp:
            g = 0.5 - 0.5 * math.cos(math.pi * (n - 1 - i) / ramp)
        v = int(AMP * g * math.sin(2.0 * math.pi * FREQ * i / rate))
        frames += struct.pack("<h", max(-32768, min(32767, v)))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(frames))
    return n, rate


def decode(src):
    """Any media file -> mono 48 kHz int16 samples, via ffmpeg."""
    if src.lower().endswith(".wav"):
        pcm = src
    else:
        pcm = tempfile.mktemp(suffix=".wav")
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", src, "-vn", "-ac", "1",
                        "-ar", "48000", "-c:a", "pcm_s16le", pcm], check=True)
    with wave.open(pcm, "rb") as w:
        sr, n = w.getframerate(), w.getnframes()
        return list(struct.unpack("<%dh" % n, w.readframes(n))), sr


def count(src, mult=6.0, quiet=False):
    x, sr = decode(src)
    n = len(x)
    d = [x[i] - 2 * x[i - 1] + x[i - 2] for i in range(2, n)]
    win = int(0.002 * sr)
    env = [max(abs(v) for v in d[b:b + win]) for b in range(0, len(d) - win, win)]
    lvl = [max(abs(v) for v in x[b:b + win]) for b in range(0, n - win, win)]
    srt = sorted(env)
    med, p95 = srt[len(srt) // 2], srt[int(len(srt) * 0.95)]
    thr = max(med * mult, 200)

    hits, last = [], -1e9
    for i, v in enumerate(env):
        t = i * win / sr
        if v > thr:
            if t - last > 0.030:      # one click can span several windows
                hits.append((t, v, lvl[i] if i < len(lvl) else 0))
            last = t

    if not quiet:
        print(f"{src}\n  {n} frames @ {sr} Hz = {n / sr:.2f} s")
        print(f"  residual floor: median={med} p95={p95}   threshold={thr:.0f}")
        peak = max(abs(v) for v in x) if x else 0
        print(f"  peak level {peak}"
              + ("   WARNING: silent take, the count means nothing" if peak == 0 else ""))
        for t, v, l in hits:
            print(f"    {t:7.3f} s  residual {v:6d}  signal {l:6d}")
        print(f"  total: {len(hits)}")
    return hits, med, p95


def main():
    if len(sys.argv) < 3:
        print(__doc__ or "see header", file=sys.stderr)
        return 2
    if sys.argv[1] == "make-tone":
        secs = float(sys.argv[3]) if len(sys.argv) > 3 else 30.0
        rate = int(sys.argv[4]) if len(sys.argv) > 4 else 48000
        n, sr = make_tone(sys.argv[2], secs, rate)
        print(f"{sys.argv[2]}  {n} frames @ {sr} Hz  {secs:.0f} s  peak {AMP}")
        return 0
    if sys.argv[1] == "count":
        mult = float(sys.argv[3]) if len(sys.argv) > 3 else 6.0
        count(sys.argv[2], mult)
        return 0
    print(f"unknown mode {sys.argv[1]}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
