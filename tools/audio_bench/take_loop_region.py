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

  - a cue gain other than unity. The derivation is compared against the file
    itself; any other gain moves every sample and the comparison fails on scale
    instead of position.
  - a derivation that never grew: silence reads as a mute take, and a mute take
    reads as zero of everything.

Buffering before the cue fires is reported and no longer discards the take. The
global audio buffer of OBS is monotonic, so a session that already buffered
cannot speak about buffering (s108) -- but that costs the buffering criterion
alone. The derivation is tapped upstream of the OBS mixer (obs_source_sink.cpp,
real_obs_backend.cpp), so the marks, the period, the seams and the exactness are
untouched by it. Discarding the take threw away six criteria to protect one, and
with C1 the event happens at startup on every take.

OBS is launched here rather than reused, for the same reason run_take.ps1 does
it: a take starts from a fresh process or it is not a take. The environment is
built explicitly, because SPECTRA_* variables from an earlier launch survive in
the harness and a take once came out in a configuration nobody asked for.

Usage:
  python take_loop_region.py --label c1-a --c1 --loops 20
  python take_loop_region.py --label mix-a --c1 --members 2
"""
import argparse
import json
import os
import subprocess
import sys
import time
import urllib.request

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "debug"))

from probe_cue_clicks import Obs, Panel, aside_autosave, find_bus  # noqa: E402

from snapshot_read import children_of, cue_params  # noqa: E402
from take_guards import buffering_count, unity_gain_problems  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHOW = os.path.join(ROOT, "examples", "shows", "01-tour.spectra")
MATERIAL = os.path.join(ROOT, "poc", "tools", "material-48000.wav")
# One file per member for the mix take, each a tone of its own so a member can
# be told from the others in the sum. Regions of different lengths on purpose:
# members sharing one would put every seam in the same place, which is the easy
# case the seventh run's spec excludes.
MEMBER_MATERIAL = [os.path.join(ROOT, "poc", "tools", "member-0-400hz.wav"),
                   os.path.join(ROOT, "poc", "tools", "member-1-600hz.wav"),
                   os.path.join(ROOT, "poc", "tools", "member-2-1000hz.wav")]
# Different lengths, so no two members put a seam in the same place, and all of
# them inside what one reader holds: criterion 7 asks whether N cues mix, and a
# member whose region does not fit its ring drags in a second question -- the
# streaming wrap -- that makes neither of them readable. That one is measured on
# its own, with --loops on a long region.
MEMBER_REGIONS_MS = [(0, 2000), (0, 1500), (0, 1000)]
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


def launch_obs(derive_base, loop_debug, c1):
    """derive_base empty: no tap. The tap fseeks, rewrites the wav header and
    flushes on every block and for every bus, all on the clock thread, so a take
    that reports dry blocks has to be able to answer whether the instrument
    caused them."""
    if subprocess.run(["powershell", "-NoProfile", "-c",
                       "if (Get-Process obs64 -EA SilentlyContinue) {exit 1} else {exit 0}"],
                      capture_output=True).returncode != 0:
        raise SystemExit("OBS is already running; every take starts from a fresh launch")

    env = {k: v for k, v in os.environ.items() if not k.startswith("SPECTRA_")}
    if derive_base:
        env["SPECTRA_DERIVE"] = derive_base
    env["SPECTRA_LOOP_DEBUG"] = loop_debug
    # The whole batch alternates on this one variable. Without it every take
    # would measure the old path, and four takes of the old path agree with each
    # other to the last digit (s114) -- which reads exactly like a confirmation.
    if c1:
        env["SPECTRA_C1"] = "1"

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
    the way of the next take, and the tap's header is patched on the way out.

    Returns whether it went. It went unreported once, in s120: three attempts
    ran out, the take said WARNING on stderr and exited 0, and what failed was
    the NEXT take, which refuses to start with OBS already up. The take that
    left it up is the one that has to say so.
    """
    for wait in (45, 60, 90):
        subprocess.run(["powershell", "-NoProfile", "-c",
                        "(Get-Process obs64 -EA SilentlyContinue).CloseMainWindow()"],
                       capture_output=True)
        try:
            proc.wait(timeout=wait)
            return True
        except subprocess.TimeoutExpired:
            print(f"OBS still up {wait} s after a close request", file=sys.stderr)
    return False


