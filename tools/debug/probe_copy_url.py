# SPDX-License-Identifier: GPL-3.0
# Offline probe: the Copy button in Settings -> Network only claims success when
# something was actually copied.
#
# What this can and cannot measure. The panel here is served from 127.0.0.1,
# which IS a secure context, so navigator.clipboard exists and the real LAN
# situation (plain HTTP, no clipboard API at all) cannot happen on its own. The
# probe therefore takes both copy routes away by hand -- the browser APIs, not
# the panel's own code -- and asserts what the panel renders afterwards. That is
# the difference between the old code and the new one: the old copyUrl set
# netCopied unconditionally, so it said "Copied" with nothing copied.
#
#   1. Settings -> Network is reachable and shows at least one URL row.
#   2. With no clipboard API and a failing execCommand, the button stays "Copy".
#   3. ...and the panel says so, with the copy_failed string.
#   4. With a working clipboard, the button says "Copied" and the stub received
#      the exact URL shown in the row. (Does NOT fall in the negative: the old
#      code called writeText too. It is here so a broken fallback cannot pass
#      checks 2 and 3 by never copying anything at all.)
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

FAILS = []


def check(name, cond, detail=""):
    if cond:
        print(f"PASS  {name}")
    else:
        print(f"FAIL  {name}  {detail}")
        FAILS.append(name)


def open_network(ws):
    ev(ws, """
      (() => {
        const b = [...document.querySelectorAll('.transport button')]
          .find(b => b.textContent.trim().toLowerCase() === 'settings');
        if (b) b.click();
        return true;
      })()
    """)
    ev(ws, """
      (() => {
        const n = [...document.querySelectorAll('.set-nav-item')]
          .find(b => b.textContent.trim().toLowerCase() === 'network');
        if (n) n.click();
        return true;
      })()
    """)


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
            if ev(ws, "!!document.querySelector('.transport .go')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered the transport"

        # 1. The network section with at least one URL row.
        open_network(ws)
        rows = ev(ws, "document.querySelectorAll('.net-url-row').length || 0")
        check("1 network section lists at least one URL", rows >= 1, f"rows={rows}")
        if rows < 1:
            raise SystemExit(1)   # the rest measures nothing without a row

        # 2/3. Both copy routes gone: the label must not claim success.
        ev(ws, """
          (() => {
            Object.defineProperty(navigator, 'clipboard',
                                  { value: undefined, configurable: true });
            document.execCommand = () => false;
            return true;
          })()
        """)
        assert ev(ws, "navigator.clipboard === undefined") is True, \
            "could not take the clipboard API away; the probe would measure nothing"
        ev(ws, "document.querySelector('.net-url-row button').click(); true")
        time.sleep(0.6)
        label = ev(ws, "(document.querySelector('.net-url-row button').textContent || '').trim()")
        check("2 the button does not say Copied when nothing was copied",
              label.lower() == "copy", f"label={label!r}")
        notice = ev(ws, "(document.querySelector('.notice')?.textContent || '')")
        check("3 the panel says the copy failed",
              "could not copy" in notice.lower(), f"notice={notice!r}")

        # 4. A working clipboard: label flips and the exact URL is handed over.
        ev(ws, """
          (() => {
            window.__copied = null;
            Object.defineProperty(navigator, 'clipboard', {
              value: { writeText: async (t) => { window.__copied = t; } },
              configurable: true });
            return true;
          })()
        """)
        shown = ev(ws, "(document.querySelector('.net-url')?.textContent || '').trim()")
        ev(ws, "document.querySelector('.net-url-row button').click(); true")
        time.sleep(0.6)
        label2 = ev(ws, "(document.querySelector('.net-url-row button').textContent || '').trim()")
        copied = ev(ws, "window.__copied || ''")
        check("4a the button says Copied when the clipboard took it",
              label2.lower() == "copied", f"label={label2!r}")
        check("4b the clipboard got exactly the URL on screen",
              copied != "" and copied == shown, f"copied={copied!r} shown={shown!r}")

        print(f"\n{'PROBE OK' if not FAILS else 'PROBE FAILED: ' + ', '.join(FAILS)}")
        raise SystemExit(1 if FAILS else 0)
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
