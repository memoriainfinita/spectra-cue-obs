# SPDX-License-Identifier: GPL-3.0
# Live smoke of phase 3 against the CEF panel inside OBS. What it covers that
# the offline probe cannot: the real bridge emitting plugins_changed, the CEF
# cache on hot reload, reactivation from enabled_plugins on a panel reload, and
# a SECOND panel -- a browser on the LAN URL -- reacting to a lifecycle command
# issued from the dock and refusing to offer the switch from anywhere else.
#
# Run with OBS already up:
#   obs64.exe --disable-updater --remote-debugging-port=9222
import json
import os
import subprocess
import sys
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json"
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
CHROME_PORT = 9334
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile_lan")
# A portable OBS keeps plugin_config inside its own folder, not under APPDATA.
CONFIG = os.environ.get("SPECTRA_PLUGIN_CONFIG") or os.path.join(
    os.environ["APPDATA"], "obs-studio", "plugin_config", "spectra-cue-obs")
INSTALLED = os.path.join(CONFIG, "plugins", "probe-plugin", "main.mjs")


class Page:
    """One CDP page connection. suppress_origin: CEF 127 rejects the handshake."""

    def __init__(self, url):
        self.ws = websocket.create_connection(url, max_size=None, suppress_origin=True)
        self.i = 0
        self.exceptions = []
        self.send("Runtime.enable")
        self.send("Page.enable")

    def send(self, method, params=None):
        self.i += 1
        mid = self.i
        self.ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("method") == "Runtime.exceptionThrown":
                det = m["params"].get("exceptionDetails", {})
                self.exceptions.append(det.get("exception", {}).get("description")
                                       or det.get("text"))
                continue
            if m.get("id") == mid:
                return m.get("result", {})

    def ev(self, expr):
        r = self.send("Runtime.evaluate",
                      {"expression": expr, "awaitPromise": True, "returnByValue": True})
        if "exceptionDetails" in r:
            return {"__exc": r["exceptionDetails"].get("text")}
        return r.get("result", {}).get("value")

    def call(self, expr):
        return self.ev("(async () => { const m = await import('/app.js');"
                       "  return " + expr + "; })()")

    def wait_ready(self, tries=60):
        # The transport, not a cue row: a real install may have an empty show
        # open, and then waiting for tr.cue waits forever on a healthy panel.
        for _ in range(tries):
            if self.ev("!!document.querySelector('.transport .go')"):
                return True
            time.sleep(0.3)
        return False

    def tabs(self, row):
        return self.ev("[...document.querySelectorAll('" + row + " button')]"
                       ".map(b => b.getAttribute('title') || b.textContent.trim())") or []

    def has_tab(self, row, title, want, timeout=6.0):
        # Polled, not read once: on the LAN panel a single read right after
        # wait_ready failed every run, and passed with 4 s of wait (s138).
        deadline = time.monotonic() + timeout
        while True:
            got = title in self.tabs(row)
            if got == want or time.monotonic() >= deadline:
                return got
            time.sleep(0.3)

    def click_tab(self, row, title):
        return self.ev("(() => { const b = [...document.querySelectorAll('" + row + " button')]"
                       "  .find(x => (x.getAttribute('title') || x.textContent.trim())"
                       "             === " + json.dumps(title) + ");"
                       "  if (!b) return false; b.click(); return true; })()")

    def open_settings(self, section):
        self.ev("(() => { const b = [...document.querySelectorAll('button')]"
                "  .find(x => x.textContent.trim().toLowerCase() === 'settings');"
                "  if (b) b.click(); return true; })()")
        time.sleep(0.4)
        return self.ev("(() => { const b = [...document.querySelectorAll('.set-nav-item')]"
                       "  .find(x => x.textContent.trim() === " + json.dumps(section) + ");"
                       "  if (!b) return false; b.click(); return true; })()")


fails = []


def check(name, got, want):
    ok = got == want
    print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})", flush=True)
    if not ok:
        fails.append(name)


def panel_target():
    for t in json.load(urllib.request.urlopen(CDP, timeout=3)):
        if t.get("type") == "page" and (t.get("title") == "Spectra"
                                        or t.get("url", "").startswith("http://127.0.0.1:44")):
            return t
    raise SystemExit("no Spectra panel target; is the dock open?")


