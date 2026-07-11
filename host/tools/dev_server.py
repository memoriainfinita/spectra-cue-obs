# SPDX-License-Identifier: GPL-3.0
# Dev-only stand-in for the bridge: serves host/data/ui with a fake token,
# a canned snapshot and a slow SSE heartbeat, so the UI runs in a normal
# browser without OBS. Not part of the plugin.
import http.server, json, os, time

UI = os.path.join(os.path.dirname(__file__), "..", "data", "ui")
TOKEN = "devtoken"
LAST_POST = {}   # last command received, exposed at /api/lastpost for drag probes
SNAPSHOT = {
    "show": {"format_version": 3, "name": "Dev Show", "active_list_id": "L",
             "button_rows": 4, "button_cols": 6, "button_pages": 2,
             "button_layout": [
                 {"page": 0, "row": 0, "col": 0, "cue_ref": "c1"},
                 {"page": 0, "row": 1, "col": 2, "key": "q",
                  "cue": {"id": "own1", "number": "9", "name": "Blip", "type": "audio",
                          "params": {"file": "beep.wav", "bus": "main"}}}],
             "buses": [
                 {"id": "main", "name": "Main", "volume": 1.0, "mute": False,
                  "routing": {"tracks": 63, "monitoring": "none"}},
                 {"id": "bus-fx", "name": "FX", "volume": 0.5, "mute": False,
                  "routing": {"tracks": 3, "monitoring": "none"}}],
             "lists": [{"id": "L", "name": "Main", "cues": [
                 # color set: the row must show the tint + stripe (UI fixes probe)
                 {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
                  "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "color": 16746496,
                  "children": [], "params": {"bus": "main", "volume": 1.0}},
                 {"id": "c2", "number": "2", "name": "Titles", "type": "video",
                  "target": "video/clip.mp4", "pre_wait_ms": 500, "post_wait_ms": 0,
                  "next_action": "trigger_after_end", "armed": True, "group_mode": "none",
                  "children": [], "params": {"bus": "main", "volume": 1.0}}
                 ,{"id": "g1", "number": "3", "name": "Scene", "type": "group",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "timeline",
                  "params": {}, "children": [
                     {"id": "g1a", "number": "3.1", "name": "Bed", "type": "audio",
                      "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                      "next_action": "do_nothing", "armed": True, "group_mode": "none",
                      "children": [], "params": {"bus": "main", "volume": 1.0}},
                     {"id": "g1b", "number": "3.2", "name": "Hit", "type": "audio",
                      "target": "audio/loop.wav", "pre_wait_ms": 1000, "post_wait_ms": 0,
                      "next_action": "do_nothing", "armed": True, "group_mode": "none",
                      "children": [],
                      # existing in-point: a left-drag can both advance and restore it
                      "params": {"bus": "main", "volume": 1.0, "media_in_ms": 500}}]}]}]},
    # g1b preselected: the inspector shows a media cue (Media in/out fields) and
    # the Timeline tab still resolves via the ancestor group (option B).
    "live": [], "playheads": {"L": "g1b"}, "active_list_id": "L",
    "broken": ["c2"], "transport_paused": False,
    # c1 over a minute: the list must render it as m:ss (timefmt probe)
    "durations": {"c1": 83500, "g1a": 3000, "g1b": 3000, "g1": 4000},
    "natural_durations": {"c1": 83500, "g1a": 3000, "g1b": 3000},
    "modified": True, "undo_label": "Add cue 3", "redo_label": None,
    "show_path": "C:/shows/demo.spectra",
    # bus-fx native volume (0.3) deliberately differs from persisted (0.5): native wins.
    "bus_levels": {"main": {"volume": 1.0, "mute": False},
                   "bus-fx": {"volume": 0.3, "mute": False}},
}

DESCRIPTORS = {
    "audio": {"schema_version": 1, "default_fade_param": "volume", "properties": [
        {"key": "file", "label": "Audio file", "kind": "file",
         "extra": {"filters": "*.wav *.mp3 *.flac *.ogg *.m4a"}},
        {"key": "bus", "label": "Audio bus", "kind": "bus", "extra": {}},
        {"key": "volume", "label": "Volume", "kind": "fader", "extra": {}},
        {"key": "loop", "label": "Loop", "kind": "bool", "extra": {}},
        {"key": "rate", "label": "Speed (1 = normal)", "kind": "number", "extra": {"min": 0.1, "max": 2.0}},
        {"key": "media_in_ms", "label": "Media in (ms)", "kind": "number", "extra": {"min": 0}}]},
    "video": {"schema_version": 1, "default_fade_param": "opacity", "properties": [
        {"key": "file", "label": "Video file", "kind": "file",
         "extra": {"filters": "*.mp4 *.mkv *.mov *.webm"}},
        {"key": "bus", "label": "Audio bus", "kind": "bus", "extra": {}},
        {"key": "volume", "label": "Volume", "kind": "fader", "extra": {}},
        {"key": "loop", "label": "Loop", "kind": "bool", "extra": {}},
        {"key": "rate", "label": "Speed (1 = normal)", "kind": "number", "extra": {"min": 0.1, "max": 2.0}},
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
}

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

    def do_GET(self):
        if self.path.startswith("/api/lastpost"):
            self._json(LAST_POST); return
        if self.path.startswith("/api/snapshot"):
            self._json(SNAPSHOT)
        elif self.path.startswith("/api/descriptors"):
            self._json(DESCRIPTORS)
        elif self.path.startswith("/api/events"):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            i = 0
            try:
                while True:
                    for cid in ("c1", "g1"):
                        ev = {"type": "cue_progress", "cue_id": cid, "list_id": "L",
                              "message": "", "progress": (i % 40) / 40.0,
                              "position": i * 100, "time": i * 100}
                        self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
                    self.wfile.flush(); i += 1; time.sleep(0.5)
            except (BrokenPipeError, ConnectionAbortedError):
                pass
        elif self.path == "/":
            with open(os.path.join(UI, "index.html"), encoding="utf-8") as f:
                body = f.read().replace("__SPECTRA_TOKEN__", TOKEN).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            super().do_GET()

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        cmd = json.loads(self.rfile.read(n).decode() or "{}")
        global LAST_POST
        LAST_POST = cmd
        print("cmd:", cmd)
        resp = {"ok": True}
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
        self._json(resp)

if __name__ == "__main__":
    http.server.ThreadingHTTPServer(("127.0.0.1", 8765), H).serve_forever()
