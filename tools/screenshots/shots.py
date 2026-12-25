# SPDX-License-Identifier: GPL-3.0
"""What each documentation screenshot shows. Run by capture.py."""
import json
import subprocess
import tempfile
import time
from pathlib import Path

from spectra_bridge import Panel

LAYOUT = "spectra.layout"
UI = Path(__file__).resolve().parents[2] / "host" / "data" / "ui"
TEXT = json.loads((UI / "strings.json").read_text("utf-8"))   # the panel's own labels, by key


def quiet(page):
    """PANIC twice cuts at once, and dismisses what is on screen."""
    page.cmd("panic")
    page.cmd("panic")
    time.sleep(.6)
    page.js("[...document.querySelectorAll('.notice-dismiss')].forEach(b=>b.click())")


def layout(page, **kw):
    page.js(f"localStorage.setItem('{LAYOUT}',JSON.stringify({json.dumps(kw)}));location.reload()")
    time.sleep(2.5)


def settings(page, section):
    if not page.js("!!document.querySelector('.set-nav')"):
        page.click(".transport button", TEXT["settings"])
    page.click(".set-nav-item", TEXT[section])
    time.sleep(.5)


def close_settings(page):
    page.click(".modal-buttons button", TEXT["close"])


def storm_playing(obs, page, shoot, lead=False):
    """The dock beside the preview with the storm's timeline open."""
    dock = Panel()
    before = dock.ev(f"localStorage.getItem('{LAYOUT}')")
    dock.ev(f"localStorage.setItem('{LAYOUT}',JSON.stringify({{sidebarHidden:true,buttonsWidth:330,bottomHeight:250}}));"
            "setTimeout(()=>location.reload(),50)")
    time.sleep(3)
    page.select("storm")   # the Timeline tab belongs to the selected group
    if not lead:
        page.cmd("play_cue", cue_id="storm")
        time.sleep(1)
    dock = Panel()
    dock.ev("[...document.querySelectorAll('.bottom-tabs button')]"
            f".find(b=>b.textContent==={json.dumps(TEXT['tab_timeline'])}).click()")
    shoot()
    quiet(page)
    dock.ev(f"localStorage.setItem('{LAYOUT}',{json.dumps(before)})" if before else f"localStorage.removeItem('{LAYOUT}')")


def obs_window(obs, page, path):
    def shoot():
        time.sleep(4)
        obs.window(path)
    storm_playing(obs, page, shoot)


def demo(obs, page, path):
    """The title card, then the storm over it: about 13 seconds, without sound."""
    def shoot():
        steps = [(1.0, "title"), (4.0, "storm")]
        with tempfile.TemporaryDirectory() as tmp:
            frames, start = [], time.time()
            while (now := time.time() - start) < 13:
                if steps and now >= steps[0][0]:
                    cue = steps.pop(0)[1]
                    page.cmd("play_cue", cue_id=cue)
                frames.append((now, obs.grab().resize((1280, 720))))
                time.sleep(max(0, .15 - (time.time() - start - now)))
            lines = []
            for n, (at, img) in enumerate(frames):
                img.save(Path(tmp) / f"{n}.png")
                end = frames[n + 1][0] if n + 1 < len(frames) else at + 1.5
                lines.append(f"file '{n}.png'\nduration {end - at:.3f}")
            (Path(tmp) / "list.txt").write_text("\n".join(lines), "utf-8")
            print(len(frames), "frames")
            subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-i", "list.txt", "-vf",
                            "fps=8,split[a][b];[a]palettegen=max_colors=160:stats_mode=diff[p];"
                            "[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle",
                            str(path)], cwd=tmp, check=True)
    storm_playing(obs, page, shoot, lead=True)


def panel(obs, page, path):
    layout(page, bottomHeight=330)
    page.select("radio")
    page.shot(path)


def playing(obs, page, path):
    layout(page, bottomHidden=True)
    page.select("storm")
    page.click(".sidebar-tabs button", TEXT["tab_active"])
    page.cmd("play_cue", cue_id="radio")
    page.cmd("play_cue", cue_id="storm")
    time.sleep(5)
    page.size(1440, 700)
    page.shot(path)
    page.size(1440, 900)
    quiet(page)


def tab(name, cue, height, zoom=None, before=None):
    def take_it(obs, page, path):
        layout(page, bottomHeight=height, buttonsHidden=True, sidebarHidden=True)
        page.size(1200, 1000)
        page.select(cue)
        page.click(".bottom-tabs button", TEXT[name])
        time.sleep(1.5)
        if before:
            before(page)
        page.shot(path, ".bottom-panel")
        page.size(1440, 900)
        page.click(".bottom-tabs button", TEXT["tab_inspector"])
    return take_it


def inspector(obs, page, path):
    layout(page, bottomHeight=500, buttonsHidden=True, sidebarHidden=True,
           inspectorSections={"behavior": False})
    page.size(1200, 1000)
    page.select("radio")
    page.shot(path, ".bottom-panel")
    page.size(1440, 900)


def buttons_edit(obs, page, path):
    layout(page, buttonsWidth=460, bottomHeight=260)
    page.click(".buttons-col button", TEXT["btn_edit"])
    time.sleep(.4)
    page.shot(path, ".buttons-col")
    page.click(".buttons-col button", TEXT["btn_play"])


def buttons_play(obs, page, path):
    layout(page, buttonsWidth=460, bottomHeight=260)
    page.shot(path, ".buttons-col")


def section(name, before=None):
    def take_it(obs, page, path):
        layout(page)
        settings(page, name)
        if before:
            before(page)
        page.shot(path, ".modal")
        close_settings(page)
    return take_it


def documentation_address(page):
    """This machine's addresses are nobody else's business (RFC 5737 instead)."""
    page.js("[...document.querySelectorAll('.net-url')].forEach((e,i)=>e.textContent='http://192.0.2.'+(10+i)+':4470/')")
    left = page.js("document.querySelector('.modal').innerText.match(/\\d+\\.\\d+\\.\\d+\\.\\d+/g)||[]")
    assert left and all(a.startswith("192.0.2.") for a in left), left


SHOTS = {
    "obs-window": obs_window,
    "demo.gif": demo,
    "panel": panel,
    "playing": playing,
    "inspector": inspector,
    "waveform": tab("tab_waveform", "radio", 330),
    "timeline": tab("tab_timeline", "storm", 260),
    "warp": tab("tab_warp", "chart", 420),
    "buttons": buttons_play,
    "buttons-edit": buttons_edit,
    "settings-buses": section("tab_buses"),
    "settings-osc": section("tab_osc"),
    "settings-control": section("tab_control"),
    "settings-feedback": section("tab_feedback"),
    "settings-general": section("settings_general"),
    "settings-network": section("network", documentation_address),
    "settings-plugins": section("settings_plugins"),
}


def take(obs, page, lang, path, want):
    if lang != "en":
        TEXT.update(json.loads((UI / f"strings.{lang}.json").read_text("utf-8")))
    for name, shot in SHOTS.items():
        if want(name):
            shot(obs, page, path(name))
            print("took", name)
