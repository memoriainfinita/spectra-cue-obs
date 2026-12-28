# SPDX-License-Identifier: GPL-3.0
# Offline probe of the phase 6 panel surface: ctx.declareTrigger,
# ctx.declareFeedback, ctx.undeclare and the ctx.store sugar, against the
# dev_server fake.
#
# What this can and cannot prove, said up front. These checks measure the panel
# half: that the four methods exist on ctx, build the right envelope, reach the
# capability by name, index by (plugin, id), refuse the bodies they should, and
# -- the one that matters -- that the panel-side ledger does NOT own them. They
# do NOT measure declare_capability.cpp, dispatch_trigger or FeedbackDriver:
# those are host tests, and nothing here sends a MIDI note. That is the live
# smoke.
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


def p6(ws, expr, default=None):
    """Read the fixture's phase 6 namespace, never bare: a missing product must
    list FAILs rather than die on a TypeError (s84)."""
    return ev(ws, "((window.__probe6||{})." + expr + ")") or default


def declared(ws):
    """What the host kept. Asserting the table's content, not that a call
    answered ok -- a capability that accepted everything and stored nothing
    would pass the second and fail the first."""
    return ev(ws, "(async () => { const r = await fetch('/api/cmd', {method:'POST',"
                  "  headers:{'content-type':'application/json'},"
                  "  body: JSON.stringify({cmd:'_declarations'})});"
                  "  return (await r.json()).result; })()") or []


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

        # 1. The methods are on the context at all. Product state: with no phase
        # 6 in plugin_api.js this is false, and the probe says so rather than
        # passing on a global the fixture itself defined (s86).
        check("1 ctx carries the declare methods", p6(ws, "hasDeclare", False), True)

        # 2. A declaration reaches the host and is stored under (plugin, id).
        ev(ws, "window.__probe6Declare()")
        time.sleep(0.4)
        rows = declared(ws)
        check("2 the declaration reached the host",
              [(r["plugin"], r["id"], r["kind"]) for r in rows],
              [("probe-plugin", "go-on-60", "trigger")])
        check("2 it carries the source the plugin gave",
              (rows[0]["source"] if rows else {}).get("number"), 60)

        # 3. The same id twice overwrites. Two panels running one plugin both
        # call activate, and dispatch applies every binding that matches, so
        # appending would be two GOs per note.
        ev(ws, "window.__probe6Redeclare()")
        time.sleep(0.4)
        rows = declared(ws)
        check("3 redeclaring the same id leaves one row", len(rows), 1)
        check("3 and it is the newer one",
              (rows[0]["source"] if rows else {}).get("number"), 72)

        # 4. A body the host cannot run is refused, by its exact name, and
        # changes nothing.
        ev(ws, "window.__probe6DeclareBad()")
        time.sleep(0.4)
        check("4 an unknown source kind throws bad_args in the plugin",
              (p6(ws, "errors", []) or [""])[0], "bad_args")
        check("4 and the table is untouched", len(declared(ws)), 1)

        # 5. Feedback lands with its port name -- not a destination id, which is
        # the whole reason it is a separate struct in the host.
        ev(ws, "window.__probe6Feedback()")
        time.sleep(0.4)
        rows = [r for r in declared(ws) if r["kind"] == "feedback"]
        check("5 the feedback declaration carries a port name",
              (rows[0] if rows else {}).get("port"), "Fixture Port")

        # 6. undeclare removes one, and says not_found for one that is not there.
        ev(ws, "window.__probe6Undeclare('pause-lamp')")
        time.sleep(0.4)
        check("6 undeclare removed it",
              [r["id"] for r in declared(ws)], ["go-on-60"])
        ev(ws, "window.__probe6Undeclare('pause-lamp')")
        time.sleep(0.4)
        check("6 undeclaring it again is not_found",
              (p6(ws, "errors", []) or [""])[-1], "not_found")

        # 7. ctx.store round-trips through the sugar rather than through
        # ctx.capability('store'), which is the point of adding it.
        ev(ws, "window.__probe6Store()")
        time.sleep(0.4)
        check("7 ctx.store.set then get round-trips", p6(ws, "store", {}), {"seen": 7})

        # 8. The budget is refused, by name, and the refusal is what stops it.
        ev(ws, "window.__probe6Flood()")
        time.sleep(1.5)
        check("8 past the cap the plugin is told too_large",
              (p6(ws, "errors", []) or [""])[-1], "too_large")
        check("8 and the table stopped at the cap", len(declared(ws)), 64)

        # 9. THE CHECK OF THIS PHASE, and it is two opposite ones, because
        # "deactivating" means two different things.
        #
        # First: the declaration must survive the panel itself going away. This
        # reloads the page, which ends that panel's session outright -- a
        # stronger form of the claim than dropping an instance in place, and the
        # only route that exists without inventing an export purely for the
        # probe. A trigger that died when the dock was closed would be
        # useless for its only job.
        before = len(declared(ws))
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(2.0)
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.transport .go')"):
                break
            time.sleep(0.2)
        # Paired with "there were any", or this compares 0 to 0 against a tree
        # with no phase 6 in it and reports the headline of the whole phase as
        # passing on nothing (s88).
        check("9 the declarations outlived the panel",
              (before > 0, len(declared(ws))), (True, before))

        # And the fresh instance re-declaring must not double anything: the
        # index is (plugin, id), which is what keeps two open panels from firing
        # one note twice.
        ev(ws, "window.__probe6Declare()")
        time.sleep(0.4)
        check("9 the new instance re-declaring adds no duplicate",
              (before > 0, len(declared(ws))), (True, before))

        # Second, and opposite: the bridge command must CLEAR them, because it
        # reaches caps_.release("", id) and the enabled list belongs to the
        # machine. One check phrased to cover both would have passed against
        # broken code down one route and failed against correct code down the
        # other.
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        time.sleep(0.6)
        check("9 disabling the plugin clears them",
              (before > 0, len(declared(ws))), (True, 0))

        # 10. A manifest naming a capability this build lacks is listed, and
        # listed with the name, so whoever installed it can act on it.
        bad = ev(ws, "(async () => { const r = await fetch('/api/plugins',"
                     "  {headers:{'x-spectra-token': window.SPECTRA_TOKEN||''}});"
                     "  const l = await r.json();"
                     "  return (l.find(p => p.id === 'wants-laser') || null); })()")
        check("10 a plugin wanting an absent capability is not loadable",
              (bad or {}).get("loadable"), False)
        check("10 and the reason names it",
              "laser" in ((bad or {}).get("error") or ""), True)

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
