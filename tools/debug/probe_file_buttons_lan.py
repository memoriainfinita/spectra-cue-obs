# SPDX-License-Identifier: GPL-3.0
# Offline probe: Open / Save / Save As are not live buttons on a panel opened
# from another device.
#
# The host refuses open_show, save_show and save_as off loopback (403 "local
# only", bridge_server.cpp), and the panel ignored the answer: off loopback the
# three buttons posted and nothing happened, with nothing said.
#
# The panel decides by location.hostname, so the probe reaches it through
# 127.0.0.2 -- not in the panel's local list, still inside 127/8, nothing
# exposed to the network. dev_server binds there via SPECTRA_DEV_BIND.
#
#   1. Through 127.0.0.1 (the dock inside OBS) the three buttons are live.
#   2. Through 127.0.0.2 (a panel from elsewhere) they are disabled...
#   3. ...and say why, rather than being silently dead.
#   4. New stays live: it is not one of the gated commands.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LOCAL_URL = "http://127.0.0.1:8765/"
REMOTE_URL = "http://127.0.0.2:8765/"

FAILS = []


def check(name, cond, detail=""):
    if cond:
        print(f"PASS  {name}")
    else:
        print(f"FAIL  {name}  {detail}")
        FAILS.append(name)


def wait_for(ws, expr, tries=60):
    for _ in range(tries):
        if ev(ws, expr):
            return True
        time.sleep(0.2)
    return False


# Reads the transport buttons by their label, so it measures what is on screen
# and not a class the probe itself chose.
BTN = """
  (() => {
    const out = {};
    for (const b of document.querySelectorAll('.transport .file-group button'))
      out[b.textContent.trim().toLowerCase()] =
        { disabled: b.disabled === true, title: b.title || '' };
    return JSON.stringify(out);
  })()
"""


def buttons(ws):
    import json
    return json.loads(ev(ws, BTN) or "{}")


def main():
    # Two servers, same port, two loopback addresses: one is the dock inside OBS and
    # the other is what a client from elsewhere reaches. Binding 0.0.0.0 would
    # have put the dev fixture on the real network, which is not a thing to do
    # for a test.
    servers = [
        subprocess.Popen(
            [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            env=dict(os.environ, SPECTRA_DEV_BIND=addr))
        for addr in ("127.0.0.1", "127.0.0.2")
    ]
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        LOCAL_URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")

        # 1. The dock inside OBS: all four live.
        send(ws, "Page.navigate", {"url": LOCAL_URL})
        time.sleep(1.5)
        assert wait_for(ws, "!!document.querySelector('.transport .file-group button')"), \
            "panel never rendered the file buttons on 127.0.0.1"
        local = buttons(ws)
        assert {"open", "save", "save as", "new"} <= set(local), \
            f"file buttons not found by label: {list(local)}"
        check("1 on loopback Open/Save/Save As are live",
              not any(local[k]["disabled"] for k in ("open", "save", "save as")),
              f"{local}")

        # 2/3/4. Reached as a non-local client.
        send(ws, "Page.navigate", {"url": REMOTE_URL})
        time.sleep(1.5)
        assert wait_for(ws, "!!document.querySelector('.transport .file-group button')"), \
            "panel never rendered the file buttons on 127.0.0.2"
        assert ev(ws, "location.hostname") == "127.0.0.2", \
            "not served through the non-local hostname; the probe would measure loopback"
        remote = buttons(ws)
        check("2 from elsewhere Open/Save/Save As are disabled",
              all(remote[k]["disabled"] for k in ("open", "save", "save as")),
              f"{remote}")
        check("3 and they say why",
              all("inside OBS" in remote[k]["title"] for k in ("open", "save", "save as")),
              f"{remote}")
        check("4 New stays live: the host does not gate it",
              remote["new"]["disabled"] is False, f"{remote}")

        print(f"\n{'PROBE OK' if not FAILS else 'PROBE FAILED: ' + ', '.join(FAILS)}")
        raise SystemExit(1 if FAILS else 0)
    finally:
        chrome.terminate()
        for s in servers:
            s.terminate()


if __name__ == "__main__":
    main()
