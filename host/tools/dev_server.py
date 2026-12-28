# SPDX-License-Identifier: GPL-3.0
# Dev-only stand-in for the bridge: serves host/data/ui with a fake token,
# a canned snapshot and a slow SSE heartbeat, so the UI runs in a normal
# browser without OBS. Not part of the plugin.
# set_button / set_button_grid mutate the snapshot and emit show_edited over
# SSE like the real bridge, so the update path (show_edited -> resync ->
# applySnapshot -> render) is exercised offline. Other commands stay canned.
# The snapshot mutates across probes: restart the server between test runs.
import http.server, json, os, time, copy, threading
import urllib.parse
import io, wave, struct, math

def _fixture_wav(ms=500, hz=8000, freq=220):
    n = int(hz * ms / 1000)
    buf = io.BytesIO()
    w = wave.open(buf, "wb")
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(hz)
    frames = bytearray()
    for i in range(n):
        # Left: base tone. Right: octave up at half amplitude, so the two lanes
        # are visibly different in split view.
        left = int(0.6 * 32767 * math.sin(2 * math.pi * freq * i / hz))
        right = int(0.3 * 32767 * math.sin(2 * math.pi * freq * 2 * i / hz))
        frames += struct.pack("<hh", left, right)
    w.writeframes(bytes(frames))
    w.close()
    return buf.getvalue()

FIXTURE_WAV = _fixture_wav()


