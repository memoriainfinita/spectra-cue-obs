# SPDX-License-Identifier: GPL-3.0
from scenarios.routing import RoutingScenario


def test_the_scenario_reads_from_two_buses():
    # "FX" with the case the show uses: a bus asked for as "fx" is a second bus,
    # and on Windows its derivation lands on the same file as the first one's.
    assert {c.bus for c in RoutingScenario().criteria} == {"main", "FX"}


def test_every_bus_it_reads_from_is_one_it_declared():
    sc = RoutingScenario()
    for c in sc.criteria:
        assert c.bus in sc.buses


def test_it_declares_no_exactness_criterion():
    names = {c.name for c in RoutingScenario().criteria}
    assert not any(n.startswith("C6") or n.startswith("C7") for n in names)


def test_the_runner_creates_every_bus_any_scenario_declares():
    # The buses belong to the session: a scenario that created its own would
    # reopen the derivation file with "wb" and truncate every earlier
    # scenario's stretch.
    from run_suite import buses_needed
    from scenarios import ORDER
    assert "FX" in buses_needed(ORDER)


def test_the_sends_it_declares_are_the_ones_it_reads_against():
    # The two halves are written in one place: a scenario that sent at 0.5 and
    # judged against 1.0 would report a defect that is its own.
    from scenarios.routing import SENDS
    sc = RoutingScenario()
    declared = {s["bus"]: s["level"] for s in sc.cue_params()["sends"]}
    assert declared == SENDS
