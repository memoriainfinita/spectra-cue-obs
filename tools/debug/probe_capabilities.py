# SPDX-License-Identifier: GPL-3.0
# Offline probe of the capability round-trip: a plugin calls the host through
# ctx.capability(), gets results back, receives asynchronous events on the ref it
# minted, and loses all of it when it is disabled.
#
# It starts its own dev_server. A probe that expects one already running reports
# everything false on a normal run, which reads exactly like a regression (s85).
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SERVER = "http://127.0.0.1:8765"   # the dev_server; :9333 is the CDP port


def call(ws, expr):
    """Await one of app.js's exported lifecycle functions."""
    return ev(ws, "(async () => { const m = await import('/app.js');"
                  "  return " + expr + "; })()")


def post(ws, body):
    """POST a command as the panel does, from inside the page."""
    return ev(ws, "(async () => { const r = await fetch('/api/cmd', {method:'POST',"
                  "  headers:{'Content-Type':'application/json',"
                  "           'X-Spectra-Token': window.SPECTRA_TOKEN},"
                  "  body: JSON.stringify(" + json.dumps(body) + ")});"
                  "  return (await r.json()).ok === true; })()")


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

        # 1. The panel mints a client id and sends it with the stream. Assert the
        # shape, not just that something is there: a default would pass too.
        cid = ev(ws, "(async () => (await import('/api.js')).CLIENT_ID)()") or ""
        check("the panel minted a 32-hex client id",
              len(cid) == 32 and all(c in "0123456789abcdef" for c in cid), True)

        # 2. The context hands the plugin a capability object.
        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        check("the plugin has ctx.capability",
              ev(ws, "((window.__probeCaps||{}).hasCapability) === true"), True)

        # 3. The listener is opened first, so its ref is the plugin's first and
        # the number below is deterministic rather than an artifact of call order.
        ev(ws, "window.__probeListen()")
        time.sleep(0.5)
        check("listen returned a panel-minted ref",
              ev(ws, "(window.__probeCaps||{}).ref || ''"), "probe-plugin#1")

        # 4. store round-trips through the host, and it really persisted: the
        # second run reads what the first wrote, not an echo of its own argument.
        ev(ws, "window.__probeRun()")
        time.sleep(0.6)
        check("store starts empty and set/get round-trips",
              ev(ws, "(window.__probeCaps || {}).store || null"), {"runs": 1})
        ev(ws, "window.__probeRun()")
        time.sleep(0.6)
        check("the store survives a second call", ev(ws, "(window.__probeCaps||{}).store||null"),
              {"runs": 2})

        # 4. obs and midi answer with the fixture's exact values.
        check("obs.enumerate returns the scenes", ev(ws, "(window.__probeCaps||{}).scenes||[]"),
              ["Fixture Main", "Fixture Interval"])
        check("midi.ports returns the ports", ev(ws, "(window.__probeCaps||{}).ports||[]"),
              ["Fixture Port", "Second Port"])

        # 5. A refused call reaches the plugin as an exception AND the Log.
        check("a bad argument throws in the plugin",
              ev(ws, "((window.__probeCaps||{}).errors||[])[0] || ''"), "bad_args")

        # 7. An asynchronous event reaches the handler registered for that ref.
        before = len(ev(ws, "((window.__probeCaps||{}).events)||[]") or [])
        post(ws, {"cmd": "_inject_midi", "port": "Fixture Port", "bytes": [144, 62, 100]})
        time.sleep(0.8)
        got = ev(ws, "((window.__probeCaps||{}).events)||[]") or []
        check("the raw MIDI event reached its handler", got[-1] if got else None,
              {"port": "Fixture Port", "bytes": [144, 62, 100]})
        check("exactly one event was delivered", len(got) - before, 1)

        # 8. An http reply comes back on its own ref, asynchronously.
        ev(ws, "window.__probeHttp()")
        time.sleep(0.8)
        check("the http reply arrived on its ref",
              (ev(ws, "((window.__probeCaps||{}).httpReplies||[])[0] || {}") or {}).get("status"),
              200)

        # 9. That flood never touches the Log. This is the reason plugin_event is
        # intercepted before the store: appendLog repaints the panel.
        rows_before = ev(ws, "document.querySelectorAll('.log-row').length") or 0
        for i in range(20):
            post(ws, {"cmd": "_inject_midi", "port": "Fixture Port", "bytes": [144, 60, i]})
        time.sleep(1.0)
        rows_after = ev(ws, "document.querySelectorAll('.log-row').length") or 0
        check("20 capability events added no Log rows", rows_after - rows_before, 0)
        check("but they did reach the plugin",
              (len(ev(ws, "((window.__probeCaps||{}).events)||[]") or []) - len(got)), 20)

        # 10. close stops that one listener.
        ev(ws, "window.__probeCloseListener()")
        time.sleep(0.4)
        n_before = len(ev(ws, "((window.__probeCaps||{}).events)||[]") or [])
        post(ws, {"cmd": "_inject_midi", "port": "Fixture Port", "bytes": [144, 61, 1]})
        time.sleep(0.6)
        check("a closed listener receives nothing",
              len(ev(ws, "((window.__probeCaps||{}).events)||[]") or []) - n_before, 0)

        # 11. Disabling the plugin takes the rest with it, host side and panel
        # side: the ledger is reverted and the host dropped its listeners.
        ev(ws, "window.__probeListen()")
        time.sleep(0.5)
        n_before = len(ev(ws, "((window.__probeCaps||{}).events)||[]") or [])
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        post(ws, {"cmd": "_inject_midi", "port": "Fixture Port", "bytes": [144, 61, 2]})
        time.sleep(0.6)
        check("a disabled plugin receives nothing",
              len(ev(ws, "((window.__probeCaps||{}).events)||[]") or []) - n_before, 0)
        check("the panel is still alive", ev(ws, "!!document.querySelector('.transport .go')"),
              True)

        print("PROBE OK" if not fails else "PROBE FAILED: " + ", ".join(fails))
    finally:
        chrome.terminate()
        server.terminate()
    sys.exit(1 if fails else 0)


main()