def build_single(p, label, loops, loop_end_ms=LOOP_END_MS,
                 material=MATERIAL, loop_start_ms=LOOP_START_MS):
    """One audio cue looping the marked material. Returns its cue id.

    loop_end_ms moves only the way out of the region: the marks and the lead-in
    stay where the material puts them, so a longer region is the same take with
    one number changed.

    material and loop_start_ms are what a take of a region no reader can hold
    needs: the marked material is 5 s long, and a region past the 30 s ring cap
    has to come off a longer file. Such a take is read from the log alone
    (read_criteria --log-only) -- the marks and the expected concatenation say
    nothing about material they do not describe.
    """
    cue_id = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
    p.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
           "patch": {"name": f"loop region {label}", "target": material},
           "params_patch": {"loop": True, "play_count": 0, "loop_count": loops,
                            "loop_start_ms": loop_start_ms,
                            "loop_end_ms": loop_end_ms,
                            "media_in_ms": 0, "volume": 1.0}})
    return cue_id


def build_mix(p, label, members, loops):
    """N audio cues under one timeline group, so one GO starts them all.

    A timeline group starts every child at once and each child's pre-wait is its
    offset (engine.cpp), which is the only way through the bridge to fire N cues
    without N round trips between them. Whether they then land on the same block
    of the clock is what the take measures; it is not assumed here and it is not
    assumed by the analyzer.
    """
    group_id = p.cmd({"cmd": "add_cue", "type": "group",
                      "mode": "timeline"})["data"]["cue_id"]
    p.cmd({"cmd": "edit_cues", "cue_ids": [group_id],
           "patch": {"name": f"mix {label}"}})
    for n in range(members):
        ls, le = MEMBER_REGIONS_MS[n]
        # parent_id lives inside `location` (bridge_commands.cpp): at the top
        # level of the body it is read by nobody, and the cue lands at the end
        # of the active list instead of inside the group. Silently -- the same
        # shape of trap as the short region keys that cost two takes in s119.
        child = p.cmd({"cmd": "add_cue", "type": "audio",
                       "location": {"parent_id": group_id}})["data"]["cue_id"]
        # pre_wait_ms is a cue field and not a param (show_io.cpp), and in a
        # timeline group it is the child's offset. Zero is the default; it is
        # stated because the take's whole question is whether both cues start
        # together, and an assumption that decides the answer belongs in sight.
        p.cmd({"cmd": "edit_cues", "cue_ids": [child],
               "patch": {"name": f"member {n}", "target": MEMBER_MATERIAL[n],
                         "pre_wait_ms": 0},
               "params_patch": {"loop": True, "play_count": 0,
                                "loop_count": loops,
                                "loop_start_ms": ls, "loop_end_ms": le,
                                "media_in_ms": 0, "volume": 1.0}})
    return group_id


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--loops", type=int, default=5,
                    help="turns of the region; 20 covers the 16,04 s spacing "
                         "of the dry block s119 found")
    ap.add_argument("--label", default="product")
    ap.add_argument("--c1", action="store_true",
                    help="open the tap: the take measures the C1 chain")
    ap.add_argument("--members", type=int, default=0,
                    help="0 = one cue; N = N cues under a timeline group")
    ap.add_argument("--no-derive", action="store_true",
                    help="run without the derivation tap: the control that says "
                         "whether the instrument is what starves the clock")
    ap.add_argument("--region-ms", type=int, default=0,
                    help="override the single take's region length, to measure a "
                         "region that does not fit a reader's ring")
    ap.add_argument("--region-start-ms", type=int, default=None,
                    help="override where the single take's region begins")
    ap.add_argument("--material",
                    help="override the single take's file. Material other than "
                         "the marked one is read with read_criteria --log-only")
    args = ap.parse_args()
    loops, label = args.loops, args.label

    if args.members > len(MEMBER_MATERIAL):
        raise SystemExit(f"no material for {args.members} members")
    # Absolute, always: the path travels to the cue as it is written, and OBS
    # resolves a relative one against its own directory. A take once ran with
    # the cue broken and the bus at zero, and the only sign was cue_broken in
    # the log -- the existence check here had passed, against this process's cwd.
    single_material = os.path.abspath(args.material) if args.material else MATERIAL
    region_start = (args.region_start_ms if args.region_start_ms is not None
                    else LOOP_START_MS)
    needed = ([single_material] if not args.members
              else MEMBER_MATERIAL[:args.members])
    for m in needed:
        if not os.path.exists(m):
            raise SystemExit(f"material not found: {m}; "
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

    region_end = args.region_ms or LOOP_END_MS
    if args.members:
        longest = max(le - ls for ls, le in MEMBER_REGIONS_MS[:args.members])
        span = loops * longest / 1000.0
    else:
        region_s = (region_end - region_start) / 1000.0
        span = region_end / 1000.0 + loops * region_s
    what = f"{args.members} members" if args.members else "one cue"
    chain = "C1" if args.c1 else "old path"
    print(f"[{label}] {what} on the {chain}, {loops} turns, "
          f"about {span:.1f} s of audio")

    aside_autosave()
    proc, log = launch_obs("" if args.no_derive else derive_base, loop_debug, args.c1)
    print(f"[{label}] up; log {os.path.basename(log)}")

    fired = None
    before_fire = 0
    try:
        p, o = Panel(), Obs()
        p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
        time.sleep(2)
        p.cmd({"cmd": "panic"})
        time.sleep(2)

        bus = find_bus(p.snap(), MAIN_BUS)
        if not bus:
            raise SystemExit("no bus in the show: the tap sits in the bus mix")

        if args.members:
            fired = build_mix(p, label, args.members, loops)
            checked = [c["id"] for c in children_of(p.ev(FULL_SNAP), fired)]
            if len(checked) != args.members:
                raise SystemExit(f"[{label}] the group holds {len(checked)} "
                                 f"cues, not {args.members}")
        else:
            fired = build_single(p, label, loops, region_end, single_material,
                                 region_start)
            checked = [fired]

        # Read the gain back rather than trust the patch above.
        for cue_id in checked:
            params = cue_params(p.ev(FULL_SNAP), cue_id)
            if params is None:
                raise SystemExit(f"[{label}] cue {cue_id} is not in the snapshot")
            problems = unity_gain_problems(params)
            if problems:
                raise SystemExit(f"[{label}] gain is not unity: {'; '.join(problems)}")
        print(f"[{label}] gain verified at unity on {len(checked)} cue(s)")

        # Counted AFTER opening the show, which is itself audio work, and
        # reported rather than enforced: see the note at the top of this file.
        before_fire = buffering_count(open(log, errors="ignore").read())
        if before_fire:
            print(f"[{label}] NOTE {before_fire} buffering event(s) before firing; "
                  f"the buffering criterion cannot be read off this take")

        t0 = time.time()
        p.cmd({"cmd": "play_cue", "cue_id": fired})
        time.sleep(span + 3.0)
        p.cmd({"cmd": "panic"})
        print(f"[{label}] fired and stopped after {time.time() - t0:.1f} s")
    finally:
        try:
            if fired:
                p.cmd({"cmd": "remove_cue", "cue_id": fired})
        except Exception as ex:
            print(f"cleanup incomplete: {ex}", file=sys.stderr)
        closed = close_obs(proc)

    derived = [os.path.join(tmp, f) for f in os.listdir(tmp)
               if f.startswith(f"derive-{label}-") and f.endswith(".wav")]
    text = open(log, errors="ignore").read()
    total = buffering_count(text)
    print("")
    print(f"[{label}] log      : {log}")
    print(f"[{label}] buffering: {total} event(s) over the take, "
          f"{before_fire} of them before firing")
    print(f"[{label}] restarts : {text.count('Restarting source audio')}")
    print(f"[{label}] loop dbg : {loop_debug}")
    # Reported before anything else can return: an OBS left up is the next
    # take's failure, and the take that left it up is the one that knows.
    rc = 0
    if not closed:
        print(f"[{label}] OBS DID NOT EXIT -- close it before the next take",
              file=sys.stderr)
        rc = 2
    if args.no_derive:
        print(f"[{label}] no derivation asked for; the log is the whole take")
        return rc
    if not derived:
        print(f"[{label}] NO DERIVATION -- the tap never wrote; nothing to measure")
        return 1
    for d in derived:
        # Mono int16 at 48 kHz past a 44-byte header. Against the span the take
        # asked for, not merely "more than a header": a derivation that stopped
        # early reads as a short take rather than as a take that failed.
        seconds = (os.path.getsize(d) - 44) / (48000.0 * 2)
        print(f"[{label}] derived  : {d}  {os.path.getsize(d) // 1024} KB, "
              f"{seconds:.1f} s of the {span:.1f} s asked")
        if seconds < span * 0.9:
            print(f"[{label}] WARNING: {os.path.basename(d)} is short; nothing "
                  f"measured off it is about the whole take", file=sys.stderr)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
