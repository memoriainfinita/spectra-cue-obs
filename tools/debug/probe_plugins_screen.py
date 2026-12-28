# SPDX-License-Identifier: GPL-3.0
# Offline probe of phase 3: the plugins screen, the three UI slots a plugin can
# contribute to, the boundary around a view that throws, safe mode, and the
# reconciliation driven by plugins_changed.
#
# The lifecycle is driven through app.js's exports, like the phase 2 probe:
# import('/app.js') hands back the instance index.html already loaded, so this
# drives the real panel rather than a second copy.
import json
import os
import subprocess
import sys
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SERVER = URL.rstrip("/")   # the dev server; PORT is the CDP one, not this


def call(ws, expr):
    """Await one of app.js's exported lifecycle functions."""
    return ev(ws, "(async () => { const m = await import('/app.js');"
                  "  return " + expr + "; })()")


def post_cmd(cmd):
    """A command from OUTSIDE the page: this is what a second panel looks like.
    Issuing it with fetch() from the page would still be this same client."""
    req = urllib.request.Request(
        SERVER + "/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json", "X-Spectra-Token": "devtoken"})
    return json.loads(urllib.request.urlopen(req, timeout=5).read().decode())


def open_settings(ws, section):
    """Open the dialog and click a section by its navigation label."""
    call(ws, "1")   # ensure the module is loaded before touching the DOM
    ev(ws, "(() => { const b = [...document.querySelectorAll('button')]"
           "  .find(x => x.textContent.trim() === 'Settings');"
           "  if (b) b.click(); return true; })()")
    time.sleep(0.3)
    return ev(ws, "(() => { const b = [...document.querySelectorAll('.set-nav-item')]"
                  "  .find(x => x.textContent.trim() === " + json.dumps(section) + ");"
                  "  if (!b) return false; b.click(); return true; })()")


def close_settings(ws):
    ev(ws, "(() => { const b = [...document.querySelectorAll('.modal-buttons button')]"
           "  .find(x => x.textContent.trim() === 'Close'); if (b) b.click(); return true; })()")
    time.sleep(0.2)


def tab_titles(ws, row):
    return ev(ws, "[...document.querySelectorAll('" + row + " button')]"
                  ".map(b => b.getAttribute('title') || b.textContent)")


def click_tab(ws, row, title):
    # Plugin tabs carry a title (their label can be too long to fit); the three
    # fixed ones do not, so matching on title alone silently never clicks them.
    return ev(ws, "(() => { const b = [...document.querySelectorAll('" + row + " button')]"
                  "  .find(x => (x.getAttribute('title') || x.textContent.trim())"
                  "             === " + json.dumps(title) + ");"
                  "  if (!b) return false; b.click(); return true; })()")


