# SPDX-License-Identifier: GPL-3.0
# Diagnostic for a phase 6 reading that turned out wrong (s91): that midi.listen
# delivered nothing while inbound MIDI reached the trigger dispatch in the same
# session.
#
# It measures the HOST alone. No panel and no plugin take part: this process is
# its own SSE client, opens the listener over HTTP with a client id it chose,
# and sends the note through winmm. So a delivery here means the whole native
# chain (RtMidi callback -> raw tap -> MidiCapability -> push_plugin_event ->
# write_to) is intact and the fault is panel-side; silence here means the fault
# is host-side and this says at which boundary.
#
# Needs OBS running with the plugin loaded and --remote-debugging-port=9222,
# and loopMIDI running (any MIDI input port would do).
import ctypes
import json
import sys
import threading
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json/list"
CLIENT = "diagprobe0001"
PLUGIN = "diag-probe"
REF = "diag-probe#1"


def spectra_target():
    with urllib.request.urlopen(CDP, timeout=5) as r:
        hits = [t for t in json.load(r) if t.get("title") == "Spectra"]
    return hits[0] if hits else None


def bridge_from_target(t):
    """Port from the target url, token from the page. Both are per-run: the
    bridge port is ephemeral and the token is minted at load (s33 recipe)."""
    url = t["url"].rstrip("/")
    ws = websocket.create_connection(t["webSocketDebuggerUrl"],
                                     suppress_origin=True, timeout=30)
    ws.send(json.dumps({"id": 1, "method": "Runtime.evaluate",
                        "params": {"expression": "window.SPECTRA_TOKEN",
                                   "returnByValue": True, "timeout": 8000}}))
    token = None
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == 1:
            token = msg.get("result", {}).get("result", {}).get("value")
            break
    ws.close()
    return url, token


def post_cmd(base, token, body):
    req = urllib.request.Request(base + "/api/cmd", method="POST",
                                 data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json",
                                          "X-Spectra-Token": token})
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.load(r)


class Stream(threading.Thread):
    """Raw SSE reader. Keeps every frame, not just plugin events: seeing the
    show's own events proves the socket is alive when nothing else arrives."""

    def __init__(self, base, token, client):
        super().__init__(daemon=True)
        self.url = base + "/api/events?token=" + token + "&client=" + client
        self.frames = []
        self.opened = threading.Event()
        self.err = None

    def run(self):
        try:
            with urllib.request.urlopen(self.url, timeout=120) as r:
                self.opened.set()
                for raw in r:
                    line = raw.decode("utf-8", "replace").strip()
                    if line.startswith("data:"):
                        self.frames.append(line[5:].strip())
        except Exception as e:      # the probe closing the socket lands here too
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
        print("FAIL: no Spectra target on :9222 -- is OBS up with the dock open?")
        return 1
    base, token = bridge_from_target(t)
    print("bridge:", base, "token:", (token or "")[:8] + "...", flush=True)
    if not token:
        print("FAIL: no token")
        return 1

    print("midi.ports (host's view of the INPUT side comes from the tap, this is out):",
          post_cmd(base, token, {"cmd": "plugin_call", "client": CLIENT, "plugin": PLUGIN,
                                 "capability": "midi", "method": "ports", "ref": "",
                                 "args": {}}), flush=True)

    stream = Stream(base, token, CLIENT)
    stream.start()
    stream.opened.wait(10)
    if stream.err:
        print("FAIL: stream did not open:", stream.err)
        return 1
    time.sleep(0.5)
    print("stream open, frames so far:", len(stream.frames), flush=True)

    r = post_cmd(base, token, {"cmd": "plugin_call", "client": CLIENT, "plugin": PLUGIN,
                               "capability": "midi", "method": "listen", "ref": REF,
                               "args": {}})
    print("listen (no port filter) ->", r, flush=True)
    if not r.get("ok"):
        print("FAIL: the host refused the listener; nothing downstream can be measured")
        return 1

    outs = midi_out_ports()
    print("winmm out ports:", outs, flush=True)
    loop = [i for i, n in outs if "loopMIDI" in n]
    if not loop:
        print("FAIL: no loopMIDI output port to send through")
        return 1

    before = len(stream.plugin_events())
    midi_out(loop[0], [(0x90, 60, 100), (0x80, 60, 0)])
    for _ in range(20):
        time.sleep(0.25)
        if len(stream.plugin_events()) > before:
            break
    got = stream.plugin_events()
    print("total frames:", len(stream.frames), "plugin events:", len(got), flush=True)
    for ev in got[-4:]:
        print("   ", json.dumps(ev), flush=True)
    print("RESULT:", "DELIVERED (host chain intact)" if len(got) > before
          else "SILENT (host chain broken)", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
