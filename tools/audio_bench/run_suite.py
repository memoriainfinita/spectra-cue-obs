# SPDX-License-Identifier: GPL-3.0
"""One batch: one OBS process per session, several scenarios inside, one report.

The runner is the only piece that knows about processes and about the show. The
buses come declared in the show the batch generates, so nothing here creates one
and nothing destroys one: the tap is created with the bus and named after it, so
a recreated bus truncates the derivation.

Nothing is deleted when a batch fails. The derivation is the only evidence of
what happened, and a bench that tidies away the proof of a failure nobody has
looked at yet is worse than one that leaves clutter.

Every path here is absolute, built off ROOT. A take once ran with a broken cue
and a silent bus because a material path was relative to somewhere else (s121).

Usage, from anywhere -- the script's own directory is what puts the analyzers and
the scenarios on the path, not the working directory:
  python tools/audio_bench/run_suite.py
  python tools/audio_bench/run_suite.py --only loop
  python tools/audio_bench/run_suite.py --compare a.json b.json
"""
import argparse
import json
import os
import platform
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "debug"))

# Panel only, deliberately: probe_cue_clicks also exports Obs, which opens
# obs-websocket on 4455 with no authentication. The suite drives everything it
# needs through the panel, and pulling in that dependency for nothing would put
# an unauthenticated socket in the path of every batch.
from probe_cue_clicks import Panel  # noqa: E402

from bounds import judge  # noqa: E402
from derivation_slice import derivation_path, frames_now, slice_from  # noqa: E402
from log_window import slice_log  # noqa: E402
from obs_session import close, launch  # noqa: E402
from report import compare, exit_code, render_text, to_json  # noqa: E402
from scenarios import select  # noqa: E402
from suite_show import verify_show, write_show  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# The DEPLOYED dll, not the build output: OBS loads this one, and a build that
# was never copied over is exactly the case this check exists to catch.
DLL = os.path.join(os.environ.get("ProgramData", r"C:\ProgramData"), "obs-studio",
                   "plugins", "spectra-obs", "bin", "64bit", "spectra-obs.dll")
SOURCE_DIRS = [os.path.join(ROOT, "host", "src"),
               os.path.join(ROOT, "host", "include"),
               os.path.join(ROOT, "core", "src"),
               os.path.join(ROOT, "core", "include")]
SOURCE_EXT = (".cpp", ".h", ".hpp")
SETTLE_S = 2.0
TAIL_S = 3.0


_OBS_VERSION = re.compile(r"^\d{2}:\d{2}:\d{2}\.\d{3}: OBS ([\d.]+) \(", re.M)

