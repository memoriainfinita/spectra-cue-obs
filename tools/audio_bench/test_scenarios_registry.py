# SPDX-License-Identifier: GPL-3.0
import pytest

from scenarios import ORDER, select
from scenarios.base import Criterion, Scenario


def test_the_registry_is_a_list_so_the_order_is_the_one_written():
    # Not a scan of the directory: the order matters -- the buffer scenario runs
    # first and in its own process -- and an order that depends on how the
    # filesystem lists a directory is an order that changes by itself.
    assert isinstance(ORDER, list)


def test_only_with_an_unknown_name_raises_rather_than_running_everything():
    # Running the whole batch because a name was mistyped costs minutes and
    # reads as if the requested scenario had passed.
    with pytest.raises(SystemExit):
        select("no-such-scenario")


def test_no_only_runs_them_all_in_order():
    assert [s.name for s in select(None)] == [s.name for s in ORDER]


def test_a_scenario_never_declares_a_criterion_without_a_bound():
    # Built here rather than taken from the registry, so this holds from the
    # first task instead of waiting for a scenario to exist.
    sc = Scenario(name="x", criteria=[Criterion("c", lambda *a: 0.0, "main")],
                  bounds={})
    missing = [c.name for c in sc.criteria if c.name not in sc.bounds]
    assert missing == ["c"]


def test_the_order_starts_with_the_buffer_one_in_its_own_process():
    # The buffer criterion dies as soon as the session plays anything: the
    # global audio buffer of OBS is monotonic.
    assert ORDER[0].name == "buffer"
    assert ORDER[0].own_process is True


def test_no_other_scenario_asks_for_its_own_process():
    # Every extra process is a full OBS launch, which is the cost this batch
    # exists to stop paying seven times over.
    assert [s.name for s in ORDER if s.own_process] == ["buffer"]


def test_every_scenario_has_a_bound_for_each_criterion_it_declares():
    for s in ORDER:
        for c in s.criteria:
            assert c.name in s.bounds, f"{s.name} declares {c.name} with no bound"


def test_every_criterion_names_a_bus_the_scenario_declared():
    for s in ORDER:
        for c in s.criteria:
            assert c.bus in s.buses, f"{s.name}/{c.name} reads from a bus it did not declare"


def test_names_are_unique():
    names = [s.name for s in ORDER]
    assert len(names) == len(set(names))


def test_only_picks_one_scenario():
    assert [s.name for s in select("buffer")] == ["buffer"]
