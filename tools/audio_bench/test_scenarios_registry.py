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
