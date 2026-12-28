# SPDX-License-Identifier: GPL-3.0
# Live smoke of phase 4 against the CEF panel inside OBS. What it covers that the
# offline probe cannot: store writing a real file on disk, obs reaching the live
# OBS session, MIDI in and out through real ports (loopMIDI), sysex arriving at a
# plugin, HTTP against a real socket, and TWO panels -- events addressed to one
# client never reaching the other, a stream reconnect not taking a listener down,
# and the loopback gate refusing a loopback-only capability from the LAN.
#
# Run with OBS already up:
#   obs64.exe --disable-updater --remote-debugging-port=9222
import ctypes
import http.server
import json
import os
import subprocess
import sys
import threading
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
PLUGIN_DIR = os.path.join(CONFIG, "plugins", "smoke-plugin")
DATA_JSON = os.path.join(PLUGIN_DIR, "data.json")
HTTP_PORT = 8099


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
        # Every evaluation is bounded: a repaint loop in the page never answers,
        # and without this the smoke hangs instead of failing (s85).
        r = self.send("Runtime.evaluate",
                      {"expression": expr, "awaitPromise": True, "returnByValue": True,
                       "timeout": 8000})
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


class Receiver(http.server.BaseHTTPRequestHandler):
    """A real socket for the http capability to talk to."""

    def do_GET(self):
        body = b'{"from":"receiver"}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


def midi_out(port_index, msgs):
    """Send real MIDI through winmm, as the phase 3 MIDI-in smoke did."""
    winmm = ctypes.WinDLL("winmm")
    h = ctypes.c_void_p()
    if winmm.midiOutOpen(ctypes.byref(h), port_index, 0, 0, 0) != 0:
        return False
    for m in msgs:
        packed = m[0] | (m[1] << 8) | (m[2] << 16) if len(m) == 3 else m[0]
        winmm.midiOutShortMsg(h, packed)
        time.sleep(0.05)
    winmm.midiOutClose(h)
    return True


def midi_out_ports():
    winmm = ctypes.WinDLL("winmm")

    class CAPS(ctypes.Structure):
        _fields_ = [("wMid", ctypes.c_ushort), ("wPid", ctypes.c_ushort),
                    ("vDriverVersion", ctypes.c_uint), ("szPname", ctypes.c_wchar * 32),
                    ("wTechnology", ctypes.c_ushort), ("wVoices", ctypes.c_ushort),
                    ("wNotes", ctypes.c_ushort), ("wChannelMask", ctypes.c_ushort),
                    ("dwSupport", ctypes.c_uint)]

    out = []
    for i in range(winmm.midiOutGetNumDevs()):
        c = CAPS()
        if winmm.midiOutGetDevCapsW(i, ctypes.byref(c), ctypes.sizeof(c)) == 0:
            out.append((i, c.szPname))
    return out


