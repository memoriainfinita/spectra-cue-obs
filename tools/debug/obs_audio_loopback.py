# SPDX-License-Identifier: GPL-3.0
# Records what actually leaves the speakers while OBS monitors a tone, so the
# monitoring path can be measured instead of listened to.
#
# The rig, built in s104:
#   - a wasapi_output_capture source on the default render device, monitoring
#     NONE, captures the endpoint mix by loopback -- i.e. what is audible;
#   - the source under test is set MONITOR_ONLY so it never reaches the mix,
#     which leaves the loopback as the only thing feeding the recording;
#   - the obs capability of the host drives the sources, the recording and the
#     media restart, so no part of the take depends on clicking in the GUI;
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
# Prerequisites: OBS launched with --remote-debugging-port=9222 and the Spectra
# panel open, which is where the bridge token lives. It talked to obs-websocket
# until s127; the host does all of this itself now.
# It adds its sources to whatever scene is on program, so an empty collection
# measures the floor and the real one measures the show. Everything it creates
# is named spectra-* and is removed by `cleanup`.
#
# Usage:
#   python obs_audio_loopback.py run [seconds]
#   python obs_audio_loopback.py cleanup
import os
import sys
import tempfile
import time

import audio_click_meter
from spectra_bridge import ObsCap, Panel

TONE = "spectra-test-tone"
LOOP = "spectra-loopback"
LEAD_S = 3.0


def cleanup(obs):
    names = obs.source_names()
    for n in (TONE, LOOP):
        if n in names:
            obs.call("remove_source", name=n)
            print(f"removed {n}")


def recording_path(obs, before, deadline_s=20.0):
    """The file OBS finished writing, polled rather than read once.

    The stop returns before the muxer is done, so the path is empty for a
    moment and then becomes the new file. `before` is what it said prior to
    recording: reading the previous take's file as this one's is a measurement
    of the wrong thing.
    """
    end = time.time() + deadline_s
    while time.time() < end:
        path = obs.call("last_recording").get("path") or ""
        if path and path != before and os.path.exists(path):
            return path
        time.sleep(0.5)
    raise RuntimeError("OBS never named a new recording")


def run(seconds=30.0):
    obs = ObsCap(Panel())
    tone_path = os.path.join(tempfile.gettempdir(), f"spectra-tone-{int(seconds)}s.wav")
    audio_click_meter.make_tone(tone_path, seconds, 48000)

    env = obs.enumerate()
    scene = env["program_scene"]
    names = obs.source_names()
    if TONE in names:
        obs.call("remove_source", name=TONE)
    obs.call("create_source", scene=scene, name=TONE, kind="ffmpeg_source",
             settings={"local_file": tone_path, "is_local_file": True,
                       "looping": False, "close_when_inactive": False,
                       "restart_on_activate": False, "clear_on_media_end": True})
    if LOOP not in names:
        obs.call("create_source", scene=scene, name=LOOP, kind="wasapi_output_capture",
                 settings={"device_id": "default"})

    obs.call("set_source_monitoring", source=LOOP, monitoring="none")
    obs.call("set_source_monitoring", source=TONE, monitoring="monitor_only")

    before = obs.call("last_recording").get("path") or ""
    obs.call("set_recording", active=True)
    time.sleep(LEAD_S)
    obs.call("restart_media", source=TONE)
    print(f"tone fired {LEAD_S:.1f} s into the recording; nothing else must sound",
          flush=True)
    time.sleep(seconds + 3.0)
    obs.call("set_recording", active=False)
    out = recording_path(obs, before)
    print(f"recorded: {out}\n")

    audio_click_meter.count(out)
    return 0


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "run"
    if mode == "cleanup":
        cleanup(ObsCap(Panel()))
        return 0
    return run(float(sys.argv[2]) if len(sys.argv) > 2 else 30.0)


if __name__ == "__main__":
    raise SystemExit(main())