# El snapshot del panel proyecta hoy solo buses y los ids vivos
# (probe_cue_clicks.py:50). El show cargado hace falta entero para comprobarlo
# contra lo declarado, y no se toca ese modulo compartido: la expresion vive
# aqui, sobre panel.ev(), que ya es publica. Son 19 cues.
SHOW_READ = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return {lists: ((s.show || {}).lists) || []};
})()"""


def loaded_show(panel):
    return panel.ev(SHOW_READ)


def stamp(t):
    return time.strftime("%H:%M:%S", time.localtime(t)) + f".{int(t % 1 * 1000):03d}"


def obs_version(log_text):
    """Which OBS wrote this log, for the report header.

    Read rather than assumed: the build under this machine moved from 32.2.1 to
    32.2.2 without anything in the project noticing, and two batches on
    different builds are not the same measurement.
    """
    m = _OBS_VERSION.search(log_text)
    return m.group(1) if m else "unknown"


def dll_is_current(dll_path, source_dirs):
    """Whether the deployed binary is newer than every source it is built from.

    Only source extensions count. Failing on a touched .md would train everyone
    to ignore the check, and a check nobody reads is worse than no check.
    """
    if not os.path.exists(dll_path):
        return False
    dll_mtime = os.path.getmtime(dll_path)
    for root in source_dirs:
        for dirpath, _, files in os.walk(root):
            for f in files:
                if f.endswith(SOURCE_EXT):
                    if os.path.getmtime(os.path.join(dirpath, f)) > dll_mtime:
                        return False
    return True


def bus_paths(snapshot, derive_base):
    """Bus handle -> the derivation file the tap writes for it.

    Two different fields: the show and the snapshot speak ids ("main"), and the
    tap names its file after the SOURCE name ("Spectra Bus: Main"). Resolved off
    the snapshot rather than assumed, so a renamed bus moves the path with it.

    Keyed by name as well as by id because a bus the suite did not declare --
    one the user's own show brought -- can only be named. An id already in the
    map wins: ids are what the show speaks.
    """
    out = {}
    for b in snapshot.get("buses", []):
        out[b["id"]] = derivation_path(derive_base, "Spectra Bus: " + b["name"])
    for b in snapshot.get("buses", []):
        out.setdefault(b["name"], out[b["id"]])
    return out


def colliding_paths(paths):
    """Derivation paths that more than one bus would write to.

    Windows filenames are not case sensitive, so two buses whose names differ
    only in case -- "FX" and "fx" -- share one file. Both taps open it with "wb"
    and write at their own offsets, and what is left is neither bus. Measured on
    the first real batch: a bus with no cues wrote silence over the one that
    sounded, and the criterion read a peak of zero.

    Returns the set of paths involved, so the criteria that read them come back
    unmeasured instead of believing a clobbered file.
    """
    seen, bad = {}, set()
    for handle, path in paths.items():
        key = os.path.normcase(path)
        if key in seen and seen[key] != path:
            bad.add(path)
            bad.add(seen[key])
        seen.setdefault(key, path)
    return bad


def _unmeasured(sc):
    return [(sc.name, c.name, judge(None, sc.bounds[c.name])) for c in sc.criteria]


def run_batch(scenarios, panel, derive_base, log_path, artifacts):
    """Every scenario in one session. Returns the report rows."""
    rows = []
    paths = bus_paths(panel.snap(), derive_base)
    clobbered = colliding_paths(paths)
    loaded = loaded_show(panel)
    for sc in scenarios:
        missing = [b for b in sc.buses if b not in paths]
        if missing:
            print(f"[{sc.name}] no medido: sin bus {missing}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        shared = [b for b in sc.buses if paths[b] in clobbered]
        if shared:
            print(f"[{sc.name}] no medido: dos buses escriben la misma "
                  f"derivacion {shared}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        # El show se lee una vez por sesion y se reparte por escenario: asi
        # solo queda sin medir el que declaro la cue que no volvio.
        problems = verify_show(sc.cues(), loaded)
        if problems:
            print(f"[{sc.name}] no medido: el show cargado no coincide con lo "
                  f"declarado: {problems}", file=sys.stderr)
            rows += _unmeasured(sc)
            continue
        origins = {bus: frames_now(paths[bus]) for bus in sc.buses}
        t0 = stamp(time.time())
        fired, failed = None, False
        try:
            fired = sc.fires()
            # A scenario may deliberately fire nothing: the buffer one measures
            # what opening the show and building the buses already cost.
            if fired is not None:
                panel.cmd({"cmd": "play_cue", "cue_id": fired})
            played_at = time.time()
            sc.during(panel)
            # What during() spent is part of the stretch, not extra to it.
            time.sleep(max(0.0, sc.duration() + TAIL_S - (time.time() - played_at)))
            if fired is not None:
                panel.cmd({"cmd": "panic"})
        except Exception as ex:
            print(f"[{sc.name}] no medido: {ex}", file=sys.stderr)
            rows += _unmeasured(sc)
            failed = True
        finally:
            # Stop, let go, and only then close the window. What a cue reports on
            # the way out -- its prefetch slack -- is written after the stop is
            # asked for, not before: measured on the eleventh batch, a slack line
            # landed 400 ms past a window that had been sealed the instant panic
            # returned, and the criterion came back unmeasured with the number
            # sitting in the log.
            time.sleep(SETTLE_S)
            t1 = stamp(time.time())
        if failed:
            continue
        whole = open(log_path, errors="ignore").read()
        # A scenario in its own process owns its whole log. The buffer one needs
        # that: what it measures happens while the show opens and the buses are
        # built, which is BEFORE its own window starts, so windowing it would
        # read zero off a session that buffered 149 ms.
        text = whole if sc.own_process else slice_log(whole, t0, t1)
        for c in sc.criteria:
            cut = slice_from(paths[c.bus], origins[c.bus],
                             os.path.join(artifacts, f"{sc.name}-{c.bus}.wav"))
            try:
                measured = c.reader(cut, text, sc)
            except Exception as ex:
                print(f"[{sc.name}/{c.name}] no medido: {ex}", file=sys.stderr)
                measured = None
            rows.append((sc.name, c.name, judge(measured, sc.bounds[c.name])))
    return rows


def open_session(derive_base, show_path):
    """Arranca OBS y abre el show de la tanda. Los buses vienen dentro."""
    proc, log = launch(derive_base)
    panel = Panel()
    panel.cmd({"cmd": "open_show", "path": show_path, "force": True,
               "from_autosave": False})
    time.sleep(SETTLE_S)
    panel.cmd({"cmd": "panic"})
    time.sleep(SETTLE_S)
    return proc, log, panel


def _run_session(scenarios, derive_base, artifacts, show_path):
    """One OBS process, from launch to close. Returns (rows, obs version)."""
    proc, log, panel = open_session(derive_base, show_path)
    try:
        rows = run_batch(scenarios, panel, derive_base, log, artifacts)
        return rows, obs_version(open(log, errors="ignore").read())
    finally:
        if not close(proc):
            print("WARNING: OBS is still up; the next batch will refuse to start",
                  file=sys.stderr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default=None, help="run one scenario by name")
    ap.add_argument("--compare", nargs=2, metavar=("A", "B"),
                    help="read two reports and print what moved; runs nothing")
    args = ap.parse_args()

    if args.compare:
        a = json.load(open(args.compare[0], encoding="utf-8"))
        b = json.load(open(args.compare[1], encoding="utf-8"))
        print(compare(a, b), end="")
        return 0

    current = dll_is_current(DLL, SOURCE_DIRS)
    if not current:
        # Aborting rather than warning: s121 measured a stale binary for three
        # rounds, and every number it produced had to be thrown away.
        raise SystemExit(f"the deployed dll is older than the sources, or missing: {DLL}")

    scenarios = select(args.only)
    if not scenarios:
        raise SystemExit("no scenarios registered yet")

    artifacts = os.path.join(os.environ.get("TEMP", "."),
                             "audio-suite-" + time.strftime("%Y%m%d-%H%M%S"))
    os.makedirs(artifacts, exist_ok=True)
    derive_base = os.path.join(artifacts, "derive")
    # Un show por tanda, y las dos sesiones abren el mismo. La del bufer tiene
    # que abrir el show completo: lo que mide es lo que cuestan abrirlo y
    # construir los buses, y un show recortado le haria medir otra cosa.
    #
    # Despues de la comprobacion del dll: una tanda que va a abortar por binario
    # viejo no deja un show huerfano.
    show_path = write_show(scenarios, os.path.join(artifacts, "suite.spectra"))

    t_start = time.time()
    rows, version = [], "unknown"
    # The ones that need a process of their own go first, each in its own: what
    # they measure is what opening the show and building the buses costs, and a
    # session that already paid it cannot be asked again.
    for sc in [s for s in scenarios if s.own_process]:
        got, version = _run_session([sc], derive_base, artifacts, show_path)
        rows += got

    shared = [s for s in scenarios if not s.own_process]
    if shared:
        got, version = _run_session(shared, derive_base, artifacts, show_path)
        rows += got

    header = {"obs": version,
              "dll": time.strftime("%Y-%m-%d %H:%M", time.localtime(os.path.getmtime(DLL))),
              "machine": platform.node(),
              "seconds": time.time() - t_start,
              "show": show_path,
              "dll_current": current}
    text = render_text(header, rows)
    print(text, end="")
    out_json = os.path.join(artifacts, "report.json")
    with open(out_json, "w", encoding="utf-8") as f:
        json.dump(to_json(header, rows), f, indent=2)
    print(f"informe: {out_json}")

    code = exit_code(rows)
    if code == 0:
        # Green: the wavs have nothing left to say. The report stays.
        for f in os.listdir(artifacts):
            if f.endswith(".wav"):
                os.remove(os.path.join(artifacts, f))
    else:
        print(f"artefactos conservados en {artifacts}", file=sys.stderr)
    return code


if __name__ == "__main__":
    sys.exit(main())
