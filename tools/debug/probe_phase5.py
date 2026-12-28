# SPDX-License-Identifier: GPL-3.0
# Offline probe of the phase 5 panel half: ctx.local, and the round-trip of the
# four new capabilities through the same envelope phase 4 built.
#
# What this probe can and cannot prove, stated up front so nobody reads more
# into a green run than is there. The panel-side change in phase 5 is ONE
# property, ctx.local. ctx.capability(name) has been a generic Proxy since phase
# 4: it forwards any name and any method without knowing they exist. So checks 2
# to 9 pass against the pre-phase-5 panel as soon as the dev_server fake answers
# -- they are regression coverage for the panel half phase 4 built, not evidence
# that phase 5 works. Only checks 1 and 10 can fail against the old tree, and
# the negative check expects exactly those two.
#
# What is actually new lives in sockets, files and processes. Only the live
# smoke touches those.
#
# It starts its own dev_server. A probe that expects one already running reports
# everything false on a normal run, which reads exactly like a regression (s85).
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def call(ws, expr):
    """Await one of app.js's exported lifecycle functions."""
    return ev(ws, "(async () => { const m = await import('/app.js');"
                  "  return " + expr + "; })()")


def p5(ws, expr, default=None):
    """Read from the fixture's phase 5 namespace, defaulting when absent.

    Never bare: reading window.__probe5 with no default returns None when the
    product is missing and the comparison below dies with a TypeError, so the
    negative run would crash instead of listing its FAILs (s84).
    """
    return ev(ws, "((window.__probe5||{})." + expr + ")") or default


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
    fails = []

    def check(name, got, want):
        ok = got == want
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})")
        if not ok:
            fails.append(name)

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

        # Tabs before anything is activated, for check 10. The registry's own
        # snapshot() would be the better instrument, but pluginRegistry is not
        # exported and adding an export for a probe is production surface bought
        # with test convenience. This is what the phase 2 probe uses.
        TABS = ("[...document.querySelectorAll('.sidebar-tabs button')]"
                ".map(b => b.textContent)")
        before_tabs = ev(ws, TABS) or []

        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        time.sleep(0.5)

        # 1. ctx.local. The probe drives the panel over 127.0.0.1, so a plugin
        # here is on loopback and fs/process are reachable. Read from what the
        # plugin was handed: reading location.hostname would measure the browser.
        check("1 ctx.local is true when the panel is served from loopback",
              p5(ws, "local", False), True)

        # 2. udp.listen mints the ref panel-side and its handler gets the bytes.
        ev(ws, "window.__probe5Udp()")
        time.sleep(0.6)
        check("2 udp.listen returned a panel-minted ref",
              (p5(ws, "refs", {}) or {}).get("udp"), "probe-plugin#1")
        check("2 the datagram reached the handler that opened it",
              (p5(ws, "udp", []) or [{}])[-1],
              {"host": "127.0.0.1", "port": 55555, "data": [1, 2, 3]})

        # 3. A refused call reaches the plugin as a thrown error, not a silent
        # resolve. Reported to the Log as well -- that half is phase 4's.
        ev(ws, "window.__probe5UdpBad()")
        time.sleep(0.5)
        check("3 a bad udp.send throws in the plugin",
              (p5(ws, "errors", []) or [""])[0], "bad_args")

        # 4. close unregisters the handler: nothing else arrives on that ref.
        n_before = len(p5(ws, "udp", []) or [])
        ev(ws, "window.__probe5UdpClose()")
        time.sleep(0.4)
        ev(ws, "window.__probe5Udp()")   # a second listen, new ref
        time.sleep(0.6)
        after = p5(ws, "udp", []) or []
        check("4 the closed ref is replaced by a new one",
              (p5(ws, "refs", {}) or {}).get("udp"), "probe-plugin#2")
        check("4 exactly one datagram arrived for the new listener",
              len(after) - n_before, 1)

        # 5. tcp delivers connected then data, in that order, to one handler.
        ev(ws, "window.__probe5Tcp()")
        time.sleep(0.6)
        tcp = p5(ws, "tcp", []) or []
        check("5 tcp delivered connected then data in order",
              [e.get("event") for e in tcp], ["connected", "data"])
        check("5 the tcp payload is bytes and not a string",
              tcp[1].get("data") if len(tcp) > 1 else None, [79, 75])

        # 6. fs.list is the synchronous path: the answer is in the call.
        ev(ws, "window.__probe5FsList()")
        time.sleep(0.5)
        check("6 fs.list answered in the call",
              ((p5(ws, "list", {}) or {}).get("entries") or [{}])[0].get("name"), "a.txt")

        # 7. fs.read is the asynchronous path: the call carries no data and the
        # chunks arrive on the ref, ending with eof.
        ev(ws, "window.__probe5FsRead()")
        time.sleep(0.6)
        # An opening call returns {ref, result} by design (plugin_api.js), so the
        # thing to assert is that `result` is empty: the bytes come on the ref.
        check("7 the fs.read call itself carried no data",
              (p5(ws, "readReturn", {}) or {}).get("result", "absent"), None)
        fs = p5(ws, "fs", []) or []
        check("7 the chunk arrived on the ref with its sequence",
              [fs[0].get("seq"), fs[0].get("data")] if fs else None, [0, [104, 105]])
        check("7 and the read ended with eof", fs[-1].get("eof") if fs else None, True)

        # 8. process reports its whole life on one ref.
        ev(ws, "window.__probe5Spawn()")
        time.sleep(0.6)
        proc = p5(ws, "proc", []) or []
        check("8 process reported started stdout and exited",
              [e.get("event") for e in proc], ["started", "stdout", "exited"])
        check("8 with the pid on the started event",
              proc[0].get("pid") if proc else None, 4242)

        # 9. Two refs of the same capability do not cross. Cross-PLUGIN
        # isolation is host-side and belongs to the live smoke; what the panel
        # can be asked here is that the router keys by ref.
        # Asserted as the exact ref, not as "different from the first one":
        # inequality is also true when nothing was ever minted, so the negative
        # run passed this vacuously the first time it was written (the s81 trap).
        check("9 the second listener holds its own ref",
              (p5(ws, "refs", {}) or {}).get("udp"), "probe-plugin#2")
        check("9 and no event landed on both", len(p5(ws, "udp", []) or []), n_before + 1)

        # 10. Deactivating leaves the panel exactly as it was found. Asserted as
        # equality with the list captured before activate, not as "the plugin
        # tab is gone": the second would pass if activate had never added it.
        check("10 activating did add the plugin tab",
              len(ev(ws, TABS) or []) - len(before_tabs), 1)
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        time.sleep(0.5)
        check("10 deactivate restored the sidebar exactly", ev(ws, TABS) or [], before_tabs)
        check("10 the panel is still alive",
              ev(ws, "!!document.querySelector('.transport .go')"), True)

        print("PROBE OK" if not fails else "PROBE FAILED: " + ", ".join(fails))
    finally:
        chrome.terminate()
        server.terminate()
    sys.exit(1 if fails else 0)


main()
