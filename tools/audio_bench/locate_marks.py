"""Where each loop enters, read off the loopback recording.

Resolution is that of the capture chain -- mixer, monitoring, device, lossy
encoder -- so this reports milliseconds, not samples. Sample-level claims belong
to compare_derived and nowhere else.

What this buys A2: the seam positions. "Zero transients" cannot be a criterion
when the monitoring floor is 1-2 per 30 s (s104, s105); "zero transients AT THE
SEAMS" can, and needs the seams located.
"""
import array
import math
import wave
from dataclasses import dataclass, field

from make_material import tone_set

WIN_MS = 10
RATIO = 4.0        # head-band energy must beat body-band by this to count
SILENCE = 200      # peak below this: the take is mute, report nothing


@dataclass
class Marks:
    entries: list = field(default_factory=list)     # seconds
    seams: list = field(default_factory=list)       # seconds
    interval_ms: list = field(default_factory=list)


def _goertzel(samples, rate, hz):
    n = len(samples)
    k = int(0.5 + n * hz / rate)
    w = 2 * math.pi * k / n
    c = 2 * math.cos(w)
    s1 = s2 = 0.0
    for x in samples:
        s0 = x + c * s1 - s2
        s2, s1 = s1, s0
    return s1 * s1 + s2 * s2 - c * s1 * s2


def locate(recording_path, material_rate):
    with wave.open(recording_path) as w:
        rate = w.getframerate()
        ch = w.getnchannels()
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    if ch > 1:
        a = array.array("h", a[::ch])

    # A mute take must report nothing rather than confident numbers: s104 lost a
    # take by pointing monitoring at one device while the loopback listened to
    # another, and there zero was not success.
    if not a or max(abs(x) for x in a) < SILENCE:
        return Marks()

    head_hz = tone_set(material_rate)["head"]
    body_hz = tone_set(material_rate)["body"]
    win = rate * WIN_MS // 1000
    flags = []
    for i in range(0, len(a) - win, win):
        seg = a[i:i + win]
        flags.append(_goertzel(seg, rate, head_hz) > RATIO * _goertzel(seg, rate, body_hz))

    entries = [i * win / rate for i, f in enumerate(flags) if f and (i == 0 or not flags[i - 1])]
    intervals = [(b - a_) * 1000.0 for a_, b in zip(entries, entries[1:])]
    return Marks(entries=entries, seams=entries[1:], interval_ms=intervals)
