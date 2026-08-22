"""Material for the loop-seam PoC: a tone with position marks inside the region.

Every tone is a whole number of samples per cycle at its own rate, so a region
in whole milliseconds is a whole number of cycles and any transient at the seam
comes from the mechanism and not from the material. The trio differs per rate
because no useful audible frequency divides both 44100 and 48000.

The marks exist because a constant tone can only say how often the loop repeats,
not which part of the file is sounding: a loop playing 1170->3170 has the exact
period with the wrong region.
"""
import array
import math
import subprocess
import wave

MARK_MS = 100
LOOP_START_MS, LOOP_END_MS = 1000, 3000
DURATION_MS = 5000


def tone_set(rate):
    if rate == 48000:
        return {"body": 480, "head": 600, "tail": 400}
    if rate == 44100:
        return {"body": 490, "head": 630, "tail": 420}
    raise ValueError(f"unsupported rate {rate}")


def expected_layout(rate):
    t = tone_set(rate)
    ms = lambda v: rate * v // 1000
    return [
        (0, ms(LOOP_START_MS), t["body"]),
        (ms(LOOP_START_MS), ms(LOOP_START_MS + MARK_MS), t["head"]),
        (ms(LOOP_START_MS + MARK_MS), ms(LOOP_END_MS - MARK_MS), t["body"]),
        (ms(LOOP_END_MS - MARK_MS), ms(LOOP_END_MS), t["tail"]),
        (ms(LOOP_END_MS), ms(DURATION_MS), t["body"]),
    ]


def _write_wav(path, a, rate):
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(a.tobytes())
    w.close()


def make_material(path, rate, fmt):
    a = array.array("h")
    for start, end, hz in expected_layout(rate):
        period = rate // hz
        # Each segment restarts its sine at phase 0, so every segment border is
        # an exact zero crossing and the material cannot click on its own.
        for i in range(end - start):
            a.append(int(20000 * math.sin(2 * math.pi * (i % period) / period)))
    wav_path = path if fmt == "wav" else path + ".tmp.wav"
    _write_wav(wav_path, a, rate)
    if fmt == "mp3":
        subprocess.run(["ffmpeg", "-y", "-i", wav_path, "-b:a", "192k", path], check=True)


