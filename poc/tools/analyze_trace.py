"""The A1 criterion, evaluated on the PoC's own trace.

The OBS log cannot be the primary criterion: the global audio buffer is
monotonic (`total_buffering_ticks` is never reset anywhere in libobs), so once
anything has pushed it to the maximum, `add_audio_buffering` returns without
logging even when a source is late. And the lines that do appear may belong to
another source, because the mechanism is core-wide.

This reads the only signal that is ours: per block, the delay between the
timestamp we stamped and os_gettime_ns() at the moment of the call.

"Bounded and not growing" is the criterion, not "small". A clock that sits at a
constant offset is fine -- OBS accepts direct timestamps near system time. A
clock that falls behind for good is the failure, because that is what makes OBS
buffer and then restart the source.
"""
from dataclasses import dataclass


@dataclass
class Report:
    blocks: int
    verdict: str          # "bounded" | "growing" | "empty"
    growing: bool
    median_ms: float = 0.0
    max_lag_ms: float = 0.0
    min_lag_ms: float = 0.0
    first_window_ms: float = 0.0
    last_window_ms: float = 0.0


def _median(xs):
    s = sorted(xs)
    n = len(s)
    return s[n // 2] if n % 2 else (s[n // 2 - 1] + s[n // 2]) / 2.0


def analyze(path, window=500):
    lags = []
    with open(path) as f:
        for line in f:
            parts = line.split()
            if len(parts) == 3:
                lags.append(int(parts[2]))
    if not lags:
        return Report(blocks=0, verdict="empty", growing=False)

    ns = 1000000.0
    w = min(window, max(1, len(lags) // 4))
    first = _median(lags[:w])
    last = _median(lags[-w:])

    # Growing means the END sits materially above the START, measured on medians
    # so one spike cannot decide it. The threshold is a block period (21.3 ms):
    # drifting by less than one block over ten minutes is not the runaway this
    # is looking for.
    growing = (last - first) > 21333333

    return Report(
        blocks=len(lags),
        verdict="growing" if growing else "bounded",
        growing=growing,
        median_ms=_median(lags) / ns,
        max_lag_ms=max(lags) / ns,
        min_lag_ms=min(lags) / ns,
        first_window_ms=first / ns,
        last_window_ms=last / ns,
    )


if __name__ == "__main__":
    import os, sys
    p = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.environ["TEMP"], "poc-trace.txt")
    r = analyze(p)
    print(f"bloques        : {r.blocks}  ({r.blocks * 1024 / 48000:.1f} s de audio)")
    print(f"veredicto      : {r.verdict}")
    print(f"retraso mediana: {r.median_ms:.3f} ms")
    print(f"retraso min/max: {r.min_lag_ms:.3f} / {r.max_lag_ms:.3f} ms")
    print(f"primera ventana: {r.first_window_ms:.3f} ms")
    print(f"ultima ventana : {r.last_window_ms:.3f} ms")
