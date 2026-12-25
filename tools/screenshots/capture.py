# SPDX-License-Identifier: GPL-3.0
"""Take the documentation screenshots from a real OBS.

    python tools/screenshots/capture.py <portable OBS folder> [--lang es] [name ...]

Runs the plugin installed in that portable OBS with a temporary profile and scene
collection, monitoring to a device that does not exist (no sound), and
puts its configuration back at the end. The demo show is generated into D:\\Show,
because the panel displays the path, and removed afterwards. The panel is
photographed in a headless Chrome pointed at the bridge; the OBS window with
PrintWindow. Writes documentation/images/*.png and demo.gif (needs
ffmpeg on PATH); names limit which. With --lang es, OBS, the panel and the demo show
are in Spanish, and the pictures go to documentation/images/es, without demo.gif.
"""
import base64
import ctypes as C
import ctypes.wintypes as W
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(REPO / "tools" / "audio_bench"), str(REPO / "tools" / "debug")]
import obs_session  # noqa: E402
from probe import CHROME  # noqa: E402
from websocket import create_connection  # noqa: E402
from PIL import Image  # noqa: E402
from make_demo_show import translate  # noqa: E402

LANG = "en"
if "--lang" in sys.argv:
    at = sys.argv.index("--lang")
    LANG = sys.argv[at + 1]
    del sys.argv[at:at + 2]
OUT = REPO / "documentation" / "images" / ("" if LANG == "en" else LANG)
SHOW = Path(r"D:\Show")
NAME = translate("The Lighthouse", LANG)   # the profile and scene collection, visible in the title bar
CDP = 9345
SIZE = (1920, 1080)


# --- OBS window layout: QMainWindow::saveState, written by hand -----------------

def _i(*v):
    return b"".join(struct.pack(">i", x) for x in v)


def _dock(name, size, visible=True):
    raw = name.encode("utf-16-be")
    return b"\xfb" + _i(len(raw)) + raw + bytes([1 if visible else 0]) + _i(0, size, 40, 16777215)


def _area(pos, size, orientation, docks):
    return _i(pos, *size) + b"\xfc" + bytes([orientation]) + _i(len(docks)) + b"".join(docks)


def dock_state(panel_w=1260):
    left = SIZE[0] - panel_w
    areas = [
        _area(1, (panel_w, 1000), 2, [_dock("spectra_dock", 1000)]),
        _area(3, (left, 300), 1, [_dock("scenesDock", 190), _dock("sourcesDock", 220), _dock("mixerDock", 310),
                                  _dock("transitionsDock", 10, False), _dock("controlsDock", 10, False)]),
    ]
    # Corners TL, TR, BL, BR: the right area takes both of its own.
    state = _i(0xFF, 0) + b"\xfd" + _i(len(areas)) + b"".join(areas) + _i(left, 600) + _i(1, 2, 8, 2) + b"\xfc" + _i(0)
    return base64.b64encode(state).decode()


def geometry():
    r = (0, 0, SIZE[0] - 1, SIZE[1] - 1)
    g = struct.pack(">IHH", 0x1D9D0CB, 3, 0) + _i(*r) + _i(*r) + _i(0) + b"\0\0" + _i(SIZE[0]) + _i(*r)
    return base64.b64encode(g).decode()


# --- OBS configuration ----------------------------------------------------------

def scene_collection():
    return translate(english_scenes(), LANG)


def english_scenes():
    def source(name, kind, settings):
        return {"name": name, "id": kind, "versioned_id": kind, "settings": settings, "enabled": True}

    def scene(name, items):
        return source(name, "scene", {"id_counter": len(items), "custom_size": False, "items": [
            {"name": n, "id": k + 1, "visible": True, "locked": False, "pos": {"x": 0, "y": 0},
             "scale": {"x": 1.5, "y": 1.5}, "align": 5, "bounds_type": 0} for k, n in enumerate(items)]})
    return {"name": NAME, "current_scene": "Titles", "current_program_scene": "Titles",
            "scene_order": [{"name": "Titles"}, {"name": "Stage camera"}, {"name": "Black"}],
            "sources": [source("Stage", "image_source", {"file": str(SHOW / "media" / "stage.png")}),
                        source("Backdrop", "image_source", {"file": str(SHOW / "media" / "title-card.png")}),
                        scene("Titles", ["Backdrop"]), scene("Stage camera", ["Stage"]), scene("Black", [])],
            "transitions": [], "groups": [], "modules": {}}


