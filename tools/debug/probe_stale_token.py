# SPDX-License-Identifier: GPL-3.0
# Offline probe: a tab whose token died with the previous OBS session says so,
# instead of showing "Reconnecting…" forever.
#
# The stale tab is not simulated with a stub: window.SPECTRA_TOKEN is planted
# before any of the page's own scripts run (Page.addScriptToEvaluateOnNewDocument),
# so api.js reads a wrong token exactly as it would after a restart, and the
# server answers the real 403 to the real EventSource. dev_server rejects a
# token that is present and wrong, like the bridge does.
#
#   1. With a good token the panel connects: no connection warning at all.
#   2. With a dead token the panel does NOT sit on "Reconnecting…".
#   3. It names the cause (an earlier session) and offers a way out (Reload).
#   4. The bridge tells the two apart itself: /api/snapshot with the dead token
#      answers 403, and with the good one 200. (Guard: without this the checks
#      above could pass against a server that rejects everything.)
import json
import os
import subprocess
import sys
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BASE = "http://127.0.0.1:8765"

FAILS = []


def check(name, cond, detail=""):
    if cond:
        print(f"PASS  {name}")
    else:
        print(f"FAIL  {name}  {detail}")
        FAILS.append(name)


def status(token):
    req = urllib.request.Request(BASE + "/api/snapshot", headers={"X-Spectra-Token": token})
    try:
        return urllib.request.urlopen(req, timeout=5).status
    except urllib.error.HTTPError as e:
        return e.code


def wait_for(ws, expr, tries=60):
    for _ in range(tries):
        if ev(ws, expr):
            return True
        time.sleep(0.2)
    return False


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

        # 4. The server itself distinguishes the two tokens.
        good, dead = status("devtoken"), status("token-from-a-dead-session")
        check("4 the server answers 200 to the live token and 403 to the dead one",
              good == 200 and dead == 403, f"good={good} dead={dead}")

        # 1. Good token: connected, no warning.
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        assert wait_for(ws, "!!document.querySelector('.transport .go')"), \
            "panel never rendered the transport"
        time.sleep(1.5)   # give a wrong connection state time to appear
        conn = ev(ws, "(document.querySelector('.transport .conn')?.textContent || '')")
        check("1 a live token shows no connection warning", conn.strip() == "",
              f"conn={conn!r}")

        # 2/3. Dead token, planted before the page's own scripts run.
        planted = None
        # Non-writable: index.html sets the live token in an inline classic
        # script that runs after this one, and a plain assignment would win.
        # That inline write becomes a silent no-op (sloppy mode), which is the
        # closest a live server gets to handing out a token from a past session.
        planted = send(ws, "Page.addScriptToEvaluateOnNewDocument",
                       {"source": 'Object.defineProperty(window, "SPECTRA_TOKEN", '
                                  '{ value: "token-from-a-dead-session", writable: false });'}
                       ).get("result", {}).get("identifier")
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        assert wait_for(ws, "!!document.querySelector('.transport .go')"), \
            "panel never rendered the transport with the dead token"
        assert ev(ws, "window.SPECTRA_TOKEN") == "token-from-a-dead-session", \
            "the dead token was not planted; the probe would measure nothing"
        # Bounded wait, not a read: "Reconnecting…" is the state the panel starts
        # in (connected is false until the stream opens), so reading the label
        # the moment .conn exists measures the initial paint and not the verdict.
        shown = wait_for(ws, "!!document.querySelector('.transport .conn.stale')")
        text = ev(ws, "(document.querySelector('.transport .conn')?.textContent || '')")
        check("2 the panel does not blame the network", shown and "reconnect" not in text.lower(),
              f"conn={text!r}")
        check("3a it says the tab is from an earlier session",
              "earlier session" in text.lower(), f"conn={text!r}")
        has_button = ev(ws, "!!document.querySelector('.transport .conn.stale button')")
        check("3b it offers a way out", has_button is True)

        # 5. The other direction: a bridge that is simply gone must still read as
        # a reconnect. A fix that answered "earlier session" to every dropped
        # stream would ask for a reload of a panel that has nothing to
        # reload from.
        assert planted, "no identifier for the planted script"
        send(ws, "Page.removeScriptToEvaluateOnNewDocument", {"identifier": planted})
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        assert wait_for(ws, "!!document.querySelector('.transport .go')"), \
            "panel never came back with the live token"
        assert ev(ws, "window.SPECTRA_TOKEN") == "devtoken", "the dead token is still planted"
        server.terminate()
        server.wait(timeout=10)
        dropped = wait_for(ws, "!!document.querySelector('.transport .conn')", tries=100)
        time.sleep(1.5)   # let the classification land before reading the label
        text5 = ev(ws, "(document.querySelector('.transport .conn')?.textContent || '')")
        stale5 = ev(ws, "!!document.querySelector('.transport .conn.stale')")
        check("5a a dead bridge still reads as a reconnect",
              dropped and "reconnect" in text5.lower(), f"conn={text5!r}")
        check("5b a dead bridge is not reported as an expired session", stale5 is False,
              f"stale={stale5}")

        print(f"\n{'PROBE OK' if not FAILS else 'PROBE FAILED: ' + ', '.join(FAILS)}")
        raise SystemExit(1 if FAILS else 0)
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
