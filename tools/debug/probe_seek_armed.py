# SPDX-License-Identifier: GPL-3.0
# CDP probe: Load-to-Time feedback. A stopped timeline group shows no playhead;
# after seek_cue arms it, the red playhead line appears at the armed position so
# the user sees where GO will start. Reuses probe.py's headless Chrome + CDP.
# Starts its own dev_server (fixture: g1b playhead -> ancestor group g1, stopped).
import json, subprocess, sys, time, urllib.request, socket, os
import websocket

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9336
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile_armed")
GROUP = "g1"
PX_PER_SEC = 100
ARM_MS = 2000              # msToPx(2000, 100) = 200px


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
    _id[0] += 1
    mid = _id[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == mid:
            return msg


def ev(ws, expr):
    r = send(ws, "Runtime.evaluate",
             {"expression": expr, "awaitPromise": True, "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text")}
    return res.get("result", {}).get("value")


def main():
    server = subprocess.Popen([sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    assert wait_port("127.0.0.1", 8765), "dev_server did not start"
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out = {}
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(0.8)
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                break
            time.sleep(0.1)

        # open the Timeline tab (focused on the stopped group g1)
        ev(ws, """[...document.querySelectorAll('.bottom-tabs button')]
             .find(x => x.textContent.trim() === 'Timeline').click()""")
        for _ in range(40):
            if ev(ws, "!!document.querySelector('.tl-canvas')"):
                break
            time.sleep(0.1)

        # stopped and not armed: no playhead line
        out["playhead_before"] = ev(ws, "!!document.querySelector('.tl-playhead')")

        # arm via seek_cue on the stopped group
        urllib.request.urlopen(urllib.request.Request(
            "http://127.0.0.1:8765/api/cmd",
            data=json.dumps({"cmd": "seek_cue", "cue_id": GROUP,
                             "position_ms": ARM_MS}).encode()))
        # wait for the SSE show_edited -> resync -> render
        left = None
        for _ in range(40):
            time.sleep(0.1)
            left = ev(ws, """(() => {
              const p = document.querySelector('.tl-playhead');
              return p ? parseFloat(p.style.left) : null;
            })()""")
            if left != None:
                break
        out["playhead_left_px"] = left

        expected = round(ARM_MS / 1000 * PX_PER_SEC)   # msToPx(2000,100) = 200
        out["expected_px"] = expected
        out["PASS"] = (out["playhead_before"] is False
                       and left is not None and abs(left - expected) <= 3)
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
    finally:
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
