# SPDX-License-Identifier: GPL-3.0
"""How far apart a video cue's audio and an audio cue's land, in samples.

The question is old -- it has been a declared gap since s123 -- and what kept it
open was the instrument, not the interest. derivation_origin.locate_mix already
places N members of a mix, but it does so by SUBTRACTING each member's material
from the derivation, which means it believes the sample values it is handed. One
of the two members here is decoded by libobs out of a video file, and the level
it comes back at is exactly what this project has never measured. An instrument
that needs the amplitude to be right cannot answer a question about timing.

So this reads attacks instead. Both materials (make_material.make_attacks) are
silent but for short bursts of the same tone, placed so that no burst of one
overlaps a burst of the other: every attack lands on a floor the other cue is
not sounding over. The first sample over that floor is the instant, and nothing
about it depends on level, on phase, or on the two sides agreeing about either.

Both cues are fired together, as children of one timeline group. If they entered
the mix at the same output sample, every attack sits exactly where its own
material puts it, and the difference between the two is zero. Whatever it is
instead is the offset -- our engine's own playback against audio libobs decoded
and handed us through the foreign ring.

There are two attacks per material, two seconds apart, so the offset is measured
twice in one stretch. Their difference is drift, and it is reported separately:
an offset that grows over two seconds is a different fault from one that is
there from the start, and averaging the two would hide the distinction.
"""
import array
import wave

# 20000 is what make_attacks writes. This floor is a fifteenth of it, low enough
# that a burst which came back well attenuated is still found -- and if the
# video member ever comes back quieter than THIS, the attack count will not
# match and the reading comes back unmeasured, which is the honest answer.
FLOOR = 1500
# An attack is only an attack after this much quiet. The bursts are 200 ms long
# with 800 ms of silence between them, so a dropout in the middle of a burst
# cannot register as a second attack, and the tone's own zero crossings -- which
# happen every couple of samples' worth of a cycle -- cannot either.
QUIET_MS = 400
# How far a computed offset may be from zero before the pairing itself stops
# being trustworthy. The attacks are a second apart; an offset approaching that
# would mean an attack had been paired with its neighbour, and the number would
# be arithmetic on the wrong two events. Well above anything a block of lead
# could explain (1024 samples is 21,3 ms), well below the 1000 ms spacing.
TRUST_MS = 250


def read_mono(path):
    """The derivation as int16, first channel only.

    The tap writes one channel (derivation_tap.h), but a cut of it is read the
    same way everywhere in the bench and a stereo file would otherwise be read
    at half speed with every other sample from the wrong side.
    """
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        if w.getnchannels() > 1:
            a = array.array("h", a[::w.getnchannels()])
        return a, w.getframerate()


def onsets(samples, floor, quiet_samples):
    """Index of the first sample over `floor` after at least that much quiet."""
    out, quiet = [], quiet_samples
    for i, v in enumerate(samples):
        if v >= floor or v <= -floor:
            if quiet >= quiet_samples:
                out.append(i)
            quiet = 0
        else:
            quiet += 1
    return out


def paired_offsets(samples, rate, audio_at_ms, video_at_ms,
                   floor=FLOOR, quiet_ms=QUIET_MS, trust_ms=TRUST_MS):
    """One offset per pair of attacks: the video cue's start minus the audio
    cue's, in samples, positive when the video's audio is late.

    Returns None rather than a number whenever the reading cannot be trusted:

    - the attack count is not what the two materials declare, which is what a
      cue that did not sound looks like, and also what a floor that split one
      burst in two looks like;
    - any offset comes out past `trust_ms`, which means an attack was paired
      with a neighbour rather than with its own. Arithmetic on the wrong two
      events is still arithmetic, and it would be reported as a measurement.

    None is the honest answer to both. A stretch that cannot be read is not a
    stretch that read zero.
    """
    want = sorted([(ms, 0) for ms in audio_at_ms] + [(ms, 1) for ms in video_at_ms])
    at = onsets(samples, floor, rate * quiet_ms // 1000)
    if len(at) != len(want):
        return None
    starts = ([], [])
    for found, (ms, side) in zip(at, want):
        starts[side].append(found - rate * ms // 1000)
    out = [v - a for a, v in zip(starts[0], starts[1])]
    trust = rate * trust_ms // 1000
    if any(o > trust or o < -trust for o in out):
        return None
    return out


def offsets_from_cut(path, audio_at_ms, video_at_ms, **kw):
    samples, rate = read_mono(path)
    return paired_offsets(samples, rate, audio_at_ms, video_at_ms, **kw)
