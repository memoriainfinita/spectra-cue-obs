# SPDX-License-Identifier: GPL-3.0
"""Measures the real length of a finite region loop against its declared one.

Why this exists. s101 measured tour cue 3 twice and both times it ran long:
1900 declared / 2820 real, then 7000 / ~9500. The declared figure is not the
suspect -- finite_loop_duration computes window + (loop_count-1)*(le-ls), and
the runtime path in MediaPlayback::update walks media_in -> loop_end, then
loop_count-1 passes of the region, then the tail, which sums to the same thing.
So the excess is what a loop turn costs in the real seam, and the question is
its SHAPE:

  - per-jump cost (pause+seek+resume on ffmpeg) scales with loop_count-1,
    and loop_count 1 (no jumps at all) would come out exact;
  - a missed loop_end crossing falls through to the region_eof path
    (media_playback.h:143), which plays to the file end and restarts -- one
    whole tail plus a restart, a step of roughly a pass, not a slope.

Sweeping loop_count separates them without instrumenting anything.

Prerequisites: OBS launched with --remote-debugging-port=9222 and the panel
open. The probe opens the tour show itself and restores loop_count on the way
out.
"""
import json
import pathlib
import time
import urllib.request

import websocket

REPO = pathlib.Path(__file__).resolve().parents[2]
SHOW = str(REPO / "examples" / "shows" / "01-tour.spectra")
CUE = "tour-audio-loop"
COUNTS = [1, 2, 3, 4]
ORIGINAL = 3          # what make_example_shows.cpp writes
SAMPLE_S = 0.02       # the engine ticks every ~5 ms; this is the measurement floor

CMD = """(async (payload) => {
  const r = await fetch('/api/cmd', {method:'POST',
    headers:{'content-type':'application/json','x-spectra-token':window.SPECTRA_TOKEN},
    body: payload});
  return {status: r.status, body: await r.text()};
})(%s)"""

