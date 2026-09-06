# SPDX-License-Identifier: GPL-3.0
"""Does the loop jump SOUND? The open question left by s105.

s105 established the mechanism -- every region jump makes libobs restart the
source audio, once per loop, 345-440 ms -- and closed the duration defect, but
the TODO still says "sin medir todavia si suena". This measures it.

The material is chosen so that a transient at the seam can only be the
mechanism:

  - 480 Hz at 48 kHz is exactly 100 samples per cycle, so a loop region on
    millisecond boundaries is a whole number of cycles and the seam is
    phase-continuous. At 440 Hz a cycle is 109.09 samples and every seam would
    click by construction, measuring the tone instead of the plugin.
  - the region is interior (1000 -> 3000 ms), so the file's own 10 ms ramps sit
    at the ends and never at a seam.

Recorded on the mix and audible at the same time (monitor_and_output), so the
seams can be heard while the count is taken.

What it found in s107: 13 transients in ~14 s against 2-3 per 30 s for a cue
without a loop, periodic with the turn, three per turn (at the seam, +0.085 s
and +0.89 s), residuals up to 5757 over a floor of 32. One carried a signal
level of 2477 against a plateau of 8000 -- a level drop, not a click, which is
the signature of libobs restarting the source audio.

LIMIT, and it is the reason the take cannot attribute all three: the measured
period came out 1.963 s against the region's 2.000, so the seek does not land
where it is asked. The phase continuity the 480 Hz material was chosen to
guarantee therefore does not hold in practice, and a phase-jump click cannot be
told apart from the restart by this take alone. Correlating against the
SPECTRA_LOOP_DEBUG log (media_playback.h, gated by the env var) is what would
separate them.

Usage:
  python probe_loop_seam_audible.py [loop_count]
"""
import json
import math
import os
import pathlib
import struct
import sys
import tempfile
import time
import wave

import audio_click_meter
from probe_cue_clicks import Obs, Panel, aside_autosave, find_bus, wait_for_file

REPO = pathlib.Path(__file__).resolve().parents[2]
SHOW = str(REPO / "examples" / "shows" / "01-tour.spectra")
SCENE = "spectra-endtest"
MAIN_BUS = "main"
LEAD_S = 3.0
RATE = 48000
FREQ = 480.0            # 100 samples per cycle at 48 kHz -- see the header
TONE_S = 6.0
LOOP_START_MS = 1000    # 480 whole cycles
LOOP_END_MS = 3000      # 1440 whole cycles


def make_tone(path):
    n = int(TONE_S * RATE)
    ramp = int(audio_click_meter.RAMP_MS * RATE / 1000.0)
    out = bytearray()
    for i in range(n):
        g = 1.0
        if i < ramp:
            g = 0.5 - 0.5 * math.cos(math.pi * i / ramp)
        elif i >= n - ramp:
            g = 0.5 - 0.5 * math.cos(math.pi * (n - 1 - i) / ramp)
        v = int(audio_click_meter.AMP * g * math.sin(2.0 * math.pi * FREQ * i / RATE))
        out += struct.pack("<h", max(-32768, min(32767, v)))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(bytes(out))


def main():
    loop_count = int(sys.argv[1]) if len(sys.argv) > 1 else 5
    tone = os.path.join(tempfile.gettempdir(), "spectra-loop-tone-480.wav")
    make_tone(tone)
    region_s = (LOOP_END_MS - LOOP_START_MS) / 1000.0
    # first pass to the region end, then the repeats, then the tail
    span = LOOP_END_MS / 1000.0 + (loop_count - 1) * region_s + (TONE_S - LOOP_END_MS / 1000.0)
    print(f"tone: {tone}  {TONE_S:.0f} s @ {FREQ:.0f} Hz, region "
          f"{LOOP_START_MS}-{LOOP_END_MS} ms x{loop_count}, expect ~{span:.1f} s")

    o = Obs()
    p = Panel()
    prev_scene = o.req("GetCurrentProgramScene")["sceneName"]
    scenes = [s["sceneName"] for s in o.req("GetSceneList")["scenes"]]
    made_scene = SCENE not in scenes
    if made_scene:
        o.req("CreateScene", {"sceneName": SCENE})
    o.req("SetCurrentProgramScene", {"sceneName": SCENE})

    aside_autosave()
    p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
    time.sleep(2)
    p.cmd({"cmd": "panic"})
    time.sleep(2)

    bus = find_bus(p.snap(), MAIN_BUS)
    bus_id, before_routing = bus["id"], bus.get("routing") or {}
    print(f"bus {bus_id}: routing was {json.dumps(before_routing)}")

    cue_id, out = None, None
    try:
        routing = dict(before_routing)
        routing["monitoring"] = "monitor_and_output"
        p.cmd({"cmd": "edit_bus", "bus": {"id": bus_id, "name": bus.get("name", "Main"),
                                          "routing": routing}})
        cue_id = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        p.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
               "patch": {"name": "loop seam tone", "target": tone},
               "params_patch": {"loop": True, "play_count": 0,
                                "loop_count": loop_count,
                                "loop_start_ms": LOOP_START_MS,
                                "loop_end_ms": LOOP_END_MS,
                                "media_in_ms": 0, "volume": 1.0}})
        print(f"cue {cue_id} -> the tone")

        o.req("StartRecord")
        time.sleep(LEAD_S)
        t0 = time.time()
        p.cmd({"cmd": "play_cue", "cue_id": cue_id})
        print("firing; the seams should be at the times listed below", flush=True)
        time.sleep(span + 4.0)
        out = o.req("StopRecord")["outputPath"]
        wait_for_file(out)
        print(f"recorded: {out}  (cue ran {time.time() - t0:.1f} s)\n")
    finally:
        try:
            p.cmd({"cmd": "panic"})
            if cue_id:
                p.cmd({"cmd": "remove_cue", "cue_id": cue_id})
            p.cmd({"cmd": "edit_bus", "bus": {"id": bus_id, "name": bus.get("name", "Main"),
                                              "routing": before_routing}})
            o.req("SetCurrentProgramScene", {"sceneName": prev_scene})
            if made_scene:
                o.req("RemoveScene", {"sceneName": SCENE})
            print("put back: cue removed, bus routing restored, scene restored\n")
        except Exception as ex:
            print(f"cleanup incomplete: {ex}", file=sys.stderr)

    if not out:
        return 1
    hits, med, p95 = audio_click_meter.count(out)
    if p95 > 3 * max(med, 1):
        print("\n  WARNING: floor not flat; something else sounded. Not comparable.")

    # Where the seams should be, measured from the start of the tone in the file.
    seams = [LOOP_END_MS / 1000.0 + k * region_s for k in range(loop_count - 1)]
    print(f"\n  seams expected at (from cue start): "
          f"{', '.join(f'{s:.3f}' for s in seams)} s")
    print("  the recording's own zero is not the cue's, so compare the GAPS:")
    if len(hits) > 1:
        gaps = [round(hits[i + 1][0] - hits[i][0], 3) for i in range(len(hits) - 1)]
        print(f"  gaps between detected transients: {gaps}")
        print(f"  the region is {region_s:.3f} s; a seam artefact repeats at that gap")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