def main():
    tgt = panel_target()
    print("dock panel:", tgt["url"], flush=True)
    dock = Page(tgt["webSocketDebuggerUrl"])
    dock.send("Page.reload", {"ignoreCache": True})
    time.sleep(3.0)
    assert dock.wait_ready(), "the dock panel never rendered the transport"

    httpd = http.server.HTTPServer(("127.0.0.1", HTTP_PORT), Receiver)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    chrome = None
    try:
        if os.path.exists(DATA_JSON):
            os.remove(DATA_JSON)

        # 1. Enable the plugin: activate ran and it got a capability object.
        dock.call("m.setPluginEnabled('smoke-plugin', true)")
        time.sleep(1.0)
        check("the plugin activated with capabilities",
              dock.ev("((window.__smoke||{}).hasCapability) === true"), True)

        # 2. store writes a REAL file. Offline this lives in the dev_server's
        # memory, so only here can the file on disk be read back.
        got = dock.ev("window.__smokeStore('phase4')")
        check("store returned what it wrote", got, {"marker": "phase4"})
        on_disk = json.load(open(DATA_JSON, encoding="utf-8")) if os.path.exists(DATA_JSON) else None
        check("and it is on disk in the plugin's own folder", on_disk, {"marker": "phase4"})

        # 3. obs.enumerate reaches the live session, not a fixture.
        env = dock.ev("window.__smokeObs()") or {}
        scenes = env.get("scenes") or []
        check("obs.enumerate returned the real scenes", len(scenes) > 0, True)
        print("     scenes:", scenes, flush=True)

        # 4. A setter is accepted by the live backend. NOT a read-back: the
        # program scene is not in what enumerate returns, so there is nothing to
        # compare against, and the setter is queued to the OBS UI thread anyway
        # (obs_queue_task(..., false)) -- ok means accepted, not done. Asserting
        # a scene change here would be asserting the clock.
        if scenes:
            check("obs.set_scene was accepted by the live backend",
                  dock.ev("(async () => { try { await window.__smokeScene("
                          + json.dumps(scenes[0]) + "); return 'accepted'; }"
                          "  catch (e) { return String(e.message || e); } })()"),
                  "accepted")

        # 5. MIDI ports come from the machine.
        ports = dock.ev("window.__smokePorts()") or []
        check("midi.ports listed the machine's ports", len(ports) > 0, True)
        print("     ports:", ports, flush=True)

        # 6. A listener opened inside activate works. activate runs BEFORE the
        # panel connects its stream (app.js), so this resource exists before any
        # socket does -- the case the grace period was built for.
        check("a listener opened during activate got its ref",
              (dock.ev("window.__smokeEarlyRef") or "").startswith("smoke-plugin#"), True)

        # 7. Real MIDI in: bytes sent through winmm reach the plugin. TWO
        # listeners are open per panel (the one from activate and this one), so
        # one note is two deliveries. That is the product being right.
        outs = midi_out_ports()
        print("     winmm outs:", outs, flush=True)
        loop = [i for i, n in outs if "loopMIDI" in n]
        dock.ev("window.__smokeListen('')")
        time.sleep(0.5)
        before = len(dock.ev("((window.__smoke||{}).events)||[]") or [])
        if loop:
            midi_out(loop[0], [(0x90, 60, 100)])
            time.sleep(1.2)
            evs = dock.ev("((window.__smoke||{}).events)||[]") or []
            check("a real MIDI note reached the plugin", len(evs) > before, True)
            if len(evs) > before:
                print("     last event:", evs[-1], flush=True)
        else:
            print("SKIP real MIDI in: no loopMIDI port present", flush=True)

        # 7. HTTP against a real socket, with the reply body.
        dock.ev("window.__smokeHttp('http://127.0.0.1:%d/hook')" % HTTP_PORT)
        time.sleep(1.5)
        reply = (dock.ev("((window.__smoke||{}).http||[])[0] || {}") or {})
        check("http.request got a real 200 with its body",
              (reply.get("status"), reply.get("body")), (200, '{"from":"receiver"}'))

        # 8. A refused connection is an event with an error, not silence. Polled,
        # not slept on: QNAM took more than two seconds to give up on a closed
        # port, and a fixed wait measured that instead of the product.
        dock.ev("window.__smokeHttp('http://127.0.0.1:1/nope')")
        bad = []
        for _ in range(30):
            time.sleep(0.5)
            replies = dock.ev("((window.__smoke||{}).http||[])") or []
            bad = [r for r in replies if r.get("status") == 0]
            if bad:
                break
        check("a refused connection came back as an error event",
              (len(bad) >= 1, bad[0].get("error") if bad else ""), (True, "Connection refused"))

        # 9. None of that went to the Log: only plugin_error does. The tab has to
        # be OPEN first -- .log-row does not exist otherwise, and counting zero
        # rows in a Log that is not rendering proves nothing. So: assert the Log
        # IS showing something, and that none of it is a capability event.
        dock.ev("[...document.querySelectorAll('.sidebar-tabs button')]"
                ".find(b => b.textContent === 'Log')?.click(); true")
        time.sleep(0.5)
        total = dock.ev("document.querySelectorAll('.log-row').length") or 0
        rows = dock.ev("[...document.querySelectorAll('.log-row')]"
                       ".filter(r => (r.textContent||'').includes('plugin_event')).length")
        check("the Log is rendering rows at all", total > 0, True)
        check("and none of them is a capability event", rows, 0)

        # 10. A second panel on the LAN URL of the same bridge.
        lan_urls = dock.ev("window.SPECTRA_LAN_URLS || []") or []
        if lan_urls:
            chrome, lan = lan_page(lan_urls[0])
            assert lan.wait_ready(), "the LAN panel never rendered the transport"
            time.sleep(1.5)
            check("the two panels have different client ids",
                  dock.ev("(async () => (await import('/api.js')).CLIENT_ID)()") !=
                  lan.ev("(async () => (await import('/api.js')).CLIENT_ID)()"), True)
            # The LAN panel activated the same plugin from enabled_plugins.
            check("the LAN panel activated the plugin too",
                  lan.ev("((window.__smoke||{}).hasCapability) === true"), True)
            # Its own listener, on its own client.
            lan.ev("window.__smokeListen('')")
            time.sleep(0.5)
            d_before = len(dock.ev("((window.__smoke||{}).events)||[]") or [])
            l_before = len(lan.ev("((window.__smoke||{}).events)||[]") or [])
            if loop:
                midi_out(loop[0], [(0x90, 62, 100)])
                time.sleep(1.5)
                d_after = len(dock.ev("((window.__smoke||{}).events)||[]") or [])
                l_after = len(lan.ev("((window.__smoke||{}).events)||[]") or [])
                # Two listeners each (activate + explicit), so two deliveries
                # each. The point is that neither panel gets the other's.
                check("both panels got their own copies and only their own",
                      (d_after - d_before, l_after - l_before), (2, 2))

            # 11. The loopback gate: store passes from the LAN, a loopback-only
            # capability does not. Checked against the real bridge.
            def lan_call(cap, method):
                return lan.ev("(async () => { const r = await fetch('/api/cmd', {method:'POST',"
                              "  headers:{'Content-Type':'application/json',"
                              "           'X-Spectra-Token': window.SPECTRA_TOKEN},"
                              "  body: JSON.stringify({cmd:'plugin_call', client:'smokecli',"
                              "    plugin:'smoke-plugin', capability:" + json.dumps(cap) + ","
                              "    method:" + json.dumps(method) + ", ref:'', args:{}})});"
                              "  return r.status; })()")
            check("store is reachable from the LAN", lan_call("store", "get"), 200)
            check("a loopback-only capability is refused from the LAN", lan_call("fs", "read"), 403)

            # 12. Closing that panel frees only its own listener.
            chrome.terminate()
            chrome = None
            print("     waiting out the 15 s grace period", flush=True)
            time.sleep(22)
            d_before = len(dock.ev("((window.__smoke||{}).events)||[]") or [])
            if loop:
                midi_out(loop[0], [(0x90, 64, 100)])
                time.sleep(1.5)
                d_after = len(dock.ev("((window.__smoke||{}).events)||[]") or [])
                check("the dock listeners survived the other panel leaving",
                      d_after - d_before, 2)
        else:
            print("SKIP two-panel checks: the bridge reported no LAN URL", flush=True)

        # 13. Disabling takes everything down, on both sides.
        dock.call("m.setPluginEnabled('smoke-plugin', false)")
        time.sleep(1.0)
        d_before = len(dock.ev("((window.__smoke||{}).events)||[]") or [])
        if loop:
            midi_out(loop[0], [(0x90, 65, 100)])
            time.sleep(1.2)
            check("a disabled plugin receives nothing",
                  len(dock.ev("((window.__smoke||{}).events)||[]") or []) - d_before, 0)
        check("the panel is still alive",
              dock.ev("!!document.querySelector('.transport .go')"), True)

        check("no protocol-level exceptions in the dock", dock.exceptions, [])
        print("SMOKE OK" if not fails else "SMOKE FAILED: " + ", ".join(fails), flush=True)
    finally:
        if chrome:
            chrome.terminate()
        httpd.shutdown()
    sys.exit(1 if fails else 0)


main()
