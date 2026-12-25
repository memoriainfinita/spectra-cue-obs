# SPDX-License-Identifier: GPL-3.0
"""What each documentation screenshot shows. Run by capture.py."""
import json
import time

from spectra_bridge import Panel

LAYOUT = "spectra.layout"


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
        page.click(".transport button", "Settings")
    page.click(".set-nav-item", section)
    time.sleep(.5)


def close_settings(page):
    page.click(".modal-buttons button", "Close")


def obs_window(obs, page, path):
    dock = Panel()
    before = dock.ev(f"localStorage.getItem('{LAYOUT}')")
    dock.ev(f"localStorage.setItem('{LAYOUT}',JSON.stringify({{sidebarHidden:true,buttonsWidth:330,bottomHeight:250}}));"
            "setTimeout(()=>location.reload(),50)")
    time.sleep(3)
    page.select("storm")
    page.cmd("play_cue", cue_id="storm")
    time.sleep(1)
    dock = Panel()
    dock.ev("[...document.querySelectorAll('.bottom-tabs button')].find(b=>b.textContent==='Timeline').click()")
    time.sleep(4)
    obs.window(path)
    quiet(page)
    dock.ev(f"localStorage.setItem('{LAYOUT}',{json.dumps(before)})" if before else f"localStorage.removeItem('{LAYOUT}')")


def panel(obs, page, path):
    layout(page, bottomHeight=330)
    page.select("radio")
    page.shot(path)


def playing(obs, page, path):
    layout(page, bottomHidden=True)
    page.select("storm")
    page.click(".sidebar-tabs button", "Active Cues")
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
        page.click(".bottom-tabs button", name)
        time.sleep(1.5)
        if before:
            before(page)
        page.shot(path, ".bottom-panel")
        page.size(1440, 900)
        page.click(".bottom-tabs button", "Inspector")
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
    page.click(".buttons-col button", "Edit")
    time.sleep(.4)
    page.shot(path, ".buttons-col")
    page.click(".buttons-col button", "Play")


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
    "panel": panel,
    "playing": playing,
    "inspector": inspector,
    "waveform": tab("Waveform", "radio", 330),
    "timeline": tab("Timeline", "storm", 260),
    "warp": tab("Warp", "chart", 420),
    "buttons": buttons_play,
    "buttons-edit": buttons_edit,
    "settings-buses": section("Buses"),
    "settings-osc": section("OSC"),
    "settings-control": section("Control"),
    "settings-feedback": section("Feedback"),
    "settings-general": section("General"),
    "settings-network": section("Network", documentation_address),
    "settings-plugins": section("Plugins"),
}


def take(obs, page, path, want):
    for name, shot in SHOTS.items():
        if want(name):
            shot(obs, page, path(name))
            print("took", name)
