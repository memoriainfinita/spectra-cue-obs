# SPDX-License-Identifier: GPL-3.0
"""The seven acceptance criteria of C1, read off one take.

One place for the readings so four takes are judged by the same code, and so a
criterion that was not measured says so instead of being absent from a table and
read as a pass. Every number here is printed with what produced it.

The derivation of the PRODUCT does not start where the cue does -- the tap is
created with the bus -- so everything sample-exact runs on a trimmed copy, and
the trim's own origin and residual are printed first. See derivation_origin.

Usage:
  python read_criteria.py --derived <wav> --log <obs log> --loops 20
  python read_criteria.py --derived <wav> --log <obs log> --loops 20 --members 2
"""
import argparse
import array
import os
import re
import wave

from compare_derived import compare
from derivation_origin import locate, locate_mix, trim
from derived_marks import mark_runs
from expected_loop import expected_concat
from expected_mix import compare_mix
from expected_mix import expected_mix as expected_mix_fn
from make_material import LOOP_END_MS, LOOP_START_MS, MARK_MS
from seam_transients import seam_report
from take_guards import buffering_count

RATE = 48000
DRY = re.compile(r"audio ran dry for (\d+) blocks?")
SLACK = re.compile(r"prefetch slack ([\d.]+) ms at its worst \((\d+) frames")
SLACK_NA = re.compile(r"prefetch slack n/a")
BUS_PEAK = re.compile(r"bus peak ([\d.]+), (\d+) sample")


