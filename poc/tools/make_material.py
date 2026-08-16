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


def make_material(path, rate, fmt):
    a = array.array("h")
    for start, end, hz in expected_layout(rate):
        period = rate // hz
        # Each segment restarts its sine at phase 0, so every segment border is
        # an exact zero crossing and the material cannot click on its own.
        for i in range(end - start):
            a.append(int(20000 * math.sin(2 * math.pi * (i % period) / period)))
    wav_path = path if fmt == "wav" else path + ".tmp.wav"
    w = wave.open(wav_path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(a.tobytes())
    w.close()
    if fmt == "mp3":
        subprocess.run(["ffmpeg", "-y", "-i", wav_path, "-b:a", "192k", path], check=True)


if __name__ == "__main__":
    make_material("material-44100.wav", 44100, "wav")
    make_material("material-48000.wav", 48000, "wav")
    make_material("material-44100.mp3", 44100, "mp3")
    print("written: material-44100.wav material-48000.wav material-44100.mp3")
