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
    print("written: member-*.wav control-*.wav")
    print("written: material-44100.wav material-48000.wav material-44100.mp3 "
          "material-48000-plain.wav material-48000-plain-quiet.wav "
          "material-48000-burst.wav")
