# SPDX-License-Identifier: GPL-3.0
# The show half of the same silence, in the real host: a feedback binding whose
# MIDI destination cannot be reached now reports, and a healthy one still says
# nothing.
#
# It also settles the ordering risk the fix creates. reevaluate() is posted from
# the show_loaded listener while sync_midi() runs inline right after load_show(),
# so on paper the destinations are in the sender's map before the first lamp is
# evaluated. On paper is not evidence: this loads a show that HAS a feedback
# binding and asserts the load produced no error at all.
#
# It works on a copy written to a temp path, so the show installed with the
# plugin is never modified.
import json
import os
import sys
import threading
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json/list"
CLIENT = "diagshowfb001"
TMP = os.path.join(os.environ.get("TEMP", "."), "spectra-diag-feedback.spectra")

FAILED = []


def check(name, got, want):
    ok = got == want
    print(("PASS  " if ok else "FAIL  ") + name, flush=True)
    if not ok:
        print("        got:  " + repr(got) + "\n        want: " + repr(want), flush=True)
        FAILED.append(name)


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
    with urllib.request.urlopen(req, timeout=15) as r:
        return json.load(r)


class Stream(threading.Thread):
    def __init__(self, base, token, client):
        super().__init__(daemon=True)
        self.url = base + "/api/events?token=" + token + "&client=" + client
        self.frames = []
        self.opened = threading.Event()

    def run(self):
        try:
            with urllib.request.urlopen(self.url, timeout=240) as r:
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


def main():
    t = spectra_target()
    if not t:
        print("FAIL: no Spectra target on :9222")
        return 1
    base = t["url"].rstrip("/")
    token = evaluate(t, "window.SPECTRA_TOKEN")

    def cmd(body):
        return post_cmd(base, token, body)

    stream = Stream(base, token, CLIENT)
    stream.start()
    stream.opened.wait(10)
    time.sleep(0.5)

    def toggle(times=1):
        for _ in range(times):
            cmd({"cmd": "resume"})
            time.sleep(0.7)
            cmd({"cmd": "pause"})
            time.sleep(0.7)

    # 1. A healthy binding: real port, real destination. It must stay silent.
    r = cmd({"cmd": "add_midi_destination", "name": "Diag Surface",
             "port_name": "loopMIDI Port 1"})
    dest = (r.get("data") or {}).get("destination_id")
    check("1 a destination on a real port was created", bool(dest), True)
    r = cmd({"cmd": "add_feedback", "state": {"kind": "transport", "params": {"op": "pause"}},
             "output": {"destination": dest, "type": "note_on", "channel": 1,
                        "number": 42, "on_value": 127, "off_value": 0},
             "enabled": True})
    fb = (r.get("data") or {}).get("feedback_id")
    check("1 the feedback binding was created", bool(fb), True)
    # A second lamp on the same device, so the report can be shown to be per
    # device and not per binding.
    r = cmd({"cmd": "add_feedback", "state": {"kind": "transport", "params": {"op": "pause"}},
             "output": {"destination": dest, "type": "note_on", "channel": 1,
                        "number": 43, "on_value": 127, "off_value": 0},
             "enabled": True})
    check("1 a second binding on the same device was created",
          bool((r.get("data") or {}).get("feedback_id")), True)

    before = len(stream.errors())
    toggle(2)
    time.sleep(0.8)
    check("1 a binding that can reach its device reports nothing",
          len(stream.errors()) - before, 0)

    # 2. Load a show that already has the binding. This is the ordering check:
    # the destinations have to be in the sender's map before the first lamp is
    # evaluated, or every healthy binding would cry once on every open.
    check("2 the show saved to a temp path",
          cmd({"cmd": "save_show", "path": TMP}).get("ok"), True)
    before = len(stream.errors())
    # from_autosave answers the recovery question: unanswered, the host refuses
    # with autosave_newer instead of opening anything.
    check("2 the show reopened", cmd({"cmd": "open_show", "path": TMP,
                                      "force": True,
                                      "from_autosave": False}).get("ok"), True)
    time.sleep(2.0)
    check("2 loading a show with feedback bindings reports nothing",
          len(stream.errors()) - before, 0)

    # 3. Take the device away by pointing the destination at nothing. The lamp
    # now has nowhere to go, and that is worth exactly one line.
    dest2 = None
    snap = json.loads(urllib.request.urlopen(urllib.request.Request(
        base + "/api/snapshot", headers={"X-Spectra-Token": token}), timeout=10).read())
    for d in snap.get("show", {}).get("midi_destinations", []):
        if d.get("name") == "Diag Surface":
            dest2 = d.get("id")
    check("3 the destination survived the reload", bool(dest2), True)
    check("3 the destination was repointed at a port that does not exist",
          cmd({"cmd": "edit_midi_destination",
               "destination": {"id": dest2, "name": "Diag Surface",
                               "port_name": "Gone Forever"}}).get("ok"), True)

    before = len(stream.errors())
    toggle(1)
    time.sleep(1.0)
    new = stream.errors()[before:]
    print("errors:", new, flush=True)
    # Exactly one, with two lamps wired to the same dead device.
    check("3 an unreachable destination is reported once for the device", len(new), 1)
    if new:
        check("3 the report names the destination and its port, not internal ids",
              ("Diag Surface" in new[0], "Gone Forever" in new[0], dest2 in new[0]),
              (True, True, False))

    after = len(stream.errors())
    toggle(3)
    time.sleep(1.0)
    check("3 and it does not repeat for later transitions",
          len(stream.errors()) - after, 0)

    print(("ALL PASS" if not FAILED else "FAILED: " + ", ".join(FAILED)), flush=True)
    return 0 if not FAILED else 2


if __name__ == "__main__":
    sys.exit(main())
