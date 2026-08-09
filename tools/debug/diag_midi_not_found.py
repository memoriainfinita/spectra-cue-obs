# SPDX-License-Identifier: GPL-3.0
# Live check of the two silences that used to swallow a MIDI send, against the
# real plugin inside OBS.
#
#   1. midi.send to a port the machine does not have now answers not_found
#      instead of ok. The name used is the INPUT spelling of a device that does
#      exist on the output side under another name, which is the mistake that
#      cost two runs in s90 -- not an invented string.
#   2. A declared feedback whose port is not there reports a cue_error naming
#      plugin, declaration and port, and reports it ONCE across several
#      transitions.
#
# The declaration is made straight over HTTP rather than through a plugin: the
# point here is the host's behaviour, and a fixture would only add a layer that
# can fail for its own reasons.
import json
import sys
import threading
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json/list"
CLIENT = "diagnotfound1"
PLUGIN = "diag-probe"
GHOST = "No Such Port At All"


def spectra_target():
    with urllib.request.urlopen(CDP, timeout=5) as r:
        hits = [t for t in json.load(r) if t.get("title") == "Spectra"]
    return hits[0] if hits else None


def evaluate(target, expr):
    ws = websocket.create_connection(target["webSocketDebuggerUrl"],
                                     suppress_origin=True, timeout=30)
    ws.send(json.dumps({"id": 1, "method": "Runtime.evaluate",
                        "params": {"expression": expr, "returnByValue": True,
                                   "awaitPromise": True, "timeout": 8000}}))
    try:
        while True:
            msg = json.loads(ws.recv())
            if msg.get("id") == 1:
                return msg.get("result", {}).get("result", {}).get("value")
    finally:
        ws.close()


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

    def run(self):
        try:
            with urllib.request.urlopen(self.url, timeout=180) as r:
                self.opened.set()
                for raw in r:
                    line = raw.decode("utf-8", "replace").strip()
                    if line.startswith("data:"):
                        self.frames.append(line[5:].strip())
        except Exception:
            self.opened.set()

    def errors(self):
        out = []
        for f in self.frames:
            try:
                ev = json.loads(f)
            except Exception:
                continue
            if ev.get("type") == "cue_error":
                out.append(ev.get("message", ""))
        return out


FAILED = []


def check(name, got, want):
    ok = got == want
    print(("PASS  " if ok else "FAIL  ") + name, flush=True)
    if not ok:
        print("        got:  " + repr(got) + "\n        want: " + repr(want), flush=True)
        FAILED.append(name)


def main():
    t = spectra_target()
    if not t:
        print("FAIL: no Spectra target on :9222")
        return 1
    base = t["url"].rstrip("/")
    token = evaluate(t, "window.SPECTRA_TOKEN")
    ports = get_json(base, token, "/api/midi_ports").get("ports", [])
    print("output ports:", ports, flush=True)

    def call(cap, method, args, ref=""):
        return post_cmd(base, token, {"cmd": "plugin_call", "client": CLIENT,
                                      "plugin": PLUGIN, "capability": cap,
                                      "method": method, "ref": ref, "args": args})

    note = {"bytes": [0x90, 40, 100]}

    # 1. The input spelling of a real device: present on the machine, useless as
    # a destination. Before this fix it answered ok and emitted nothing.
    r = call("midi", "send", dict(note, port="loopMIDI Port 0"))
    check("1 midi.send to an input-side name is refused by name",
          (r.get("ok"), r.get("error")), (False, "not_found"))

    out_port = next((p for p in ports if "loopMIDI" in p), None)
    if out_port:
        check("1 midi.send to the real output port is still accepted",
              call("midi", "send", dict(note, port=out_port)).get("ok"), True)

    # 2. A declared feedback pointed at nothing.
    stream = Stream(base, token, CLIENT)
    stream.start()
    stream.opened.wait(10)
    time.sleep(0.5)

    r = call("declare", "feedback", {"id": "ghost-lamp",
                                     "state": {"kind": "transport", "params": {"op": "pause"}},
                                     "port": GHOST, "type": "note_on",
                                     "channel": 1, "number": 41})
    check("2 the declaration itself is accepted (the port is not checked here)",
          r.get("ok"), True)

    before = len(stream.errors())
    post_cmd(base, token, {"cmd": "resume"})
    time.sleep(1.0)
    post_cmd(base, token, {"cmd": "pause"})
    for _ in range(24):
        time.sleep(0.25)
        if len(stream.errors()) > before:
            break
    new = stream.errors()[before:]
    print("errors after the first transition:", new, flush=True)
    check("2 a declared port that is not there is reported", len(new), 1)
    if new:
        msg = new[0]
        check("2 the report names plugin, declaration and port",
              (PLUGIN in msg, "ghost-lamp" in msg, GHOST in msg), (True, True, True))

    # Several more transitions: an absent device must not narrate the show.
    after_first = len(stream.errors())
    for _ in range(3):
        post_cmd(base, token, {"cmd": "resume"})
        time.sleep(0.6)
        post_cmd(base, token, {"cmd": "pause"})
        time.sleep(0.6)
    time.sleep(1.0)
    check("2 and it stays quiet for the transitions after that",
          len(stream.errors()) - after_first, 0)

    call("declare", "undeclare", {"id": "ghost-lamp"})
    post_cmd(base, token, {"cmd": "resume"})
    print(("ALL PASS" if not FAILED else "FAILED: " + ", ".join(FAILED)), flush=True)
    return 0 if not FAILED else 2


if __name__ == "__main__":
    sys.exit(main())