def make_plain(path, rate, amplitude):
    """Constant tone, no marks. The only material A2 and B2 can be counted on."""
    t = tone_set(rate)
    period = rate // t["body"]
    a = array.array("h")
    for i in range(rate * DURATION_MS // 1000):
        a.append(int(amplitude * math.sin(2 * math.pi * (i % period) / period)))
    _write_wav(path, a, rate)


def make_burst(path, rate, silence_ms, tone_ms, amplitude):
    """Silence, then full amplitude from a zero crossing. B3 needs an attack."""
    t = tone_set(rate)
    period = rate // t["body"]
    a = array.array("h", [0] * (rate * silence_ms // 1000))
    for i in range(rate * tone_ms // 1000):
        a.append(int(amplitude * math.sin(2 * math.pi * (i % period) / period)))
    _write_wav(path, a, rate)


# Body tones for the bus-frontier tanda, one per member. Whole samples per cycle
# at 48000 (120, 80, 48, 32), all dividing 480 so a region in whole 10 ms steps
# is a whole number of cycles, and none an integer multiple of another so the
# per-member band attribution of E4 does not confuse two members.
MEMBER_TONES = [400, 600, 1000, 1500]


ATTACK_HZ = 400          # both materials, on purpose -- see make_attacks
ATTACK_TONE_MS = 200
ATTACK_DURATION_MS = 5000
# Every attack of one material falls in the middle of the other's silence, a
# second away from its neighbours on either side. The pairing that reads them is
# by position and it only holds while the offset stays far under that second.
AUDIO_ATTACKS_MS = [300, 2300]
VIDEO_ATTACKS_MS = [1300, 3300]


def make_attacks(path, rate, hz, amplitude, at_ms, tone_ms, duration_ms):
    """Silence, with a burst of tone starting at each of `at_ms`.

    The instrument this feeds reads the first sample over a floor, so each burst
    starts at FULL amplitude -- a cosine, not a sine. That is the difference
    between an instrument that depends on level and one that does not: a burst
    that ramps up from zero crosses a fixed floor later the quieter it is, and
    measured on the first version of this generator, a member at a fifth of its
    level read 6 samples late. A step crosses any floor under it on its first
    sample, whatever the level. That matters because one of the two materials
    makes the trip through libobs' decoder, and the level it comes back at is
    precisely what this project has never measured.

    The step is a discontinuity, and here that is the point rather than a
    defect: nothing in this scenario judges the material for seams, and 48000
    in equals 48000 out with no resampler in between, so it arrives intact.

    The two materials share ONE frequency (ATTACK_HZ), which looks like a lost
    chance to tell them apart and is not. They are told apart by position: the
    bursts never overlap. What sharing the tone buys is that the sub-sample lag
    between phase 0 and the floor crossing is the SAME for both, so it cancels
    exactly in the subtraction instead of leaving a bias of a sample or so.
    """
    period = rate // hz
    a = array.array("h", [0] * (rate * duration_ms // 1000))
    for start_ms in at_ms:
        start = rate * start_ms // 1000
        for i in range(rate * tone_ms // 1000):
            if start + i >= len(a):
                break
            a[start + i] = int(amplitude * math.cos(2 * math.pi * (i % period) / period))
    _write_wav(path, a, rate)


def make_marked_clip(path, wav_path, size="320x240", fps=30):
    """A video file whose audio track is `wav_path`, muxed without recoding.

    PCM in Matroska at the wav's own rate. Not AAC and not 44100, which is what
    the clip the project ships (host/data/video/clip.mp4) carries and the reason
    it cannot answer this question: OBS resamples 44100 on the way in, and AAC
    adds an encoder priming delay of one to two thousand samples -- the same
    order as the offset being measured, and indistinguishable from it. A lossy
    codec also smears the attack that IS the instrument.

    Matroska rather than MP4 because PCM in MP4 is not a thing every muxer
    agrees on. Nothing here goes through media_import, so no extension whitelist
    is involved: the show declares an absolute path.
    """
    with wave.open(wav_path) as w:
        seconds = w.getnframes() / w.getframerate()
    subprocess.run(
        ["ffmpeg", "-y",
         "-f", "lavfi", "-i", f"testsrc=size={size}:rate={fps}:duration={seconds}",
         "-i", wav_path,
         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-g", "15",
         "-c:a", "pcm_s16le", "-shortest", path],
        check=True, capture_output=True)


# The AV-against-picture material. Ten events rather than one, and spaced so
# their sub-frame phases spread: a flash can only be seen on the frame that
# carries it, so ONE event is quantised to the recording's frame period (16,7 ms
# at 60 fps) and cannot resolve the 21,3 ms the anchor lead is worth. Ten phases
# spread over a frame average that quantisation down to a couple of ms.
#
# The spacing walks by 3 ms per event on purpose: a round 950 would put every
# event on the same phase at any frame rate that divides it, and ten readings of
# the same phase are one reading taken ten times.
FLASH_FIRST_MS = 500
FLASH_SPACING_MS = 950
FLASH_WALK_MS = 3
FLASH_COUNT = 10
FLASH_TONE_MS = 200
FLASH_FPS = 60
# Canvas sized: the analyzer reads the MEAN luma of the recorded frame, and a
# clip covering a tenth of the canvas moves that mean by a tenth of the swing.
# Full frame keeps the jump unmistakable whatever the geometry does to it.
FLASH_SIZE = "1920x1080"
# Room for the last event (9077 ms) and its 200 ms of tone, and no more.
FLASH_DURATION_MS = 10000


def flash_times_ms(count=FLASH_COUNT, first=FLASH_FIRST_MS,
                   spacing=FLASH_SPACING_MS, walk=FLASH_WALK_MS):
    return [first + k * spacing + k * walk for k in range(count)]


def make_flash_clip(path, wav_path, at_ms, tone_ms=FLASH_TONE_MS,
                    fps=FLASH_FPS, size=FLASH_SIZE):
    """A clip that is black but for a full-frame white flash at each of `at_ms`,
    with `wav_path` as its audio track, muxed without recoding.

    Flash and attack are aligned in the FILE by construction, which is the whole
    trick: whatever the product then does to the picture and to the audio, any
    distance between them in a recording of the program was put there by the
    product. Nothing has to be synchronised at take time, and no clock outside
    the file is trusted.

    Full frame and not a marker in a corner, because the mean luma of the frame
    is what the analyzer reads -- one byte per frame out of ffmpeg -- and a
    small marker on a large canvas would leave the jump inside the noise.
    """
    with wave.open(wav_path) as w:
        seconds = w.getnframes() / w.getframerate()
    enable = "+".join(f"between(t,{ms / 1000:.6f},{(ms + tone_ms) / 1000:.6f})"
                      for ms in at_ms)
    subprocess.run(
        ["ffmpeg", "-y",
         "-f", "lavfi", "-i", f"color=c=black:s={size}:r={fps}:d={seconds}",
         "-i", wav_path,
         "-vf", f"drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:enable='{enable}'",
         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-g", "15", "-crf", "18",
         "-c:a", "pcm_s16le", "-shortest", path],
        check=True, capture_output=True)


def make_member(path, rate, hz, amplitude, duration_ms):
    """Constant tone for one bus member. No marks: every seam position in this
    tanda is known a priori from the configured region, and a mark's frequency
    change breaks the second-difference detector (measured s109)."""
    period = rate // hz
    a = array.array("h")
    for i in range(rate * duration_ms // 1000):
        a.append(int(amplitude * math.sin(2 * math.pi * (i % period) / period)))
    _write_wav(path, a, rate)


if __name__ == "__main__":
    make_material("material-44100.wav", 44100, "wav")
    make_material("material-48000.wav", 48000, "wav")
    make_material("material-44100.mp3", 44100, "mp3")
    make_plain("material-48000-plain.wav", 48000, 20000)
    make_plain("material-48000-plain-quiet.wav", 48000, 8000)
    make_burst("material-48000-burst.wav", 48000, 500, 1500, 20000)
    # Four members at 5000 each: the sum of four cannot reach the int16 ceiling,
    # so the tap never clips and a clip cannot be misread as a mix error.
    # 30 s covers the ~60 s takes, since every region loops well inside it.
    for i, hz in enumerate(MEMBER_TONES):
        make_member(f"member-{i}-{hz}hz.wav", 48000, hz, 5000, 30000)
    # E3's control: longer than any take and played once, so it has no seam at
    # all -- neither a region seam nor a file-end seam.
    for i, hz in enumerate(MEMBER_TONES):
        make_member(f"control-{i}-{hz}hz.wav", 48000, hz, 5000, 90000)
    # The pair the AV offset is read off: same tone, interleaved attacks, and
    # the video one muxed into a clip whose audio track is the wav untouched.
    make_attacks("attacks-audio.wav", 48000, ATTACK_HZ, 20000,
                 AUDIO_ATTACKS_MS, ATTACK_TONE_MS, ATTACK_DURATION_MS)
    make_attacks("attacks-video.wav", 48000, ATTACK_HZ, 20000,
                 VIDEO_ATTACKS_MS, ATTACK_TONE_MS, ATTACK_DURATION_MS)
    make_marked_clip("attacks-video.mkv", "attacks-video.wav")
    print("written: attacks-audio.wav attacks-video.wav attacks-video.mkv")
    # Audio against PICTURE: one clip, flash and attack aligned in the file.
    flashes = flash_times_ms()
    make_attacks("flash.wav", 48000, ATTACK_HZ, 20000, flashes, FLASH_TONE_MS,
                 FLASH_DURATION_MS)
    make_flash_clip("flash.mkv", "flash.wav", flashes)
    print("written: flash.wav flash.mkv")
    print("written: member-*.wav control-*.wav")
    print("written: material-44100.wav material-48000.wav material-44100.mp3 "
          "material-48000-plain.wav material-48000-plain-quiet.wav "
          "material-48000-burst.wav")
