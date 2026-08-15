# SPDX-License-Identifier: GPL-3.0
# Records what actually leaves the speakers while OBS monitors a tone, so the
# monitoring path can be measured instead of listened to.
#
# The rig, built in s104:
#   - a wasapi_output_capture source on the default render device, monitoring
#     NONE, captures the endpoint mix by loopback -- i.e. what is audible;
#   - the source under test is set MONITOR_ONLY so it never reaches the mix,
#     which leaves the loopback as the only thing feeding the recording;
#   - obs-websocket drives StartRecord/StopRecord and the media restart, so no
#     part of the take depends on clicking in the GUI;
#   - audio_click_meter counts the transients in the result.
#
# What it isolates: everything downstream of OBS' monitor. The mix path is a
# different one -- in s104 a take was clean in the direct recording and had 9
# clicks in the loopback of the same playback.
#
# Traps, both hit in s104:
#   - the loopback captures the WHOLE device, so any other sound (a browser
#     tab) lands in the take and invalidates it. The meter's floor gives it
#     away: a clean take reads median 18 / p95 19, the polluted one read 18/243.
#   - pointing OBS' monitoring at an explicit device that is not the default
#     yields a silent take, because the loopback still watches the default.
#     The meter warns on a silent take; do not read 0 clicks as success.
#
# Prerequisites: obs-websocket enabled (Tools -> WebSocket Server Settings).
# It adds its sources to whatever scene is on program, so an empty collection
# measures the floor and the real one measures the show. Everything it creates
# is named spectra-* and is removed by `cleanup`.
#
# Usage:
#   python obs_audio_loopback.py run [seconds]
#   python obs_audio_loopback.py cleanup
import json
import os
import subprocess
import sys
import tempfile
import time

import websocket

import audio_click_meter

TONE = "spectra-test-tone"
LOOP = "spectra-loopback"
LEAD_S = 3.0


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


def cleanup(o):
    names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
    for n in (TONE, LOOP):
        if n in names:
            o.req("RemoveInput", {"inputName": n})
            print(f"removed {n}")


def run(seconds=30.0):
    o = Obs()
    tone_path = os.path.join(tempfile.gettempdir(), f"spectra-tone-{int(seconds)}s.wav")
    audio_click_meter.make_tone(tone_path, seconds, 48000)

    scene = o.req("GetCurrentProgramScene")["sceneName"]
    names = [i["inputName"] for i in o.req("GetInputList")["inputs"]]
    if TONE in names:
        o.req("RemoveInput", {"inputName": TONE})
    o.req("CreateInput", {
        "sceneName": scene, "inputName": TONE, "inputKind": "ffmpeg_source",
        "inputSettings": {"local_file": tone_path, "is_local_file": True,
                          "looping": False, "close_when_inactive": False,
                          "restart_on_activate": False, "clear_on_media_end": True},
        "sceneItemEnabled": True})
    if LOOP not in names:
        o.req("CreateInput", {
            "sceneName": scene, "inputName": LOOP,
            "inputKind": "wasapi_output_capture",
            "inputSettings": {"device_id": "default"}, "sceneItemEnabled": True})

    o.req("SetInputAudioMonitorType",
          {"inputName": LOOP, "monitorType": "OBS_MONITORING_TYPE_NONE"})
    o.req("SetInputAudioMonitorType",
          {"inputName": TONE, "monitorType": "OBS_MONITORING_TYPE_MONITOR_ONLY"})

    o.req("StartRecord")
    time.sleep(LEAD_S)
    o.req("TriggerMediaInputAction",
          {"inputName": TONE, "mediaAction": "OBS_WEBSOCKET_MEDIA_INPUT_ACTION_RESTART"})
    print(f"tone fired {LEAD_S:.1f} s into the recording; nothing else must sound",
          flush=True)
    time.sleep(seconds + 3.0)
    out = o.req("StopRecord")["outputPath"]
    print(f"recorded: {out}\n")

    audio_click_meter.count(out)
    return 0


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "run"
    if mode == "cleanup":
        cleanup(Obs())
        return 0
    return run(float(sys.argv[2]) if len(sys.argv) > 2 else 30.0)


if __name__ == "__main__":
    raise SystemExit(main())
