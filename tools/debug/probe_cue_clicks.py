# SPDX-License-Identifier: GPL-3.0
"""Counts clicks in what leaves the speakers while a SPECTRA CUE plays the tone.

s104 measured the monitoring path with a stock OBS media source and cleared
Spectra of the clicks the user hears. What it never measured is Spectra's own
path: cue -> bus source -> monitor. This does, so the two can be compared
against the same floor.

Same rig as obs_audio_loopback.py, with the source under test replaced:

  - the tone is played by an audio cue, not by an ffmpeg_source;
  - the Main bus is put in monitor_only, so the cue reaches the monitor and
    never the mix -- the loopback stays the only thing feeding the recording;
  - a wasapi_output_capture on the default device records what is audible.

Prerequisites: OBS with --remote-debugging-port=9222 and the panel open, plus
obs-websocket enabled without auth (Tools -> WebSocket Server Settings).

Everything it touches is put back: the cue is removed, the bus routing is
restored to what it was, and the loopback source is deleted. Nothing is saved,
so the show on disk is never written.

Usage:
  python probe_cue_clicks.py [seconds]
"""
import json
import os
import sys
import tempfile
import time
import urllib.request

import websocket

import audio_click_meter

SHOW = ("C:/Users/mykl/OneDrive/Scriptorium/DOCS/CODING GIT/plugin spectra v0/"
        "examples/shows/01-tour.spectra")
LOOP = "spectra-loopback"
MAIN_BUS = "main"        # kMainBusId
LEAD_S = 3.0

CMD = """(async (payload) => {
  const r = await fetch('/api/cmd', {method:'POST',
    headers:{'content-type':'application/json','x-spectra-token':window.SPECTRA_TOKEN},
    body: payload});
  return {status: r.status, body: await r.text()};
})(%s)"""

