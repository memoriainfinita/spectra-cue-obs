"""What makes a take valid, decided before the take rather than after it.

Both of these answer a question whose wrong answer is silent. A take that
buffered before it started reads as a normal take; a cue whose gain is not unity
reads as "not exact" for a reason that has nothing to do with what is being
measured. Neither shows up in the output.
"""
import re

# "adding 43 milliseconds of audio buffering, total 64 milliseconds (source: x)"
# Deliberately not matched on "buffering" alone: the restart line that travels
# with it says something else, and counting it would throw away good takes.
_BUFFERING = re.compile(r"adding \d+ milliseconds of audio buffering")


def buffering_count(log_text):
    """Buffering events in the OBS log so far.

    The precondition of a valid take is zero. The global audio buffer of OBS is
    monotonic -- total_buffering_ticks is never reset anywhere in libobs -- so
    one late block from any source leaves its latency in place for the rest of
    the session, and once the cap is reached add_audio_buffering stops logging
    altogether. A take on a session that already buffered cannot speak about
    buffering, and cannot be rescued by interpretation.
    """
    return len(_BUFFERING.findall(log_text))


def unity_gain_problems(params):
    """Why this cue's gain would corrupt a sample-for-sample comparison.

    Empty list = nothing in the way. Anything else has to stop the take: the
    derivation is compared against the file itself, so any gain other than 1.0
    moves every sample and the comparison fails on scale rather than position.

    Absent keys are problems, not passes. The whole point is to catch the
    configuration that looks compliant because nobody set it.
    """
    problems = []
    if "volume" not in params:
        problems.append("no volume in the cue params")
    elif params["volume"] != 1.0:
        problems.append(f"volume is {params['volume']}, not 1.0")

    if "sends" not in params:
        problems.append("no sends in the cue params")
    elif not params["sends"]:
        problems.append("the cue sends to no bus")
    else:
        for s in params["sends"]:
            if s.get("level") != 1.0:
                problems.append(f"send to {s.get('bus')} is {s.get('level')}, not 1.0")
    return problems


def blocks_exactness(params):
    """Why this cue's gain rules out a sample-for-sample comparison.

    Split from unity_gain_problems, which speaks for a whole take: a batch runs
    fades and bus trims on purpose, and those scenarios are valid takes that
    simply cannot carry the exactness criteria. Empty list = nothing in the way.

    Absent keys are problems, not passes, for the same reason as above: the
    configuration nobody set reads as compliant. The legacy volume_envelope key
    counts as a volume lane because the product's parser reads it as one.
    """
    problems = unity_gain_problems(params)
    for lane in params.get("automation", []):
        if lane.get("target") in ("volume", "pan"):
            problems.append(f"an automation lane moves {lane['target']}")
    if params.get("volume_envelope"):
        problems.append("a legacy volume_envelope moves volume")
    return problems
