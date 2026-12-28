# SPDX-License-Identifier: GPL-3.0
# Offline probe of the serial capability's panel round-trip, against the
# dev_server fake.
#
# What this can and cannot prove, said up front. ctx.capability(name) is a
# generic Proxy: it forwards any name and any method. So these checks measure
# that the envelope, the panel-minted ref, the handler routing and the error
# path all work for "serial" -- they do NOT measure serial_capability.cpp, which
# the host tests cover, and nothing here touches a COM port. That is the
# deferred live smoke.
#
# It starts its own dev_server: a probe that expects one already running reports
# everything false, which reads exactly like a regression (s85).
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


def ps(ws, expr, default=None):
    """Read the fixture's serial namespace, never bare: a missing product must
    list FAILs rather than die on a TypeError (s84)."""
    return ev(ws, "((window.__probeSerial||{})." + expr + ")") or default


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

        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        time.sleep(0.5)

        # 1. list comes back through the envelope with both fields.
        ev(ws, "window.__probeSerialList()")
        time.sleep(0.4)
        check("1 serial.list returns ports with a path and a name",
              (ps(ws, "ports", {}) or {}).get("ports"),
              [{"path": "COM3", "name": "Fake port (COM3)"}])

        # 2. open mints a ref panel-side and the events land on that handler.
        ev(ws, "window.__probeSerialOpen()")
        time.sleep(0.6)
        check("2 serial.open returned a panel-minted ref",
              (ps(ws, "refs", {}) or {}).get("serial"), "probe-plugin#1")
        check("2 the open event reached the handler that opened it",
              (ps(ws, "events", []) or [{}])[0], {"event": "open"})
        check("2 the bytes reached the same handler",
              (ps(ws, "events", []) or [{}])[-1],
              {"event": "data", "data": [79, 75, 13]})

        # 3. A refused open reaches the plugin as a thrown error, not a silent
        # resolve. Asserting the exact word, not merely that something threw.
        ev(ws, "window.__probeSerialBad()")
        time.sleep(0.5)
        check("3 a non-COM path throws bad_args in the plugin",
              (ps(ws, "errors", []) or [""])[0], "bad_args")

        # 4. close unregisters the handler: a second open gets a fresh ref, and
        # asserting the exact ref rather than "different from the first" is what
        # stops the check passing when no ref was minted at all (s88).
        #
        # #3 and not #2: the panel mints a ref per invoke, so the open that
        # check 3 had refused spent one too. Measured, not assumed -- the first
        # run of this probe expected #2 and said so.
        n_before = len(ps(ws, "events", []) or [])
        ev(ws, "window.__probeSerialClose()")
        time.sleep(0.4)
        ev(ws, "window.__probeSerialOpen()")
        time.sleep(0.6)
        check("4 the second open minted the next ref exactly",
              (ps(ws, "refs", {}) or {}).get("serial"), "probe-plugin#3")
        check("4 events kept arriving after the reopen",
              len(ps(ws, "events", []) or []) > n_before, True)

        # 5. A deactivated plugin cannot keep using the capability. Asserting the
        # exact message, not merely that something threw: deactivate() does NOT
        # delete these window hooks (the fixture only counts the call), so
        # checking that they vanished would measure the fixture and fail for the
        # wrong reason.
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        time.sleep(0.5)
        ev(ws, "window.__probeSerialOpen()")
        time.sleep(0.4)
        check("5 a deactivated plugin is refused by its own context",
              (ps(ws, "errors", []) or [""])[-1],
              "capability called after deactivate")

    finally:
        for p in (chrome, server):
            try:
                p.terminate()
            except Exception:
                pass
    print("\nPASS" if not fails else "\nFAILED: " + ", ".join(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
