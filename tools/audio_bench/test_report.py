# SPDX-License-Identifier: GPL-3.0
from bounds import Bound, judge
from report import compare, exit_code, render_text, to_json

HEADER = {"obs": "32.2.2", "dll": "2026-08-20 06:46", "machine": "box-a",
          "seconds": 154.0, "dll_current": True}


def _rows():
    return [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120"))),
            ("loop", "C6 exact", judge(1, Bound(0, "exact", "s120"))),
            ("mix", "C7 mix", judge(None, Bound(None, "max", "[PENDIENTE]")))]


def test_the_text_names_every_criterion_with_its_origin():
    out = render_text(HEADER, _rows())
    assert "C2 period" in out and "s120" in out
    assert "32.2.2" in out


def test_the_text_says_unmeasured_rather_than_leaving_a_blank():
    out = render_text(HEADER, _rows())
    assert "no medido" in out


def test_a_stale_dll_is_called_out_in_the_header():
    # s121 measured a stale binary for three turns. The report says it before
    # any number, because every number below it is about another build.
    out = render_text({**HEADER, "dll_current": False}, _rows())
    assert "AVISO" in out.splitlines()[1]


def test_a_failure_outranks_an_unmeasured_in_the_exit_code():
    # A red hidden behind "some measurements are missing" is a red nobody looks
    # at.
    assert exit_code(_rows()) == 1


def test_unmeasured_alone_has_its_own_code():
    rows = [("mix", "C7 mix", judge(None, Bound(None, "max", "[PENDIENTE]")))]
    assert exit_code(rows) == 2


def test_all_green_is_zero():
    rows = [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120")))]
    assert exit_code(rows) == 0


def test_json_round_trips_through_compare():
    a = to_json(HEADER, [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120")))])
    b = to_json(HEADER, [("loop", "C2 period", judge(2000.4, Bound(2000.5, "max", "s120")))])
    out = compare(a, b)
    assert "C2 period" in out


def test_compare_names_what_only_one_side_has():
    a = to_json(HEADER, [("loop", "C2 period", judge(2000.0, Bound(2000.5, "max", "s120")))])
    b = to_json(HEADER, [("video", "sync", judge(1.0, Bound(5.0, "max", "s123")))])
    out = compare(a, b)
    assert "desaparecido" in out and "aparecido" in out


def test_compare_warns_when_the_headers_do_not_match():
    # Two batches on different OBS builds are not the same measurement, and the
    # numbers underneath must not be read as a trend.
    a = to_json(HEADER, _rows())
    b = to_json({**HEADER, "obs": "33.0.0"}, _rows())
    out = compare(a, b)
    assert out.splitlines()[0].startswith("AVISO")
