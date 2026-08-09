# SPDX-License-Identifier: GPL-3.0
# The verification phase 6 could not close: a DECLARED feedback actually
# emitting bytes through a real MIDI port. RealMidiSender::send_raw driven by a
# declaration has been built since s90 and never observed.
#
# The loop is physical, not simulated: the declaration writes to the loopMIDI
# OUTPUT port, loopMIDI feeds it back to its INPUT port, the host's raw tap
# picks it up and a midi.listen opened from here (own client, no panel needed
# for the listening half) reports the bytes. So a PASS means the bytes were on
# the wire, not that a function returned true.
#
# The two spellings matter and are printed: RtMidiOut calls the device
# "loopMIDI Port 1" and RtMidiIn calls it "loopMIDI Port 0". A declaration must
# use the output spelling.
import json
import sys
import threading
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json/list"
CLIENT = "diagfeedback01"
PLUGIN = "diag-probe"
REF = "diag-probe#fb"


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


def get_json(base, token, path):
    req = urllib.request.Request(base + path, headers={"X-Spectra-Token": token})
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.load(r)


class Stream(threading.Thread):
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

    def notes(self):
        """Every byte triple the tap saw, flattened, so a caller can look for
        the one the declaration was supposed to write."""
        out = []
        for f in self.frames:
            try:
                ev = json.loads(f)
            except Exception:
                continue
            if ev.get("type") == "plugin_event" and ev.get("capability") == "midi":
                out.append(ev.get("payload", {}).get("bytes"))
        return out


def main():
    t = spectra_target()
    if not t:
        print("FAIL: no Spectra target on :9222")
        return 1
    p = Panel(t)
    base, token = p.url, p.ev("window.SPECTRA_TOKEN")
    print("bridge:", base, flush=True)
    print("output ports (RtMidiOut spelling):",
          get_json(base, token, "/api/midi_ports").get("ports"), flush=True)

    # The plugin has to be active to declare: the declaration is made by plugin
    # JS, unlike the listening half.
    post_cmd(base, token, {"cmd": "enable_plugin", "id": "smoke6"})
    for _ in range(20):
        time.sleep(0.5)
        if p.ev("typeof window.__s6Declare === 'function'"):
            break
    print("fixture active:", p.ev("typeof window.__s6Declare === 'function'"), flush=True)
    print("declare ->", p.ev("window.__s6Declare()"),
          "errors:", p.ev("(window.__s6||{}).errors"), flush=True)

    stream = Stream(base, token, CLIENT)
    stream.start()
    stream.opened.wait(10)
    r = post_cmd(base, token, {"cmd": "plugin_call", "client": CLIENT, "plugin": PLUGIN,
                               "capability": "midi", "method": "listen", "ref": REF,
                               "args": {}})
    print("listener on the input side ->", r, flush=True)

    # The declared feedback lights on the paused state, so make the transport
    # move: resume first (so pause is a real transition), then pause.
    post_cmd(base, token, {"cmd": "resume"})
    time.sleep(1.0)
    before = len(stream.notes())
    post_cmd(base, token, {"cmd": "pause"})
    for _ in range(24):
        time.sleep(0.25)
        if len(stream.notes()) > before:
            break
    heard = stream.notes()[before:]
    print("bytes heard after pause:", heard, flush=True)

    # note_on, channel 1, number 40 -- what the fixture declared.
    want = [0x90, 40]
    hit = [b for b in heard if b and b[:2] == want]
    print("RESULT:",
          "DECLARED FEEDBACK REACHED A REAL PORT" if hit
          else "NOTHING ON THE WIRE (declared feedback still unobserved)", flush=True)
    p.close()
    return 0 if hit else 2


if __name__ == "__main__":
    sys.exit(main())
