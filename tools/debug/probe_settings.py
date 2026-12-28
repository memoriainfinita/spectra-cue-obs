# SPDX-License-Identifier: GPL-3.0
# Offline probe: global configuration lives in the dialog, not in the bottom panel.
#   1. The bottom panel offers only cue-contextual tabs.
#   2. The Settings button opens a dialog with both labelled blocks.
#   3. Picking a section swaps the body (Buses -> the bus panel).
#   4. The Application block shows the network section.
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
        # between runs. Without this reload the probe can run against a cached
        # strings.json or a cached module and fail for the wrong reason.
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
            if ev(ws, "!!document.querySelector('.bottom-tabs')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered the bottom tabs"

        # 1. Only cue-contextual tabs remain.
        tabs = ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
                      ".map(b => b.textContent.trim().toLowerCase()).join(',')")
        for gone in ["buses", "osc", "http", "midi", "feedback", "control"]:
            assert gone not in tabs, f"{gone} still in the bottom panel: {tabs}"
        assert "inspector" in tabs, f"inspector missing from the bottom panel: {tabs}"

        # 2. The Settings button opens the dialog with both blocks.
        opened = ev(ws, """
          (() => {
            const b = [...document.querySelectorAll('.transport button')]
              .find(b => b.textContent.trim().toLowerCase() === 'settings');
            if (!b) return false;
            b.click();
            return true;
          })()
        """)
        assert opened is True, "no Settings button in the transport"
        assert ev(ws, "!!document.querySelector('.modal[role=dialog] .set-nav')") is True, \
            "settings dialog did not open"
        blocks = ev(ws, "[...document.querySelectorAll('.set-block-label')]"
                        ".map(e => e.textContent.trim().toLowerCase()).join(',')")
        assert "show" in blocks and "application" in blocks, f"blocks missing: {blocks}"

        # 3. Picking Buses swaps the body.
        ev(ws, """
          [...document.querySelectorAll('.set-nav-item')]
            .find(b => b.textContent.trim().toLowerCase() === 'buses').click(); true
        """)
        assert ev(ws, "!!document.querySelector('.set-body')") is True, "no settings body"
        assert ev(ws, "document.querySelector('.set-body').children.length > 0") is True, \
            "the buses section rendered empty"

        # 4. The network section is reachable under Application.
        ev(ws, """
          [...document.querySelectorAll('.set-nav-item')]
            .find(b => b.textContent.trim().toLowerCase() === 'network').click(); true
        """)
        assert ev(ws, "!!document.querySelector('.set-body .net-hint')") is True, \
            "network section did not render"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
