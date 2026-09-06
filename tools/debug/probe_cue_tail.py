# SPDX-License-Identifier: GPL-3.0
"""Compares the natural END of a tone through two paths, recorded on the mix.

s104 reported that a cue's end cuts at full amplitude and the file's own 10 ms
down-ramp never reaches the output. That was only ever measured on a Spectra
cue. This asks the prior question -- is it ours at all? -- by putting a stock
ffmpeg_source through the identical measurement, and answered it in s107: over
8 pairs both paths lost the tail equally (mean descent 1.0 blocks each).

The rig, and why each part is the way it is:

  - a scratch scene becomes program, so nothing else in the collection feeds
    the mix. This is the mix-side twin of the loopback pollution trap that
    obs_audio_loopback.py documents;
  - the stock source is created INSIDE the recording rather than muted and
    unmuted between takes. Muting it left 4 of 5 takes silent, and a silent
    take reads like a clean one;
  - bus routing goes to monitor_and_output, not none. `none` sends a bus to
    the emission mix only, which records correctly and means nobody in the
    room can tell the probe is working;
  - the default AAC recorder is kept deliberately. The tone was encoded
    through the profile's exact chain (hybrid_mp4 / aac 160k) at ten sub-frame
    offsets and the ramp survived every one to within 0.2 points, so the
    encoder is not what truncates the tail. Simple-mode Lossless would record
    huffyuv AVI and cost tens of GB for nothing.

Read the result off the descent column: the source file's ramp falls over ~9
one-millisecond blocks, so a take that reproduces it scores 5 or more and a
take that cuts scores 0 or 1.

Everything is put back: scene restored and deleted, cue removed, bus routing
restored, inputs removed. Nothing is saved, so the show on disk is never
written.

Usage:
  python probe_cue_tail.py [reps] [tone_seconds]
"""
import json
import os
import pathlib
import sys
import tempfile
import time

import audio_click_meter
from probe_cue_clicks import Obs, Panel, aside_autosave, find_bus, wait_for_file

REPO = pathlib.Path(__file__).resolve().parents[2]
SHOW = str(REPO / "examples" / "shows" / "01-tour.spectra")
SCENE = "spectra-endtest"
STOCK = "spectra-endtest-stock"
MAIN_BUS = "main"
LEAD_S = 3.0
NOMINAL = audio_click_meter.AMP
# The source file's own ramp, measured off the wav with this same analyser.
REF = [94.6, 83.9, 69.0, 51.8, 47.2, 34.2, 18.9, 7.4]


def profile(path):
    """(audible seconds, blocks of descent before silence, last 12 blocks %)."""
    x, sr = audio_click_meter.decode(path)
    w = max(1, int(sr / 1000.0))
    env = [max(abs(v) for v in x[b:b + w]) for b in range(0, len(x) - w, w)]
    if not env or max(env) == 0:
        return None
    idx = [i for i, v in enumerate(env) if v > 0.02 * NOMINAL]
    if not idx:
        return None
    first, last = idx[0], idx[-1]
    tail = [round(100.0 * env[i] / NOMINAL, 1) for i in range(max(0, last - 11), last + 1)]
    desc, i = 0, last
    while i > 0 and env[i] < 0.9 * NOMINAL:
        desc += 1
        i -= 1
    return (last - first + 1) / 1000.0, desc, tail


def take(o, fire, after, seconds):
    o.req("StartRecord")
    time.sleep(LEAD_S)
    fire()
    time.sleep(seconds + 3.0)
    out = o.req("StopRecord")["outputPath"]
    after()
    wait_for_file(out)
    return out


