# SPDX-License-Identifier: GPL-3.0
"""Which stretch of a bus's derivation belongs to one scenario.

A batch keeps one OBS process and one derivation per bus, growing across every
scenario. The origin of a scenario's stretch is how long the file was just
before it fired -- a fact read off the file, not a count of seconds.

This works because the tap patches the wav header and flushes on every write
(derivation_tap.h), so the declared length is live truth rather than something
that only settles when OBS closes.

Locating by mark instead was tried on paper and does not hold: head_origin
returns the FIRST head mark in the file and locate only scans the first 90 s,
so every scenario after the first would land on the first one's mark.
"""
import os
import wave


_FORBIDDEN = '<>:"/\|?*'


def derivation_path(base, bus_display_name):
    """The file the tap opens for one bus.

    Mirrors derivation_file_name in derivation_tap.h, including the sanitising:
    bus names are not path components, and the default one carries a colon.

    The argument is the bus's SOURCE name ("Spectra Bus: Main"), not the id the
    show uses ("main"). They are different fields (bus_manager.cpp), and
    building this from the id yields a path nobody ever writes.
    """
    safe = "".join("_" if ch in _FORBIDDEN else ch for ch in bus_display_name)
    return f"{base}-{safe}-{_name_tag(bus_display_name)}.wav"


def _name_tag(bus_display_name):
    """FNV-1a of the exact name, low 16 bits. Mirrors derivation_name_tag.

    Sanitising cannot tell "FX" from "fx" and neither can Windows, so without
    this the two buses share one file and what is left belongs to neither. Both
    sides pin the expected strings literally on purpose: a formula copied twice
    is how the two drift apart with nothing failing.
    """
    h = 2166136261
    for b in bus_display_name.encode("utf-8"):
        h = ((h ^ b) * 16777619) & 0xffffffff
    return f"{h & 0xffff:04x}"


def frames_now(path):
    if not os.path.exists(path):
        return 0
    try:
        with wave.open(path) as w:
            return w.getnframes()
    except (wave.Error, EOFError):
        # A header caught mid-patch. Zero, not a guess: a wrong origin is worse
        # than a late one, and the caller reads again.
        return 0


def slice_from(path, first_frame, out_path):
    with wave.open(path) as w:
        rate, chans, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
        total = w.getnframes()
        start = min(first_frame, total)
        w.setpos(start)
        frames = w.readframes(total - start)
    with wave.open(out_path, "w") as o:
        o.setnchannels(chans)
        o.setsampwidth(width)
        o.setframerate(rate)
        o.writeframes(frames)
    return out_path
