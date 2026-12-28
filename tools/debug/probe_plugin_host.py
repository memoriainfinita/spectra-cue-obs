# SPDX-License-Identifier: GPL-3.0
# Offline probe of the panel's plugin host: enabling a plugin runs activate and
# its registered interval, disabling reverts both, a plugin that throws is a log
# row and not a dead panel, and reloading re-imports instead of duplicating.
#
# The lifecycle is driven through app.js's exports. app.js is loaded as a module
# by index.html, so import('/app.js') hands back the instance already running --
# this drives the real panel, not a second copy.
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
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"

        # 1. Nothing is enabled at boot, so nothing activated.
        check("no plugin active at boot", ev(ws, "window.__probeActivations || 0"), 0)

        # 2. Enabling one runs activate: its notice is on screen and its interval
        # ticks. "ran ONCE" is also the guard on the lifecycle being serialized
        # per plugin: the enable command comes back as plugins_changed, so the
        # panel's own call and the reconciliation reach activate together, and
        # the "already running" check sits before an await. Verified in s85 by
        # removing the serialization: this is the check that turns red. An
        # explicit concurrency check was tried and dropped -- it passed with and
        # without the fix, which is worse than no check.
        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        check("activate ran once", ev(ws, "window.__probeActivations || 0"), 1)
        check("its notice is showing",
              ev(ws, "(document.querySelector('.notice .notice-text')||{}).textContent || ''"),
              "probe plugin active")
        time.sleep(0.4)
        check("its interval is running", (ev(ws, "window.__probeTicks") or 0) > 0, True)

        # 3. Its event handler sees the SSE stream.
        time.sleep(1.0)
        check("it receives events", ev(ws, "window.__probeLastEvent || ''"), "cue_progress")

        # 4. Disabling reverts everything: deactivate ran and the interval is cleared.
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        check("deactivate ran", ev(ws, "window.__probeDeactivations || 0"), 1)
        frozen = ev(ws, "window.__probeTicks || 0")
        time.sleep(0.6)
        check("the registered interval is cleared", ev(ws, "window.__probeTicks || 0"), frozen)

        # 5. A plugin that throws in activate is a log row, not a dead panel.
        call(ws, "m.setPluginEnabled('broken-plugin', true)")
        check("the panel survived it", ev(ws, "!!document.querySelector('.cuelist')"), True)
        ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
               ".find(b => b.textContent === 'Log').click(); true")
        time.sleep(0.4)
        check("the failure is logged as an error, with the plugin named",
              ev(ws, "(() => { const r = document.querySelector('.log-row.error');"
                     "  return r ? r.querySelector('.log-what').textContent : ''; })()"),
              "broken-plugin: activate failed: boom")

        # 6. Reload re-imports with a fresh URL: activate ran a second time.
        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        call(ws, "m.reloadPlugin('probe-plugin')")
        check("reload activated it again", ev(ws, "window.__probeActivations || 0"), 3)
        check("reload deactivated the old instance first",
              ev(ws, "window.__probeDeactivations || 0"), 2)

        print("PROBE OK" if not fails else "PROBE FAILED: " + ", ".join(fails))
    finally:
        chrome.terminate()
        server.terminate()
    sys.exit(1 if fails else 0)


main()
