"""Sample-exact comparison of what the PoC handed over against what a correct
region loop must produce.

The only instrument in this bench with sample resolution. The loopback recording
crosses a mixer, monitoring, a device and a lossy encoder, and cannot resolve one
sample; claims at that level belong here and nowhere else.

The derivation is tapped before the resampler, in the file's sample domain, so
this comparison is valid for material at any rate.
"""
import array
import wave
from dataclasses import dataclass, field

from expected_loop import expected_concat, entry_offsets


@dataclass
class Report:
    exact: bool
    per_loop_offset: list = field(default_factory=list)
    first_mismatch: int = None
    short_by: int = 0   # derivation did not reach the requested number of loops


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a, w.getframerate()


_PROBE = 6000   # spans the 4800-sample head mark and into the body after it


def _find_file_offset(derived, source, at, loop_start, window):
    """At which file sample did this turn begin, relative to loop_start.

    Positive = entered late in the file. The question A3 asks is about the FILE
    position, not the output position: a turn can enter at the right moment of
    the output and still be playing the wrong part of the file, which is exactly
    the defect measured in s107 (asked for 1000, landed at 1170).

    The probe is long enough to contain the head-mark/body frequency change.
    That is load-bearing: the material is periodic, so a probe of pure tone
    correlates just as well at any shift differing by one period -- measured, a
    short probe returned 32 for a true shift of 48, which is 48 - 80, and
    reported the alias with full confidence.
    """
    if at + _PROBE > len(derived):
        return 0
    best, best_err = 0, None
    for shift in range(-window, window + 1):
        i = loop_start + shift
        if i < 0 or i + _PROBE > len(source):
            continue
        err = sum(abs(derived[at + k] - source[i + k]) for k in range(0, _PROBE, 16))
        if best_err is None or err < best_err:
            best, best_err = shift, err
    return best


def compare(derived_path, source_path, loop_start_ms, loop_end_ms, loops,
            window_ms=10):
    """Judges the first `loops` turns of the derivation.

    The derivation keeps growing for as long as OBS is open, so requiring equal
    lengths would fail every real take. What is required is that the derivation
    reaches the expected length and agrees with it over that prefix.

    window_ms bounds the search for the entry offset. The default is the ten
    milliseconds this analyzer was born with, which suits a path landing within
    a sample or two of the mark. Clamped, the correlator returns the best fit
    inside the window and says nothing about being clamped -- measured, a true
    shift of 8160 samples was reported as 460.

    Widening it does not extend the reach, though: past the mark the probe is
    plain body tone, and every shift differing by a whole period correlates
    equally well. The same 8160 came out as -14340 with a 300 ms window, which
    is 225 periods away. For a turn that enters far from a mark, the instrument
    is derived_marks; per_loop_offset here is only meaningful near one.
    """
    derived, rate = _read(derived_path)
    expected = expected_concat(source_path, loop_start_ms, loop_end_ms, loops)
    offsets = entry_offsets(loop_start_ms, loop_end_ms, loops, rate)
    short_by = max(0, len(expected) - len(derived))

    # Content is checked over the available prefix BEFORE reporting short: a
    # dropped block makes the derivation both short and wrong, and "wrong at
    # sample 60000" is the diagnosis that matters. Short-circuiting on length
    # would hide it behind "it did not finish".
    first = None
    for i in range(min(len(derived), len(expected))):
        if derived[i] != expected[i]:
            first = i
            break

    if first is None and short_by == 0:
        return Report(exact=True, per_loop_offset=[0] * loops)
    source, _ = _read(source_path)
    loop_start = rate * loop_start_ms // 1000
    per_loop = ([] if first is None
                else [_find_file_offset(derived, source, at, loop_start,
                                        rate * window_ms // 1000)
                      for at in offsets])
    return Report(exact=False, per_loop_offset=per_loop,
                  first_mismatch=first, short_by=short_by)
