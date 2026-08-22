# SPDX-License-Identifier: GPL-3.0
"""What a criterion is judged against, and how much room it had.

The report gives margin rather than a bare verdict: a criterion that passes by a
hair and one that passes with ten times the room say the same word and are not
the same health, and it is the room that transfers to another machine.

Every limit carries where it came from. A threshold without an origin is a made
up number that nobody can tell demanding from generous three months later.
"""
from dataclasses import dataclass
from typing import Optional

DIRECTIONS = ("max", "min", "exact", "within")


@dataclass(frozen=True)
class Bound:
    limit: Optional[float]     # None = still to be measured
    direction: str             # "max", "min" or "exact"
    origin: str                # which session measured it, on which machine


@dataclass(frozen=True)
class Reading:
    status: str                # "pass", "fail" or "unmeasured"
    measured: Optional[float]
    limit: Optional[float]
    margin: Optional[float]    # room left; negative when over. None when it has no meaning
    origin: str


def judge(measured, bound):
    # A misspelled direction would otherwise fall through to one of the two and
    # read a criterion upside down, which passes loudly and wrongly.
    if bound.direction not in DIRECTIONS:
        raise ValueError(f"unknown direction {bound.direction!r}")
    if measured is None or bound.limit is None:
        return Reading("unmeasured", measured, bound.limit, None, bound.origin)
    if bound.direction == "exact":
        status = "pass" if measured == bound.limit else "fail"
        return Reading(status, measured, bound.limit, None, bound.origin)
    if bound.direction == "within":
        # Judged on the magnitude, reported with its sign. A signed quantity
        # that has to stay near zero cannot be bounded by "max": a large
        # negative would pass loudly. And the sign is not noise to be thrown
        # away before the report -- for the AV offset it is the whole reason
        # the number is being taken, since it says which side to compensate.
        margin = bound.limit - abs(measured)
    elif bound.direction == "max":
        margin = bound.limit - measured
    else:
        margin = measured - bound.limit
    return Reading("pass" if margin >= 0 else "fail",
                   measured, bound.limit, margin, bound.origin)
