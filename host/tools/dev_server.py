# SPDX-License-Identifier: GPL-3.0
# Dev-only stand-in for the bridge: serves host/data/ui with a fake token,
# a canned snapshot and a slow SSE heartbeat, so the UI runs in a normal
# browser without OBS. Not part of the plugin.
import http.server, json, os, time

UI = os.path.join(os.path.dirname(__file__), "..", "data", "ui")
TOKEN = "devtoken"
SNAPSHOT = {
    "show": {"format_version": 1, "name": "Dev Show", "active_list_id": "L",
             "lists": [{"id": "L", "name": "Main", "cart_layout": [], "cues": [
                 {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
                  "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {}},
                 {"id": "c2", "number": "2", "name": "Titles", "type": "video",
                  "target": "video/clip.mp4", "pre_wait_ms": 500, "post_wait_ms": 0,
                  "next_action": "trigger_after_end", "armed": True, "group_mode": "none",
                  "children": [], "params": {}}]}]},
    "live": [], "playheads": {"L": "c1"}, "active_list_id": "L",
    "broken": ["c2"], "transport_paused": False, "durations": {"c1": 4000},
}

class H(http.server.SimpleHTTPRequestHandler):
    # On Windows, mimetypes may map .js to text/plain via the registry, which
    # blocks ES modules. Pin the ones the UI needs.
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".js": "text/javascript", ".mjs": "text/javascript",
                      ".json": "application/json"}

    def __init__(self, *a, **kw):
        super().__init__(*a, directory=UI, **kw)

    def do_GET(self):
        if self.path.startswith("/api/snapshot"):
            body = json.dumps(SNAPSHOT).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif self.path.startswith("/api/events"):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            i = 0
            try:
                while True:
                    ev = {"type": "cue_progress", "cue_id": "c1", "list_id": "L",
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
        print("cmd:", self.rfile.read(n).decode())
        body = b'{"ok":true}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

if __name__ == "__main__":
    http.server.ThreadingHTTPServer(("127.0.0.1", 8765), H).serve_forever()
