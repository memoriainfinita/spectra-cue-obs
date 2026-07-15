# Throwaway spike (loop-counted / loop-from-in-point slice).
# Measures the audible seam of a host-driven loop on a plain OBS Media Source,
# and confirms whether NATIVE looping fires media_ended per loop.
# Does NOT touch spectra. Load in OBS: Tools -> Scripts -> +, pick this file.
#
# Usage:
#   1. Add a Media Source to a scene, point it at an audio (or video) file.
#   2. Load this script, pick that source in the dropdown, set the in-point (ms).
#   3. Press one of the test buttons and listen at the loop boundary.
#   4. Read the log the script writes next to itself: spike_loop_seam.log
#
# Test modes:
#   A restart+seek : on media_ended -> media_restart + media_set_time(in_point)
#                    (the documented, safe path spectra would implement)
#   B seek+resume  : on media_ended -> media_set_time(in_point) + play_pause(false)
#                    (potentially smaller seam; may not re-arm cleanly)
#   NATIVE looping : looping=true, just log every media_ended (expect: none per loop)

import obspython as obs
import time
import os

LOG = os.path.join(obs.script_path(), "spike_loop_seam.log")

g = {
    "source_name": "",
    "in_point": 0,
    "mode": None,          # "A", "B", or "NATIVE"
    "connected": False,
    "t_end": None,         # perf_counter at last media_ended
    "loops": 0,
    "awaiting_resume": False,
}


def logline(msg):
    stamp = time.strftime("%H:%M:%S")
    line = "[{}] {}".format(stamp, msg)
    print(line)
    try:
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(line + "\n")
    except Exception as e:
        print("log write failed: {}".format(e))


def get_source():
    if not g["source_name"]:
        return None
    return obs.obs_get_source_by_name(g["source_name"])  # caller releases


def set_looping(source, value):
    settings = obs.obs_source_get_settings(source)
    obs.obs_data_set_bool(settings, "looping", value)
    # keep the last frame instead of a black flash when we drive the loop ourselves
    obs.obs_data_set_bool(settings, "clear_on_media_end", False)
    obs.obs_data_set_bool(settings, "restart_on_activate", False)
    obs.obs_source_update(source, settings)
    obs.obs_data_release(settings)


def on_media_ended(calldata):
    g["loops"] += 1
    now = time.perf_counter()
    if g["mode"] == "NATIVE":
        logline("NATIVE: media_ended FIRED (loop #{}) -- native looping is NOT gapless-internal here".format(g["loops"]))
        return

    g["t_end"] = now
    g["awaiting_resume"] = True
    source = get_source()
    if not source:
        return
    if g["mode"] == "A":
        obs.obs_source_media_restart(source)
        obs.obs_source_media_set_time(source, g["in_point"])
    elif g["mode"] == "B":
        obs.obs_source_media_set_time(source, g["in_point"])
        obs.obs_source_media_play_pause(source, False)
    obs.obs_source_release(source)
    logline("media_ended (loop #{}) -> mode {} restart/seek issued".format(g["loops"], g["mode"]))


def poll_resume():
    # Fires every few ms; detects when playback resumes past the in-point and
    # reports the wall-clock seam since media_ended.
    if not g["awaiting_resume"] or g["t_end"] is None:
        return
    source = get_source()
    if not source:
        return
    state = obs.obs_source_media_get_state(source)
    t = obs.obs_source_media_get_time(source)
    obs.obs_source_release(source)
    if state == obs.OBS_MEDIA_STATE_PLAYING and t >= g["in_point"] and t < g["in_point"] + 2000:
        seam_ms = (time.perf_counter() - g["t_end"]) * 1000.0
        g["awaiting_resume"] = False
        logline("RESUMED at t={}ms  ->  seam ~= {:.1f} ms (poll-granularity ~5ms)".format(t, seam_ms))


def connect_signal(source):
    if g["connected"]:
        return
    sh = obs.obs_source_get_signal_handler(source)
    obs.signal_handler_connect(sh, "media_ended", on_media_ended)
    g["connected"] = True


def disconnect_signal(source):
    if not g["connected"]:
        return
    sh = obs.obs_source_get_signal_handler(source)
    obs.signal_handler_disconnect(sh, "media_ended", on_media_ended)
    g["connected"] = False


def start(mode):
    source = get_source()
    if not source:
        logline("no source selected named '{}'".format(g["source_name"]))
        return
    g["mode"] = mode
    g["loops"] = 0
    g["awaiting_resume"] = False
    set_looping(source, mode == "NATIVE")
    connect_signal(source)
    obs.obs_source_media_restart(source)
    if mode != "NATIVE" and g["in_point"] > 0:
        obs.obs_source_media_set_time(source, g["in_point"])
    obs.obs_source_release(source)
    logline("=== START mode {} on '{}' in_point={}ms ===".format(mode, g["source_name"], g["in_point"]))


def stop_all():
    source = get_source()
    if source:
        disconnect_signal(source)
        obs.obs_source_media_stop(source)
        obs.obs_source_release(source)
    g["mode"] = None
    g["awaiting_resume"] = False
    logline("=== STOP (total loops observed: {}) ===".format(g["loops"]))


# ---- OBS script hooks ----

def start_a(props, prop):
    start("A")
    return True


def start_b(props, prop):
    start("B")
    return True


def start_native(props, prop):
    start("NATIVE")
    return True


def stop_cb(props, prop):
    stop_all()
    return True


def script_properties():
    props = obs.obs_properties_create()
    p = obs.obs_properties_add_list(props, "source_name", "Media Source",
                                    obs.OBS_COMBO_TYPE_EDITABLE, obs.OBS_COMBO_FORMAT_STRING)
    sources = obs.obs_enum_sources()
    if sources is not None:
        for src in sources:
            sid = obs.obs_source_get_unversioned_id(src)
            if sid == "ffmpeg_source":
                name = obs.obs_source_get_name(src)
                obs.obs_property_list_add_string(p, name, name)
        obs.source_list_release(sources)
    obs.obs_properties_add_int(props, "in_point", "In-point (ms)", 0, 3600000, 10)
    obs.obs_properties_add_button(props, "start_a", "Start A: restart+seek", start_a)
    obs.obs_properties_add_button(props, "start_b", "Start B: seek+resume", start_b)
    obs.obs_properties_add_button(props, "start_native", "Start NATIVE looping (expect no per-loop media_ended)", start_native)
    obs.obs_properties_add_button(props, "stop", "Stop", stop_cb)
    return props


def script_update(settings):
    g["source_name"] = obs.obs_data_get_string(settings, "source_name")
    g["in_point"] = obs.obs_data_get_int(settings, "in_point")


def script_description():
    return ("Spike: measure the loop seam on a plain Media Source and confirm "
            "native-looping media_ended behavior. Writes spike_loop_seam.log next "
            "to the script. Does not touch spectra.")


def script_load(settings):
    obs.timer_add(poll_resume, 5)
    logline("spike loaded; log at {}".format(LOG))


def script_unload():
    obs.timer_remove(poll_resume)
    source = get_source()
    if source:
        disconnect_signal(source)
        obs.obs_source_release(source)
