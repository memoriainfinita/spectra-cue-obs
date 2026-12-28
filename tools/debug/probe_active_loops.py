# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the Active Cues loop counter:
#   - a live cue with loops_done=1, loops_total=3 renders .ac-loops == "2/3"
#   - loops_total=0 (infinite loop) renders "∞"
#   - loops_total=1 (single play) renders empty
# Uses _set_live, which the dev_server reflects into the snapshot.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9347
PROFILE = os.path.join(HERE, "cdp_profile_active_loops")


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
    r = send(ws, "Runtime.evaluate", {"expression": expr, "awaitPromise": True, "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text")}
    return res.get("result", {}).get("value")


def post(cmd):
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


def open_active(ws):
    ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
           ".find(b => b.textContent.trim() === 'Active Cues').click()")
    time.sleep(0.4)


def loops_text(ws, cue_id):
    return ev(ws, f"""(() => {{
      const rows = [...document.querySelectorAll('.ac-row')];
      const r = rows.find(x => x.querySelector('.ac-num') &&
        x.querySelector('.ac-name'));
      // single-row fixture: read the first row's .ac-loops
      const el = document.querySelector('.ac-loops');
      return el ? el.textContent : null;
    }})()""")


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
        send(ws, "Runtime.enable"); send(ws, "Page.enable")
        send(ws, "Network.enable"); send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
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

        out = {}
        # finite: 2/3
        post({"cmd": "_set_live", "entries": [{"cue_id": "c1", "loops_done": 1, "loops_total": 3}]})
        time.sleep(0.3); open_active(ws)
        out["finite"] = loops_text(ws, "c1")
        # infinite: ∞
        post({"cmd": "_set_live", "entries": [{"cue_id": "c1", "loops_done": 0, "loops_total": 0}]})
        time.sleep(0.4)
        out["infinite"] = loops_text(ws, "c1")
        # single play: empty
        post({"cmd": "_set_live", "entries": [{"cue_id": "c1", "loops_done": 0, "loops_total": 1}]})
        time.sleep(0.4)
        out["single"] = loops_text(ws, "c1")
        # SSE path: the live entry is born from cue_progress ticks only (no
        # snapshot refetch), so the counter must ride the event itself.
        # Regression for the real-OBS bug of s63 (counter invisible live).
        post({"cmd": "_set_live", "entries": []})
        time.sleep(0.4)
        post({"cmd": "_sse_live", "entries": [{"cue_id": "c1", "loops_done": 1, "loops_total": 3}]})
        time.sleep(0.8)  # > one 0.5 s tick
        out["sse"] = loops_text(ws, "c1")
        out["errors"] = ev(ws, "window.__errs") or []
        out["PASS"] = (
            out["finite"] == "2/3" and out["infinite"] == "∞"
            and out["single"] == "" and out["sse"] == "2/3" and not out["errors"]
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
