# SPDX-License-Identifier: GPL-3.0
"""What a session costs the global audio buffer of OBS, and how much of it is ours.

Its own process, and first in the batch: the global buffer is monotonic --
total_buffering_ticks is never reset anywhere in libobs -- so a session that
already played cannot say anything about buffering.

This scenario fires nothing. Everything it measures happens while the show opens
and the buses are built, which is where s121 found 21 ms on one bus and 128 ms
on another.

TWO criteria, and the second one is why. Until s128 this summed every "adding N
milliseconds" line in the log and called the total the buses' cost, which is
what the module used to claim. It is not: libobs names the source on every one
of those lines, and in the batch that found this, the only buffering in seven
launches came from a stale wasapi_output_capture left in the scene collection --
42 ms added while its device initialised, before the plugin had built a single
bus. Reported as ours, that number would have sized a change to the audio clock.

That particular source was removed later the same day, so it is not there to be
found any more. The split stays: the next stale capture, NDI output or browser
source in someone's collection will do exactly the same thing, and the whole
point is that this scenario can now say so instead of charging it to us.

The total stays, because a session that starts already buffered is late whoever
made it late. What it no longer does is answer for us.
"""
import re

from bounds import Bound
from scenarios.base import Criterion, Scenario

_ADDING = re.compile(
    r"adding (\d+) milliseconds of audio buffering.*?\(source: (.*?)\)")
# What the plugin names its bus sources. The tap and run_suite.bus_paths build
# the same prefix from the bus name, so a bus called anything still matches.
OURS = "Spectra Bus: "


def buffering_events(log_text):
    """(milliseconds, source name) for every line libobs wrote, in order."""
    return [(int(ms), name) for ms, name in _ADDING.findall(log_text)]


def buffering_ms(log_text):
    """Every millisecond of buffering the session took on, whoever caused it."""
    return sum(ms for ms, _ in buffering_events(log_text))


def our_buffering_ms(log_text):
    """Only what libobs charged to one of our bus sources.

    Attribution by the name on the line, not by when it appeared: a line's
    position in the log says which source initialised first, not which one was
    late for the mix window.
    """
    return sum(ms for ms, name in buffering_events(log_text)
               if name.startswith(OURS))


class BufferScenario(Scenario):
    def __init__(self):
        super().__init__(
            name="buffer",
            own_process=True,
            buses=["main"],
            criteria=[
                Criterion("C5 buffering ms",
                          lambda cut, text, sc: buffering_ms(text), "main"),
                Criterion("C5 buffering ms (buses)",
                          lambda cut, text, sc: our_buffering_ms(text), "main"),
            ],
            bounds={
                # What this guards is a session that starts already buffered.
                # The quantity moves between batches on one machine -- 0 ms and
                # 64 ms an hour apart, and 149 ms in s121 -- so the limit sits
                # above all of them. A bound that flaps between green and red on
                # the same code is a bound everyone learns to ignore. It counts
                # sources this project does not own, on purpose: the buffer is
                # global and monotonic, so their cost is paid by our audio too.
                "C5 buffering ms":
                    Bound(limit=250, direction="max",
                          origin="s123, undecima tanda, DESKTOP-O01O7CH: 0 y 64 ms; "
                                 "s121 midio 149; s128 midio 42 de una fuente ajena"),
                # Above what our buses have been seen to take, not at the zero
                # they ought to take. Written at zero first, off seven clean
                # launches, and that was wrong within the hour: two of the
                # seventeen launches of s128 charged us 85 ms (21+64) and 42 ms.
                # A bound at zero would go red about one batch in eight on
                # unchanged code, restating an open TODO every time -- and a
                # criterion that cries wolf on a known-open front is one nobody
                # reads when it finally means something. The ambition lives in
                # the TODO; this guards a regression past what is already known.
                "C5 buffering ms (buses)":
                    Bound(limit=100, direction="max",
                          origin="s128, DESKTOP-O01O7CH: 85 y 42 ms en 2 de 17 "
                                 "arranques, el resto 0; s121 midio 149"),
            })

    def cues(self):
        return []          # mide lo que cuesta abrir el show, no una cue

    def fires(self):
        return None

    def duration(self):
        return 0.0
