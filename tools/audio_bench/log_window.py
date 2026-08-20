# SPDX-License-Identifier: GPL-3.0
"""The stretch of an OBS log that belongs to one scenario.

A batch runs several scenarios inside one OBS process, so the counts that come
off the log -- restarts, buffering, dry stretches, prefetch slack, bus peak --
are not attributable to any of them without this. Every OBS record starts with
HH:MM:SS.mmm; the wrapped tail of a record carries no stamp and belongs to the
stamp above it.

The stamps are compared as text, which is the same order as time within one day
and the wrong order across midnight. A batch that straddles midnight would read
its windows empty rather than wrong.

An empty result is a real answer. Falling back to the whole log when the window
matches nothing would report a clean count taken off somebody else's stretch.
"""
import re

_STAMP = re.compile(r"^(\d{2}:\d{2}:\d{2}\.\d{3}):")


def slice_log(text, start, end):
    out, keeping = [], False
    for line in text.splitlines(keepends=True):
        m = _STAMP.match(line)
        if m:
            keeping = start <= m.group(1) <= end
        elif not out:
            keeping = False
        if keeping:
            out.append(line)
    return "".join(out)
