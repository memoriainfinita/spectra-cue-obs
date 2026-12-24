# SPDX-License-Identifier: GPL-3.0
"""The OBS process a batch runs inside.

One launch per batch, several scenarios inside it. Split out of the single take
because the runner needs exactly this and nothing else of it.

The environment is rebuilt from scratch on every launch: SPECTRA_* variables
from an earlier launch survive in the harness, and a take once came out in a
configuration nobody asked for.
"""
import json
import os
import subprocess
import sys
import time
import urllib.request

OBS_EXE = (r"C:\Program Files (x86)\Steam\steamapps\common"
           r"\OBS Studio\bin\64bit\obs64.exe")
LOGDIR = os.path.join(os.environ["APPDATA"], "obs-studio", "logs")
READY = "spectra: bridge on"
SENTINELS = os.path.join(os.environ["APPDATA"], "obs-studio", ".sentinel")


def clear_stale_sentinels(sentinel_dir=SENTINELS):
    """OBS marks a live run with a run_<uuid> file here and removes it on a
    clean exit; a stray one on startup is what it reads as a crash and what
    puts the recovery dialog in front of the next batch. There is no flag for
    it. Only safe because launch() has already proved no OBS is running, so
    every file left here belongs to a run that is over."""
    if not os.path.isdir(sentinel_dir):
        return []
    gone = [f for f in os.listdir(sentinel_dir) if f.startswith("run_")]
    for f in gone:
        os.remove(os.path.join(sentinel_dir, f))
    return gone


def newest_log(exclude):
    logs = [f for f in os.listdir(LOGDIR) if f.endswith(".txt") and f not in exclude]
    if not logs:
        return None
    logs.sort(key=lambda f: os.path.getmtime(os.path.join(LOGDIR, f)))
    return os.path.join(LOGDIR, logs[-1])


def bridge_ready(log_text):
    return READY in log_text


def launch(derive_base, env_extra=None):
    """derive_base empty: no tap. The tap fseeks, rewrites the wav header and
    flushes on every block and for every bus, all on the clock thread, so a take
    that reports dry blocks has to be able to answer whether the instrument
    caused them."""
    if subprocess.run(["powershell", "-NoProfile", "-c",
                       "if (Get-Process obs64 -EA SilentlyContinue) {exit 1} else {exit 0}"],
                      capture_output=True).returncode != 0:
        raise SystemExit("OBS is already running; every take starts from a fresh launch")

    for stale in clear_stale_sentinels():
        print(f"cleared a stale crash sentinel: {stale}", file=sys.stderr)

    env = {k: v for k, v in os.environ.items() if not k.startswith("SPECTRA_")}
    if derive_base:
        env["SPECTRA_DERIVE"] = derive_base
    env.update(env_extra or {})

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
        if cand and bridge_ready(open(cand, errors="ignore").read()):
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


# Exit codes of the OBS processes that went, but crashing on the way out. For
# whole sessions the panel answered, the takes passed and OBS died while closing,
# and nothing said so because nobody read the code.
unclean_exits = []


def note_exit(returncode):
    if returncode != 0:
        unclean_exits.append(returncode)
        print(f"OBS crashed while closing: exit code {returncode & 0xffffffff:#x}",
              file=sys.stderr)


def close(proc):
    """WM_CLOSE, never a kill: a killed OBS leaves the unclean-shutdown dialog in
    the way of the next take, and the tap's header is patched on the way out.

    Returns whether it went; whether it went cleanly is in unclean_exits. It
    went unreported once, in s120: three attempts ran out, the take said WARNING on stderr and exited 0, and what failed was
    the NEXT take, which refuses to start with OBS already up. The take that
    left it up is the one that has to say so.
    """
    for wait in (45, 60, 90):
        subprocess.run(["powershell", "-NoProfile", "-c",
                        "(Get-Process obs64 -EA SilentlyContinue).CloseMainWindow()"],
                       capture_output=True)
        try:
            proc.wait(timeout=wait)
            note_exit(proc.returncode)
            return True
        except subprocess.TimeoutExpired:
            print(f"OBS still up {wait} s after a close request", file=sys.stderr)
    return False
