# SPDX-License-Identifier: GPL-3.0
# Offline probe: the row wears the cue colour through custom properties (never
# an inline background), the status column exists, the playhead keeps its
# colour, and colouring a group reaches its children.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main():
    server = subprocess.Popen(
        [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        # Chrome is launched with the URL, so the first load beats
        # setCacheDisabled and a stale strings.json fails in confusing ways.
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"

        # 1. The status column exists and is the first cell of every row.
        first = ev(ws, "document.querySelector('tr.cue td').className")
        assert first == "cue-status", f"first cell is not the status column: {first}"

        # 2. No row is ever painted inline (c1 carries a colour in the fixture),
        # and an uncoloured row declares no custom property at all.
        inline = ev(ws, "[...document.querySelectorAll('tr.cue')]"
                        ".map(r => r.getAttribute('style') || '')"
                        ".filter(s => s.includes('background')).join('|')")
        assert inline == "", f"rows painted inline: {inline}"
        plain = ev(ws, "[...document.querySelectorAll('tr.cue')]"
                       ".filter(r => !r.classList.contains('colored')).length")
        assert plain > 0, "fixture has no uncoloured row to check"
        leaked = ev(ws, "[...document.querySelectorAll('tr.cue:not(.colored)')]"
                        ".map(r => r.getAttribute('style') || '')"
                        ".filter(s => s.includes('--cue-')).join('|')")
        assert leaked == "", f"uncoloured row declares cue properties: {leaked}"

        # 3. Pick a palette swatch in the inspector and the row wears it.
        ev(ws, "document.querySelector('tr.cue').click(); true")
        time.sleep(0.6)
        swatches = ev(ws, "document.querySelectorAll('.color-swatch').length")
        assert swatches == 7, f"expected None + 6 palette swatches, got {swatches}"
        # c1 already carries a colour in the fixture, so assert the exact value
        # the red swatch must produce -- "has --cue-bg" would pass without the
        # click ever landing.
        ev(ws, "document.querySelectorAll('.color-swatch')[1].click(); true")
        time.sleep(0.8)
        style = ev(ws, "document.querySelector('tr.cue').getAttribute('style') || ''")
        assert "--cue-bg: #9d3f4e" in style, f"red swatch did not land: {style}"
        assert "--cue-fg: #ffffff" in style, f"wrong foreground on red: {style}"
        assert "background:" not in style, f"row still painted inline: {style}"

        # 4. The playhead row keeps its colour (the old code dropped it).
        cls = ev(ws, "document.querySelector('tr.cue').className")
        assert "playhead" in cls, f"clicked row is not the playhead: {cls}"
        bg = ev(ws, "getComputedStyle(document.querySelector('tr.cue'))"
                    ".getPropertyValue('--cue-bg').trim()")
        assert bg, "playhead row lost its cue colour"

        # 5. The status column shows the playhead marker.
        marks = ev(ws, "[...document.querySelectorAll('tr.cue.playhead .cue-status .st')]"
                       ".map(e => [...e.classList].find(c => c.startsWith('st-'))).join(',')")
        assert "st-playhead" in marks, f"no playhead marker: {marks}"

        # 6. Colouring a group reaches its children, in one command.
        gid = ev(ws, """(() => {
          const rows = [...document.querySelectorAll('tr.cue')];
          const g = rows.find(r => r.querySelector('.group-toggle'));
          return g ? g.dataset.cueId : '';
        })()""")
        assert gid, "fixture has no group row"
        ev(ws, f"document.querySelector('tr.cue[data-cue-id=\\'{gid}\\']').click(); true")
        time.sleep(0.6)
        ev(ws, "document.querySelectorAll('.color-swatch')[4].click(); true")
        time.sleep(0.9)
        painted = ev(ws, f"""(() => {{
          const rows = [...document.querySelectorAll('tr.cue')];
          const i = rows.findIndex(r => r.dataset.cueId === '{gid}');
          const child = rows[i + 1];
          return child ? (child.getAttribute('style') || '') : 'no child row';
        }})()""")
        assert "--cue-bg" in painted, f"group child not coloured: {painted}"

        # 7. Clearing with the None swatch removes the properties again.
        ev(ws, "document.querySelectorAll('.color-swatch')[0].click(); true")
        time.sleep(0.8)
        style = ev(ws, f"document.querySelector('tr.cue[data-cue-id=\\'{gid}\\']')"
                       ".getAttribute('style') || ''")
        assert "--cue-bg" not in style, f"None did not clear the colour: {style}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
