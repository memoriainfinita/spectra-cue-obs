"""Reading the panel snapshot without guessing its shape.

Cues live in show.lists[].cues[] and nest through children. Reading them from
show.cues -- which does not exist -- returned nothing for a cue that was there,
and the gain guard downstream reported it as missing fields. The take was
refused, correctly, for a reason that had nothing to do with the take.
"""


def _walk(cues):
    for c in cues or []:
        yield c
        yield from _walk(c.get("children"))


def cue_params(snapshot, cue_id):
    """The cue's params, or None if there is no such cue.

    None rather than {}: an empty dict flows on and is reported as a cue with
    missing fields, which is a different fault with a different fix.
    """
    for lst in ((snapshot.get("show") or {}).get("lists") or []):
        for c in _walk(lst.get("cues")):
            if c.get("id") == cue_id:
                return c.get("params") or {}
    return None
