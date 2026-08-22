# SPDX-License-Identifier: GPL-3.0
import pytest

from bounds import Bound, judge


def test_a_value_under_a_max_passes_and_reports_its_slack():
    r = judge(3.0, Bound(limit=10.0, direction="max", origin="s120 novena tanda"))
    assert r.status == "pass"
    assert r.margin == pytest.approx(7.0)
    assert r.origin == "s120 novena tanda"


def test_a_value_over_a_max_fails_and_reports_how_far_over():
    r = judge(12.0, Bound(limit=10.0, direction="max", origin="s120"))
    assert r.status == "fail"
    assert r.margin == pytest.approx(-2.0)


def test_a_value_at_the_limit_passes_with_no_slack():
    r = judge(10.0, Bound(limit=10.0, direction="max", origin="s120"))
    assert r.status == "pass"
    assert r.margin == pytest.approx(0.0)


def test_a_min_bound_reads_the_other_way_round():
    r = judge(480.0, Bound(limit=100.0, direction="min", origin="s121"))
    assert r.status == "pass"
    assert r.margin == pytest.approx(380.0)


def test_an_exact_bound_has_no_margin_to_speak_of():
    r = judge(0, Bound(limit=0, direction="exact", origin="s120"))
    assert r.status == "pass"
    assert r.margin is None
    assert judge(1, Bound(limit=0, direction="exact", origin="s120")).status == "fail"


def test_a_pending_bound_is_unmeasured_and_never_a_pass():
    # The whole reason this type exists: a criterion with no threshold yet must
    # not disappear from the table and read as a pass.
    r = judge(3.0, Bound(limit=None, direction="max", origin="[PENDIENTE]"))
    assert r.status == "unmeasured"
    assert r.measured == 3.0


def test_a_measurement_that_never_happened_is_unmeasured_too():
    r = judge(None, Bound(limit=10.0, direction="max", origin="s120"))
    assert r.status == "unmeasured"
    assert r.margin is None


def test_a_direction_nobody_defined_raises_rather_than_guessing():
    # A typo in a direction would otherwise be read as "min" and turn a max
    # criterion upside down, which passes loudly and wrongly.
    with pytest.raises(ValueError):
        judge(3.0, Bound(limit=10.0, direction="maxx", origin="s120"))


def test_within_judges_the_magnitude_and_keeps_the_sign():
    b = Bound(limit=100, direction="within", origin="test")
    for measured in (0, 100, -100, 37, -37):
        r = judge(measured, b)
        assert r.status == "pass", measured
        assert r.measured == measured          # the sign survives to the report
    assert judge(101, b).status == "fail"
    # The case a "max" bound would pass loudly, and the reason this exists.
    assert judge(-101, b).status == "fail"
    assert judge(-500, Bound(limit=100, direction="max", origin="t")).status == "pass"


def test_within_reports_the_room_left_on_the_magnitude():
    b = Bound(limit=100, direction="within", origin="test")
    assert judge(-60, b).margin == 40
    assert judge(60, b).margin == 40