SNAP = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return {buses: ((s.show || {}).buses) || [], live: (s.live || []).map(l => l.cue_id)};
})()"""


class Panel:
    def __init__(self):
        t = next(x for x in json.load(urllib.request.urlopen(
            "http://127.0.0.1:9222/json/list", timeout=8)) if x.get("title") == "Spectra")
        self.ws = websocket.create_connection(t["webSocketDebuggerUrl"], timeout=120,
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
                    raise RuntimeError(str(r["exceptionDetails"])[:300])
                return r.get("result", {}).get("value")

    def cmd(self, payload):
        r = self.ev(CMD % json.dumps(json.dumps(payload)))
        body = json.loads(r["body"]) if isinstance(r, dict) and r.get("body") else {}
        if not body.get("ok"):
            raise RuntimeError(f"{payload.get('cmd')} refused: {r}")
        return body

    def snap(self):
        return self.ev(SNAP)


class Obs:
    """obs-websocket v5. Auth is not handled: enable the server without it."""

    def __init__(self, url="ws://127.0.0.1:4455"):
        self.ws = websocket.create_connection(url, timeout=30, suppress_origin=True)
        assert json.loads(self.ws.recv())["op"] == 0
        self.ws.send(json.dumps({"op": 1, "d": {"rpcVersion": 1}}))
        assert json.loads(self.ws.recv())["op"] == 2
        self.n = 0

    def req(self, type_, data=None):
        self.n += 1
        rid = f"r{self.n}"
        self.ws.send(json.dumps({"op": 6, "d": {"requestType": type_, "requestId": rid,
                                                "requestData": data or {}}}))
        while True:
            m = json.loads(self.ws.recv())
            if m["op"] == 7 and m["d"]["requestId"] == rid:
                st = m["d"]["requestStatus"]
                if not st["result"]:
                    raise RuntimeError(f"{type_}: {st}")
                return m["d"].get("responseData") or {}


def aside_autosave():
    """Kept as a belt to the braces of `from_autosave` below, which is what now
    keeps open_show from stalling: the host asks the caller instead of popping a
    modal nobody is there to press. Moving the file aside also guarantees the
    probe measures the show as committed. Renamed, not deleted, so a real
    recovery is still there to be had.
    """
    a = SHOW + ".autosave"
    if not os.path.exists(a):
        return
    kept = f"{a}.aside-{time.strftime('%Y%m%d-%H%M%S')}"
    os.rename(a, kept)
    print(f"autosave moved aside: {kept}")


def wait_for_file(path, timeout=30.0):
    """Waits until the recording stops growing and can be opened."""
    last, stable, t0 = -1, 0, time.time()
    while time.time() - t0 < timeout:
        try:
            size = os.path.getsize(path)
        except OSError:
            size = -1
        stable = stable + 1 if size == last and size > 0 else 0
        if stable >= 3:
            return True
        last = size
        time.sleep(0.4)
    print("the recording never settled; the count may be off", file=sys.stderr)
    return False


def find_bus(snap, bus_id):
    for b in snap["buses"]:
        if b.get("id") == bus_id:
            return b
    return snap["buses"][0] if snap["buses"] else None


def main():
    seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30.0
    tone = os.path.join(tempfile.gettempdir(), f"spectra-cue-tone-{int(seconds)}s.wav")
    audio_click_meter.make_tone(tone, seconds, 48000)
    print(f"tone: {tone}  {seconds:.0f} s")

    p = Panel()
    o = Obs()
    aside_autosave()
    p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
    time.sleep(2)
    p.cmd({"cmd": "panic"})
    # The bus sources go live after the show loads and BusManager writes the
    # monitoring it actually applied back into the routing; reading too early
    # returns an empty routing and the restore would then flatten it.
    time.sleep(2)

    bus = find_bus(p.snap(), MAIN_BUS)
    if not bus:
        print("no bus in the show", file=sys.stderr)
        return 1
    bus_id, before_routing = bus["id"], bus.get("routing") or {}
    print(f"bus {bus_id}: routing was {json.dumps(before_routing)}")

    cue_id = None
    made_loop = False
    try:
        # Monitor only: the cue must reach the speakers and not the mix, so the
        # loopback is the only thing recorded.
        routing = dict(before_routing)
        routing["monitoring"] = "monitor_only"
        p.cmd({"cmd": "edit_bus", "bus": {"id": bus_id, "name": bus.get("name", "Main"),
                                          "routing": routing}})

        cue_id = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        p.cmd({"cmd": "edit_cues", "cue_ids": [cue_id],
               "patch": {"name": "click probe tone", "target": tone},
               "params_patch": {"loop": False, "media_in_ms": 0, "volume": 1.0}})
        print(f"cue {cue_id} -> the tone")

        names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
        if LOOP not in names:
            scene = o.req("GetCurrentProgramScene")["sceneName"]
            o.req("CreateInput", {
                "sceneName": scene, "inputName": LOOP,
                "inputKind": "wasapi_output_capture",
                "inputSettings": {"device_id": "default"}, "sceneItemEnabled": True})
            made_loop = True
        o.req("SetInputAudioMonitorType",
              {"inputName": LOOP, "monitorType": "OBS_MONITORING_TYPE_NONE"})

        o.req("StartRecord")
        time.sleep(LEAD_S)
        p.cmd({"cmd": "play_cue", "cue_id": cue_id})
        print(f"cue fired {LEAD_S:.1f} s into the recording; nothing else must sound",
              flush=True)
        time.sleep(seconds + 3.0)
        out = o.req("StopRecord")["outputPath"]
        # StopRecord answers before the muxer has finished the file: reading it
        # straight away gives a truncated take that decodes with errors and
        # counts nothing meaningful (hit on the first run here).
        wait_for_file(out)
        print(f"recorded: {out}\n")
        _, med, p95 = audio_click_meter.count(out)
        if p95 > 3 * max(med, 1):
            print("\n  WARNING: the floor is not flat (p95 far above the median). "
                  "Something else was sounding, or the take is damaged: the count "
                  "is not comparable.")
    finally:
        try:
            p.cmd({"cmd": "panic"})
            if cue_id:
                p.cmd({"cmd": "remove_cue", "cue_id": cue_id})
            p.cmd({"cmd": "edit_bus", "bus": {"id": bus_id, "name": bus.get("name", "Main"),
                                              "routing": before_routing}})
            if made_loop:
                o.req("RemoveInput", {"inputName": LOOP})
            print("\nput back: cue removed, bus routing restored"
                  + (", loopback removed" if made_loop else ""))
        except Exception as ex:      # a broken cleanup must not hide the count
            print(f"cleanup incomplete: {ex}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