def text_of(ws, sel):
    return ev(ws, "(document.querySelector(" + json.dumps(sel) + ") || {}).textContent || ''")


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

        # 1. The screen exists and lists what is installed.
        check("the plugins section is in the dialog", open_settings(ws, "Plugins"), True)
        check("every installed plugin is listed",
              ev(ws, "document.querySelectorAll('.plug-row').length"), 5)

        # 2. The ones that do not load are listed WITH the reason.
        check("the broken ones say why",
              ev(ws, "(() => { const r = [...document.querySelectorAll('.plug-row.broken')]"
                     "  .map(x => (x.querySelector('.plug-error')||{}).textContent || '');"
                     "  return r.join('|'); })()"),
              "Does not load: needs a capability this build does not have: laser"
              "|Does not load: manifest.json is not valid JSON")

        # 3. The switch activates.
        ev(ws, "(() => { const r = [...document.querySelectorAll('.plug-row')]"
               "  .find(x => x.textContent.includes('Probe plugin'));"
               "  r.querySelector('.plug-actions button').click(); return true; })()")
        time.sleep(0.8)
        check("the switch ran activate", ev(ws, "window.__probeActivations || 0"), 1)

        # 4/5. The three slots fill, and they paint. Asserting the exact text,
        # not the mere presence of a node: "X exists" can pass for reasons that
        # have nothing to do with the code under test.
        check("its settings section is in the navigation",
              ev(ws, "[...document.querySelectorAll('.set-nav-item')]"
                     ".map(b => b.textContent.trim()).includes('Setup')"), True)
        ev(ws, "(() => { const b = [...document.querySelectorAll('.set-nav-item')]"
               "  .find(x => x.textContent.trim() === 'Setup'); b.click(); return true; })()")
        time.sleep(0.3)
        check("its settings view paints", text_of(ws, ".probe-settings-view"),
              "probe settings view")
        close_settings(ws)

        check("its sidebar tab is there", "Monitor" in tab_titles(ws, ".sidebar-tabs"), True)
        click_tab(ws, ".sidebar-tabs", "Monitor")
        time.sleep(0.3)
        check("its sidebar view paints", text_of(ws, ".probe-sidebar-view"), "probe sidebar view")

        check("its bottom tab is there", "Meter" in tab_titles(ws, ".bottom-tabs"), True)
        click_tab(ws, ".bottom-tabs", "Meter")
        time.sleep(0.3)
        check("its bottom view paints", text_of(ws, ".probe-bottom-view"), "probe bottom view")

        # 6. A view that throws does not take the panel with it. Both paths:
        # throwing when render is called, and returning a tree that throws.
        call(ws, "m.setPluginEnabled('bad-view-plugin', true)")
        click_tab(ws, ".sidebar-tabs", "Direct throw")
        time.sleep(0.3)
        check("the direct throw is caught", text_of(ws, ".plugin-failed-why"), "render exploded")
        check("the panel is still alive", ev(ws, "document.querySelectorAll('tr.cue').length > 0"), True)

        click_tab(ws, ".bottom-tabs", "Child throw")
        time.sleep(0.4)
        check("the child throw is caught too",
              ev(ws, "[...document.querySelectorAll('.plugin-failed-why')]"
                     ".map(e => e.textContent).includes('mount exploded')"), True)
        check("the panel is still alive after both",
              ev(ws, "document.querySelectorAll('tr.cue').length > 0"), True)

        # 7. And it left a trace with the plugin named.
        click_tab(ws, ".sidebar-tabs", "Log")
        time.sleep(0.3)
        check("the render failure is logged",
              ev(ws, "[...document.querySelectorAll('.log-row.error .log-what')]"
                     ".some(e => e.textContent.startsWith('bad-view-plugin: '))"), True)

        # 8. Disabling empties the three slots and the open tab falls back.
        click_tab(ws, ".sidebar-tabs", "Monitor")
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        time.sleep(0.5)
        check("the sidebar tab is gone", "Monitor" in tab_titles(ws, ".sidebar-tabs"), False)
        check("the bottom tab is gone", "Meter" in tab_titles(ws, ".bottom-tabs"), False)
        check("the sidebar fell back to the lists, not to an empty body",
              ev(ws, "!!document.querySelector('.sidebar-body')"), True)
        check("its settings section is gone", open_settings(ws, "Setup"), False)
        close_settings(ws)

        # 9. A lifecycle command from another client reconciles this panel on
        # its own, with nobody calling app.js.
        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        time.sleep(0.5)
        before = ev(ws, "window.__probeDeactivations || 0")
        post_cmd({"cmd": "disable_plugin", "id": "probe-plugin"})
        time.sleep(1.2)
        check("the panel deactivated on its own",
              (ev(ws, "window.__probeDeactivations") or 0) - before, 1)
        check("and its tab went with it", "Monitor" in tab_titles(ws, ".sidebar-tabs"), False)

        # 10. Safe mode: enabled, yet nothing starts, and the switch still works.
        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        time.sleep(0.5)
        send(ws, "Page.navigate", {"url": URL + "?safe=1"})
        time.sleep(2.0)
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                break
            time.sleep(0.2)
        check("safe mode started nothing", ev(ws, "window.__probeActivations || 0"), 0)
        open_settings(ws, "Plugins")
        check("and says so", text_of(ws, ".plugins-safe").startswith("Safe mode:"), True)
        # Turning the offender OFF is what safe mode is for, so the switch has to
        # follow what is enabled: nothing is running here to follow.
        switch = ("[...document.querySelectorAll('.plug-row')]"
                  ".find(x => x.textContent.includes('Probe plugin'))"
                  ".querySelector('.plug-actions button')")
        check("the switch offers to turn it off", ev(ws, switch + ".textContent.trim()"), "Disable")
        check("and is usable, which is the point", ev(ws, switch + ".disabled"), False)
        ev(ws, switch + ".click()")
        time.sleep(0.5)
        check("clicking it disabled the plugin",
              [p["enabled"] for p in json.loads(urllib.request.urlopen(
                  SERVER + "/api/plugins", timeout=5).read().decode())
               if p["id"] == "probe-plugin"], [False])
        check("and the switch now offers to turn it on",
              ev(ws, switch + ".textContent.trim()"), "Enable")

        print("PROBE OK" if not fails else "PROBE FAILED: " + ", ".join(fails))
    finally:
        chrome.terminate()
        server.terminate()
    sys.exit(1 if fails else 0)


main()
