# SPDX-License-Identifier: GPL-3.0
from scenarios.buffer import buffering_ms


def test_no_buffering_line_is_zero_milliseconds():
    assert buffering_ms("07:00:24.000: CPU Name: whatever\n") == 0


def test_the_milliseconds_of_each_line_are_added_up():
    # s121 measured 21 ms on the monitor bus and 128 ms on the FX bus, both
    # before any cue fired. The count of events was never the quantity that
    # mattered; the milliseconds are.
    log = ("07:00:26.982: adding 21 milliseconds of audio buffering, total audio "
           "buffering is now 21 milliseconds (source: Spectra Bus: Monitor)\n"
           "07:00:29.157: adding 128 milliseconds of audio buffering, total audio "
           "buffering is now 149 milliseconds (source: Spectra Bus: FX)\n")
    assert buffering_ms(log) == 149


def test_a_restart_line_adds_nothing():
    assert buffering_ms("07:00:31.000: Restarting source audio\n") == 0
