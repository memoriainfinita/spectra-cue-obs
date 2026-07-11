# SPDX-License-Identifier: GPL-3.0
# Faithful dev bridge: like host/tools/dev_server.py but ALSO mutates the
# snapshot on set_button / set_button_grid AND emits a show_edited SSE event,
# exactly as the real OBS bridge does. This is what the real update path
# (show_edited -> resync -> applySnapshot -> render) needs to be exercised
# offline. The stock dev_server never did this, so the create-refresh flow
# was never actually tested offline (session 31 blind spot).
import http.server, json, os, sys, copy, threading, time

HERE = os.path.dirname(__file__)
TOOLS = os.path.join(HERE, "..", "..", "host", "tools")  # not used; absolute below
REPO = r"C:\Users\mykl\OneDrive\Scriptorium\DOCS\CODING GIT\plugin spectra v0"
sys.path.insert(0, os.path.join(REPO, "host", "tools"))
import dev_server as base  # reuse the real fixture + DESCRIPTORS

UI = os.path.join(REPO, "host", "data", "ui")
TOKEN = "devtoken"

LOCK = threading.Lock()
SNAPSHOT = copy.deepcopy(base.SNAPSHOT)
DESCRIPTORS = base.DESCRIPTORS
GENERATION = 0          # bumped on every mutating command -> SSE emits show_edited
LAST_POST = {}


def _same(s, p, r, c):
    return s.get("page") == p and s.get("row") == r and s.get("col") == c


def _without(layout, p, r, c):
    return [s for s in layout if not _same(s, p, r, c)]


def apply_set_button(cmd):
    show = SNAPSHOT["show"]
    layout = show.get("button_layout", [])
    action = cmd.get("action")
    p, r, c = cmd.get("page"), cmd.get("row"), cmd.get("col")
    if action == "create":
        t = cmd.get("type", "audio")
        # Mirror the REAL bridge cue_to_json shape (show_io.cpp:162-183) exactly,
        # so the panel renders what OBS actually serves. Params = default_params
        # of the type (image_cue.cpp:106).
        default_params = {
            "audio": {"file": "", "bus": "main", "volume": 1.0, "loop": False, "rate": 1.0},
            "video": {"file": "", "bus": "main", "volume": 1.0, "loop": False, "rate": 1.0,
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
        show["button_layout"] = _without(layout, p, r, c) + [
            {"page": p, "row": r, "col": c, "key": "", "cue": owned}]
    elif action == "remove":
        show["button_layout"] = _without(layout, p, r, c)
    elif action == "assign_ref":
        show["button_layout"] = _without(layout, p, r, c) + [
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
            show["button_layout"] = nxt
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
        show["button_layout"] = new


def apply_set_button_grid(cmd):
    show = SNAPSHOT["show"]
    if "rows" in cmd:
        show["button_rows"] = cmd["rows"]
    if "cols" in cmd:
        show["button_cols"] = cmd["cols"]
    if "pages" in cmd:
        show["button_pages"] = cmd["pages"]


class H(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".js": "text/javascript", ".mjs": "text/javascript",
                      ".json": "application/json"}

    def __init__(self, *a, **kw):
        super().__init__(*a, directory=UI, **kw)

    def log_message(self, *a):
        pass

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
            with LOCK:
                self._json(copy.deepcopy(SNAPSHOT))
        elif self.path.startswith("/api/descriptors"):
            self._json(DESCRIPTORS)
        elif self.path.startswith("/api/events"):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            i = 0
            seen_gen = GENERATION
            try:
                while True:
                    # Emit show_edited as soon as a mutating command bumped GEN,
                    # exactly like the bridge signalling an edit.
                    if GENERATION != seen_gen:
                        seen_gen = GENERATION
                        ev = {"type": "show_edited"}
                        self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
                        self.wfile.flush(); i += 1
                    # keep a heartbeat so EventSource stays open
                    ev = {"type": "cue_progress", "cue_id": "c1", "list_id": "L",
                          "message": "", "progress": 0.0, "position": 0, "time": 0}
                    self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
                    self.wfile.flush(); i += 1
                    time.sleep(0.1)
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
        global LAST_POST, GENERATION
        LAST_POST = cmd
        with LOCK:
            if cmd.get("cmd") == "set_button":
                apply_set_button(cmd); GENERATION += 1
            elif cmd.get("cmd") == "set_button_grid":
                apply_set_button_grid(cmd); GENERATION += 1
        self._json({"ok": True})


if __name__ == "__main__":
    http.server.ThreadingHTTPServer(("127.0.0.1", 8766), H).serve_forever()
