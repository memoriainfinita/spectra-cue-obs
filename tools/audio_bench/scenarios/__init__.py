# SPDX-License-Identifier: GPL-3.0
"""The batch, in the order it runs.

An explicit list, not a scan of the directory: the order matters -- the buffer
scenario runs first and in its own process -- and an order that depends on how
the filesystem lists a directory is an order that changes by itself.
"""
from scenarios.av_sync import AvSyncScenario
from scenarios.buffer import BufferScenario
from scenarios.envelopes import EnvelopeScenario
from scenarios.load import LoadScenario
from scenarios.loop import LoopScenario
from scenarios.mix import MixScenario
from scenarios.routing import RoutingScenario
from scenarios.streaming import StreamingScenario
from scenarios.video_sync import VideoSyncScenario

ORDER = [BufferScenario(), LoopScenario(), MixScenario(), EnvelopeScenario(),
         RoutingScenario(), VideoSyncScenario(), AvSyncScenario(),
         StreamingScenario(), LoadScenario()]


def select(only):
    if only is None:
        return list(ORDER)
    picked = [s for s in ORDER if s.name == only]
    if not picked:
        names = ", ".join(s.name for s in ORDER) or "(ninguno)"
        raise SystemExit(f"no scenario named {only!r}; there are: {names}")
    return picked
