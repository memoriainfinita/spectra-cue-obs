# SPDX-License-Identifier: GPL-3.0
import wave

from scenarios.streaming import MATERIAL, REGION_MS, StreamingScenario


def test_the_region_does_not_fit_one_reader():
    # The whole point: a region inside the ring is the case the loop scenario
    # already covers, and it would measure nothing new here.
    ls, le = REGION_MS
    assert le - ls > 30000


def test_the_material_is_long_enough_to_hold_the_region():
    # A region past the end of the file would be a scenario measuring its own
    # material rather than the reader.
    with wave.open(MATERIAL) as w:
        ms = w.getnframes() * 1000 // w.getframerate()
    assert ms >= REGION_MS[1]


def test_it_reads_the_log_and_not_the_samples():
    # The tone carries no marks, so position and exactness are not readable off
    # it. Declaring them would be declaring a reading nobody can take.
    names = {c.name for c in StreamingScenario().criteria}
    assert names == {"dry stretches", "prefetch slack ms"}


def test_dry_stretches_are_judged_exactly_against_zero():
    assert StreamingScenario().bounds["dry stretches"].direction == "exact"


def test_the_duration_covers_every_turn_of_the_region():
    sc = StreamingScenario()
    ls, le = REGION_MS
    assert sc.duration() >= (le - ls) / 1000.0
