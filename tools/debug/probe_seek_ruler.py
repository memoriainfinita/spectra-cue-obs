# SPDX-License-Identifier: GPL-3.0
# CDP probe: click the timeline ruler to seek the focused group. Opens the
# Timeline tab, clicks the canvas at a known x, and asserts the panel emits
# seek_cue on the group with position_ms = pxToMs(x). Reuses probe.py's scaffold.
# Starts its own dev_server (fixture: g1b playhead -> ancestor group g1, whose
# total is indefinite -- no durations entry -- so this also proves an indefinite
# group, as if a child were broken, stays ruler-scrubbable via the contentMs clamp).
import json, subprocess, sys, time, urllib.request, socket, os
import websocket

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9335
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile_ruler")
GROUP = "g1"        # ancestor timeline group resolved from the g1b playhead
PX_PER_SEC = 100    # default zoom; pxToMs(300) = 3000ms
CLICK_X = 300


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
        # otherwise serve a stale timeline.js (the documented CEF/Chrome cache trap).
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

        # open the Timeline tab
        out["tab_click"] = ev(ws, """(() => {
          const b = [...document.querySelectorAll('.bottom-tabs button')]
            .find(x => x.textContent.trim() === 'Timeline');
          if (!b) return 'no-tab'; b.click(); return 'ok';
        })()""")
        for _ in range(40):
            if ev(ws, "!!document.querySelector('.tl-canvas')"):
                break
            time.sleep(0.1)
        out["canvas_present"] = ev(ws, "!!document.querySelector('.tl-canvas')")

        urllib.request.urlopen(urllib.request.Request(
            "http://127.0.0.1:8765/api/cmd",
            data=json.dumps({"cmd": "noop_marker"}).encode()))

        # click the ruler strip (top of the canvas, clear of any block) at CLICK_X
        out["click"] = ev(ws, f"""(() => {{
          const c = document.querySelector('.tl-canvas');
          if (!c) return {{err: 'no-canvas'}};
          const r = c.getBoundingClientRect();
          const x = r.left + {CLICK_X};
          const y = r.top + 6;               // ruler zone, above the track blocks
          c.dispatchEvent(new PointerEvent('pointerdown',
            {{ bubbles: true, cancelable: true, clientX: x, clientY: y }}));
          window.dispatchEvent(new PointerEvent('pointerup',
            {{ bubbles: true, cancelable: true, clientX: x, clientY: y }}));
          return {{ left: r.left, width: r.width }};
        }})()""")
        time.sleep(0.3)
        lp = lastpost()
        out["lastpost"] = lp

        expected = round(CLICK_X / PX_PER_SEC * 1000)   # pxToMs(300,100) = 3000
        ok = (lp.get("cmd") == "seek_cue" and lp.get("cue_id") == GROUP
              and abs(lp.get("position_ms", 0) - expected) <= 60)
        out["expected_ms"] = expected
        out["PASS"] = bool(out["canvas_present"]) and ok
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
    finally:
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
