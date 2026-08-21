# SPDX-License-Identifier: GPL-3.0
"""What every scenario looks like.

A scenario DECLARES its cues -- the batch's show carries them -- fires one, waits
out its audio and stops. It never creates, edits or removes a cue, and it never
launches OBS or touches a bus: the tap is created with the bus and the derivation
file is named after it and opened with "wb", so a bus recreated under the same
name truncates the file and takes every earlier scenario's stretch with it.
"""
from dataclasses import dataclass, field
from typing import Callable, List


@dataclass(frozen=True)
class Criterion:
    name: str
    reader: Callable          # (slice_path, log_window_text, scenario) -> number or None
    bus: str                  # which bus's derivation this is read from


@dataclass
class Scenario:
    name: str
    criteria: List[Criterion]
    bounds: dict
    own_process: bool = False
    buses: List[str] = field(default_factory=lambda: ["main"])

    def cues(self):
        """Las cues que este escenario declara en el show.

        Declaradas, no construidas: el editor no entra en el camino de nada que
        se mida. Los grupos traen sus hijos dentro.
        """
        raise NotImplementedError

    def fires(self):
        """El id que el corredor dispara, o None si no dispara nada."""
        raise NotImplementedError

    def duration(self):
        """Seconds of audio that have to sound."""
        raise NotImplementedError

    def during(self, panel):
        """Anything the scenario does while its audio plays.

        Transport lives here: a pause, a seek and a resume are what the fourth
        scenario measures, and they have to happen inside the stretch. Whatever
        this spends is taken off the wait that follows, so a scenario that acts
        for two seconds still sounds for as long as duration() says.
        """
        return None
