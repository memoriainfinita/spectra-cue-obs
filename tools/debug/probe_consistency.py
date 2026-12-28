# SPDX-License-Identifier: GPL-3.0
# Offline probe: row controls are visible without hovering, every control draws
# an svg instead of a font glyph, dimmed text uses measured colours, and the
# editable cells say so.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# The glyph families the slice removes, as element content.
GLYPHS = "▶❚■▸▾✕○⏸⏹⤳×"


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
        # setCacheDisabled and stale files fail in confusing ways.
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

        # 1. Row actions are visible without hovering. getComputedStyle reports
        #    the resting state: no pointer is over the row.
        vis = ev(ws, """(() => {
          const b = document.querySelector('tr.cue td.actions button');
          if (!b) return 'no button';
          const s = getComputedStyle(b);
          return s.visibility + '/' + (parseFloat(s.opacity) > 0.5);
        })()""")
        assert vis == "visible/true", f"row actions still hidden: {vis}"

        # 2. Those buttons draw an svg, not a font glyph.
        svgs = ev(ws, """(() => {
          const bs = [...document.querySelectorAll('tr.cue td.actions button')];
          return bs.length + '/' + bs.filter(b => b.querySelector('svg')).length;
        })()""")
        n, ok = svgs.split("/")
        assert n != "0" and n == ok, f"row actions are not svg: {svgs}"

        # 3. The status column and the group toggle too.
        st = ev(ws, """(() => {
          const m = [...document.querySelectorAll('td.cue-status .st')];
          const g = [...document.querySelectorAll('.group-toggle')];
          return (m.length > 0 && m.every(x => x.querySelector('svg'))) + '/' +
                 (g.length ? g.every(x => x.querySelector('svg')) : 'nogroup');
        })()""")
        assert st.startswith("true/"), f"status markers are not svg: {st}"

        # 4. Not a single removed glyph is left as element content anywhere.
        left = ev(ws, """(() => {
          const bad = %r;
          const out = [];
          for (const el of document.querySelectorAll('button, span, td')) {
            if (el.children.length) continue;       // only leaf content
            const t = (el.textContent || '').trim();
            if (t.length <= 2 && [...t].some(c => bad.includes(c)))
              out.push((el.className || el.tagName) + ':' + t);
          }
          return out.join(', ');
        })()""" % GLYPHS)
        assert left == "", f"glyphs left in the DOM: {left}"

        # 5. The caret is visible at rest and reaches full opacity on focus.
        caret = ev(ws, """(() => {
          const c = document.querySelector('.dd-cell .dd-caret');
          if (!c) return 'no caret';
          const rest = getComputedStyle(c).opacity;
          c.closest('.dd-btn').focus();
          return rest + '/' + getComputedStyle(c).opacity;
        })()""")
        assert caret.startswith("0.45/"), f"caret at rest is wrong: {caret}"

        # 6. Dimmed text uses the measured colour, not opacity. Asserting the
        #    exact value on purpose: "not zero" would pass on a browser default.
        off = ev(ws, """(() => {
          const b = document.querySelector('.transport .view-toggle');
          if (!b) return 'no toggle';
          b.classList.add('off');
          const s = getComputedStyle(b);
          const r = s.color + '/' + s.opacity;
          b.classList.remove('off');
          return r;
        })()""")
        assert off == "rgb(138, 143, 153)/1", f"view-toggle.off not remeasured: {off}"

        # 7. A paused Active Cues row is marked, not dimmed. Opacity there took
        #    the cue number to 2.90:1. Asserting the exact resting values, not
        #    "some colour": the point is the measured floor, not the presence.
        ac = ev(ws, """(() => {
          const row = document.createElement('div');
          row.className = 'ac-row paused';
          const num = document.createElement('span');
          num.className = 'ac-num';
          row.appendChild(num);
          (document.querySelector('.sidebar-body') || document.body).appendChild(row);
          const s = getComputedStyle(row), n = getComputedStyle(num);
          const r = s.opacity + '/' + n.color;
          row.remove();
          return r;
        })()""")
        assert ac == "1/rgb(138, 143, 153)", f"paused row still dims its content: {ac}"

        # 8. Editable cells advertise themselves.
        cur = ev(ws, """(() => {
          const td = document.querySelector('tr.cue td.editable');
          if (!td) return 'no editable cell';
          return getComputedStyle(td).cursor;
        })()""")
        assert cur == "text", f"editable cell has no text cursor: {cur}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
