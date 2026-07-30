# SPDX-License-Identifier: GPL-3.0
# Minimal HTTP receiver for the HTTP-output-cue live smoke. Logs method, path,
# headers and body for every request. Any path returns 200 except "/fail", which
# returns 500 (to exercise the non-2xx error path). Usage:
#   python tools/debug/http_listen.py [port]   (default 8137)
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer


class Handler(BaseHTTPRequestHandler):
    def _handle(self):
        length = int(self.headers.get("Content-Length", 0) or 0)
        body = self.rfile.read(length).decode("utf-8", "replace") if length else ""
        print("=" * 60)
        print(f"{self.command} {self.path}")
        for k, v in self.headers.items():
            print(f"  {k}: {v}")
        if body:
            print(f"  body: {body}")
        sys.stdout.flush()
        code = 500 if self.path == "/fail" else 200
        self.send_response(code)
        self.send_header("Content-Type", "text/plain")
        self.end_headers()
        self.wfile.write(b"ok" if code == 200 else b"fail")

    def do_GET(self):    self._handle()
    def do_POST(self):   self._handle()
    def do_PUT(self):    self._handle()
    def do_PATCH(self):  self._handle()
    def do_DELETE(self): self._handle()

    def log_message(self, *_):  # silence the default per-request stderr line
        pass


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8137
    print(f"http_listen on 127.0.0.1:{port} (/fail -> 500)")
    sys.stdout.flush()
    HTTPServer(("127.0.0.1", port), Handler).serve_forever()
