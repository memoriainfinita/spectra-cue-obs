"""Records the PoC source through the loopback, for A2 and A3b.

Differs from tools/debug/obs_audio_loopback.py in one thing that matters: it
creates NO source under test. The PoC source starts with OBS, is private and
hidden, and is already looping -- so there is nothing to trigger and nothing to
create. obs-websocket cannot even see it (GetInputList does not list private
sources), which is why its monitoring is set from the plugin instead, with
SPECTRA_POC_MONITOR.

Traps inherited from s104/s105, all still live here:
  - the loopback captures the WHOLE device, so the machine must be silent for
    the whole take or the numbers are worthless. The floor gives it away: a
    clean take has p95 close to the median.
  - StopRecord answers before the muxer has closed the file, so the file is
    read only after a settle wait.
  - a silent take is not a clean take. Zero transients on a mute recording is
    a failed take, not a pass.

Usage:
  python record_poc.py [seconds]
  python record_poc.py cleanup
"""
import json
import os
import sys
import time

import websocket

# The analyzers moved out of the bench in s114: the product harness uses them
# too, and poc/ is not in git.
_BENCH = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))), "tools", "audio_bench")

LOOP = "spectra-poc-loopback"
SETTLE_S = 3.0

# Explicit device, never "default". Two reasons, both measured in the log of the
# 00-55 session: the default render endpoint moved on its own twice in nine
# hours (Philips FTV -> Synaptics at 08:41, back at 10:12), so a take taken on
# "default" cannot say which endpoint it listened to; and monitoring resolves
# "default" independently, so the two can end up on different endpoints and the
# take comes out silent for a reason that has nothing to do with what is being
# measured. This id must match MonitoringDeviceId in the profile's basic.ini.
DEVICES = {
    "synaptics": "{0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}",
    "philips": "{0.0.0.00000000}.{f3366269-154a-46c1-a030-790fe22fe9c8}",
}
# Whichever endpoint is chosen, MonitoringDeviceId in the profile's basic.ini
# has to name the same one, or the take records an endpoint nothing is playing
# to and comes out silent.
DEVICE_ID = DEVICES[os.environ.get("SPECTRA_LOOPBACK_DEVICE", "synaptics")]


class Obs:
    """obs-websocket v5. Auth is not handled: enable the server without it."""

    def __init__(self, url="ws://127.0.0.1:4455"):
        self.ws = websocket.create_connection(url, timeout=30, suppress_origin=True)
        hello = json.loads(self.ws.recv())
        assert hello["op"] == 0, hello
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


def cleanup(o=None):
    o = o or Obs()
    names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
    if LOOP in names:
        o.req("RemoveInput", {"inputName": LOOP})
        print(f"removed {LOOP}")


def run(seconds=45.0):
    o = Obs()
    scene = o.req("GetCurrentProgramScene")["sceneName"]
    names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
    if LOOP not in names:
        o.req("CreateInput", {
            "sceneName": scene, "inputName": LOOP,
            "inputKind": "wasapi_output_capture",
            "inputSettings": {"device_id": DEVICE_ID}, "sceneItemEnabled": True})
    else:
        # A source left behind by an earlier take keeps the device it was
        # created with, so creating is not enough: it has to be written every
        # run or the take silently listens to the wrong endpoint.
        o.req("SetInputSettings",
              {"inputName": LOOP, "inputSettings": {"device_id": DEVICE_ID}})
    o.req("SetInputAudioMonitorType",
          {"inputName": LOOP, "monitorType": "OBS_MONITORING_TYPE_NONE"})
    got = o.req("GetInputSettings", {"inputName": LOOP})["inputSettings"].get("device_id")
    if got != DEVICE_ID:
        raise RuntimeError(f"loopback is on {got}, not on {DEVICE_ID}")

    print(f"recording {seconds:.0f} s; nothing else must sound on this machine",
          flush=True)
    o.req("StartRecord")
    time.sleep(seconds)
    out = o.req("StopRecord")["outputPath"]
    time.sleep(SETTLE_S)   # the muxer closes after StopRecord answers
    print(f"recorded: {out}")
    return out


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "cleanup":
        cleanup()
        return 0
    secs = float(sys.argv[1]) if len(sys.argv) > 1 else 45.0
    out = run(secs)
    print("\nnext:")
    # locate_marks vive en tools/audio_bench desde s114, no aqui.
    print(f"  python -c \"import sys; sys.path.insert(0, r'{_BENCH}');"
          f" from locate_marks import locate; m=locate(r'{out}',48000);"
          f" print(len(m.entries),'entradas'); print(m.interval_ms)\"")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
