# SPDX-License-Identifier: GPL-3.0
# Second half of the phase 6 midi.listen diagnosis. diag_midi_listen.py already
# showed the native chain delivers to a raw HTTP client, so this one measures
# the panel: the real plugin, the real ctx.capability("midi").listen, the real
# EventSource.
#
# The instrument that makes it a diagnosis and not a retry: a SHADOW stream,
# opened from here with the PANEL'S OWN client id. write_to fans out to every
# socket holding that id, so the shadow sees exactly what the host emitted for
# the panel. Silent shadow means the host never emitted for that client; loud
# shadow with an empty plugin means the panel got it and did not route it.
#
# Needs OBS with --remote-debugging-port=9222, loopMIDI, and the smoke6 fixture
# installed in the plugins folder.
import ctypes
import json
import sys
import threading
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json/list"


def spectra_target():
    with urllib.request.urlopen(CDP, timeout=5) as r:
        hits = [t for t in json.load(r) if t.get("title") == "Spectra"]
    return hits[0] if hits else None


class Panel:
    def __init__(self, target):
        self.ws = websocket.create_connection(target["webSocketDebuggerUrl"],
                                              suppress_origin=True, timeout=30)
        self.n = 0
        self.url = target["url"].rstrip("/")

    def send(self, method, params=None):
        self.n += 1
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params or {}}))
        while True:
            msg = json.loads(self.ws.recv())
            if msg.get("id") == self.n:
                return msg.get("result", {})

    def ev(self, expr):
        r = self.send("Runtime.evaluate", {"expression": expr, "awaitPromise": True,
                                           "returnByValue": True, "timeout": 8000})
        return r.get("result", {}).get("value")

    def close(self):
        try:
            self.ws.close()
        except Exception:
            pass


def post_cmd(base, token, body):
    req = urllib.request.Request(base + "/api/cmd", method="POST",
                                 data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json",
                                          "X-Spectra-Token": token})
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.load(r)


class Shadow(threading.Thread):
    def __init__(self, base, token, client):
        super().__init__(daemon=True)
        self.url = base + "/api/events?token=" + token + "&client=" + client
        self.frames = []
        self.opened = threading.Event()
        self.err = None

    def run(self):
        try:
            with urllib.request.urlopen(self.url, timeout=180) as r:
                self.opened.set()
                for raw in r:
                    line = raw.decode("utf-8", "replace").strip()
                    if line.startswith("data:"):
                        self.frames.append(line[5:].strip())
        except Exception as e:
            self.err = str(e)
            self.opened.set()

    def plugin_events(self):
        out = []
        for f in self.frames:
            try:
                ev = json.loads(f)
            except Exception:
                continue
            if ev.get("type") == "plugin_event":
                out.append(ev)
        return out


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


def midi_out(port_index, msgs):
    winmm = ctypes.WinDLL("winmm")
    h = ctypes.c_void_p()
    if winmm.midiOutOpen(ctypes.byref(h), port_index, 0, 0, 0) != 0:
        return False
    for m in msgs:
        winmm.midiOutShortMsg(h, m[0] | (m[1] << 8) | (m[2] << 16))
        time.sleep(0.05)
    winmm.midiOutClose(h)
    return True


def main():
    t = spectra_target()
    if not t:
        print("FAIL: no Spectra target on :9222")
        return 1
    p = Panel(t)
    base = p.url
    token = p.ev("window.SPECTRA_TOKEN")
    client = p.ev("(async () => (await import('/api.js')).CLIENT_ID)()")
    print("bridge:", base, "panel client:", client, flush=True)

    print("enable smoke6 ->", post_cmd(base, token, {"cmd": "enable_plugin", "id": "smoke6"}),
          flush=True)
    # plugins_changed makes the panel re-sync and activate; poll for the global
    # the fixture writes rather than sleeping on a guess.
    for _ in range(20):
        time.sleep(0.5)
        if p.ev("typeof window.__s6Listen === 'function'"):
            break
    print("fixture active:", p.ev("typeof window.__s6Listen === 'function'"),
          "activations:", p.ev("(window.__s6||{}).activations"), flush=True)
    if not p.ev("typeof window.__s6Listen === 'function'"):
        print("FAIL: the plugin never activated; nothing downstream can be measured")
        return 1

    shadow = Shadow(base, token, client)
    shadow.start()
    shadow.opened.wait(10)
    time.sleep(0.5)
    print("shadow stream open on the panel's id, err:", shadow.err, flush=True)

    ref = p.ev("window.__s6Listen()")
    print("panel-side listen ref:", ref, flush=True)

    outs = midi_out_ports()
    loop = [i for i, n in outs if "loopMIDI" in n]
    if not loop:
        print("FAIL: no loopMIDI output port")
        return 1
    before_shadow = len(shadow.plugin_events())
    before_panel = p.ev("(window.__s6Heard||[]).length") or 0
    midi_out(loop[0], [(0x90, 60, 100), (0x80, 60, 0)])
    for _ in range(20):
        time.sleep(0.25)
        if (p.ev("(window.__s6Heard||[]).length") or 0) > before_panel:
            break
    after_shadow = len(shadow.plugin_events())
    after_panel = p.ev("(window.__s6Heard||[]).length") or 0

    print("shadow plugin events:", before_shadow, "->", after_shadow, flush=True)
    print("panel __s6Heard:", before_panel, "->", after_panel, flush=True)
    for ev in shadow.plugin_events()[-3:]:
        print("    shadow:", json.dumps(ev), flush=True)
    print("    panel last:", json.dumps(p.ev("(window.__s6Heard||[]).slice(-1)[0] || null")),
          flush=True)

    if after_shadow > before_shadow and after_panel > before_panel:
        verdict = "BOTH: no defect on this path today"
    elif after_shadow > before_shadow:
        verdict = "PANEL-SIDE: the host emitted for this client, the panel did not route it"
    else:
        verdict = "HOST-SIDE for this client: nothing was emitted at all"
    print("VERDICT:", verdict, flush=True)
    p.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
