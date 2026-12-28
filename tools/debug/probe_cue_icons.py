# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the cue-list type-icon column:
#   - a leading empty <th> is present (one more column header than before)
#   - every cue row has a td.cue-icon holding an <svg>
#   - each row's data-icon matches its type: c1 audio, c2 video, i1 image,
#     f1 control, g1 group; the group's child g1a shows its own type (audio)
#   - the icon svg uses currentColor (monochrome)
#   - no page errors
# Starts its own dev_server (fresh SNAPSHOT) and Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9341
PROFILE = os.path.join(HERE, "cdp_profile_icons")


def wait_port(host, port, t=10):
    end = time.time() + t
    while time.time() < end:
        try:
            socket.create_connection((host, port), 0.3).close(); return True
        except OSError:
            time.sleep(0.1)
    return False


def cdp():
    targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json"))
    page = next(t for t in targets if t["type"] == "page")
    return websocket.create_connection(page["webSocketDebuggerUrl"], max_size=None)


_id = [0]
def send(ws, method, params=None):
    _id[0] += 1; mid = _id[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == mid:
            return msg


def ev(ws, expr):
    r = send(ws, "Runtime.evaluate", {
        "expression": expr, "awaitPromise": True, "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text")}
    return res.get("result", {}).get("value")


def main():
    server = subprocess.Popen([sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = None
    try:
        assert wait_port("127.0.0.1", 8765), "dev_server did not start"
        chrome = subprocess.Popen([
            CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
            "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
            "--window-size=1400,1400", "--lang=en-US",
            "--no-first-run", "--no-default-browser-check",
            URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        for _ in range(80):
            if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
                break
            time.sleep(0.1)
        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")
        time.sleep(0.3)

        out = {}
        out["header_has_icon_col"] = ev(ws, "document.querySelectorAll('.cuelist thead th').length === 10 && "
            "document.querySelector('.cuelist tbody tr.cue').cells.length === 10")
        out["every_row_has_svg"] = ev(ws,
            "[...document.querySelectorAll('.cuelist tbody tr.cue')].every(r => !!r.querySelector('td.cue-icon svg'))")
        out["icons"] = ev(ws, """(() => {
          const pick = id => {
            const r = document.querySelector(`tr.cue[data-cue-id="${id}"]`);
            const c = r && r.querySelector('td.cue-icon');
            return c ? c.getAttribute('data-icon') : null;
          };
          return { c1: pick('c1'), c2: pick('c2'), i1: pick('i1'),
                   f1: pick('f1'), g1: pick('g1'), g1a: pick('g1a') };
        })()""")
        out["svg_current_color"] = ev(ws,
            "document.querySelector('td.cue-icon svg').getAttribute('stroke') === 'currentColor'")
        out["errors"] = ev(ws, "window.__errs")

        out["PASS"] = (
            out["header_has_icon_col"]
            and out["every_row_has_svg"]
            and out["icons"] == {"c1": "audio", "c2": "video", "i1": "image",
                                 "f1": "control", "g1": "group", "g1a": "audio"}
            and out["svg_current_color"]
            and not out["errors"]
        )
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
    finally:
        if chrome is not None:
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
