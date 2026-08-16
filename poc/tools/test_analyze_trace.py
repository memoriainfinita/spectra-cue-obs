import os, tempfile
from analyze_trace import analyze


def _write(path, lags):
    with open(path, "w") as f:
        for i, lag in enumerate(lags):
            f.write(f"{i} {1000000 + i * 21333333} {lag}\n")


def _write_raw(path, text):
    with open(path, "w") as f:
        f.write(text)


def test_a_flat_lag_is_bounded_and_not_growing():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        _write(p, [500000 + (i % 7) * 1000 for i in range(28000)])
        r = analyze(p)
        assert r.blocks == 28000
        assert not r.growing
        assert r.verdict == "bounded"


def test_a_lag_that_climbs_all_the_way_is_caught():
    # The failure A1 is really looking for: the clock falling behind for good.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        _write(p, [i * 1000 for i in range(28000)])
        r = analyze(p)
        assert r.growing
        assert r.verdict == "growing"


def test_a_spike_that_recovers_is_not_called_growing():
    # A startup transient or one scheduling hiccup must not fail the take: what
    # matters is whether it comes back, not whether it ever happened.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        lags = [500000] * 28000
        for i in range(200, 260):
            lags[i] = 40000000
        _write(p, lags)
        r = analyze(p)
        assert not r.growing
        assert r.max_lag_ms > 30


def test_an_empty_trace_reports_nothing_instead_of_passing():
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        open(p, "w").close()
        r = analyze(p)
        assert r.blocks == 0
        assert r.verdict == "empty"


def test_a_constant_offset_has_no_slope():
    # A clock that sits at a constant offset is not drifting. This is the case
    # A1 already passes and it must not start reporting drift.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        _write(p, [500000] * 3000)          # 0.5 ms flat
        assert abs(analyze(p).slope_ms_per_min) < 0.01


def test_a_linear_drift_is_reported_in_ms_per_minute():
    # 1 ms per 2812 blocks is 1 ms per minute at 21.333 ms per block.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        _write(p, [int(i * 1e6 / 2812) for i in range(6000)])
        assert 0.9 < analyze(p).slope_ms_per_min < 1.1


def test_a_fourth_column_does_not_empty_the_report():
    # Task 6 adds the delivered frame count as a fourth column. The parser
    # requires exactly three fields today, so every line would be skipped and
    # the report would come back "empty" -- which reads as a dead clock thread,
    # not as a parser that stopped matching.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        _write_raw(p, "0 1000 500000 1024\n1 1021 500000 512\n")
        assert analyze(p).blocks == 2


def test_a_spike_creates_no_slope_wherever_it_falls():
    # Lateness is spikes; drift is a line. The spike is walked across the run on
    # purpose: least squares weighs a point by its distance from the centre, so
    # a spike parked at the midpoint has zero leverage and would pass against a
    # raw fit that the same spike near either end fails.
    for pos in (0, 300, 1500, 2999):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "t.txt")
            lags = [1000] * 3000
            lags[pos] = 150000000     # a 150 ms stall, the size measured with N=8
            _write(p, lags)
            assert abs(analyze(p).slope_ms_per_min) < 0.05, f"pico en {pos}"


def test_spikes_that_thin_out_over_the_run_are_not_drift():
    # Shaped after the N=8 traces of s111, which do not drift: spikes counted
    # per window there run 37% at the start down to 19%, never a majority. A raw
    # fit read -3.06 ms/min on them, the size of a 50 ppm crystal, and it would
    # have been published as drift. Resistance holds while the spikes are a
    # minority inside each window; nothing recovers a median past 50%, and that
    # is a stalled machine, not a measurement.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.txt")
        n = 7000
        lags = [10000] * n
        for i in range(n):
            share = 0.37 - 0.18 * i / n          # 37% down to 19%
            if (i * 7919) % 1000 < share * 1000:  # scattered, not bunched
                lags[i] = 40000000
        _write(p, lags)
        assert abs(analyze(p).slope_ms_per_min) < 0.5
