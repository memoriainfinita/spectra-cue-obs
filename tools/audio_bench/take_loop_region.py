# SPDX-License-Identifier: GPL-3.0
"""One take of the PRODUCT playing a loop region, measured like the PoC.

What this exists for: the product's numbers for the loop defect come from s107,
taken against OBS 32.1.1 with an analyzer that had none of the protections the
bench learned afterwards. Comparing them against the PoC's is comparing two
different methods as much as two different paths. This takes the product's side
with the bench's instruments, so an alternating batch can be run in one sitting.

The measurement lands in the derivation, tapped by SPECTRA_DERIVE in the bus
mix: what the cue handed over before a mixer, a device or an encoder touched
it. tools/audio_bench/derived_marks reads which part of the file actually
sounded off that file.

What invalidates a take, checked here rather than discovered later:

  - any 'adding N milliseconds of audio buffering' before the cue fires. The
    global audio buffer of OBS is monotonic, so a session that already buffered
    cannot speak about buffering (s108).
  - a cue gain other than unity. The derivation is compared against the file
    itself; any other gain moves every sample and the comparison fails on scale
    instead of position.
  - a derivation that never grew: silence reads as a mute take, and a mute take
    reads as zero of everything.

OBS is launched here rather than reused, for the same reason run_take.ps1 does
it: a take starts from a fresh process or it is not a take. The environment is
built explicitly, because SPECTRA_* variables from an earlier launch survive in
the harness and a take once came out in a configuration nobody asked for.

Usage:
  python take_loop_region.py [loops] [label]
"""
import json
import os
import subprocess
import sys
import time
import urllib.request

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "debug"))

from probe_cue_clicks import Obs, Panel, aside_autosave, find_bus  # noqa: E402

from snapshot_read import cue_params  # noqa: E402
from take_guards import buffering_count, unity_gain_problems  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHOW = os.path.join(ROOT, "examples", "shows", "01-tour.spectra")
MATERIAL = os.path.join(ROOT, "poc", "tools", "material-48000.wav")
OBS_EXE = (r"C:\Program Files (x86)\Steam\steamapps\common"
           r"\OBS Studio\bin\64bit\obs64.exe")
LOGDIR = os.path.join(os.environ["APPDATA"], "obs-studio", "logs")

MAIN_BUS = "main"
LOOP_START_MS, LOOP_END_MS = 1000, 3000     # the region the material marks
READY = "spectra: bridge on"

# The full snapshot: probe_cue_clicks' SNAP returns buses and live ids only, and
# this take has to read the cue's own gain back rather than trust that it was
# set.
FULL_SNAP = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  return await r.json();
})()"""


def newest_log(exclude):
    logs = [f for f in os.listdir(LOGDIR) if f.endswith(".txt") and f not in exclude]
    if not logs:
        return None
    logs.sort(key=lambda f: os.path.getmtime(os.path.join(LOGDIR, f)))
    return os.path.join(LOGDIR, logs[-1])


def launch_obs(derive_base, loop_debug):
    if subprocess.run(["powershell", "-NoProfile", "-c",
                       "if (Get-Process obs64 -EA SilentlyContinue) {exit 1} else {exit 0}"],
                      capture_output=True).returncode != 0:
        raise SystemExit("OBS is already running; every take starts from a fresh launch")

    env = {k: v for k, v in os.environ.items() if not k.startswith("SPECTRA_")}
    env["SPECTRA_DERIVE"] = derive_base
    env["SPECTRA_LOOP_DEBUG"] = loop_debug

    before = {f for f in os.listdir(LOGDIR) if f.endswith(".txt")}
    proc = subprocess.Popen([OBS_EXE, "--remote-debugging-port=9222"],
                            cwd=os.path.dirname(OBS_EXE), env=env)

    # Wait for the marker, not for a fixed sleep: the scene-collection load is
    # what brings the bridge up and it does not take a constant time.
    deadline = time.time() + 90
    log = None
    while time.time() < deadline and not log:
        time.sleep(0.5)
        cand = newest_log(before)
        if cand and READY in open(cand, errors="ignore").read():
            log = cand
    if not log:
        raise SystemExit("timed out waiting for the bridge; OBS may be showing a dialog")

    # And then for the panel itself. The bridge line is written before the CEF
    # panel has loaded, so connecting on the log line alone is a race -- lost
    # once, with the CDP target appearing seconds later. Waiting here also means
    # OBS is done initializing, which is what lets it answer WM_CLOSE at the end:
    # a close sent mid-startup was ignored and left the process up.
    while time.time() < deadline:
        try:
            targets = json.load(urllib.request.urlopen(
                "http://127.0.0.1:9222/json/list", timeout=8))
            if any(t.get("title") == "Spectra" for t in targets):
                return proc, log
        except Exception:
            pass
        time.sleep(0.5)
    raise SystemExit("the bridge came up but the panel never did")


def close_obs(proc):
    """WM_CLOSE, never a kill: a killed OBS leaves the unclean-shutdown dialog in
    the way of the next take, and the tap's header is patched on the way out."""
    for attempt in range(3):
        subprocess.run(["powershell", "-NoProfile", "-c",
                        "(Get-Process obs64 -EA SilentlyContinue).CloseMainWindow()"],
                       capture_output=True)
        try:
            proc.wait(timeout=45)
            return
        except subprocess.TimeoutExpired:
            print(f"OBS still up after close attempt {attempt + 1}", file=sys.stderr)
    print("WARNING: OBS did not exit; the next take will refuse to start",
          file=sys.stderr)


