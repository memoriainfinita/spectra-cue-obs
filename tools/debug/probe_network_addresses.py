# SPDX-License-Identifier: GPL-3.0
# Offline probe: Settings -> Network offers ONE address to open the panel from,
# not the four the machine happens to have.
#
# The host decides which one by asking the OS which interface a route out would
# use, and hands the list with that one first; the panel shows the first and
# folds the rest away. What is measured here is the panel's half: given an
# ordered list, exactly one row is on show and the others are still reachable.
# Which address the host picks is C++ and is covered by its own tests plus the
# live smoke.
#
#   1. One URL row is visible; the rest are not.
#   2. The visible one is the first the host handed over.
#   3. The others are one click away, not gone.
#   4. Their Copy buttons work once unfolded (a control inside a closed
#      <details> is in the DOM but unusable -- s81).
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


# Visibility as it is on screen. NOT offsetParent: Chrome implements
# a closed <details> with content-visibility, not display:none, so the hidden
# rows keep their layout box and offsetParent stays non-null -- measured, and it
# made every row read as visible. checkVisibility reports it correctly.
VISIBLE_URLS = """
  [...document.querySelectorAll('.net-url-row')]
    .filter(r => r.checkVisibility({ contentVisibilityAuto: true, visibilityProperty: true }))
    .map(r => r.querySelector('.net-url').textContent.trim()).join(',')
"""
ALL_URLS = """
  [...document.querySelectorAll('.net-url-row .net-url')]
    .map(e => e.textContent.trim()).join(',')
"""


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
        ok = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.transport .go')"):
                ok = True
                break
            time.sleep(0.2)
        assert ok, "panel never rendered the transport"

        ev(ws, """
          (() => {
            const b = [...document.querySelectorAll('.transport button')]
              .find(b => b.textContent.trim().toLowerCase() === 'settings');
            if (b) b.click();
            const n = [...document.querySelectorAll('.set-nav-item')]
              .find(b => b.textContent.trim().toLowerCase() === 'network');
            if (n) n.click();
            return true;
          })()
        """)
        handed = ev(ws, "(window.SPECTRA_LAN_URLS || []).join(',')")
        assert handed.count(",") >= 2, \
            f"the fixture must hand over several addresses or nothing is measured: {handed!r}"

        visible = ev(ws, VISIBLE_URLS) or ""
        every = ev(ws, ALL_URLS) or ""
        check("1 exactly one address is on show", visible.count(",") == 0 and visible != "",
              f"visible={visible!r}")
        check("2 it is the one the host put first",
              visible == handed.split(",")[0], f"visible={visible!r} handed={handed!r}")
        check("3 the others are still reachable", every == handed,
              f"all={every!r} handed={handed!r}")

        # 4. Unfold, then use one: a closed <details> hides them,
        # not from querySelector.
        ev(ws, "document.querySelector('.net-more').open = true; true")
        time.sleep(0.3)
        visible2 = ev(ws, VISIBLE_URLS) or ""
        second = handed.split(",")[1]
        # Focus, and assert where focus landed (s81): a control inside a closed
        # <details> answers querySelector and ignores focus(), so "the button is
        # there" proves nothing about it being usable. The
        # copy itself is not asserted here: headless refuses the clipboard, so
        # that would measure the browser.
        focused = ev(ws, f"""
          (() => {{
            const row = [...document.querySelectorAll('.net-url-row')]
              .find(r => r.querySelector('.net-url').textContent.trim() === "{second}");
            if (!row) return 'no row';
            const b = row.querySelector('button');
            b.focus();
            return document.activeElement === b ? 'focused' : 'not focused';
          }})()
        """)
        check("4a unfolding shows the rest", visible2 == handed,
              f"visible={visible2!r} handed={handed!r}")
        check("4b a folded-away address becomes usable, not just present",
              focused == "focused", f"focus={focused!r}")

        print(f"\n{'PROBE OK' if not FAILS else 'PROBE FAILED: ' + ', '.join(FAILS)}")
        raise SystemExit(1 if FAILS else 0)
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
