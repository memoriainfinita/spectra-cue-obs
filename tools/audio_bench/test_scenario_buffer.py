# SPDX-License-Identifier: GPL-3.0
"""The two readings, and above all that they are not the same reading.

Until s128 there was one, it summed every line whatever the source, and the
module called the result the buses' cost. A stale wasapi_output_capture in the
scene collection is what showed it was not: 42 ms charged to it, before a single
bus existed, and about to be read as a number the audio clock should be sized
against.
"""
from scenarios.buffer import (OURS, BufferScenario, buffering_events,
                              buffering_ms, our_buffering_ms)

OURS_LINE = ("07:00:26.982: adding 21 milliseconds of audio buffering, total audio "
             "buffering is now 21 milliseconds (source: Spectra Bus: Monitor)\n")
OURS_LINE_2 = ("07:00:29.157: adding 128 milliseconds of audio buffering, total audio "
               "buffering is now 149 milliseconds (source: Spectra Bus: FX)\n")
# Copied from the log of the launch that found this, not invented.
FOREIGN_LINE = ("13:49:42.120: adding 42 milliseconds of audio buffering, total audio "
                "buffering is now 42 milliseconds (source: spectra-poc-loopback)\n")


def test_no_buffering_line_is_zero_milliseconds():
    assert buffering_ms("07:00:24.000: CPU Name: whatever\n") == 0
    assert our_buffering_ms("07:00:24.000: CPU Name: whatever\n") == 0


def test_the_milliseconds_of_each_line_are_added_up():
    # s121 measured 21 ms on the monitor bus and 128 ms on the FX bus, both
    # before any cue fired. The count of events was never the quantity that
    # mattered; the milliseconds are.
    assert buffering_ms(OURS_LINE + OURS_LINE_2) == 149


def test_a_restart_line_adds_nothing():
    assert buffering_ms("07:00:31.000: Restarting source audio\n") == 0


def test_a_foreign_source_counts_in_the_total_and_not_in_ours():
    # The whole point. The total is what the session pays, whoever caused it;
    # ours is what this project has to answer for.
    assert buffering_ms(FOREIGN_LINE) == 42
    assert our_buffering_ms(FOREIGN_LINE) == 0


def test_a_mixed_log_splits_the_two_apart():
    log = FOREIGN_LINE + OURS_LINE + OURS_LINE_2
    assert buffering_ms(log) == 191
    assert our_buffering_ms(log) == 149


def test_the_source_is_read_off_the_line_and_not_from_its_position():
    # A line's place in the log says which source initialised first, not which
    # one was late. In the launch this came from, the foreign line was FIRST.
    events = buffering_events(FOREIGN_LINE + OURS_LINE)
    assert events == [(42, "spectra-poc-loopback"), (21, "Spectra Bus: Monitor")]


def test_a_bus_under_any_name_is_still_ours():
    # bus_paths builds the same prefix off whatever the show calls the bus, so
    # attribution must not depend on the three names the suite happens to use.
    line = ("07:00:26.982: adding 7 milliseconds of audio buffering, total audio "
            "buffering is now 7 milliseconds (source: " + OURS + "Sala)\n")
    assert our_buffering_ms(line) == 7


def test_the_scenario_declares_both_criteria():
    sc = BufferScenario()
    assert [c.name for c in sc.criteria] == ["C5 buffering ms",
                                             "C5 buffering ms (buses)"]


def test_our_bound_sits_above_what_our_buses_have_been_seen_to_take():
    # Not at the zero they ought to take. s128 wrote zero off seven clean
    # launches and was wrong within the hour: two of seventeen charged us 85
    # and 42 ms. A bound at zero restates an open TODO one batch in eight, and
    # a criterion that cries wolf on a known-open front is one nobody reads.
    sc = BufferScenario()
    limit = sc.bounds["C5 buffering ms (buses)"].limit
    assert limit > 85, "por debajo de lo ya medido: rojo sobre codigo sin tocar"
    assert limit < sc.bounds["C5 buffering ms"].limit,         "lo nuestro no puede tolerar mas que el total del que forma parte"
    assert "85" in sc.bounds["C5 buffering ms (buses)"].origin


def test_it_still_fires_nothing_and_owns_its_process():
    sc = BufferScenario()
    assert sc.cues() == []
    assert sc.fires() is None
    assert sc.own_process is True
