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
    slope_ms_per_min: float = 0.0
    frames: int = 0        # delivered frames, from the fourth column when present


def _median(xs):
    s = sorted(xs)
    n = len(s)
    return s[n // 2] if n % 2 else (s[n // 2 - 1] + s[n // 2]) / 2.0


def _least_squares_slope(ys):
    """Slope of the best-fit line, in units of y per step of x."""
    n = len(ys)
    if n < 2:
        return 0.0
    mean_x = (n - 1) / 2.0
    mean_y = sum(ys) / float(n)
    num = sum((i - mean_x) * (v - mean_y) for i, v in enumerate(ys))
    den = sum((i - mean_x) ** 2 for i in range(n))
    return num / den if den else 0.0


def _slope_ns_per_block(lags, window):
    """Least squares over the window medians, not over the raw lags.

    Drift is a line and lateness is spikes, and the difference of two window
    medians cannot tell a line from a step. But least squares on the raw lags
    cannot either: it is not resistant, and a spike far from the centre pulls
    the line in proportion to its distance. Measured on the s111 traces, which
    do not drift: -3.06 ms/min raw against -0.31 on window medians, and a
    crystal at 50 ppm is 3 ms/min -- the noise sat on top of the only figure B1
    produces. Taking the median inside each window first removes the spikes
    without inventing a clipping threshold, and leaves a real drift untouched
    (a synthetic 1 ms/min reads 1.0002 both ways).
    """
    pts = [_median(lags[i:i + window]) for i in range(0, len(lags) - window + 1, window)]
    return _least_squares_slope(pts) / window


def analyze(path, window=500):
    lags = []
    frames = 0
    with open(path) as f:
        for line in f:
            parts = line.split()
            # Three fields or more: the device-driven producer adds the frame
            # count as a fourth column, and a parser that demanded exactly three
            # would report every one of those traces as empty.
            if len(parts) >= 3:
                lags.append(int(parts[2]))
                # Blocks are not 1024 frames when the device is in charge: 480
                # and 1056 both appear in the same take. Multiplying blocks by
                # 1024 reported 1281 s of audio for a 600 s run.
                frames += int(parts[3]) if len(parts) >= 4 else 1024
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

    # 2812.5 blocks of 1024 samples per minute at 48 kHz.
    slope = _slope_ns_per_block(lags, w) * (60.0 * 48000.0 / 1024.0) / 1000000.0

    return Report(
        blocks=len(lags),
        verdict="growing" if growing else "bounded",
        growing=growing,
        median_ms=_median(lags) / ns,
        max_lag_ms=max(lags) / ns,
        min_lag_ms=min(lags) / ns,
        first_window_ms=first / ns,
        last_window_ms=last / ns,
        slope_ms_per_min=slope,
        frames=frames,
    )


if __name__ == "__main__":
    import os, sys
    p = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.environ["TEMP"], "poc-trace.txt")
    r = analyze(p)
    print(f"bloques        : {r.blocks}  ({r.frames / 48000:.1f} s de audio, {r.frames} tramas)")
    print(f"veredicto      : {r.verdict}")
    print(f"retraso mediana: {r.median_ms:.3f} ms")
    print(f"retraso min/max: {r.min_lag_ms:.3f} / {r.max_lag_ms:.3f} ms")
    print(f"primera ventana: {r.first_window_ms:.3f} ms")
    print(f"ultima ventana : {r.last_window_ms:.3f} ms")
    print(f"pendiente      : {r.slope_ms_per_min:.4f} ms/min")