def lan_page(lan_url):
    """A second, real panel: a browser on the LAN URL of the same bridge."""
    proc = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={CHROME_PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        lan_url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(40):
        try:
            d = json.load(urllib.request.urlopen(f"http://127.0.0.1:{CHROME_PORT}/json", timeout=2))
            for t in d:
                if t.get("type") == "page" and t.get("url", "").startswith("http"):
                    return proc, Page(t["webSocketDebuggerUrl"])
        except Exception:
            time.sleep(0.5)
    proc.terminate()
    raise SystemExit("the LAN panel never came up")


def main():
    tgt = panel_target()
    print("dock panel:", tgt["url"], flush=True)
    dock = Page(tgt["webSocketDebuggerUrl"])
    dock.send("Page.reload", {"ignoreCache": True})
    time.sleep(3.0)
    assert dock.wait_ready(), "the dock panel never rendered a cue row"
    original = open(INSTALLED, encoding="utf-8").read()
    chrome = None
    try:
        # 1. The host really scanned the module folder.
        check("both installed plugins are listed",
              dock.ev("(async () => { const r = await fetch('/api/plugins',"
                      "  {headers:{'X-Spectra-Token': window.SPECTRA_TOKEN}});"
                      "  return (await r.json()).map(e => e.id).sort().join(','); })()"),
              "bad-view-plugin,probe-plugin")

        # 2. Enabling from the dock fills the three slots.
        dock.call("m.setPluginEnabled('probe-plugin', true)")
        time.sleep(1.0)
        check("sidebar tab appeared", "Monitor" in dock.tabs(".sidebar-tabs"), True)
        check("bottom tab appeared", "Meter" in dock.tabs(".bottom-tabs"), True)
        dock.click_tab(".sidebar-tabs", "Monitor")
        time.sleep(0.4)
        check("its sidebar view paints",
              dock.ev("(document.querySelector('.probe-sidebar-view')||{}).textContent || ''"),
              "probe sidebar view")

        # 3. And the host persisted it.
        check("the host persisted it",
              dock.ev("(async () => { const r = await fetch('/api/plugins',"
                      "  {headers:{'X-Spectra-Token': window.SPECTRA_TOKEN}});"
                      "  const j = await r.json();"
                      "  return j.filter(e => e.enabled).map(e => e.id).join(','); })()"),
              "probe-plugin")

        # 4. Hot reload against the CEF cache: edit the INSTALLED file and reload.
        # http_response sends no cache headers, so this is the trap from s33.
        open(INSTALLED, "w", encoding="utf-8").write(
            original.replace("probe sidebar view", "reloaded sidebar view"))
        dock.call("m.reloadPlugin('probe-plugin')")
        time.sleep(1.2)
        dock.click_tab(".sidebar-tabs", "Monitor")
        time.sleep(0.4)
        check("hot reload beat the CEF cache",
              dock.ev("(document.querySelector('.probe-sidebar-view')||{}).textContent || ''"),
              "reloaded sidebar view")

        # 5. A panel reload activates it again from enabled_plugins, with nobody
        # pressing anything. Offline this is invisible: the dev server resets.
        dock.send("Page.reload", {"ignoreCache": True})
        time.sleep(3.0)
        assert dock.wait_ready(), "the dock panel did not come back"
        check("it came back on its own after a reload",
              "Monitor" in dock.tabs(".sidebar-tabs"), True)

        # 6. A SECOND panel, on the LAN URL of the same bridge.
        lan_urls = dock.ev("window.SPECTRA_LAN_URLS || []")
        check("the bridge advertises a LAN url", bool(lan_urls), True)
        if not lan_urls:
            return
        chrome, lan = lan_page(lan_urls[0])
        assert lan.wait_ready(), "the LAN panel never rendered a cue row"
        check("the second panel sees the plugin too",
              lan.has_tab(".sidebar-tabs", "Monitor", True), True)

        # 7. Off loopback the switch is visibly off, not silently 403.
        check("the plugins screen opens on the LAN panel", lan.open_settings("Plugins"), True)
        check("its switch is disabled",
              lan.ev("(() => { const r = [...document.querySelectorAll('.plug-row')]"
                     "  .find(x => x.textContent.includes('Probe plugin'));"
                     "  return r ? r.querySelector('.plug-actions button').disabled : null; })()"),
              True)
        check("and it says why",
              lan.ev("[...document.querySelectorAll('.net-hint')]"
                     ".some(e => e.textContent.includes('inside OBS'))"), True)
        lan.ev("(() => { const b = [...document.querySelectorAll('.modal-buttons button')]"
               "  .find(x => x.textContent.trim() === 'Close'); if (b) b.click(); return true; })()")

        # 8. Disabling from the dock reaches the other panel with nobody asking.
        dock.call("m.setPluginEnabled('probe-plugin', false)")
        time.sleep(2.0)
        check("the dock dropped it", "Monitor" in dock.tabs(".sidebar-tabs"), False)
        check("and so did the second panel, on its own",
              lan.has_tab(".sidebar-tabs", "Monitor", False), False)

        print("\ndock exceptions:", dock.exceptions, flush=True)
        print("lan exceptions:", lan.exceptions, flush=True)
        check("no protocol-level exceptions", dock.exceptions + lan.exceptions, [])
    finally:
        open(INSTALLED, "w", encoding="utf-8").write(original)
        if chrome:
            chrome.terminate()
    print("SMOKE OK" if not fails else "SMOKE FAILED: " + ", ".join(fails), flush=True)
    sys.exit(1 if fails else 0)


main()