def _write(path, samples, rate=RATE):
    with wave.open(path, "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(array.array("h", samples).tobytes())


def seam_reference(samples, members, path):
    """The same seam reading on a concatenation that is correct by construction.

    Criterion 3 says zero transients, and zero is not reachable with this
    instrument: the region's seam joins the end of the tail mark to the start of
    the head mark, both at zero crossings but with different slopes, so a second
    difference at that sample is non-zero for a perfect loop. Measured on the
    expected concatenation: peak 523 against a p99 background of 118.

    Round 4 already met this once and answered it by moving the criterion from
    "anywhere" to "at the seams" (seam_transients). This is the same move one
    step further: the take is read against what a correct take gives, not
    against a zero the material cannot produce.
    """
    _write(path, samples)
    return seam_report(path, members)


def _frames(path):
    with wave.open(path) as w:
        return w.getnframes()


def read_log(path):
    return read_log_text(open(path, errors="ignore").read())


def read_log_text(text):
    """The same reading off text already in hand: the suite windows the log by
    scenario, so what it holds is a stretch and not a file."""
    return {
        "buffering": buffering_count(text),
        "restarts": text.count("Restarting source audio"),
        # Counted as distinct lines, not as occurrences: the collector announces
        # a dry stretch when it opens and again when it closes with its final
        # length, so every stretch appears twice (s119).
        "dry_lines": len(set(l.strip() for l in text.splitlines() if DRY.search(l))),
        # The margin, which is what transfers to another machine, and the level,
        # which is what says whether the sum had room. Absent when the plugin
        # that writes them is older than the take.
        "slack_ms": [float(m.group(1)) for m in SLACK.finditer(text)],
        "slack_na": len(SLACK_NA.findall(text)),
        "bus_peak": [(float(m.group(1)), int(m.group(2)))
                     for m in BUS_PEAK.finditer(text)],
    }


def report_log(lg):
    print(f"C4 restarts  : {lg['restarts']}")
    print(f"C5 buffering : {lg['buffering']}")
    print(f"dry stretches: {lg['dry_lines']}")
    slack = lg["slack_ms"]
    if slack:
        print(f"prefetch slack: {slack} ms at worst, per cue "
              f"({lg['slack_na']} cue(s) never needed the disk)")
    elif lg["slack_na"]:
        print(f"prefetch slack: n/a for {lg['slack_na']} cue(s) -- the loop was "
              f"held whole and never raced the disk")
    else:
        print("prefetch slack: not reported (plugin older than the take)")
    for peak, over in lg["bus_peak"]:
        print(f"bus level    : peak {peak:.4f}, {over} sample(s) over full scale")


def marks_report(path, loops):
    """Criterion 1 and criterion 2, off the trimmed derivation."""
    head = mark_runs(path, RATE, "head")
    tail = mark_runs(path, RATE, "tail")
    to_ms = lambda n: round(n * 1000.0 / RATE, 1)
    head_ms = [to_ms(e - s) for s, e in head]
    tail_ms = [to_ms(e - s) for s, e in tail]
    starts = [s for s, _ in head]
    periods = [to_ms(b - a) for a, b in zip(starts, starts[1:])]
    return {
        "head_lengths_ms": head_ms,
        "tail_lengths_ms": tail_ms,
        "head_intact": sum(1 for v in head_ms if v >= MARK_MS - 2),
        "tail_intact": sum(1 for v in tail_ms if v >= MARK_MS - 2),
        "turns_seen": len(head),
        "turns_asked": loops,
        "periods_ms": periods,
    }


def single(derived, log, loops, material, keep):
    src = material
    o = locate(derived, src, LOOP_START_MS, LOOP_END_MS)
    if o is None:
        print("no origin: the derivation carries no head mark. "
              "A mute take, or a take that never entered the region.")
        return 1
    print(f"origin   : sample {o.sample} (mark said {o.from_mark}, "
          f"fit moved it {o.shift}); probe mismatch {o.probe_mismatch}")

    span = RATE * (LOOP_END_MS - LOOP_START_MS) // 1000
    length = RATE * LOOP_START_MS // 1000 + span * loops
    # One region past what is judged. Without the margin the trim cuts through
    # the last turn's tail mark and the analyzer reports it short -- 95 ms of
    # 100 in the offline smoke -- which is the trim's doing and would be written
    # down as the path's.
    n = trim(derived, keep, o.sample, length + span)
    # And a second copy cut at exactly what was asked, for the seams. The margin
    # above carries the take past its last turn into whatever follows -- silence
    # in a real take, and the analyzer, which derives seam positions
    # arithmetically, places a seam there and reads the step into silence as
    # one. Measured on a synthetic take that is correct by construction: peak
    # 1049 with the margin against 523 without it.
    exact_cut = os.path.splitext(keep)[0] + "-exact.wav"
    trim(derived, exact_cut, o.sample, length)
    print(f"trimmed  : {n} samples, judging the first {length} "
          f"({length / RATE:.1f} s) -> {keep}")

    m = marks_report(keep, loops)
    print(f"C1 marks : head {m['head_intact']}/{m['turns_seen']} intact, "
          f"tail {m['tail_intact']}/{m['turns_seen']} intact "
          f"(threshold {MARK_MS - 2} of {MARK_MS} ms)")
    print(f"           head ms {m['head_lengths_ms']}")
    print(f"           tail ms {m['tail_lengths_ms']}")
    print(f"C2 period: {m['periods_ms']}  (asked {LOOP_END_MS - LOOP_START_MS},0 ms)")

    members = [(src, LOOP_START_MS, LOOP_END_MS)]
    peak, background = seam_report(exact_cut, members)
    ref_peak, ref_bg = seam_reference(
        expected_concat(src, LOOP_START_MS, LOOP_END_MS, loops), members,
        os.path.splitext(keep)[0] + "-reference.wav")
    print(f"C3 seams : peak second difference {peak} against a p99 background "
          f"of {background}")
    print(f"           a correct concatenation of the same material gives "
          f"peak {ref_peak} over background {ref_bg}")

    r = compare(keep, src, LOOP_START_MS, LOOP_END_MS, loops)
    print(f"C6 exact : {r.exact}; first mismatch {r.first_mismatch}, "
          f"short by {r.short_by}, per-loop offsets {r.per_loop_offset}")

    lg = read_log(log)
    report_log(lg)
    print("C7 N cues    : not measured by this take; run with --members")
    return 0


def mix(derived, log, loops, members, regions, keep):
    ms = list(zip(members, [r[0] for r in regions], [r[1] for r in regions]))
    o = locate_mix(derived, ms)
    if o is None:
        print("no origin: the derivation carries no signal at all")
        return 1
    print(f"origin   : sample {o.sample}, member starts {o.starts} samples "
          f"after it; probe mismatch {o.probe_mismatch}")
    if o.probe_mismatch:
        print("           the best fit on the block grid still mismatches: the "
              "cues did not start on block boundaries, and C7 below is judged "
              "against a sum the take does not have")

    longest = max(le - ls for ls, le in regions)
    length = RATE * longest * loops // 1000
    n = trim(derived, keep, o.sample, length)
    print(f"trimmed  : {n} samples of {length} asked ({n / RATE:.1f} s) -> {keep}")

    r = compare_mix(keep, ms, start_offsets=o.starts)
    print(f"C7 mix   : exact {r.exact}; {r.differing} of {r.compared} samples "
          f"differ, worst {r.worst}, first at {r.first_mismatch}, "
          f"short members {r.short_members}")

    peak, background = seam_report(keep, ms)
    ref_peak, ref_bg = seam_reference(
        expected_mix_fn(ms, length, start_offsets=o.starts), ms,
        os.path.splitext(keep)[0] + "-reference.wav")
    print(f"C3 seams : peak second difference {peak} against a p99 background "
          f"of {background}")
    print(f"           a correct mix of the same material gives "
          f"peak {ref_peak} over background {ref_bg}")

    lg = read_log(log)
    report_log(lg)
    print("C1/C2/C6     : not measured by a mix take -- member material carries "
          "no marks (make_material)")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--derived", required=True)
    ap.add_argument("--log", required=True)
    ap.add_argument("--loops", type=int, required=True)
    ap.add_argument("--members", type=int, default=0)
    ap.add_argument("--log-only", action="store_true",
                    help="read only what the log carries. For a take whose region "
                         "is not the one the material marks, where the marks and "
                         "the expected concatenation say nothing.")
    ap.add_argument("--material")
    args = ap.parse_args()

    root = os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.abspath(__file__))))
    keep = os.path.splitext(args.derived)[0] + "-trimmed.wav"
    print(f"take     : {args.derived}  ({_frames(args.derived)} samples)")

    if args.log_only:
        report_log(read_log(args.log))
        return 0

    if args.members:
        from take_loop_region import MEMBER_MATERIAL, MEMBER_REGIONS_MS
        return mix(args.derived, args.log, args.loops,
                   MEMBER_MATERIAL[:args.members],
                   MEMBER_REGIONS_MS[:args.members], keep)
    material = args.material or os.path.join(root, "poc", "tools",
                                             "material-48000.wav")
    return single(args.derived, args.log, args.loops, material, keep)


if __name__ == "__main__":
    raise SystemExit(main())
