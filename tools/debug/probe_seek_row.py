# SPDX-License-Identifier: GPL-3.0
# CDP probe: drag a live cue's row progress bar to scrub. Verifies the panel
# emits exactly one seek_cue on pointerup (not during pointermove) with the
# position derived from the drop x over the track, offset by the cue duration.
# Reuses probe.py's headless Chrome + CDP scaffold. Starts its own dev_server.
import json, subprocess, sys, time, urllib.request, socket, os
import websocket

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9334
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile_row")
CUE = "g1b"   # live media cue seeded in the fixture (duration 3000ms)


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


def lastpost():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))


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
        # Disable the disk cache: cdp_profile persists across runs and would
        # otherwise serve a stale app.js (the documented CEF/Chrome cache trap).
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

        # the seektrack for the live cue's row must exist
        out["seektrack_present"] = ev(ws, f"""
          !!document.querySelector('tr[data-cue-id="{CUE}"] .seektrack')""")

        # Seed a known lastpost so we can detect any seek emitted mid-drag.
        urllib.request.urlopen(urllib.request.Request(
            "http://127.0.0.1:8765/api/cmd",
            data=json.dumps({"cmd": "noop_marker"}).encode()))

        # Synthesize the drag with real PointerEvents (headless honors synthetic
        # dispatch reliably). Step 1: pointerdown + pointermove to 60% of the
        # track width. The bar should preview but NO command should be posted yet.
        res = ev(ws, f"""(() => {{
          const track = document.querySelector('tr[data-cue-id="{CUE}"] .seektrack');
          if (!track) return {{err: 'no-track'}};
          const r = track.getBoundingClientRect();
          window.__seek = {{ r, x60: r.left + r.width * 0.6, y: r.top + r.height / 2 }};
          const pd = (type, x, target) => target.dispatchEvent(new PointerEvent(type, {{
            bubbles: true, cancelable: true, clientX: x, clientY: window.__seek.y }}));
          pd('pointerdown', r.left + 2, track);
          pd('pointermove', window.__seek.x60, window);
          return {{ barW: track.querySelector('.progress').style.width, width: r.width }};
        }})()""")
        out["after_move"] = res
        time.sleep(0.2)
        out["lastpost_during_drag"] = lastpost().get("cmd")   # must still be noop_marker

        # Step 2: pointerup -> exactly here the seek_cue is posted.
        ev(ws, """(() => {
          const s = window.__seek;
          window.dispatchEvent(new PointerEvent('pointerup', {
            bubbles: true, cancelable: true, clientX: s.x60, clientY: s.y }));
          return true;
        })()""")
        time.sleep(0.3)
        lp = lastpost()
        out["lastpost"] = lp

        dur = json.load(urllib.request.urlopen(
            "http://127.0.0.1:8765/api/snapshot"))["durations"][CUE]
        expected = round(0.6 * dur)
        commit_ok = (lp.get("cmd") == "seek_cue" and lp.get("cue_id") == CUE
                     and abs(lp.get("position_ms", 0) - expected) <= dur * 0.03)
        out["expected_ms"] = expected
        out["PASS"] = (bool(out["seektrack_present"])
                       and out["lastpost_during_drag"] == "noop_marker"
                       and commit_ok)
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
    finally:
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
