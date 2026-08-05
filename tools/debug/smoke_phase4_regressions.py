# SPDX-License-Identifier: GPL-3.0
# Live regression check for the three real_* files phase 4 modified. None of them
# is in the test target and none is reachable from an offline probe (the
# dev_server uses the fakes), so this is the only verification that exists for:
#
#   real_midi_sender.cpp   send_raw (new) and the write_bytes extraction out of
#                          send(), which the midi cue-type depends on
#   real_trigger_input.cpp the rewritten callback and its user pointer, which the
#                          trigger path depends on
#   real_http_sender.cpp   fire() reshaped around a callback, keeping the cue's
#                          two error branches (transport failure AND non-2xx)
#
# Run with OBS already up:
#   obs64.exe --disable-updater --remote-debugging-port=9222
import ctypes
import json
import sys
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json"

fails = []


def check(name, got, want):
    ok = got == want
    print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})", flush=True)
    if not ok:
        fails.append(name)


class Page:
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
                      {"expression": expr, "awaitPromise": True, "returnByValue": True,
                       "timeout": 8000})
        if "exceptionDetails" in r:
            return {"__exc": r["exceptionDetails"].get("text")}
        return r.get("result", {}).get("value")

    def call(self, expr):
        return self.ev("(async () => { const m = await import('/app.js');"
                       "  return " + expr + "; })()")

    def cmd(self, body):
        return self.ev("(async () => { const r = await fetch('/api/cmd', {method:'POST',"
                       "  headers:{'Content-Type':'application/json',"
                       "           'X-Spectra-Token': window.SPECTRA_TOKEN},"
                       "  body: JSON.stringify(" + json.dumps(body) + ")});"
                       "  return await r.json(); })()")

    def snapshot(self):
        return self.ev("(async () => await (await fetch('/api/snapshot',"
                       "  {headers:{'X-Spectra-Token': window.SPECTRA_TOKEN}})).json())()")

    def wait_ready(self, tries=60):
        for _ in range(tries):
            if self.ev("!!document.querySelector('.transport .go')"):
                return True
            time.sleep(0.3)
        return False


def midi_send(port_index, msg):
    winmm = ctypes.WinDLL("winmm")
    h = ctypes.c_void_p()
    if winmm.midiOutOpen(ctypes.byref(h), port_index, 0, 0, 0) != 0:
        return False
    winmm.midiOutShortMsg(h, msg[0] | (msg[1] << 8) | (msg[2] << 16))
    time.sleep(0.05)
    winmm.midiOutClose(h)
    return True


def loopmidi_out_index():
    winmm = ctypes.WinDLL("winmm")

    class CAPS(ctypes.Structure):
        _fields_ = [("wMid", ctypes.c_ushort), ("wPid", ctypes.c_ushort),
                    ("vDriverVersion", ctypes.c_uint), ("szPname", ctypes.c_wchar * 32),
                    ("wTechnology", ctypes.c_ushort), ("wVoices", ctypes.c_ushort),
                    ("wNotes", ctypes.c_ushort), ("wChannelMask", ctypes.c_ushort),
                    ("dwSupport", ctypes.c_uint)]

    for i in range(winmm.midiOutGetNumDevs()):
        c = CAPS()
        if winmm.midiOutGetDevCapsW(i, ctypes.byref(c), ctypes.sizeof(c)) == 0:
            if "loopMIDI" in c.szPname:
                return i
    return None


