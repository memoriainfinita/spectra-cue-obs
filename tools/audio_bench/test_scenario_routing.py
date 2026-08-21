# SPDX-License-Identifier: GPL-3.0
from scenarios.routing import FX_BUS, RoutingScenario


def test_every_criterion_reads_from_a_bus_the_show_declares():
    # The bus ID, not its name: the suite's show declares it, so there is
    # nothing left to resolve against the snapshot.
    assert {c.bus for c in RoutingScenario().criteria} == {"main", FX_BUS}


def test_every_bus_it_reads_from_is_one_it_declared():
    sc = RoutingScenario()
    for c in sc.criteria:
        assert c.bus in sc.buses


def test_it_declares_no_exactness_criterion():
    names = {c.name for c in RoutingScenario().criteria}
    assert not any(n.startswith("C6") or n.startswith("C7") for n in names)


def test_the_show_declares_the_bus_this_scenario_reads():
    # The buses belong to the session and come declared in the batch's show: a
    # scenario that created its own would reopen the derivation file with "wb"
    # and truncate every earlier scenario's stretch.
    from suite_show import BUSES
    assert FX_BUS in {b["id"] for b in BUSES}


def test_the_sends_it_declares_are_the_ones_it_reads_against():
    # The two halves are written in one place: a scenario that sent at 0.5 and
    # judged against 1.0 would report a defect that is its own.
    from scenarios.routing import SENDS
    sc = RoutingScenario()
    declared = {s["bus"]: s["level"] for s in sc.cue_params()["sends"]}
    assert declared == SENDS
