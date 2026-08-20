# SPDX-License-Identifier: GPL-3.0
from log_window import slice_log

LOG = ("07:00:24.329: CPU Name: whatever\n"
       "07:00:26.982: adding 21 milliseconds of audio buffering, total 21\n"
       "07:00:29.157: adding 21 milliseconds of audio buffering, total 42\n"
       "07:00:31.000: Restarting source audio\n")


def test_a_window_keeps_only_the_lines_inside_it():
    out = slice_log(LOG, "07:00:26.000", "07:00:30.000")
    assert out.count("audio buffering") == 2
    assert "Restarting" not in out
    assert "CPU Name" not in out


def test_the_bounds_are_inclusive():
    out = slice_log(LOG, "07:00:26.982", "07:00:26.982")
    assert out.strip().endswith("total 21")


def test_an_empty_window_yields_nothing_rather_than_everything():
    # The failure that matters: a window that matches no line must not fall
    # back to the whole log, which would read as a clean count off the wrong
    # session and would be believed.
    assert slice_log(LOG, "08:00:00.000", "08:00:01.000") == ""


def test_a_continuation_line_belongs_to_the_stamp_above_it():
    # OBS wraps some records across lines; the tail carries no stamp of its
    # own and dropping it would lose half a record.
    log = ("07:00:26.982: audio settings reset:\n"
           "\tmax buffering:   960 milliseconds\n"
           "07:00:40.000: later\n")
    out = slice_log(log, "07:00:26.000", "07:00:27.000")
    assert "max buffering" in out
    assert "later" not in out


def test_a_leading_line_without_any_stamp_is_dropped():
    assert slice_log("\tno stamp yet\n07:00:26.982: in\n",
                     "07:00:26.000", "07:00:27.000").strip() == "07:00:26.982: in"