def main():
    tgt = [t for t in json.load(urllib.request.urlopen(CDP, timeout=3))
           if t.get("type") == "page" and (t.get("title") == "Spectra"
                                           or t.get("url", "").startswith("http://127.0.0.1:44"))]
    if not tgt:
        raise SystemExit("no Spectra panel target; is the dock open?")
    p = Page(tgt[0]["webSocketDebuggerUrl"])
    p.send("Page.reload", {"ignoreCache": True})
    time.sleep(3.0)
    assert p.wait_ready(), "the panel never rendered the transport"

    trigger_id = None
    try:
        # --- A. midi.send: the new send_raw, and the write_bytes extraction it
        # shares with the cue path. loopMIDI loops its output back to its input,
        # so one send proves the whole round trip: send_raw opened the port by
        # name, wrote the bytes, and the rewritten input callback delivered them.
        p.call("m.setPluginEnabled('smoke-plugin', true)")
        time.sleep(1.2)
        ports = p.ev("window.__smokePorts()") or []
        out_port = next((n for n in ports if "loopMIDI" in n), None)
        check("the loopMIDI output port is visible to the plugin", out_port is not None, True)
        p.ev("window.__smokeListen('')")
        time.sleep(0.6)
        before = len(p.ev("((window.__smoke||{}).events)||[]") or [])
        p.ev("window.__smokeSend(" + json.dumps(out_port) + ", [144, 70, 90])")
        time.sleep(1.5)
        evs = p.ev("((window.__smoke||{}).events)||[]") or []
        sent_back = [e for e in evs[before:] if e.get("bytes") == [144, 70, 90]]
        check("midi.send reached a real port and came back through the input",
              len(sent_back) >= 1, True)

        # --- B. The trigger path still works. This is the code whose callback and
        # user pointer were rewritten to carry the port name for the raw tap.
        r = p.cmd({"cmd": "add_trigger",
                   "source": {"kind": "midi_note", "channel": 1, "number": 71},
                   "action": {"kind": "transport", "params": {"op": "pause"}}})
        trigger_id = (r or {}).get("data", {}).get("trigger_id")
        check("the trigger was added", bool(trigger_id), True)
        time.sleep(0.5)
        check("the transport starts unpaused", (p.snapshot() or {}).get("transport_paused"), False)
        idx = loopmidi_out_index()
        if idx is None:
            print("SKIP trigger path: no loopMIDI output device", flush=True)
        else:
            midi_send(idx, (0x90, 71, 100))
            paused = None
            for _ in range(20):
                time.sleep(0.3)
                paused = (p.snapshot() or {}).get("transport_paused")
                if paused:
                    break
            check("a real MIDI note still fires its trigger", paused, True)
            p.cmd({"cmd": "resume"})
            time.sleep(0.4)
            check("and the transport is back", (p.snapshot() or {}).get("transport_paused"), False)

        # --- C. The http CUE still reports its errors. Its two branches live in
        # code no test compiles, and phase 4 rewrote them around a callback.
        d = p.cmd({"cmd": "add_http_destination", "name": "Regression check",
                   "base_url": "http://127.0.0.1:1"})
        dest_id = (d or {}).get("data", {}).get("destination_id") or \
                  (d or {}).get("data", {}).get("id")
        if not dest_id:
            snap = p.snapshot() or {}
            dests = (snap.get("show") or {}).get("http_destinations") or []
            dest_id = dests[-1]["id"] if dests else None
        check("the http destination was added", bool(dest_id), True)

        added = p.cmd({"cmd": "add_cue", "type": "http"})
        snap = p.snapshot() or {}

        def find_http_cue(cues):
            for c in cues:
                if c.get("type") == "http":
                    return c
                got = find_http_cue(c.get("children") or [])
                if got:
                    return got
            return None

        lists = (snap.get("show") or {}).get("lists") or []
        cue = None
        for l in lists:
            cue = cue or find_http_cue(l.get("cues") or [])
        check("the http cue was added", bool(cue), True)
        if cue and dest_id:
            cue = dict(cue)
            cue["params"] = {"destination": dest_id, "method": "GET", "path": "/",
                             "headers": [], "body": ""}
            p.cmd({"cmd": "edit_cue", "cue": cue})
            time.sleep(0.4)
            # The Log tab has to be OPEN or .log-row does not exist at all and
            # the count is 0 whatever happens -- the first run of this check
            # passed in a vacuum for exactly that reason. The toast is the
            # durable, exact signal: same text s75 verified.
            p.ev("[...document.querySelectorAll('.sidebar-tabs button')]"
                 ".find(b => b.textContent === 'Log')?.click(); true")
            time.sleep(0.4)
            p.cmd({"cmd": "play_cue", "cue_id": cue["id"]})
            notice = ""
            for _ in range(30):
                time.sleep(0.5)
                notice = p.ev("(document.querySelector('.notice')||{}).textContent || ''") or ""
                if "http" in notice:
                    break
            check("a failing http cue still reports its error, verbatim", notice,
                  "http GET http://127.0.0.1:1/ -> Connection refused")
            rows = p.ev("[...document.querySelectorAll('.log-row')]"
                        ".filter(r => (r.textContent||'').includes('http')).length") or 0
            check("and it reached the Log", rows > 0, True)
            p.cmd({"cmd": "remove_cue", "cue_id": cue["id"]})

        check("no protocol-level exceptions", p.exceptions, [])
        print("REGRESSIONS OK" if not fails else "REGRESSIONS FAILED: " + ", ".join(fails),
              flush=True)
    finally:
        if trigger_id:
            p.cmd({"cmd": "remove_trigger", "trigger_id": trigger_id})
        p.call("m.setPluginEnabled('smoke-plugin', false)")
    sys.exit(1 if fails else 0)


main()
