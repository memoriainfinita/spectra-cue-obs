import os, tempfile
from analyze_trace import analyze


def _write(path, lags):
    with open(path, "w") as f:
        for i, lag in enumerate(lags):
            f.write(f"{i} {1000000 + i * 21333333} {lag}\n")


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