SNAP = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return {live: (s.live || []).map(l => l.cue_id), durations: s.durations || {}};
})()"""


class Panel:
    def __init__(self):
        t = next(x for x in json.load(urllib.request.urlopen(
            "http://127.0.0.1:9222/json/list", timeout=8)) if x.get("title") == "Spectra")
        self.ws = websocket.create_connection(t["webSocketDebuggerUrl"], timeout=300,
                                              suppress_origin=True)
        self.n = 0

    def ev(self, expr):
        self.n += 1
        cur = self.n
        self.ws.send(json.dumps({"id": cur, "method": "Runtime.evaluate",
                                 "params": {"expression": expr, "returnByValue": True,
                                            "awaitPromise": True, "timeout": 20000}}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("id") == cur:
                r = m.get("result", {})
                if "exceptionDetails" in r:
                    raise RuntimeError(str(r["exceptionDetails"])[:300])
                return r.get("result", {}).get("value")

    def cmd(self, payload):
        return self.ev(CMD % json.dumps(json.dumps(payload)))

    def snap(self):
        return self.ev(SNAP)


def set_loop_count(p, n):
    r = p.cmd({"cmd": "edit_cues", "cue_ids": [CUE], "params_patch": {"loop_count": n}})
    body = json.loads(r["body"]) if isinstance(r, dict) else {}
    if not body.get("ok"):
        raise RuntimeError(f"edit_cues loop_count={n} refused: {r}")


def run_once(p, n):
    set_loop_count(p, n)
    declared = p.snap()["durations"].get(CUE)

    p.cmd({"cmd": "panic"})
    time.sleep(0.5)
    p.cmd({"cmd": "play_cue", "cue_id": CUE})

    # Wait for it to appear before timing, so the round trip of the GO itself
    # is not counted as playing time.
    t_appear = None
    t0 = time.time()
    while time.time() - t0 < 5.0:
        if CUE in p.snap()["live"]:
            t_appear = time.time()
            break
        time.sleep(SAMPLE_S)
    if t_appear is None:
        return declared, None

    while time.time() - t_appear < 60.0:
        if CUE not in p.snap()["live"]:
            return declared, int((time.time() - t_appear) * 1000)
        time.sleep(SAMPLE_S)
    return declared, None


def set_file(p, path, total_ms):
    """Points the cue at another bed and fits the points to it.

    The region is the same 1000 ms in every run (500..1500) and the jump count
    is the same, so the only thing that varies is how much file there is. If the
    excess scales with that, the cue is playing whole passes it should not; if
    it stays put in seconds, the cost is in the seek itself.
    """
    r = p.cmd({"cmd": "edit_cues", "cue_ids": [CUE],
               "patch": {"target": path},
               "params_patch": {"loop": True, "loop_count": 3, "media_in_ms": 0,
                                "loop_start_ms": 500, "loop_end_ms": 1500,
                                "media_out_ms": total_ms}})
    body = json.loads(r["body"]) if isinstance(r, dict) else {}
    if not body.get("ok"):
        raise RuntimeError(f"edit_cues file={path} refused: {r}")


def measure(p):
    declared = p.snap()["durations"].get(CUE)
    p.cmd({"cmd": "panic"})
    time.sleep(0.5)
    p.cmd({"cmd": "play_cue", "cue_id": CUE})
    t_appear = None
    t0 = time.time()
    while time.time() - t0 < 5.0:
        if CUE in p.snap()["live"]:
            t_appear = time.time()
            break
        time.sleep(SAMPLE_S)
    if t_appear is None:
        return declared, None
    while time.time() - t_appear < 90.0:
        if CUE not in p.snap()["live"]:
            return declared, int((time.time() - t_appear) * 1000)
        time.sleep(SAMPLE_S)
    return declared, None


def mode_repeat(p, n):
    set_loop_count(p, 3)
    reals = []
    for i in range(n):
        declared, real = measure(p)
        reals.append(real)
        print(f"run {i + 1}: declared={declared}  real={real}", flush=True)
    got = [r for r in reals if r is not None]
    if got:
        print(f"\nspread: min={min(got)} max={max(got)} "
              f"range={max(got) - min(got)} over {len(got)} runs")


def mode_files(p, beds, runs=3):
    for path, total in beds:
        set_file(p, path, total)
        print(f"\n--- {path}  file={total} ms  region 500..1500  loop_count=3")
        for i in range(runs):
            declared, real = measure(p)
            excess = None if real is None or declared is None else real - declared
            print(f"  run {i + 1}: declared={declared}  real={real}  excess={excess}",
                  flush=True)


def main():
    import sys

    p = Panel()
    # from_autosave: the host refuses with autosave_newer until the question is
    # answered. False opens the named file, not an interrupted edit.
    p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
    time.sleep(2)
    p.cmd({"cmd": "panic"})
    time.sleep(0.5)

    # Nothing here is saved: the show on disk is only touched by save_show, and
    # reopening at the top of every run puts the cue back as generated.
    if len(sys.argv) > 2 and sys.argv[1] == "repeat":
        try:
            mode_repeat(p, int(sys.argv[2]))
        finally:
            p.cmd({"cmd": "panic"})
        return
    if len(sys.argv) > 2 and sys.argv[1] == "files":
        beds = [(sys.argv[i], int(sys.argv[i + 1])) for i in range(2, len(sys.argv), 2)]
        try:
            mode_files(p, beds)
        finally:
            p.cmd({"cmd": "panic"})
        return

    rows = []
    try:
        for n in COUNTS:
            declared, real = run_once(p, n)
            jumps = max(n - 1, 0)
            excess = None if real is None or declared is None else real - declared
            rows.append((n, jumps, declared, real, excess))
            print(f"loop_count={n}  jumps={jumps}  declared={declared}  "
                  f"real={real}  excess={excess}", flush=True)
    finally:
        p.cmd({"cmd": "panic"})
        set_loop_count(p, ORIGINAL)

    print()
    print("excess per jump:")
    for n, jumps, declared, real, excess in rows:
        if excess is None:
            print(f"  loop_count={n}: no measurement")
        elif jumps == 0:
            print(f"  loop_count={n}: {excess} ms with no jumps at all "
                  f"(a per-jump cost cannot explain this one)")
        else:
            print(f"  loop_count={n}: {excess} ms over {jumps} jump(s) "
                  f"= {excess / jumps:.0f} ms each")


if __name__ == "__main__":
    raise SystemExit(main())