class Obs:
    def __init__(self, root):
        self.exe = Path(root) / "bin" / "64bit" / "obs64.exe"
        self.cfg = Path(root) / "config" / "obs-studio"
        self.profile = self.cfg / "basic" / "profiles" / NAME
        self.scenes = self.cfg / "basic" / "scenes" / (NAME + ".json")

    def __enter__(self):
        if subprocess.run(["powershell", "-NoProfile", "-c",
                           "if (Get-Process obs64 -EA SilentlyContinue) {exit 1}"]).returncode:
            sys.exit("OBS is running")
        self.saved = {f: f.read_bytes() for f in (self.cfg / "user.ini", self.cfg / "global.ini",
                      self.cfg / "plugin_config" / "spectra-cue-obs" / "settings.json")}
        self.plugin = self.cfg / "plugin_config" / "spectra-cue-obs" / "plugins" / "shot-log"
        if self.profile.exists() or self.plugin.exists():
            sys.exit("left over from an earlier run: remove " + str(self.profile) + " and " + str(self.plugin))
        self.profile.mkdir()
        # File by file: copytree carries over the read-only mark OneDrive puts on
        # folders, and then the copy cannot be removed.
        self.plugin.mkdir(parents=True)
        for f in (REPO / "examples" / "shot-log").iterdir():
            shutil.copyfile(f, self.plugin / f.name)
        self.proc = None
        try:
            self.start()
        except BaseException:
            self.__exit__()
            raise
        return self

    def start(self):
        (self.profile / "basic.ini").write_text(
            f"[General]\nName={NAME}\n[Audio]\nMonitoringDeviceId={{spectra-silent}}\n"
            "MonitoringDeviceName=silent\n[Video]\nBaseCX=1920\nBaseCY=1080\nOutputCX=1920\nOutputCY=1080\n", "utf-8-sig")
        self.scenes.write_text(json.dumps(scene_collection()), "utf-8")
        user = self.cfg / "user.ini"
        text = user.read_text("utf-8-sig")
        for k, v in (("Profile", NAME), ("ProfileDir", NAME), ("SceneCollection", NAME),
                     ("SceneCollectionFile", NAME + ".json"), ("Language", {"en": "en-US", "es": "es-ES"}[LANG]),
                     ("geometry", geometry()), ("DockState", dock_state())):
            text, n = re.subn(rf"(?m)^{k}=.*$", lambda _m: f"{k}={v}", text)
            assert n == 1, k
        user.write_text(text, "utf-8-sig")
        env = {k: v for k, v in os.environ.items() if not k.startswith("SPECTRA_")}
        self.proc = subprocess.Popen([str(self.exe), "--portable", "--disable-updater",
                                      "--remote-debugging-port=9222"], cwd=self.exe.parent, env=env)
        port = json.loads((self.cfg / "plugin_config/spectra-cue-obs/settings.json").read_text("utf-8"))["network_port"]
        self.url = f"http://127.0.0.1:{port}/"
        for _ in range(60):
            time.sleep(1)
            try:
                urllib.request.urlopen(self.url, timeout=2)
                break
            except OSError:
                pass
        else:
            raise SystemExit("the bridge did not come up")
        time.sleep(4)

    def __exit__(self, *_):
        if self.proc:
            obs_session.close(self.proc)
        for f, b in self.saved.items():
            f.write_bytes(b)
        for d in (self.profile, self.plugin):
            for _ in range(10):   # Windows lets go of a watched folder a moment after the process ends
                shutil.rmtree(d, ignore_errors=True)
                if not d.exists():
                    break
                time.sleep(1)
        for f in (self.scenes, Path(str(self.scenes) + ".bak")):
            f.unlink(missing_ok=True)

    def window(self, path):
        self.grab().save(path, optimize=True)

    def grab(self):
        """The main window, wherever it is on screen and whatever covers it."""
        u, g = C.windll.user32, C.windll.gdi32
        u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
        for fn in (u.GetWindowDC, g.CreateCompatibleDC, g.CreateCompatibleBitmap, g.SelectObject):
            fn.restype = C.c_void_p
        found = []

        @C.WINFUNCTYPE(C.c_bool, C.c_void_p, C.c_void_p)
        def each(h, _):
            pid = W.DWORD()
            u.GetWindowThreadProcessId(C.c_void_p(h), C.byref(pid))
            title = C.create_unicode_buffer(200)
            u.GetWindowTextW(C.c_void_p(h), title, 200)
            if pid.value == self.proc.pid and u.IsWindowVisible(C.c_void_p(h)) and title.value.startswith("OBS "):
                found.append(h)
            return True
        u.EnumWindows(each, None)
        h, r = C.c_void_p(found[0]), W.RECT()
        u.GetWindowRect(h, C.byref(r))
        w, hh = r.right - r.left, r.bottom - r.top
        dc = C.c_void_p(u.GetWindowDC(h))
        mem = C.c_void_p(g.CreateCompatibleDC(dc))
        bmp = C.c_void_p(g.CreateCompatibleBitmap(dc, w, hh))
        g.SelectObject(mem, bmp)
        u.PrintWindow(h, mem, 2)   # PW_RENDERFULLCONTENT: includes the GPU-drawn preview
        head = struct.pack("<IiiHHIIiiII", 40, w, -hh, 1, 32, 0, 0, 0, 0, 0, 0)
        buf = C.create_string_buffer(w * hh * 4)
        g.GetDIBits(mem, bmp, 0, hh, buf, head, 0)
        img = Image.frombuffer("RGB", (w, hh), buf, "raw", "BGRX", 0, 1)
        g.DeleteObject(bmp), g.DeleteDC(mem), u.ReleaseDC(h, dc)
        # Windows 10 windows carry an invisible resize border.
        frame = W.RECT()
        C.windll.dwmapi.DwmGetWindowAttribute(h, 9, C.byref(frame), C.sizeof(frame))
        return img.crop((frame.left - r.left, frame.top - r.top, frame.right - r.left, frame.bottom - r.top))


