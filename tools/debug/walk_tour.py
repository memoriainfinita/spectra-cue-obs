"""Walks the parts of the tour that can be measured without ears or eyes.

The tour's cue names are promises. Some of them the engine can be held to:
how long a fade takes, whether a choke cuts, whether a retrigger stacks or is
ignored, whether a disarmed cue stays silent, whether a button fires. Those are
checked here.

What is deliberately NOT checked, because it needs a person: the sound of the
fades, the pan sweep, the warped geometry, and the difference between the four
group modes. Those stay in the human walkthrough.
"""
import json
import pathlib
import sys
import time
import urllib.request

import websocket

REPO = pathlib.Path(__file__).resolve().parents[2]
# The Spanish one has the same cues: walk_tour.py 01-recorrido.spectra
SHOW = str(REPO / "examples" / "shows" / (sys.argv[1:] or ["01-tour.spectra"])[0])

CMD = """(async (payload) => {
  const r = await fetch('/api/cmd', {method:'POST',
    headers:{'content-type':'application/json','x-spectra-token':window.SPECTRA_TOKEN},
    body: payload});
  return {status: r.status, body: await r.text()};
})(%s)"""

LIVE = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return (s.live || []).map(l => l.cue_id);
})()"""


class Panel:
    def __init__(self):
        t = next(x for x in json.load(urllib.request.urlopen(
            "http://127.0.0.1:9222/json/list", timeout=8)) if x.get("title") == "Spectra")
        self.ws = websocket.create_connection(t["webSocketDebuggerUrl"], timeout=60,
                                              suppress_origin=True)
        self.n = 0

    def ev(self, expr):
        self.n += 1
        cur = self.n
        self.ws.send(json.dumps({"id": cur, "method": "Runtime.evaluate",
                                 "params": {"expression": expr, "returnByValue": True,
                                            "awaitPromise": True, "timeout": 20000}}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("id") == cur:
                r = m.get("result", {})
                if "exceptionDetails" in r:
                    return {"exception": str(r["exceptionDetails"])[:200]}
                return r.get("result", {}).get("value")

    def cmd(self, payload):
        return self.ev(CMD % json.dumps(json.dumps(payload)))

    def live(self):
        return self.ev(LIVE) or []

    def fire(self, cue_id):
        return self.cmd({"cmd": "play_cue", "cue_id": cue_id})

    def panic(self):
        self.cmd({"cmd": "panic"})
        time.sleep(0.8)

    def wait_live(self, cue_id, present, timeout=8.0):
        """Waits for cue_id to appear or disappear. Returns seconds waited, or None."""
        t0 = time.time()
        while time.time() - t0 < timeout:
            has = cue_id in self.live()
            if has == present:
                return time.time() - t0
            time.sleep(0.05)
        return None


results = []


def check(name, ok, detail):
    results.append((name, ok, detail))
    print("%-46s %s  %s" % (name, "PASS" if ok else "FAIL", detail), flush=True)


def main():
    p = Panel()
    # from_autosave answers the recovery question up front: unanswered, the host
    # refuses with autosave_newer rather than opening the show. False is what a
    # probe wants -- the file it named, not somebody's interrupted edit.
    p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
    time.sleep(2)
    p.panic()

    # A. The fade control cue must take about three seconds, as its name says.
    #    An instant stop is the failure this whole check exists for: the length
    #    lives in duration_override, and writing it as a param would snap.
    p.fire("tour-audio-loop")
    if p.wait_live("tour-audio-loop", True) is None:
        check("cue 3 starts", False, "never became live")
    else:
        p.fire("tour-control-fade")
        gone = p.wait_live("tour-audio-loop", False, timeout=8.0)
        if gone is None:
            check("cue 15 fades cue 3 out over ~3 s", False, "cue 3 never stopped")
        else:
            ok = 2.0 <= gone <= 5.0
            check("cue 15 fades cue 3 out over ~3 s", ok, "took %.2f s" % gone)
    p.panic()

    # B. Choke: firing 11 cuts 10, both in group 1.
    p.fire("tour-choke-a")
    if p.wait_live("tour-choke-a", True) is None:
        check("cue 11 chokes cue 10", False, "cue 10 never became live")
    else:
        p.fire("tour-choke-b")
        gone = p.wait_live("tour-choke-a", False, timeout=6.0)
        check("cue 11 chokes cue 10", gone is not None,
              "cut after %.2f s" % gone if gone is not None else "cue 10 kept playing")
    p.panic()

    # C. new_instance stacks a second voice.
    p.fire("tour-retrigger-new")
    time.sleep(0.1)
    p.fire("tour-retrigger-new")
    time.sleep(0.15)
    n = p.live().count("tour-retrigger-new")
    check("cue 12 stacks a second voice", n == 2, "%d live instances" % n)
    p.panic()

    # D. ignore drops the second press.
    p.fire("tour-retrigger-ignore")
    time.sleep(0.1)
    p.fire("tour-retrigger-ignore")
    time.sleep(0.15)
    n = p.live().count("tour-retrigger-ignore")
    check("cue 13 ignores the second press", n == 1, "%d live instances" % n)
    p.panic()

    # E. A disarmed cue makes no sound.
    p.fire("tour-disarmed")
    time.sleep(0.3)
    n = p.live().count("tour-disarmed")
    check("cue 14 stays silent while disarmed", n == 0, "%d live instances" % n)
    p.panic()

    # F. The owned Action Button stops cue 3.
    p.fire("tour-audio-loop")
    if p.wait_live("tour-audio-loop", True) is None:
        check("button q stops cue 3", False, "cue 3 never became live")
    else:
        p.cmd({"cmd": "press_button", "page": 0, "row": 0, "col": 0})
        gone = p.wait_live("tour-audio-loop", False, timeout=6.0)
        check("button q stops cue 3", gone is not None,
              "stopped after %.2f s" % gone if gone is not None else "kept playing")
    p.panic()

    failed = [n for n, ok, _ in results if not ok]
    print("\n%d/%d checks passed" % (len(results) - len(failed), len(results)))
    if failed:
        print("FAILED:", ", ".join(failed))
    p.ws.close()


if __name__ == "__main__":
    main()
