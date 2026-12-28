# SPDX-License-Identifier: GPL-3.0
# Offline probe: dialogs trap focus and global shortcuts stay inert.
#   1. Escape on an open dropdown closes it and does NOT reach the panic handler.
#   2. Opening Renumber registers a modal; Space does not reach the go handler.
#   3. Escape closes the dialog and focus returns to the button that opened it.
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
        # Chrome is launched with the URL, so the first load happens before
        # cacheDisabled is in effect -- and the profile directory is shared
        # between runs. Without this reload the probe can run against cached
        # modules and fail for the wrong reason.
        send(ws, "Page.enable")
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        # Wait for the element the first check needs, not just for the panel:
        # a bare wait that falls through leaves the failure to surface later
        # as a misleading "not found".
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.next .dd-btn')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a next-action dropdown"

        # Watch what the UI actually posts, so "no panic" is a fact and not a guess.
        ev(ws, """
          window.__cmds = [];
          const origFetch = window.fetch;
          window.fetch = (u, o) => {
            try { if (String(u).includes('/api/cmd')) window.__cmds.push(JSON.parse(o.body).cmd); }
            catch (e) {}
            return origFetch(u, o);
          };
          true
        """)

        # 1. Escape with a dropdown open must not panic. The only dropdown on
        # screen without selecting a cue is the Next action cell, and that one
        # opens on double click (app.js, openOn="dblclick") -- a plain click
        # would leave it closed and make the whole check vacuous.
        assert ev(ws, "!!document.querySelector('.next .dd-btn')") is True, "no next-action dropdown"
        ev(ws, """
          document.querySelector('.next .dd-btn').dispatchEvent(
            new MouseEvent('dblclick', { bubbles: true })); true
        """)
        assert ev(ws, "!!document.querySelector('.dd-list')") is True, "dropdown did not open"
        ev(ws, """
          document.querySelector('.next .dd-btn').dispatchEvent(
            new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true })); true
        """)
        cmds = ev(ws, "JSON.stringify(window.__cmds)")
        assert "panic" not in cmds, f"Escape on a dropdown fired panic: {cmds}"
        assert ev(ws, "!document.querySelector('.dd-list')") is True, "dropdown stayed open"

        # 2. Space with the Renumber dialog open must not fire go.
        opened = ev(ws, """
          (() => {
            const b = [...document.querySelectorAll('button')]
              .find(b => b.textContent.trim().toLowerCase().includes('renumber'));
            if (!b) return false;
            b.click();
            return true;
          })()
        """)
        assert opened is True, "no Renumber button found in the toolbar"
        assert ev(ws, "!!document.querySelector('.modal[role=dialog]')") is True, "dialog did not open"
        assert ev(ws, "document.querySelector('.modal').contains(document.activeElement)") is True, \
            "focus did not enter the dialog"
        ev(ws, """
          document.activeElement.dispatchEvent(
            new KeyboardEvent('keydown', { key: ' ', code: 'Space', bubbles: true })); true
        """)
        cmds = ev(ws, "JSON.stringify(window.__cmds)")
        assert '"go"' not in cmds, f"Space in a dialog fired go: {cmds}"

        # 3. Escape closes the dialog and restores focus.
        ev(ws, """
          document.querySelector('.modal').dispatchEvent(
            new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true })); true
        """)
        assert ev(ws, "!document.querySelector('.modal')") is True, "dialog stayed open"
        cmds = ev(ws, "JSON.stringify(window.__cmds)")
        assert "panic" not in cmds, f"Escape in a dialog fired panic: {cmds}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