# --- the panel, in a browser -----------------------------------------------------

class Page:
    def __init__(self, url):
        self.dir = tempfile.mkdtemp(prefix="spectra-shots-")
        self.proc = subprocess.Popen([CHROME, "--headless=new", f"--remote-debugging-port={CDP}",
                                      "--remote-allow-origins=*", "--mute-audio", "--lang=en-US", "--no-first-run",
                                      "--user-data-dir=" + self.dir, url],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(40):
            time.sleep(.5)
            try:
                tabs = json.load(urllib.request.urlopen(f"http://127.0.0.1:{CDP}/json/list", timeout=2))
                tab = next(t for t in tabs if t["type"] == "page" and t["url"].startswith(url))
                break
            except (OSError, StopIteration):
                pass
        self.ws = create_connection(tab["webSocketDebuggerUrl"], timeout=30)
        self.n = 0
        self.size(1440, 900)
        time.sleep(1)

    def send(self, method, **params):
        self.n += 1
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("id") == self.n:
                return m["result"]

    def size(self, w, h):
        self.send("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=2, mobile=False)
        time.sleep(.4)

    def js(self, code):
        r = self.send("Runtime.evaluate", expression=code, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r:
            raise RuntimeError(code[:120] + " -> " + str(r["exceptionDetails"])[:300])
        return r["result"].get("value")

    def cmd(self, name, **kw):
        body = json.dumps(json.dumps({"cmd": name, **kw}))
        r = self.js("fetch('/api/cmd',{method:'POST',headers:{'content-type':'application/json',"
                    f"'x-spectra-token':window.SPECTRA_TOKEN}},body:{body}}}).then(r=>r.json())")
        if not r.get("ok"):
            raise RuntimeError(f"{name}: {r}")

    def click(self, selector, text=None):
        ok = self.js(f"(()=>{{const e=[...document.querySelectorAll({json.dumps(selector)})]"
                     f".find(e=>{json.dumps(text)}===null||e.textContent.trim()==={json.dumps(text)});"
                     "if(!e)return false;e.click();return true})()")
        if not ok:
            raise RuntimeError(f"nothing to click: {selector} {text or ''}")
        time.sleep(.4)

    def select(self, cue):
        self.cmd("select", cue_id=cue)
        time.sleep(.5)

    def shot(self, path, selector=None, pad=0):
        # A cue row under the pointer or a focused control would be highlighted.
        self.js("document.activeElement&&document.activeElement.blur()")
        time.sleep(.2)
        clip = {}
        if selector:
            b = self.js(f"(()=>{{const r=document.querySelector({json.dumps(selector)}).getBoundingClientRect();"
                        "return [r.x,r.y,r.width,r.height]})()")
            clip = {"clip": {"x": max(0, b[0] - pad), "y": max(0, b[1] - pad),
                             "width": b[2] + 2 * pad, "height": b[3] + 2 * pad, "scale": 1}}
        path.write_bytes(base64.b64decode(self.send("Page.captureScreenshot", format="png", **clip)["data"]))

    def close(self):
        try:
            self.send("Browser.close")
        except Exception:   # the socket goes with the browser
            pass
        self.proc.wait(15)
        time.sleep(1)
        shutil.rmtree(self.dir, ignore_errors=True)


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    only = set(sys.argv[2:])
    if SHOW.exists():
        sys.exit(f"{SHOW} already exists")
    OUT.mkdir(exist_ok=True)
    try:
        subprocess.run([sys.executable, str(Path(__file__).with_name("make_demo_show.py")), str(SHOW), LANG], check=True)
        with Obs(sys.argv[1]) as obs:
            page = Page(obs.url)
            try:
                page.cmd("open_show", path=str(SHOW / translate("the-lighthouse.spectra", LANG)), force=True, from_autosave=False)
                time.sleep(3)
                from shots import take
                take(obs, page, LANG, lambda n: OUT / (n if "." in n else f"{n}.png"),
                     lambda n: n in only if only else LANG == "en" or n != "demo.gif")
            finally:
                page.close()
    finally:
        shutil.rmtree(SHOW, ignore_errors=True)


if __name__ == "__main__":
    main()