def main():
    reps = int(sys.argv[1]) if len(sys.argv) > 1 else 8
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 5.0
    tone = os.path.join(tempfile.gettempdir(), f"spectra-tail-tone-{int(seconds)}s.wav")
    audio_click_meter.make_tone(tone, seconds, 48000)
    print(f"tone: {tone}  {seconds:.1f} s, {audio_click_meter.RAMP_MS:.0f} ms ramps")

    o = Obs()
    p = Panel()

    prev_scene = o.req("GetCurrentProgramScene")["sceneName"]
    scenes = [s["sceneName"] for s in o.req("GetSceneList")["scenes"]]
    made_scene = SCENE not in scenes
    if made_scene:
        o.req("CreateScene", {"sceneName": SCENE})
    o.req("SetCurrentProgramScene", {"sceneName": SCENE})
    print(f"program scene {prev_scene!r} -> {SCENE!r}")

    aside_autosave()
    p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
    time.sleep(2)
    p.cmd({"cmd": "panic"})
    time.sleep(2)

    bus = find_bus(p.snap(), MAIN_BUS)
    bus_id, before_routing = bus["id"], bus.get("routing") or {}
    print(f"bus {bus_id}: routing was {json.dumps(before_routing)}")

    cue_id, rows = None, []
    try:
        # Audible AND in the mix, so the room can hear the run and the
        # recording still measures the emission path.
        routing = dict(before_routing)
        routing["monitoring"] = "monitor_and_output"
        p.cmd({"cmd": "edit_bus", "bus": {"id": bus_id, "name": bus.get("name", "Main"),
                                          "routing": routing}})
        cue_id = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        p.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
               "patch": {"name": "tail probe tone", "target": tone},
               "params_patch": {"loop": False, "media_in_ms": 0, "volume": 1.0}})
        print(f"cue {cue_id} -> the tone\n")

        def make_stock():
            o.req("CreateInput", {
                "sceneName": SCENE, "inputName": STOCK, "inputKind": "ffmpeg_source",
                "inputSettings": {"local_file": tone, "is_local_file": True,
                                  "looping": False, "close_when_inactive": False,
                                  "restart_on_activate": False,
                                  "clear_on_media_end": True},
                "sceneItemEnabled": True})
            o.req("SetInputAudioMonitorType",
                  {"inputName": STOCK,
                   "monitorType": "OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT"})

        def drop_stock():
            names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
            if STOCK in names:
                o.req("RemoveInput", {"inputName": STOCK})

        for r in range(1, reps + 1):
            out = take(o, make_stock, drop_stock, seconds)
            rows.append(("A stock", r, profile(out), os.path.basename(out)))
            print(f"  A{r}: {rows[-1][2]}", flush=True)

            out = take(o, lambda: p.cmd({"cmd": "play_cue", "cue_id": cue_id}),
                       lambda: p.cmd({"cmd": "panic"}), seconds)
            rows.append(("B cue", r, profile(out), os.path.basename(out)))
            print(f"  B{r}: {rows[-1][2]}", flush=True)
    finally:
        try:
            p.cmd({"cmd": "panic"})
            if cue_id:
                p.cmd({"cmd": "remove_cue", "cue_id": cue_id})
            p.cmd({"cmd": "edit_bus", "bus": {"id": bus_id, "name": bus.get("name", "Main"),
                                              "routing": before_routing}})
            names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
            if STOCK in names:
                o.req("RemoveInput", {"inputName": STOCK})
            o.req("SetCurrentProgramScene", {"sceneName": prev_scene})
            if made_scene:
                o.req("RemoveScene", {"sceneName": SCENE})
            print("\nput back: cue removed, bus routing restored, scene restored")
        except Exception as ex:
            print(f"cleanup incomplete: {ex}", file=sys.stderr)

    print(f"\n{'path':9} {'rep':>3} {'audible s':>10} {'desc':>5}  last 12 blocks (% of plateau)")
    for path, r, prof, name in rows:
        if not prof:
            print(f"{path:9} {r:3}   -- unusable take --   {name}")
            continue
        dur, desc, tail = prof
        print(f"{path:9} {r:3} {dur:10.3f} {desc:5d}  {tail}")
    print(f"\nsource file ramp: {REF}")
    for label in ("A stock", "B cue"):
        d = [p[1] for n, _, p, _ in rows if n == label and p]
        if d:
            kept = sum(1 for v in d if v >= 5)
            print(f"{label}: ramp reproduced in {kept}/{len(d)} takes "
                  f"(descent blocks {sorted(d)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
