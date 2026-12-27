# SPDX-License-Identifier: GPL-3.0
"""Set up OBS on a Mac for the picture of its window, obs-window-mac.png.

    python tools/screenshots/stage_mac.py [--lang es]

capture.py takes its pictures through the Windows API. This one starts the installed
OBS as capture.py does, muted and with a temporary profile and scene collection, opens
the demo show and keeps the storm playing, for the picture to be taken by hand
(Shift-Command-4, then Space). Return closes OBS and puts its configuration back.
Needs ffmpeg on PATH and the packages numpy, Pillow and websocket-client.
"""
import json
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

os.environ.setdefault("APPDATA", "")   # read on import by the Windows side of capture.py
import capture as cap   # noqa: E402  takes --lang from the command line
from make_demo_show import translate  # noqa: E402
from spectra_bridge import Panel  # noqa: E402

cap.SHOW = Path("/Users/Shared/Show")   # the panel displays the path
cap.SIZE = (1500, 900)
CFG = Path.home() / "Library/Application Support/obs-studio"
PROFILE = CFG / "basic" / "profiles" / cap.NAME
SCENES = CFG / "basic" / "scenes" / (cap.NAME + ".json")
STRINGS = cap.REPO / "host/data/ui" / ("strings.json" if cap.LANG == "en" else "strings.es.json")


def configure():
    PROFILE.mkdir()
    (PROFILE / "basic.ini").write_text(
        f"[General]\nName={cap.NAME}\n[Audio]\nMonitoringDeviceId=spectra-silent\nMonitoringDeviceName=silent\n"
        "[Video]\nBaseCX=1920\nBaseCY=1080\nOutputCX=1920\nOutputCY=1080\n", "utf-8")
    SCENES.write_text(json.dumps(cap.scene_collection()), "utf-8")
    user = CFG / "user.ini"
    text = user.read_text("utf-8-sig")
    for k, v in (("Profile", cap.NAME), ("ProfileDir", cap.NAME), ("SceneCollection", cap.NAME),
                 ("SceneCollectionFile", cap.NAME + ".json"),
                 ("Language", {"en": "en-US", "es": "es-ES"}[cap.LANG]),
                 ("geometry", cap.geometry()), ("DockState", cap.dock_state(960))):
        text, n = re.subn(rf"(?m)^{k}=.*$", lambda _m: f"{k}={v}", text)
        if not n:   # OBS leaves out what was never changed
            section = "BasicWindow" if k in ("geometry", "DockState") else "General"
            text = text.replace(f"[{section}]\n", f"[{section}]\n{k}={v}\n", 1)
    user.write_text(text, "utf-8")


def show_storm():
    port = json.loads((CFG / "plugin_config/spectra-cue-obs/settings.json").read_text("utf-8"))["network_port"]
    for _ in range(60):
        try:
            urllib.request.urlopen(f"http://127.0.0.1:{port}/", timeout=2)
            break
        except OSError:
            time.sleep(1)
    time.sleep(4)
    dock = Panel()
    dock.cmd({"cmd": "open_show", "path": str(cap.SHOW / translate("the-lighthouse.spectra", cap.LANG)),
              "force": True, "from_autosave": False})
    dock.ev("localStorage.setItem('spectra.layout',JSON.stringify("
            "{sidebarHidden:true,buttonsWidth:300,bottomHeight:230}));setTimeout(()=>location.reload(),50)")
    time.sleep(3)
    dock = Panel()
    dock.cmd({"cmd": "select", "cue_id": "storm"})
    time.sleep(.5)
    label = json.loads(STRINGS.read_text("utf-8"))["tab_timeline"]
    dock.ev("[...document.querySelectorAll('.bottom-tabs button')]"
            f".find(b=>b.textContent==={json.dumps(label)}).click()")
    print("ready: take the picture, then press Return", flush=True)
    while True:
        dock.cmd({"cmd": "play_cue", "cue_id": "storm"})
        if select.select([sys.stdin], [], [], 18)[0]:
            break
    dock.cmd({"cmd": "panic"})
    dock.ev("localStorage.removeItem('spectra.layout')")


def main():
    if not subprocess.run(["pgrep", "-x", "OBS"], stdout=subprocess.DEVNULL).returncode:
        sys.exit("OBS is running")
    for left in (cap.SHOW, PROFILE, SCENES):
        if left.exists():
            sys.exit(f"left over from an earlier run: {left}")
    saved = {f: f.read_bytes() for f in (CFG / "user.ini", CFG / "global.ini",
                                         CFG / "plugin_config/spectra-cue-obs/settings.json") if f.exists()}
    obs = None
    try:
        subprocess.run([sys.executable, str(Path(__file__).with_name("make_demo_show.py")), str(cap.SHOW), cap.LANG],
                       check=True)
        configure()
        env = {k: v for k, v in os.environ.items() if not k.startswith("SPECTRA_")}
        obs = subprocess.Popen(["/Applications/OBS.app/Contents/MacOS/OBS", "--disable-updater",
                                "--remote-debugging-port=9222"], env=env,
                               stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        show_storm()
    finally:
        if obs:
            obs.send_signal(signal.SIGINT)   # OBS closes as from its menu
            obs.wait(60)
        for f, b in saved.items():
            f.write_bytes(b)
        shutil.rmtree(PROFILE, ignore_errors=True)
        shutil.rmtree(cap.SHOW, ignore_errors=True)
        for f in (SCENES, Path(str(SCENES) + ".bak")):
            f.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
