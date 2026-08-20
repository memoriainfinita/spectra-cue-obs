# SPDX-License-Identifier: GPL-3.0
"""What the buses alone cost the global audio buffer of OBS.

Its own process, and first in the batch: the global buffer is monotonic --
total_buffering_ticks is never reset anywhere in libobs -- so a session that
already played cannot say anything about buffering.

This scenario fires nothing. Everything it measures happens while the show opens
and the buses are built, which is where s121 found 21 ms on one bus and 128 ms
on another.
"""
import re

from bounds import Bound
from scenarios.base import Criterion, Scenario

_ADDING = re.compile(r"adding (\d+) milliseconds of audio buffering")


def buffering_ms(log_text):
    return sum(int(m) for m in _ADDING.findall(log_text))


class BufferScenario(Scenario):
    def __init__(self):
        super().__init__(
            name="buffer",
            own_process=True,
            buses=["main"],
            criteria=[Criterion("C5 buffering ms",
                                lambda cut, text, sc: buffering_ms(text), "main")],
            bounds={"C5 buffering ms": Bound(limit=None, direction="max",
                                             origin="[PENDIENTE]")})

    def material(self):
        return {}

    def build(self, panel):
        return None      # fires nothing

    def duration(self):
        return 0.0

    def teardown(self, panel):
        pass