def _peaks(query):
    """The /api/peaks answer over the fixture, in the shape plugin_main.cpp gives."""
    q = {k: int(v[0]) for k, v in urllib.parse.parse_qs(query).items() if k != "cue"}
    with wave.open(io.BytesIO(FIXTURE_WAV)) as w:
        rate, chans, length = w.getframerate(), w.getnchannels(), w.getnframes()
        samples = struct.unpack("<%dh" % (length * chans), w.readframes(length))
    start, end, bins, ch = q.get("from", 0), q.get("to", -1), q.get("bins", 800), q.get("ch", -1)
    if end < 0:
        end = length
    lanes = range(chans) if ch < 0 else [ch]
    out = []
    for i in range(bins):
        a = start + (end - start) * i // bins
        b = max(a + 1, start + (end - start) * (i + 1) // bins)
        span = [samples[f * chans + c] / 32768 for f in range(a, min(b, length)) for c in lanes]
        out.append([min(span), max(span)] if span else [0, 0])
    return {"version": "fixture", "rate": rate, "length": length, "channels": chans, "bins": out}

UI = os.path.join(os.path.dirname(__file__), "..", "data", "ui")
PLUGINS_DIR = os.path.join(os.path.dirname(__file__), "fixtures", "plugins")
# Mirrors what the bridge's plugins_json emits. `enabled` is mutated by the
# lifecycle commands below, like enabled_plugins in settings.json.
PLUGINS = [
    {"id": "broken-plugin", "name": "Broken plugin", "version": "1.0.0",
     "author": "spectra", "description": "Throws in activate.",
     "entrypoint": "main.mjs", "loadable": True, "error": "", "enabled": False},
    {"id": "bad-view-plugin", "name": "Bad view plugin", "version": "1.0.0",
     "author": "spectra", "description": "Views that throw.",
     "entrypoint": "main.mjs", "loadable": True, "error": "", "enabled": False},
    {"id": "probe-plugin", "name": "Probe plugin", "version": "1.0.0",
     "author": "spectra", "description": "Fixture used by the offline probe.",
     "entrypoint": "main.mjs", "loadable": True, "error": "", "enabled": False},
    # Mirrors what scan_plugins reports when a manifest names a capability the
    # registry does not offer. No folder on disk: the point is the listing.
    {"id": "wants-laser", "name": "wants-laser", "version": "1.0.0",
     "author": "spectra", "description": "Declares a capability this build lacks.",
     "entrypoint": "main.mjs", "loadable": False,
     "error": "needs a capability this build does not have: laser", "enabled": False},
    {"id": "unloadable-plugin", "name": "unloadable-plugin", "version": "",
     "author": "", "description": "", "entrypoint": "",
     "loadable": False, "error": "manifest.json is not valid JSON", "enabled": False},
]
TOKEN = "devtoken"
LAST_POST = {}   # last command received, exposed at /api/lastpost for drag probes
PREVIEW = {"active": False, "cue_id": "", "playing": False,
           "position_ms": 0, "duration_ms": 0}   # simulated warp-preview transport
LOCK = threading.Lock()
GENERATION = 0   # bumped on every mutating command -> SSE emits show_edited
LEARN = {"armed": False, "captured": None}   # simulated MIDI/OSC learn for probes
PENDING_EVENTS = []   # dev-only: _emit_event pushes here, the SSE loop drains it
# Per-client queues, drained only by the stream that carries that client id.
# A single global list would let the first stream swallow the other panel's
# events, and the isolation a capability event is supposed to have would pass
# by accident.
PENDING_BY_CLIENT = {}
# Capability state, mirroring the host: plugin data by id, and listeners keyed
# by (client, plugin, ref) exactly like MidiCapability.
CAP_STORE = {}
# What plugins declared, keyed by (plugin, id). Deliberately NOT cleared when a
# client goes: a declaration outliving its panel is the behaviour under test, and
# a fixture that dropped them would make the probe pass on the fixture.
CAP_DECLARED = {}
MAX_DECLARATIONS_PER_PLUGIN = 64
CAP_LISTENERS = []
CAP_SENT_MIDI = []
CAP_OBS_CALLS = []
CAP_MIDI_PORTS = ["Fixture Port", "Second Port"]
CAP_SCENES = ["Fixture Main", "Fixture Interval"]


def _push_to_client(client, payload):
    if not client:
        return
    PENDING_BY_CLIENT.setdefault(client, []).append(payload)


def _cap_event(client, plugin, capability, ref, payload):
    _push_to_client(client, {"type": "plugin_event", "plugin": plugin,
                             "capability": capability, "ref": ref, "payload": payload})


_TRIGGER_SOURCE_KINDS = ("midi_note", "midi_cc", "midi_pc", "osc")
_TRIGGER_ACTION_KINDS = ("transport", "cue", "action_button", "command")
_FEEDBACK_STATE_KINDS = ("cue", "transport", "action_button")
_MIDI_TYPES = ("note_on", "note_off", "cc", "program_change")


def _declared_ids(plugin):
    return [k[1] for k in CAP_DECLARED if k[0] == plugin]


def _declare_reserve(plugin, decl_id):
    if decl_id in _declared_ids(plugin):
        return True   # replacing costs nothing, same as the host
    return len(_declared_ids(plugin)) < MAX_DECLARATIONS_PER_PLUGIN


def _declare_call(plugin, method, args):
    # Mirrors DeclareCapability: the same refusals, so a probe that drives the
    # panel offline exercises the same branches it would live.
    if method == "undeclare":
        key = (plugin, args.get("id") or "")
        if key not in CAP_DECLARED:
            return {"ok": False, "error": "not_found"}
        del CAP_DECLARED[key]
        return {"ok": True, "result": None}

    decl_id = args.get("id") or ""
    if not decl_id:
        return {"ok": False, "error": "bad_args"}

    if method == "trigger":
        src = args.get("source") or {}
        act = args.get("action") or {}
        if src.get("kind") not in _TRIGGER_SOURCE_KINDS:
            return {"ok": False, "error": "bad_args"}
        if src.get("kind") == "osc" and not src.get("address"):
            return {"ok": False, "error": "bad_args"}
        if act.get("kind") not in _TRIGGER_ACTION_KINDS:
            return {"ok": False, "error": "bad_args"}
        # The host asks action_to_command whether this body renders a command;
        # the only kind that can come back empty is "command" with no command.
        if act.get("kind") == "command" and not (act.get("params") or {}).get("command"):
            return {"ok": False, "error": "bad_args"}
        entry = {"kind": "trigger", "source": src, "action": act}
    elif method == "feedback":
        st = args.get("state") or {}
        if st.get("kind") not in _FEEDBACK_STATE_KINDS:
            return {"ok": False, "error": "bad_args"}
        if not args.get("port"):
            return {"ok": False, "error": "bad_args"}
        if args.get("type", "note_on") not in _MIDI_TYPES:
            return {"ok": False, "error": "bad_args"}
        entry = {"kind": "feedback", "state": st, "port": args.get("port")}
    else:
        return {"ok": False, "error": "unknown_method"}

    if not _declare_reserve(plugin, decl_id):
        return {"ok": False, "error": "too_large"}
    CAP_DECLARED[(plugin, decl_id)] = entry
    return {"ok": True, "result": None}


def _drop_declarations(plugin_id):
    # What caps_.release("", id) does in the host. Without it the probe's
    # "disabling clears them" half would measure a stand-in that never clears,
    # and would pass against any code at all.
    for key in [k for k in CAP_DECLARED if k[0] == plugin_id]:
        del CAP_DECLARED[key]


def _plugin_call(cmd):
    """The bridge's plugin_call, faithfully enough to probe the panel half."""
    client = cmd.get("client", "")
    plugin = cmd.get("plugin", "")
    capability = cmd.get("capability", "")
    method = cmd.get("method", "")
    ref = cmd.get("ref", "")
    args = cmd.get("args") or {}
    # Owner first, like CapabilityRegistry::dispatch: an untaggable resource
    # could never be closed.
    if not client or not plugin:
        return {"ok": False, "error": "bad_call"}
    if capability not in ("store", "obs", "midi", "http",
                          "udp", "tcp", "fs", "process", "serial", "declare"):
        return {"ok": False, "error": "unknown_capability"}
    if method == "close":
        if not ref:
            return {"ok": False, "error": "bad_args"}
        CAP_LISTENERS[:] = [l for l in CAP_LISTENERS
                            if not (l["client"] == client and l["plugin"] == plugin
                                    and l["ref"] == ref)]
        return {"ok": True, "result": None}

    if capability == "declare":
        return _declare_call(plugin, method, args)

    if capability == "store":
        if method == "get":
            return {"ok": True, "result": CAP_STORE.get(plugin, {})}
        if method == "set":
            data = args.get("data")
            if not isinstance(data, dict):
                return {"ok": False, "error": "bad_args"}
            CAP_STORE[plugin] = data
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "obs":
        if method == "enumerate":
            return {"ok": True, "result": {"scenes": CAP_SCENES, "scene_sources": {},
                                           "audio_sources": [], "source_filters": {},
                                           "hotkeys": []}}
        if method in ("set_scene", "set_muted", "set_recording"):
            CAP_OBS_CALLS.append({"op": method, **args})
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "midi":
        if method == "ports":
            return {"ok": True, "result": {"ports": CAP_MIDI_PORTS}}
        if method == "send":
            port = args.get("port")
            data = args.get("bytes")
            if not isinstance(port, str) or not isinstance(data, list) or not data:
                return {"ok": False, "error": "bad_args"}
            for b in data:
                if not isinstance(b, int) or b < 0 or b > 255:
                    return {"ok": False, "error": "bad_args"}
            CAP_SENT_MIDI.append({"port": port, "bytes": data})
            return {"ok": True, "result": None}
        if method == "listen":
            if not ref:
                return {"ok": False, "error": "bad_args"}
            for l in CAP_LISTENERS:
                if l["client"] == client and l["plugin"] == plugin and l["ref"] == ref:
                    return {"ok": True, "result": None}
            CAP_LISTENERS.append({"client": client, "plugin": plugin, "ref": ref,
                                  "port": args.get("port", "")})
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "http":
        if method != "request":
            return {"ok": False, "error": "unknown_method"}
        if not ref or not isinstance(args.get("url"), str) or not args.get("url"):
            return {"ok": False, "error": "bad_args"}
        # Answers later, like the real one: a fake that replied inline would
        # never show an ordering bug.
        def reply():
            time.sleep(0.15)
            with LOCK:
                _cap_event(client, plugin, "http", ref,
                           {"status": 200, "body": "fixture body for " + args["url"],
                            "error": ""})
        threading.Thread(target=reply, daemon=True).start()
        return {"ok": True, "result": None}

    # Faked, not implemented: the probe measures the panel half -- that a ref is
    # minted before the call, that events reach the handler that opened them and
    # that close unregisters it. Real sockets and real processes are the live
    # smoke's job, and a probe that opened them would be testing the OS.
    if capability == "udp":
        if method == "send":
            if not isinstance(args.get("data"), list):
                return {"ok": False, "error": "bad_args"}
            return {"ok": True, "result": None}
        if method == "listen":
            port = args.get("port")
            if not ref or not isinstance(port, int):
                return {"ok": False, "error": "bad_args"}
            # One datagram back, so the probe can assert the handler ran with
            # the bytes it was given rather than merely that no error came out.
            def datagram():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "udp", ref,
                               {"host": "127.0.0.1", "port": 55555, "data": [1, 2, 3]})
            threading.Thread(target=datagram, daemon=True).start()
            return {"ok": True, "result": {"port": port}}
        if method in ("join", "leave"):
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "tcp":
        if method == "connect":
            if not ref:
                return {"ok": False, "error": "bad_args"}
            def stream():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "tcp", ref, {"event": "connected"})
                    _cap_event(client, plugin, "tcp", ref,
                               {"event": "data", "data": [79, 75]})
            threading.Thread(target=stream, daemon=True).start()
            return {"ok": True, "result": None}
        if method == "write":
            if not isinstance(args.get("data"), list):
                return {"ok": False, "error": "bad_args"}
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "fs":
        if method == "list":
            return {"ok": True,
                    "result": {"entries": [{"name": "a.txt", "dir": False, "size": 2}]}}
        if method == "read":
            if not ref:
                return {"ok": False, "error": "bad_args"}
            def chunks():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "fs", ref,
                               {"path": args.get("path", ""), "seq": 0, "data": [104, 105]})
                    _cap_event(client, plugin, "fs", ref,
                               {"path": args.get("path", ""), "eof": True, "total": 2})
            threading.Thread(target=chunks, daemon=True).start()
            return {"ok": True, "result": None}
        if method == "write":
            data = args.get("data")
            if not ref or not isinstance(data, list):
                return {"ok": False, "error": "bad_args"}
            def written():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "fs", ref,
                               {"path": args.get("path", ""), "written": len(data)})
            threading.Thread(target=written, daemon=True).start()
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "process":
        if method == "spawn":
            if not ref or not isinstance(args.get("program"), str) or not args.get("program"):
                return {"ok": False, "error": "bad_args"}
            def life():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "process", ref,
                               {"event": "started", "pid": 4242})
                    _cap_event(client, plugin, "process", ref,
                               {"event": "stdout", "data": [104, 105]})
                    _cap_event(client, plugin, "process", ref,
                               {"event": "exited", "code": 0})
            threading.Thread(target=life, daemon=True).start()
            return {"ok": True, "result": None}
        if method in ("write", "kill"):
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "serial":
        if method == "list":
            return {"ok": True,
                    "result": {"ports": [{"path": "COM3", "name": "Fake port (COM3)"}]}}
        if method == "open":
            path = args.get("path")
            if not ref or not isinstance(path, str) or not path.upper().startswith("COM"):
                return {"ok": False, "error": "bad_args"}
            def line():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "serial", ref, {"event": "open"})
                    _cap_event(client, plugin, "serial", ref,
                               {"event": "data", "data": [79, 75, 13]})
            threading.Thread(target=line, daemon=True).start()
            return {"ok": True, "result": None}
        if method == "write":
            if not isinstance(args.get("data"), list):
                return {"ok": False, "error": "bad_args"}
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    return {"ok": False, "error": "unknown_capability"}
# Cue ids the SSE ticker drives with cue_progress. Defaults to the historical
# ["c1"] so every existing probe behaves identically; _set_live/transport
# handlers below rewrite it so stopped/paused cues are not resurrected by a tick.
TICK_IDS = ["c1"]
SNAPSHOT = {
    "show": {"format_version": 3, "name": "Dev Show", "active_list_id": "L",
             "active_set_id": "SET1",
             "button_sets": [
                 {"id": "SET1", "name": "Set 1", "rows": 4, "cols": 6, "pages": 2,
                  "layout": [
                      {"page": 0, "row": 0, "col": 0, "cue_ref": "c1"},
                      {"page": 0, "row": 1, "col": 2, "key": "q",
                       "cue": {"id": "own1", "number": "9", "name": "Blip", "type": "audio",
                               "params": {"file": "beep.wav", "sends": [{"bus": "main", "level": 1.0}]}}}]}],
             "buses": [
                 {"id": "main", "name": "Main", "volume": 1.0, "mute": False,
                  "routing": {"tracks": 63, "monitoring": "none"}},
                 {"id": "bus-fx", "name": "FX", "volume": 0.5, "mute": False,
                  "routing": {"tracks": 3, "monitoring": "none"}}],
             "osc_destinations": [],
             "midi_destinations": [],
             "http_destinations": [],
             "triggers": [],
             "feedback": [],
             "lists": [{"id": "L", "name": "Main", "cues": [
                 # color set: the row must wear it as its background (color probe)
                 {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
                  "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "color": 16746496,
                  "children": [], "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0}},
                 {"id": "c2", "number": "2", "name": "Titles", "type": "video",
                  "target": "video/clip.mp4", "pre_wait_ms": 500, "post_wait_ms": 0,
                  "next_action": "trigger_after_end", "armed": True, "group_mode": "none",
                  "children": [], "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0}}
                 ,{"id": "g1", "number": "3", "name": "Scene", "type": "group",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "timeline",
                  "params": {}, "children": [
                     {"id": "g1a", "number": "3.1", "name": "Bed", "type": "audio",
                      "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                      "next_action": "do_nothing", "armed": True, "group_mode": "none",
                      "children": [], "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0}},
                     {"id": "g1b", "number": "3.2", "name": "Hit", "type": "audio",
                      "target": "audio/loop.wav", "pre_wait_ms": 1000, "post_wait_ms": 0,
                      "next_action": "do_nothing", "armed": True, "group_mode": "none",
                      "children": [],
                      # existing in-point: a left-drag can both advance and restore it
                      "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0, "media_in_ms": 500}}]}
                 ,{"id": "f1", "number": "4", "name": "Fade out intro", "type": "control",
                  "target": "c1", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [],
                  "params": {"action": "fade", "param": "", "to": 0.0,
                             "curve": "linear", "stop_target": True}}
                 ,{"id": "i1", "number": "5", "name": "Logo still", "type": "image",
                  "target": "image/logo.png", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {}}
                 ,{"id": "o1", "number": "6", "name": "Switch to Cam", "type": "obs",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {"action": "set_scene", "scene": "Main"}}
                 ,{"id": "osc1", "number": "7", "name": "To lights", "type": "osc",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {"address": "/", "args": []}}
                 ,{"id": "midi1", "number": "8", "name": "To synth", "type": "midi",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {"messages": []}}
                 ,{"id": "http1", "number": "9", "name": "To webhook", "type": "http",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {"method": "GET", "path": "/", "headers": [], "body": ""}}]}]},
    # g1b preselected: the inspector shows a media cue (Media in/out fields) and
    # the Timeline tab still resolves via the ancestor group (option B).
    # g1b seeded live so its row renders a draggable progress bar (seek probe).
    "live": [{"cue_id": "g1b", "state": "running", "paused": False}],
    "armed": None,   # Load to Time target; set by seek_cue on a stopped cue
    "playheads": {"L": "g1b"}, "active_list_id": "L", "active_set_id": "SET1",
    "broken": ["c2"], "transport_paused": False,
    # c1 over a minute: the list must render it as m:ss (timefmt probe).
    # g1 has NO entry: its total is indefinite (as if a child were broken), so
    # the ruler-scrub probe exercises the indefinite-group seek path.
    "durations": {"c1": 83500, "g1a": 3000, "g1b": 3000},
    "natural_durations": {"c1": 83500, "g1a": 3000, "g1b": 3000},
    "modified": True, "undo_label": "Add cue 3", "redo_label": None,
    "show_path": "C:/shows/demo.spectra",
    # bus-fx native volume (0.3) deliberately differs from persisted (0.5): native wins.
    # bus-fx native balance 0.25: the balance slider must read it (native wins).
    "bus_levels": {"main": {"volume": 1.0, "mute": False, "balance": 0.0},
                   "bus-fx": {"volume": 0.3, "mute": False, "balance": 0.25}},
}

DESCRIPTORS = {
    "audio": {"schema_version": 1, "default_fade_param": "volume", "properties": [
        {"key": "file", "label": "Audio file", "kind": "file",
         "extra": {"filters": "*.wav *.mp3 *.flac *.ogg *.m4a"}},
        {"key": "sends", "label": "Sends", "kind": "sends", "extra": {}},
        {"key": "volume", "label": "Volume", "kind": "fader", "extra": {}},
        {"key": "loop", "label": "Loop", "kind": "bool", "extra": {}},
        {"key": "play_count", "label": "Play count", "kind": "number",
         "extra": {"min": 1, "show_when": {"loop": False}}},
        {"key": "loop_count", "label": "Loop count", "kind": "number",
         "extra": {"min": 0, "show_when": {"loop": True}}},
        {"key": "rate", "label": "Speed (1 = normal; pitch shifts)", "kind": "number", "extra": {"min": 0.1, "max": 2.0}},
        {"key": "media_in_ms", "label": "Media in (ms)", "kind": "number", "extra": {"min": 0}}]},
    "video": {"schema_version": 1, "default_fade_param": "opacity", "properties": [
        {"key": "file", "label": "Video file", "kind": "file",
         "extra": {"filters": "*.mp4 *.mkv *.mov *.webm"}},
        {"key": "sends", "label": "Sends", "kind": "sends", "extra": {}},
        {"key": "volume", "label": "Volume", "kind": "fader", "extra": {}},
        {"key": "loop", "label": "Loop", "kind": "bool", "extra": {}},
        {"key": "play_count", "label": "Play count", "kind": "number",
         "extra": {"min": 1, "show_when": {"loop": False}}},
        {"key": "loop_count", "label": "Loop count", "kind": "number",
         "extra": {"min": 0, "show_when": {"loop": True}}},
        {"key": "rate", "label": "Speed (1 = normal; pitch shifts)", "kind": "number", "extra": {"min": 0.1, "max": 2.0}},
        {"key": "media_in_ms", "label": "Media in (ms)", "kind": "number", "extra": {"min": 0}},
        {"key": "x", "label": "X (px)", "kind": "number", "extra": {}},
        {"key": "y", "label": "Y (px)", "kind": "number", "extra": {}},
        {"key": "scale", "label": "Scale (x)", "kind": "number", "extra": {"min": 0.0}},
        {"key": "rotation", "label": "Rotation (deg)", "kind": "number", "extra": {}},
        {"key": "opacity", "label": "Opacity (0-1)", "kind": "number", "extra": {"min": 0.0, "max": 1.0}},
        {"key": "anchor", "label": "Anchor", "kind": "enum",
         "extra": {"values": ["top_left", "center", "bottom_right"]}},
        {"key": "fill", "label": "Fill mode", "kind": "enum",
         "extra": {"values": ["fit", "fill", "stretch"]}}]},
    "image": {"schema_version": 1, "default_fade_param": "opacity", "properties": [
        {"key": "file", "label": "Image file", "kind": "file",
         "extra": {"filters": "*.png *.jpg *.jpeg *.bmp *.gif *.webp"}},
        {"key": "x", "label": "X (px)", "kind": "number", "extra": {}},
        {"key": "y", "label": "Y (px)", "kind": "number", "extra": {}},
        {"key": "scale", "label": "Scale (x)", "kind": "number", "extra": {"min": 0.0}},
        {"key": "rotation", "label": "Rotation (deg)", "kind": "number", "extra": {}},
        {"key": "opacity", "label": "Opacity (0-1)", "kind": "number", "extra": {"min": 0.0, "max": 1.0}},
        {"key": "anchor", "label": "Anchor", "kind": "enum",
         "extra": {"values": ["top_left", "center", "bottom_right"]}},
        {"key": "fill", "label": "Fill mode", "kind": "enum",
         "extra": {"values": ["fit", "fill", "stretch"]}}]},
    "control": {"schema_version": 1, "default_fade_param": None, "properties": [
        {"key": "target_cue", "label": "Target cue", "kind": "cue", "extra": {}},
        {"key": "action", "label": "Action", "kind": "enum",
         "extra": {"values": ["fade", "start", "stop", "pause", "resume", "devamp"]}},
        {"key": "fade_time", "label": "Fade time", "kind": "duration",
         "extra": {"show_when": {"action": ["fade", "start"]}}},
        {"key": "param", "label": "Param to fade", "kind": "enum",
         "extra": {"values": ["", "volume", "opacity"], "show_when": {"action": "fade"}}},
        {"key": "to", "label": "Fade to", "kind": "fader",
         "extra": {"show_when": {"action": "fade"}}},
        {"key": "curve", "label": "Curve", "kind": "enum",
         "extra": {"values": ["linear", "ease_in", "ease_out", "s_curve"],
                   "show_when": {"action": ["fade", "start"]}}},
        {"key": "stop_target", "label": "Stop target at end", "kind": "bool",
         "extra": {"show_when": {"action": "fade"}}}]},
    "obs": {"schema_version": 1, "default_fade_param": None, "properties": [
        {"key": "action", "label": "Action", "kind": "enum",
         "extra": {"values": ["set_scene", "show_source", "hide_source", "mute", "unmute",
                              "enable_filter", "disable_filter", "transition",
                              "rec_start", "rec_stop", "stream_start", "stream_stop",
                              "trigger_hotkey"]}},
        {"key": "scene", "label": "Scene", "kind": "obs_scene",
         "extra": {"show_when": {"action": ["set_scene", "show_source", "hide_source", "transition"]}}},
        {"key": "source", "label": "Source", "kind": "obs_source",
         "extra": {"depends_on": "scene",
                   "show_when": {"action": ["show_source", "hide_source", "mute", "unmute",
                                            "enable_filter", "disable_filter"]}}},
        {"key": "filter", "label": "Filter", "kind": "obs_filter",
         "extra": {"depends_on": "source",
                   "show_when": {"action": ["enable_filter", "disable_filter"]}}},
        {"key": "hotkey", "label": "Hotkey", "kind": "obs_hotkey",
         "extra": {"show_when": {"action": "trigger_hotkey"}}}]},
    "osc": {"schema_version": 1, "default_fade_param": None, "properties": [
        {"key": "destination", "label": "Destination", "kind": "osc_destination", "extra": {}},
        {"key": "address", "label": "Address", "kind": "string", "extra": {}},
        {"key": "args", "label": "Arguments", "kind": "osc_args", "extra": {}}]},
    "http": {"schema_version": 1, "default_fade_param": None, "properties": [
        {"key": "destination", "label": "Destination", "kind": "http_destination", "extra": {}},
        {"key": "method", "label": "Method", "kind": "enum",
         "extra": {"values": ["GET", "POST", "PUT", "PATCH", "DELETE"]}},
        {"key": "path", "label": "Path", "kind": "string", "extra": {}},
        {"key": "headers", "label": "Headers", "kind": "http_headers", "extra": {}},
        {"key": "body", "label": "Body", "kind": "text", "extra": {}}]},
    "midi": {"schema_version": 1, "default_fade_param": None, "properties": [
        {"key": "destination", "label": "Destination", "kind": "midi_destination", "extra": {}},
        {"key": "messages", "label": "Messages", "kind": "midi_messages", "extra": {}}]},
}

OBS_ENV = {
    "scenes": ["Main", "Cam"],
    "scene_sources": {"Main": ["Cam1", "Logo"], "Cam": ["Cam1"]},
    "audio_sources": ["Mic"],
    "source_filters": {"Cam1": ["Blur", "Color"]},
    "hotkeys": [{"name": "OBSBasic.StartRecording", "description": "Start Recording"}],
}

def _replace_cue(cues, cue):
    for i, c in enumerate(cues):
        if c.get("id") == cue.get("id"):
            cues[i] = {**c, **cue}
            return True
        if _replace_cue(c.get("children", []), cue):
            return True
    return False


# --- plural cue commands -----------------------------------------------------
# The panel's only offline counterpart. These have to behave like the bridge or
# a probe passes while measuring this file instead of the product.

def _active_cues():
    show = SNAPSHOT["show"]
    for lst in show["lists"]:
        if lst["id"] == show.get("active_list_id", lst["id"]):
            return lst["cues"]
    return show["lists"][0]["cues"]


def _is_media(cue):
    return cue.get("type") in ("audio", "video")


def _duration_to_media_out(cue):
    """What the core does with the duration of a media cue (show_io.cpp)."""
    if _is_media(cue) and cue.get("duration_ms") is not None:
        p = dict(cue.get("params") or {})
        p["media_out_ms"] = round(p.get("media_in_ms", 0)
                                  + cue.pop("duration_ms") * (p.get("rate") or 1))
        cue["params"] = p


def _find_cue(cues, cue_id):
    for c in cues:
        if c.get("id") == cue_id:
            return c
        hit = _find_cue(c.get("children", []), cue_id)
        if hit:
            return hit
    return None


def _take_cue(cues, cue_id):
    for i, c in enumerate(cues):
        if c.get("id") == cue_id:
            return cues.pop(i)
        got = _take_cue(c.get("children", []), cue_id)
        if got:
            return got
    return None


def _subtree_ids(cue):
    out = [cue.get("id")]
    for ch in cue.get("children", []):
        out += _subtree_ids(ch)
    return out


def _normalize_ids(ids):
    """Drop ids that already travel inside another one, like need_cue_ids."""
    owned = set()
    for i in ids:
        c = _find_cue(_active_cues(), i)
        if c:
            owned |= set(_subtree_ids(c)[1:])
    return [i for i in ids if i not in owned]


def _insert_cue(loc, cue):
    cues = _active_cues()
    parent_id = loc.get("parent_id") or ""
    target = cues
    if parent_id:
        p = _find_cue(cues, parent_id)
        if p is None:
            return False
        target = p.setdefault("children", [])
    idx = int(loc.get("index", len(target)))
    target.insert(max(0, min(idx, len(target))), cue)
    return True


def _emit_playhead(cue_id, cause):
    # Called from do_POST, which already holds LOCK. threading.Lock is not
    # reentrant, so taking it again here deadlocks the request.
    SNAPSHOT["playheads"]["L"] = cue_id
    PENDING_EVENTS.append({"type": "playhead_moved", "list_id": "L",
                           "cue_id": cue_id, "cause": cause})


def _same(s, p, r, c):
    return s.get("page") == p and s.get("row") == r and s.get("col") == c


def _without(layout, p, r, c):
    return [s for s in layout if not _same(s, p, r, c)]


def _active_set(cmd):
    show = SNAPSHOT["show"]
    sid = cmd.get("set_id") or show.get("active_set_id")
    for s in show.get("button_sets", []):
        if s["id"] == sid:
            return s
    return show["button_sets"][0]


def apply_set_button(cmd):
    target = _active_set(cmd)
    layout = target.get("layout", [])
    action = cmd.get("action")
    p, r, c = cmd.get("page"), cmd.get("row"), cmd.get("col")
    if action == "create":
        t = cmd.get("type", "audio")
        # Owned cue mirrors the bridge cue_to_json shape (show_io.cpp:162-183);
        # params = default_params of the type.
        default_params = {
            "audio": {"file": "", "sends": [{"bus": "main", "level": 1.0}], "volume": 1.0, "loop": False, "play_count": 1, "rate": 1.0},
            "video": {"file": "", "sends": [{"bus": "main", "level": 1.0}], "volume": 1.0, "loop": False, "play_count": 1, "rate": 1.0,
                      "x": 0.0, "y": 0.0, "scale": 1.0, "rotation": 0.0, "opacity": 1.0,
                      "anchor": "center", "fill": "fit"},
            "image": {"x": 0.0, "y": 0.0, "scale": 1.0, "rotation": 0.0,
                      "opacity": 1.0, "anchor": "center", "fill": "fit"},
        }.get(t, {})
        owned = {"id": f"own_{p}_{r}_{c}", "number": str(90 + len(layout)),
                 "name": "", "notes": "", "color": 0, "type": t, "target": "",
                 "pre_wait_ms": 0, "post_wait_ms": 0,
                 "next_action": "do_nothing", "retrigger": "restart",
                 "armed": True, "group_mode": "none",
                 "children": [], "params": default_params}
        target["layout"] = _without(layout, p, r, c) + [
            {"page": p, "row": r, "col": c, "key": "", "cue": owned}]
    elif action == "remove":
        target["layout"] = _without(layout, p, r, c)
    elif action == "assign_ref":
        target["layout"] = _without(layout, p, r, c) + [
            {"page": p, "row": r, "col": c, "key": "", "cue_ref": cmd.get("cue_id")}]
    elif action == "move":
        tp, tr, tc = cmd.get("to_page"), cmd.get("to_row"), cmd.get("to_col")
        src = next((s for s in layout if _same(s, p, r, c)), None)
        if src:
            dst = next((s for s in layout if _same(s, tp, tr, tc)), None)
            nxt = _without(_without(layout, p, r, c), tp, tr, tc)
            nxt.append({**src, "page": tp, "row": tr, "col": tc})
            if dst:
                nxt.append({**dst, "page": p, "row": r, "col": c})
            target["layout"] = nxt
    elif action == "set_key":
        key = cmd.get("key", "")
        new = []
        for s in layout:
            if _same(s, p, r, c):
                new.append({**s, "key": key})
            elif key and s.get("key") == key:
                new.append({**s, "key": ""})
            else:
                new.append(s)
        target["layout"] = new


def apply_set_button_grid(cmd):
    target = _active_set(cmd)
    if "rows" in cmd:
        target["rows"] = cmd["rows"]
    if "cols" in cmd:
        target["cols"] = cmd["cols"]
    if "pages" in cmd:
        target["pages"] = cmd["pages"]


# What /api/host_status reports under "settings" and the host keeps on disk.
APP_SETTINGS = {"panic_fade_ms": 500, "autosave_interval_ms": 60000,
                "default_monitoring": "none", "network_port": 4470,
                "osc_input_port": 9000}

class H(http.server.SimpleHTTPRequestHandler):
    # On Windows, mimetypes may map .js to text/plain via the registry, which
    # blocks ES modules. Pin the ones the UI needs.
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".js": "text/javascript", ".mjs": "text/javascript",
                      ".json": "application/json"}

    def __init__(self, *a, **kw):
        super().__init__(*a, directory=UI, **kw)

    def _json(self, obj):
        body = json.dumps(obj).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _token_rejected(self):
        # Lenient on purpose: probes that predate the token send none at all and
        # must keep working. What IS checked is a token that is present and
        # wrong, which is the real case -- a tab left open across a restart,
        # still sending the token the previous bridge minted for it.
        sent = self.headers.get("X-Spectra-Token")
        if sent is None and "token=" in self.path:
            sent = urllib.parse.parse_qs(
                urllib.parse.urlparse(self.path).query).get("token", [None])[0]
        if sent is None or sent == TOKEN:
            return False
        body = b'{"ok":false,"error":"forbidden"}'
        self.send_response(403)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
        return True

    def do_GET(self):
        if self.path.startswith("/api/") and self._token_rejected():
            return
        if self.path.startswith("/api/lastpost"):
            self._json(LAST_POST); return
        if self.path.startswith("/api/media"):
            self.send_response(200)
            self.send_header("Content-Type", "audio/wav")
            self.send_header("Content-Length", str(len(FIXTURE_WAV)))
            self.end_headers()
            self.wfile.write(FIXTURE_WAV)
            return
        if self.path.startswith("/api/snapshot"):
            with LOCK:
                self._json(copy.deepcopy(SNAPSHOT))
        elif self.path.startswith("/api/descriptors"):
            self._json(DESCRIPTORS)
        elif self.path.startswith("/api/obs_environment"):
            self._json(OBS_ENV)
        elif self.path.startswith("/api/peaks"):
            self._json(_peaks(urllib.parse.urlsplit(self.path).query))
        elif self.path.startswith("/api/midi_ports"):
            self._json({"ports": []})   # no MIDI hardware behind the mock
        elif self.path.startswith("/api/host_status"):
            # What the host could not do at startup. SPECTRA_DEV_OSC_DOWN=<port>
            # plays the case a probe cannot otherwise reach: the real failure
            # needs another program already holding the OSC port.
            down = os.environ.get("SPECTRA_DEV_OSC_DOWN", "")
            with LOCK:
                self._json({"osc_input": {"active": not down,
                                          "port": int(down) if down else 9000},
                            "settings": dict(APP_SETTINGS)})
        elif self.path.startswith("/api/plugins"):
            with LOCK:
                self._json(copy.deepcopy(PLUGINS))
        elif self.path.startswith("/plugins/"):
            # Same shape as the bridge: files come from the plugin folder, and
            # nothing outside it is reachable.
            rel = self.path[len("/plugins/"):].split("?")[0]
            full = os.path.normpath(os.path.join(PLUGINS_DIR, rel))
            if not full.startswith(os.path.normpath(PLUGINS_DIR) + os.sep) \
               or not os.path.isfile(full):
                self.send_error(404); return
            with open(full, "rb") as f:
                body = f.read()
            self.send_response(200)
            self.send_header("Content-Type", self.extensions_map.get(
                os.path.splitext(full)[1], "application/octet-stream"))
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif self.path.startswith("/api/events"):
            # The panel mints this and sends it with the stream; it is what a
            # per-client event is addressed to.
            q = urllib.parse.urlparse(self.path).query
            client_id = urllib.parse.parse_qs(q).get("client", [""])[0]
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            i = 0
            tick = 0
            seen_gen = GENERATION
            try:
                while True:
                    # A mutating command bumped GENERATION: emit show_edited
                    # like the bridge signalling an edit.
                    if GENERATION != seen_gen:
                        seen_gen = GENERATION
                        ev = {"type": "show_edited"}
                        self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
                        self.wfile.flush(); i += 1
                    mine = []
                    if client_id and PENDING_BY_CLIENT.get(client_id):
                        with LOCK:
                            mine = PENDING_BY_CLIENT[client_id][:]
                            del PENDING_BY_CLIENT[client_id][:]
                    if PENDING_EVENTS or mine:
                        with LOCK:
                            drain = PENDING_EVENTS[:] + mine
                            del PENDING_EVENTS[:]
                        for pe in drain:
                            self.wfile.write(f"id: {i}\ndata: {json.dumps(pe)}\n\n".encode())
                            self.wfile.flush(); i += 1
                    if tick % 5 == 0:   # heartbeat every 0.5 s, as before
                        # c1 only: a live leaf drives its row progress. g1 stays
                        # stopped so the Load-to-Time armed playhead can be probed
                        # (a live group's position would otherwise win over armed).
                        for cid in list(TICK_IDS):
                            # Mirror the bridge: cue_progress carries the loop
                            # counters, taken from the live entry for that cue.
                            loops = {"loops_done": 0, "loops_total": 1}
                            for l in SNAPSHOT.get("live", []):
                                if l.get("cue_id") == cid:
                                    loops = {"loops_done": l.get("loops_done", 0),
                                             "loops_total": l.get("loops_total", 1)}
                            ev = {"type": "cue_progress", "cue_id": cid, "list_id": "L",
                                  "message": "", "progress": (i % 40) / 40.0,
                                  "position": i * 100, "media_pos": i * 100,
                                  "time": i * 100, **loops}
                            self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
                        self.wfile.flush(); i += 1
                    tick += 1; time.sleep(0.1)
            except (BrokenPipeError, ConnectionAbortedError):
                pass
        elif self.path.split("?")[0] == "/":   # "/?safe=1" is the same page
            with open(os.path.join(UI, "index.html"), encoding="utf-8") as f:
                # Both placeholders, like the bridge does. Left alone, the LAN
                # one leaves a syntax error in the page and Settings -> Network
                # renders empty -- a probe would read that as a product bug.
                body = (f.read()
                        .replace("__SPECTRA_TOKEN__", TOKEN)
                        # SPECTRA_DEV_LOCALE=es-ES plays an OBS in Spanish.
                        .replace("__SPECTRA_LOCALE__",
                                 os.environ.get("SPECTRA_DEV_LOCALE", "en-US"))
                        # Several, like the real machine (LAN, VPN, VM, WSL),
                        # with the routable one first as the bridge orders them.
                        .replace("__SPECTRA_LAN_URLS__",
                                 '"http://192.168.1.20:4470/", '
                                 '"http://100.64.0.7:4470/", '
                                 '"http://172.20.176.1:4470/"')
                        .encode())
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            super().do_GET()

    def do_POST(self):
        if self._token_rejected():
            return
        n = int(self.headers.get("Content-Length", 0))
        cmd = json.loads(self.rfile.read(n).decode() or "{}")
        global LAST_POST, GENERATION, TICK_IDS
        LAST_POST = cmd
        print("cmd:", cmd)
        resp = {"ok": True}
        with LOCK:
            if cmd.get("cmd") == "set_button":
                apply_set_button(cmd); GENERATION += 1
            elif cmd.get("cmd") == "set_button_grid":
                apply_set_button_grid(cmd); GENERATION += 1
            elif cmd.get("cmd") == "plugin_call":
                resp = _plugin_call(cmd)
            elif cmd.get("cmd") == "_inject_midi":
                # Dev-only: stands in for the RtMidi tap, so the probe can make a
                # raw MIDI event arrive without any hardware.
                port = cmd.get("port", "")
                data = cmd.get("bytes", [])
                for l in CAP_LISTENERS:
                    if l["port"] and l["port"] != port:
                        continue
                    _cap_event(l["client"], l["plugin"], "midi", l["ref"],
                               {"port": port, "bytes": data})
            elif cmd.get("cmd") in ("enable_plugin", "disable_plugin"):
                want = cmd.get("cmd") == "enable_plugin"
                resp = {"ok": False, "error": "unknown_plugin"}
                for p in PLUGINS:
                    if p["id"] == cmd.get("id"):
                        p["enabled"] = want
                        resp = {"ok": True}
                # No GENERATION bump: the plugin list is not show state, so it
                # must not ride on show_edited.
                # Mirrors the bridge: every panel hears a lifecycle change. A
                # fixture that stays quiet here would let a probe pass without
                # the reconciliation path ever running.
                if resp["ok"]:
                    PENDING_EVENTS.append({"type": "plugins_changed"})
                    if not want:
                        # Machine-wide, like the bridge: every panel's resources
                        # for this plugin go.
                        CAP_LISTENERS[:] = [l for l in CAP_LISTENERS
                                            if l["plugin"] != cmd.get("id")]
                        _drop_declarations(cmd.get("id"))
            elif cmd.get("cmd") == "reload_plugin":
                resp = {"ok": any(p["id"] == cmd.get("id") for p in PLUGINS)}
                if resp["ok"]:
                    PENDING_EVENTS.append({"type": "plugins_changed"})
                    CAP_LISTENERS[:] = [l for l in CAP_LISTENERS
                                        if l["plugin"] != cmd.get("id")]
                    _drop_declarations(cmd.get("id"))
            elif cmd.get("cmd") == "select":
                # Reflect the playhead like the bridge does, so probes can put
                # any fixture cue in the inspector. cause distinguishes this
                # from the show advancing; a panel must not collapse another
                # panel's selection just because someone clicked a row.
                _emit_playhead(cmd.get("cue_id", ""), "select")
                armed = SNAPSHOT.get("armed")
                if armed and armed.get("cue_id") != cmd.get("cue_id", ""):
                    SNAPSHOT["armed"] = None    # moving the playhead clears the arm
                GENERATION += 1
            elif cmd.get("cmd") == "go":
                # Advance one step down the active list's top level and say so.
                cues = _active_cues()
                cur = SNAPSHOT["playheads"].get("L", "")
                ids = [c["id"] for c in cues]
                nxt = ""
                if cur in ids and ids.index(cur) + 1 < len(ids):
                    nxt = ids[ids.index(cur) + 1]
                _emit_playhead(nxt, "advance")
            elif cmd.get("cmd") == "remove_cue":
                # The singular command the bridge has always had. Its absence
                # here is a gap in the substitute, not in the product, and it
                # has now cost two sessions (s93, s94): a probe driving a
                # one-cue delete measured nothing happening and read like a bug.
                if _take_cue(_active_cues(), cmd.get("cue_id", "")):
                    GENERATION += 1
            elif cmd.get("cmd") == "remove_cues":
                for cid in _normalize_ids(cmd.get("cue_ids", [])):
                    _take_cue(_active_cues(), cid)
                GENERATION += 1
            elif cmd.get("cmd") == "move_cues":
                loc = dict(cmd.get("location", {}))
                block = []
                for cid in _normalize_ids(cmd.get("cue_ids", [])):
                    got = _take_cue(_active_cues(), cid)
                    if got:
                        block.append(got)
                idx = int(loc.get("index", 0))
                for cue in block:
                    _insert_cue({**loc, "index": idx}, cue)
                    idx += 1
                GENERATION += 1
            elif cmd.get("cmd") == "edit_cues":
                patch = cmd.get("patch") or {}
                unset = cmd.get("unset") or []
                params_patch = cmd.get("params_patch") or {}
                params_unset = cmd.get("params_unset") or []
                if "params" in patch and (params_patch or params_unset):
                    resp["ok"] = False
                    resp["error"] = "params and params_patch are exclusive"
                else:
                    for cid in _normalize_ids(cmd.get("cue_ids", [])):
                        c = _find_cue(_active_cues(), cid)
                        if c is None:
                            continue
                        c.update(patch)
                        for k in unset:
                            c.pop(k, None)
                            if k == "duration_ms" and _is_media(c):
                                c["params"] = {**(c.get("params") or {})}
                                c["params"].pop("media_out_ms", None)
                        # Per-key merge inside params, mirroring the bridge: a
                        # shared edit must not copy the anchor's file to the rest.
                        if params_patch or params_unset:
                            p = dict(c.get("params") or {})
                            p.update(params_patch)
                            for k in params_unset:
                                p.pop(k, None)
                            c["params"] = p
                        _duration_to_media_out(c)
                    GENERATION += 1
            elif cmd.get("cmd") == "add_cues":
                loc = dict(cmd.get("location", {}))
                idx = int(loc.get("index", 0))
                made = []
                # Numbers are unique per show, so paste must not be the one door
                # that lets a duplicate in. Mirrors the bridge.
                taken = set()

                def _collect_numbers(cues):
                    for c in cues:
                        taken.add(str(c.get("number", "")))
                        _collect_numbers(c.get("children") or [])

                for lst in SNAPSHOT["show"]["lists"]:
                    _collect_numbers(lst["cues"])

                def _numbers_free(cue):
                    n = str(cue.get("number", ""))
                    if not n or n in taken:
                        return False
                    taken.add(n)
                    return all(_numbers_free(ch) for ch in (cue.get("children") or []))

                for cue in cmd.get("cues", []):
                    if not cue.get("id") or _find_cue(_active_cues(), cue["id"]):
                        resp["ok"] = False
                        resp["error"] = "cue id missing or already in the show"
                        made = []
                        break
                    if not _numbers_free(cue):
                        resp["ok"] = False
                        resp["error"] = "cue number missing or already in the show"
                        made = []
                        break
                    _insert_cue({**loc, "index": idx}, cue)
                    made.append(cue["id"])
                    idx += 1
                if made:
                    resp["data"] = {"cue_ids": made}
                    GENERATION += 1
            elif cmd.get("cmd") == "edit_cue":
                # Reflect edits so conditional UI (show_when) re-renders offline.
                _duration_to_media_out(cmd.get("cue", {}))
                for lst in SNAPSHOT["show"]["lists"]:
                    if _replace_cue(lst["cues"], cmd.get("cue", {})):
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "color_cue":
                # Mirrors ColorCuesCommand: the whole subtree, so the probe can
                # check that colouring a group reaches its children.
                def _paint_all(cues, color):
                    for c in cues:
                        c["color"] = color
                        _paint_all(c.get("children", []), color)

                def _paint(cues, cue_id, color):
                    for c in cues:
                        if c["id"] == cue_id:
                            _paint_all([c], color)
                            return True
                        if _paint(c.get("children", []), cue_id, color):
                            return True
                    return False

                targets = (_normalize_ids(cmd.get("cue_ids", []))
                           if cmd.get("cue_ids") is not None
                           else [cmd.get("cue_id", "")])
                for cid in targets:
                    for lst in SNAPSHOT["show"]["lists"]:
                        if _paint(lst["cues"], cid, cmd.get("color", 0)):
                            break
                GENERATION += 1
            elif cmd.get("cmd") == "add_osc_destination":
                dests = SNAPSHOT["show"].setdefault("osc_destinations", [])
                did = "osc-dest-%d" % (len(dests) + 1)
                dests.append({"id": did, "name": cmd.get("name", "Destination"),
                              "host": cmd.get("host", ""), "port": cmd.get("port", 0)})
                resp["data"] = {"destination_id": did}
                GENERATION += 1
            elif cmd.get("cmd") == "edit_osc_destination":
                jd = cmd.get("destination", {})
                for d in SNAPSHOT["show"].get("osc_destinations", []):
                    if d["id"] == jd.get("id"):
                        d.update({k: jd[k] for k in ("name", "host", "port") if k in jd})
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "remove_osc_destination":
                dests = SNAPSHOT["show"].get("osc_destinations", [])
                SNAPSHOT["show"]["osc_destinations"] = [
                    d for d in dests if d["id"] != cmd.get("destination_id")]
                GENERATION += 1
            elif cmd.get("cmd") == "add_http_destination":
                dests = SNAPSHOT["show"].setdefault("http_destinations", [])
                did = "http-dest-%d" % (len(dests) + 1)
                dests.append({"id": did, "name": cmd.get("name", "Destination"),
                              "base_url": cmd.get("base_url", "https://"),
                              "headers": cmd.get("headers", [])})
                resp["data"] = {"destination_id": did}
                GENERATION += 1
            elif cmd.get("cmd") == "edit_http_destination":
                jd = cmd.get("destination", {})
                for d in SNAPSHOT["show"].get("http_destinations", []):
                    if d["id"] == jd.get("id"):
                        d.update({k: jd[k] for k in ("name", "base_url", "headers") if k in jd})
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "remove_http_destination":
                dests = SNAPSHOT["show"].get("http_destinations", [])
                SNAPSHOT["show"]["http_destinations"] = [
                    d for d in dests if d["id"] != cmd.get("destination_id")]
                GENERATION += 1
            elif cmd.get("cmd") == "add_trigger":
                trigs = SNAPSHOT["show"].setdefault("triggers", [])
                tid = "trig-%d" % (len(trigs) + 1)
                trigs.append({"id": tid, "enabled": True,
                              "source": cmd.get("source", {}),
                              "action": cmd.get("action", {})})
                resp["data"] = {"trigger_id": tid}
                GENERATION += 1
            elif cmd.get("cmd") == "edit_trigger":
                jt = cmd.get("trigger", {})
                for t in SNAPSHOT["show"].get("triggers", []):
                    if t["id"] == jt.get("id"):
                        t.update({k: jt[k] for k in ("enabled", "source", "action") if k in jt})
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "remove_trigger":
                trigs = SNAPSHOT["show"].get("triggers", [])
                SNAPSHOT["show"]["triggers"] = [
                    t for t in trigs if t["id"] != cmd.get("trigger_id")]
                GENERATION += 1
            elif cmd.get("cmd") == "add_midi_destination":
                dests = SNAPSHOT["show"].setdefault("midi_destinations", [])
                did = "midi-dest-%d" % (len(dests) + 1)
                dests.append({"id": did, "name": cmd.get("name", "Destination"),
                              "port_name": cmd.get("port_name", "")})
                resp["data"] = {"destination_id": did}
                GENERATION += 1
            elif cmd.get("cmd") == "edit_midi_destination":
                jd = cmd.get("destination", {})
                for d in SNAPSHOT["show"].get("midi_destinations", []):
                    if d["id"] == jd.get("id"):
                        d.update({k: jd[k] for k in ("name", "port_name") if k in jd})
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "remove_midi_destination":
                dests = SNAPSHOT["show"].get("midi_destinations", [])
                SNAPSHOT["show"]["midi_destinations"] = [
                    d for d in dests if d["id"] != cmd.get("destination_id")]
                GENERATION += 1
            elif cmd.get("cmd") == "add_feedback":
                fbs = SNAPSHOT["show"].setdefault("feedback", [])
                fid = "fb-%d" % (len(fbs) + 1)
                fbs.append({"id": fid, "enabled": True,
                            "state": cmd.get("state", {}),
                            "output": cmd.get("output", {})})
                resp["data"] = {"feedback_id": fid}
                GENERATION += 1
            elif cmd.get("cmd") == "edit_feedback":
                jf = cmd.get("feedback", {})
                for f in SNAPSHOT["show"].get("feedback", []):
                    if f["id"] == jf.get("id"):
                        f.update({k: jf[k] for k in ("enabled", "state", "output") if k in jf})
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "remove_feedback":
                fbs = SNAPSHOT["show"].get("feedback", [])
                SNAPSHOT["show"]["feedback"] = [
                    f for f in fbs if f["id"] != cmd.get("feedback_id")]
                GENERATION += 1
            elif cmd.get("cmd") == "learn_start":
                LEARN["armed"] = True
                LEARN["captured"] = None
            elif cmd.get("cmd") == "learn_stop":
                LEARN["armed"] = False
            elif cmd.get("cmd") == "learn_poll":
                if LEARN.get("captured"):
                    resp["data"] = {"captured": True, "source": LEARN["captured"]}
                    LEARN["captured"] = None
                else:
                    resp["data"] = {"captured": False}
                resp["data"]["learning"] = LEARN["armed"]
            elif cmd.get("cmd") == "set_app_settings":
                APP_SETTINGS.update({k: v for k, v in cmd.items() if k in APP_SETTINGS})
            elif cmd.get("cmd") == "set_network_port":
                APP_SETTINGS["network_port"] = cmd.get("port")
            elif cmd.get("cmd") == "set_osc_input_port":
                APP_SETTINGS["osc_input_port"] = cmd.get("port")
            elif cmd.get("cmd") == "__inject_capture":   # probe-only test hook
                LEARN["captured"] = cmd.get("source", {})
            elif cmd.get("cmd") == "seek_cue":
                cid = cmd.get("cue_id", "")
                pos = cmd.get("position_ms", 0)
                total = SNAPSHOT["durations"].get(cid, 1000)
                live_ids = {l.get("cue_id") for l in SNAPSHOT["live"]}
                if cid in live_ids:
                    # Live cue: reflect the progress move so the row bar re-renders.
                    for l in SNAPSHOT["live"]:
                        if l.get("cue_id") == cid:
                            l["progress"] = min(1.0, max(0.0, pos / total))
                else:
                    # Stopped cue: Load to Time arms a start offset (timeline playhead).
                    SNAPSHOT["armed"] = {"cue_id": cid, "position_ms": pos}
                GENERATION += 1
            elif cmd.get("cmd") == "set_corner_pin_live":
                # Live warp: ephemeral, no snapshot mutation. Recorded at /api/lastpost.
                pass
            elif cmd.get("cmd") == "preview_corner_pin":
                # Toggle the simulated preview transport (dev-only, for probes).
                if cmd.get("on"):
                    PREVIEW.update({"active": True, "cue_id": cmd.get("cue_id", ""),
                                    "playing": False, "position_ms": 0, "duration_ms": 5000})
                else:
                    PREVIEW.update({"active": False, "playing": False, "position_ms": 0})
            elif cmd.get("cmd") == "preview_play":
                PREVIEW["playing"] = True
            elif cmd.get("cmd") == "preview_pause":
                PREVIEW["playing"] = False
            elif cmd.get("cmd") == "preview_seek":
                PREVIEW["position_ms"] = cmd.get("position_ms", 0)
            elif cmd.get("cmd") == "preview_state":
                resp["data"] = dict(PREVIEW)
            elif cmd.get("cmd") == "_sse_live":
                # Dev-only: like _set_live but WITHOUT bumping GENERATION, so the
                # app never refetches the snapshot and the live entry is born
                # purely from cue_progress SSE ticks (the real-playback path).
                entries = cmd.get("entries", [])
                SNAPSHOT["live"] = [{"cue_id": e["cue_id"], "state": "running",
                                     "paused": e.get("paused", False),
                                     "vamping": e.get("vamping", False),
                                     "loops_done": e.get("loops_done", 0),
                                     "loops_total": e.get("loops_total", 1)} for e in entries]
                TICK_IDS[:] = [e["cue_id"] for e in entries
                               if not e.get("paused") and e["cue_id"] in SNAPSHOT["durations"]]
            elif cmd.get("cmd") == "_declarations":
                # Dev-only: the probe needs to assert what the host kept, not
                # just that a call returned ok.
                resp = {"ok": True,
                        "result": [{"plugin": k[0], "id": k[1], **v}
                                   for k, v in sorted(CAP_DECLARED.items())]}
            elif cmd.get("cmd") == "_emit_event":
                # Dev-only: put an arbitrary event on the SSE stream, so probes
                # can exercise paths the fixture never produces (errors above
                # all). GENERATION is untouched: no resync, no snapshot refetch.
                PENDING_EVENTS.append(cmd.get("event", {}))
            elif cmd.get("cmd") == "_set_live":
                # Dev-only: install a live hierarchy for the Active Cues probe
                # without touching the default fixture. entries: [{cue_id,paused?}].
                entries = cmd.get("entries", [])
                SNAPSHOT["live"] = [{"cue_id": e["cue_id"], "state": "running",
                                     "paused": e.get("paused", False),
                                     "vamping": e.get("vamping", False),
                                     "loops_done": e.get("loops_done", 0),
                                     "loops_total": e.get("loops_total", 1)} for e in entries]
                TICK_IDS[:] = [e["cue_id"] for e in entries
                               if not e.get("paused") and e["cue_id"] in SNAPSHOT["durations"]]
                GENERATION += 1
            elif cmd.get("cmd") in ("pause_cue", "resume_cue"):
                cid = cmd.get("cue_id", "")
                paused = cmd.get("cmd") == "pause_cue"
                for l in SNAPSHOT["live"]:
                    if l.get("cue_id") == cid:
                        l["paused"] = paused
                # A paused cue must not be re-ticked (a tick would reset it to running).
                if paused and cid in TICK_IDS:
                    TICK_IDS.remove(cid)
                elif not paused and cid not in TICK_IDS and cid in SNAPSHOT["durations"]:
                    TICK_IDS.append(cid)
                GENERATION += 1
            elif cmd.get("cmd") == "stop_cue":
                cid = cmd.get("cue_id", "")
                SNAPSHOT["live"] = [l for l in SNAPSHOT["live"] if l.get("cue_id") != cid]
                if cid in TICK_IDS:
                    TICK_IDS.remove(cid)
                GENERATION += 1
            elif cmd.get("cmd") == "devamp_cue":
                # Leaving the loop clears the vamping flag; the row's devamp
                # button disappears (mirrors the cue_devamped event in store.js).
                cid = cmd.get("cue_id", "")
                for l in SNAPSHOT["live"]:
                    if l.get("cue_id") == cid:
                        l["vamping"] = False
                GENERATION += 1
            elif cmd.get("cmd") in ("pause", "resume"):
                paused = cmd.get("cmd") == "pause"
                for l in SNAPSHOT["live"]:
                    l["paused"] = paused
                if paused:
                    TICK_IDS.clear()
                else:
                    TICK_IDS[:] = [l["cue_id"] for l in SNAPSHOT["live"]
                                   if l["cue_id"] in SNAPSHOT["durations"]]
                GENERATION += 1
            elif cmd.get("cmd") == "panic":
                SNAPSHOT["live"] = []
                TICK_IDS.clear()
                GENERATION += 1
            elif cmd.get("cmd") == "add_list":
                show = SNAPSHOT["show"]
                n = 1
                names = {l.get("name") for l in show["lists"]}
                while f"Cue List {n}" in names:
                    n += 1
                new_id = f"list_{len(show['lists']) + 1}"
                show["lists"].append({"id": new_id, "name": f"Cue List {n}", "cues": []})
                show["active_list_id"] = new_id
                SNAPSHOT["active_list_id"] = new_id
                SNAPSHOT["playheads"][new_id] = ""
                GENERATION += 1
            elif cmd.get("cmd") == "rename_list":
                for l in SNAPSHOT["show"]["lists"]:
                    if l["id"] == cmd.get("list_id"):
                        l["name"] = cmd.get("name", l["name"])
                GENERATION += 1
            elif cmd.get("cmd") == "reorder_list":
                lists = SNAPSHOT["show"]["lists"]
                src = next((l for l in lists if l["id"] == cmd.get("list_id")), None)
                if src:
                    lists.remove(src)
                    lists.insert(min(cmd.get("index", 0), len(lists)), src)
                GENERATION += 1
            elif cmd.get("cmd") == "remove_list":
                lists = SNAPSHOT["show"]["lists"]
                if len(lists) > 1:
                    idx = next((i for i, l in enumerate(lists) if l["id"] == cmd.get("list_id")), None)
                    if idx is not None:
                        was_active = SNAPSHOT["active_list_id"] == cmd.get("list_id")
                        del lists[idx]
                        if was_active:
                            nb = lists[idx - 1] if idx > 0 else lists[0]
                            SNAPSHOT["active_list_id"] = nb["id"]
                            SNAPSHOT["show"]["active_list_id"] = nb["id"]
                    GENERATION += 1
            elif cmd.get("cmd") == "set_active_list":
                SNAPSHOT["active_list_id"] = cmd.get("list_id", "")
                SNAPSHOT["show"]["active_list_id"] = cmd.get("list_id", "")
                GENERATION += 1
            elif cmd.get("cmd") == "add_set":
                show = SNAPSHOT["show"]
                n = 1
                names = {s.get("name") for s in show["button_sets"]}
                while f"Set {n}" in names:
                    n += 1
                new_id = f"set_{len(show['button_sets']) + 1}"
                show["button_sets"].append({"id": new_id, "name": f"Set {n}",
                                            "rows": 4, "cols": 6, "pages": 1, "layout": []})
                show["active_set_id"] = new_id
                SNAPSHOT["active_set_id"] = new_id
                GENERATION += 1
            elif cmd.get("cmd") == "rename_set":
                for s in SNAPSHOT["show"]["button_sets"]:
                    if s["id"] == cmd.get("set_id"):
                        s["name"] = cmd.get("name", s["name"])
                GENERATION += 1
            elif cmd.get("cmd") == "reorder_set":
                sets = SNAPSHOT["show"]["button_sets"]
                src_set = next((s for s in sets if s["id"] == cmd.get("set_id")), None)
                if src_set:
                    sets.remove(src_set)
                    sets.insert(min(cmd.get("index", 0), len(sets)), src_set)
                GENERATION += 1
            elif cmd.get("cmd") == "remove_set":
                sets = SNAPSHOT["show"]["button_sets"]
                if len(sets) > 1:
                    idx = next((i for i, s in enumerate(sets) if s["id"] == cmd.get("set_id")), None)
                    if idx is not None:
                        was_active = SNAPSHOT["active_set_id"] == cmd.get("set_id")
                        del sets[idx]
                        if was_active:
                            nb = sets[idx - 1] if idx > 0 else sets[0]
                            SNAPSHOT["active_set_id"] = nb["id"]
                            SNAPSHOT["show"]["active_set_id"] = nb["id"]
                    GENERATION += 1
            elif cmd.get("cmd") == "set_active_set":
                SNAPSHOT["active_set_id"] = cmd.get("set_id", "")
                SNAPSHOT["show"]["active_set_id"] = cmd.get("set_id", "")
                GENERATION += 1
        if cmd.get("cmd") == "undo":
            resp["data"] = {"undo_label": None, "redo_label": "Add cue 3"}
        elif cmd.get("cmd") == "redo":
            resp["data"] = {"undo_label": "Add cue 3", "redo_label": None}
        elif cmd.get("cmd") == "pick_file":
            resp["data"] = {"path": "C:/media/example.wav"}
        elif cmd.get("cmd") == "import_media":
            resp["data"] = {"target": "C:/shows/demo/media/example.wav",
                            "name": "example.wav", "copied": True}
        elif cmd.get("cmd") == "add_cue":
            resp["data"] = {"cue_id": "c1"}
        elif cmd.get("cmd") == "add_list":
            # Mirror the created id back (the UI reads r.data if it needs it).
            show = SNAPSHOT["show"]
            resp["data"] = {"list_id": show["active_list_id"], "name": next(
                (l["name"] for l in show["lists"] if l["id"] == show["active_list_id"]), "")}
        elif cmd.get("cmd") == "add_set":
            show = SNAPSHOT["show"]
            resp["data"] = {"set_id": show["active_set_id"], "name": next(
                (s["name"] for s in show["button_sets"] if s["id"] == show["active_set_id"]), "")}
        self._json(resp)

if __name__ == "__main__":
    # 127.0.0.1 unless told otherwise. The override exists so a probe can reach
    # the panel by a hostname that is NOT in the panel's own local list (e.g.
    # 127.0.0.2), which is the only way offline to exercise what a LAN client
    # sees. It stays inside 127/8: nothing is exposed to the network.
    http.server.ThreadingHTTPServer(
        (os.environ.get("SPECTRA_DEV_BIND", "127.0.0.1"), 8765), H).serve_forever()