def main():
    loops = int(sys.argv[1]) if len(sys.argv) > 1 else 5
    label = sys.argv[2] if len(sys.argv) > 2 else "product"
    if not os.path.exists(MATERIAL):
        raise SystemExit(f"material not found: {MATERIAL}\n"
                         f"generate it with make_material.py from poc/tools")

    tmp = os.environ["TEMP"]
    derive_base = os.path.join(tmp, f"derive-{label}")
    loop_debug = os.path.join(tmp, f"loopdbg-{label}.txt")
    # Clear anything from an earlier run of this label: a derivation left over
    # would be measured as if it were this take's.
    for f in os.listdir(tmp):
        if f.startswith(f"derive-{label}-") or f == f"loopdbg-{label}.txt":
            try:
                os.remove(os.path.join(tmp, f))
            except OSError:
                pass

    region_s = (LOOP_END_MS - LOOP_START_MS) / 1000.0
    span = LOOP_END_MS / 1000.0 + loops * region_s
    print(f"[{label}] {loops} turns of {region_s:.1f} s, about {span:.1f} s of audio")

    aside_autosave()
    proc, log = launch_obs(derive_base, loop_debug)
    print(f"[{label}] up; log {os.path.basename(log)}")

    cue_id = None
    try:
        p, o = Panel(), Obs()
        p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
        time.sleep(2)
        p.cmd({"cmd": "panic"})
        time.sleep(2)

        bus = find_bus(p.snap(), MAIN_BUS)
        if not bus:
            raise SystemExit("no bus in the show: the tap sits in the bus mix")

        cue_id = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        p.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
               "patch": {"name": f"loop region {label}", "target": MATERIAL},
               "params_patch": {"loop": True, "play_count": 0, "loop_count": loops,
                                "loop_start_ms": LOOP_START_MS,
                                "loop_end_ms": LOOP_END_MS,
                                "media_in_ms": 0, "volume": 1.0}})

        # Read the gain back rather than trust the patch above.
        params = cue_params(p.ev(FULL_SNAP), cue_id)
        if params is None:
            raise SystemExit(f"[{label}] cue {cue_id} is not in the snapshot")
        problems = unity_gain_problems(params)
        if problems:
            raise SystemExit(f"[{label}] gain is not unity: {'; '.join(problems)}")
        print(f"[{label}] gain verified at unity")

        # The buffer precondition, checked AFTER opening the show: opening it and
        # panicking is itself audio work, and a check taken only at launch would
        # miss anything that happened since.
        n = buffering_count(open(log, errors="ignore").read())
        if n:
            raise SystemExit(f"[{label}] {n} buffering event(s) before firing; "
                             f"take discarded rather than interpreted")
        print(f"[{label}] buffer precondition clean")

        t0 = time.time()
        p.cmd({"cmd": "play_cue", "cue_id": cue_id})
        time.sleep(span + 3.0)
        p.cmd({"cmd": "panic"})
        print(f"[{label}] fired and stopped after {time.time() - t0:.1f} s")
    finally:
        try:
            if cue_id:
                p.cmd({"cmd": "remove_cue", "cue_id": cue_id})
        except Exception as ex:
            print(f"cleanup incomplete: {ex}", file=sys.stderr)
        close_obs(proc)

    derived = [os.path.join(tmp, f) for f in os.listdir(tmp)
               if f.startswith(f"derive-{label}-") and f.endswith(".wav")]
    text = open(log, errors="ignore").read()
    print(f"\n[{label}] log      : {log}")
    print(f"[{label}] buffering: {buffering_count(text)} event(s) over the take")
    print(f"[{label}] restarts : {text.count('Restarting source audio')}")
    print(f"[{label}] loop dbg : {loop_debug}")
    if not derived:
        print(f"[{label}] NO DERIVATION -- the tap never wrote; nothing to measure")
        return 1
    for d in derived:
        print(f"[{label}] derived  : {d}  {os.path.getsize(d) // 1024} KB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
