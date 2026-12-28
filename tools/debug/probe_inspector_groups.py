# SPDX-License-Identifier: GPL-3.0
# Offline probe: the inspector is grouped, the type section is second, the
# collapsed state persists, and choke group is a pick list.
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

        # A fresh profile may carry a persisted layout from an earlier run.
        ev(ws, "localStorage.removeItem('spectra.layout'); true")
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(2.0)

        # Select the first cue so the inspector has something to show.
        ev(ws, "document.querySelector('tr.cue').click(); true")
        time.sleep(0.8)

        # 1. Sections and their order. The first fixture cue is c1, type "audio"
        # and not a group (dev_server.py), so the type section must be titled
        # "audio" and must sit second -- asserted positively, not by elimination.
        titles = ev(ws, "[...document.querySelectorAll('.inspector summary')]"
                        ".map(e => e.textContent.trim().toLowerCase()).join(',')")
        assert titles.split(",") == ["identity", "audio", "timing", "behavior"], \
            f"unexpected sections or order: {titles}"

        # 2. Behavior starts collapsed, the rest open.
        state = ev(ws, """
          Object.fromEntries([...document.querySelectorAll('.inspector details')]
            .map(d => [d.querySelector('summary').textContent.trim().toLowerCase(), d.open]))
        """)
        assert state.get("behavior") is False, f"behavior should start collapsed: {state}"
        assert state.get("identity") is True, f"identity should start open: {state}"

        # 3. Opening Behavior persists to localStorage.
        ev(ws, """
          [...document.querySelectorAll('.inspector details')]
            .find(d => d.querySelector('summary').textContent.trim().toLowerCase() === 'behavior')
            .querySelector('summary').click(); true
        """)
        time.sleep(0.5)
        saved = ev(ws, "JSON.parse(localStorage.getItem('spectra.layout') || '{}')"
                       ".inspectorSections.behavior")
        assert saved is True, f"opening Behavior was not persisted: {saved}"

        # 4. Choke group is a dropdown offering None and a new group.
        opened = ev(ws, """
          (() => {
            const labels = [...document.querySelectorAll('.inspector label')];
            const l = labels.find(l => /choke/i.test(l.textContent));
            if (!l) return 'no choke label';
            const b = l.querySelector('.dd-btn');
            if (!b) return 'choke is not a dropdown';
            b.click();
            return [...document.querySelectorAll('.dd-item')].map(i => i.textContent.trim()).join(',');
          })()
        """)
        assert isinstance(opened, str) and "None" in opened, f"choke options wrong: {opened}"
        assert "New group" in opened, f"no new-group option: {opened}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
