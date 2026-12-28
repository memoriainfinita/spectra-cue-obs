# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the corner-pin Warp panel:
#   - selecting the video cue c2 reveals the "Warp" bottom-tab button
#   - the panel renders 4 draggable .warp-handle corners
#   - dragging a corner posts set_corner_pin_live (throttled, cue c2)
#   - releasing posts edit_cue carrying params.corners
#   - the Preview toggle posts preview_corner_pin{on:true}
# The dev_server's corner-pin commands are no-ops, so we assert /api/lastpost.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9351
PROFILE = os.path.join(HERE, "cdp_profile_cornerpin")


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


def post(cmd):
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


def lastpost():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))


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
        # Select the video cue c2 so the Warp tab becomes available; wait for the
        # SSE resync to reflect the playhead before opening the tab.
        post({"cmd": "select", "cue_id": "c2"})
        ph = None
        for _ in range(40):
            ph = ev(ws, "(() => { const r = document.querySelector('tr.cue.playhead'); return r ? r.getAttribute('data-cue-id') : null; })()")
            if ph == "c2":
                break
            time.sleep(0.1)
        out["selected_playhead"] = ph

        # Open the Warp tab (button identified by its label).
        out["warp_tab_opened"] = ev(ws, """(() => {
          const b = [...document.querySelectorAll('.bottom-tabs button')].find(x => x.textContent.trim() === 'Warp');
          if (!b) return false; b.click(); return true;
        })()""")
        time.sleep(0.3)
        out["handle_count"] = ev(ws, "document.querySelectorAll('.warp-handle').length")

        # Drag the top-left corner (data-corner=0) toward the lane interior.
        ev(ws, """(() => {
          const h = document.querySelector('.warp-handle[data-corner="0"]');
          const lane = document.querySelector('.warp-lane');
          const hr = h.getBoundingClientRect(), lr = lane.getBoundingClientRect();
          const tx = lr.left + lr.width * 0.35, ty = lr.top + lr.height * 0.30;
          const pe = (type, x, y, target) => target.dispatchEvent(new PointerEvent(type, {
            bubbles: true, cancelable: true, clientX: x, clientY: y }));
          pe('pointerdown', hr.left + hr.width/2, hr.top + hr.height/2, h);
          pe('pointermove', tx, ty, document);
          return true;
        })()""")
        time.sleep(0.4)   # let the throttled rAF fire
        out["live"] = lastpost()

        # Release -> commit.
        ev(ws, """(() => {
          document.dispatchEvent(new PointerEvent('pointerup', {
            bubbles: true, cancelable: true, clientX: 100, clientY: 100 }));
          return true;
        })()""")
        time.sleep(0.3)
        out["commit"] = lastpost()

        # Preview toggle -> the app starts polling preview_state, so the transport
        # row appears (round-trip through the poll). Assert via the DOM, not
        # lastpost (the poll overwrites it every ~120ms).
        out["preview_toggled"] = ev(ws, """(() => {
          const b = document.querySelector('.warp-preview');
          if (b) { b.click(); return true; }
          return false;
        })()""")
        time.sleep(0.4)   # let the poll fetch + redraw
        out["transport_present"] = ev(ws, "!!document.querySelector('.warp-transport')")
        out["playpause_before"] = ev(ws, "(() => { const b = document.querySelector('.warp-playpause'); return b ? (b.title || '') + '/' + !!b.querySelector('svg') : null; })()")

        # Play -> the glyph flips to pause after the next poll.
        ev(ws, "document.querySelector('.warp-playpause').click()")
        time.sleep(0.4)
        out["playpause_after"] = ev(ws, "(() => { const b = document.querySelector('.warp-playpause'); return b ? (b.title || '') + '/' + !!b.querySelector('svg') : null; })()")

        # Scrub to ~50% -> the head moves to ~50% after the next poll.
        ev(ws, """(() => {
          const s = document.querySelector('.warp-scrub');
          const r = s.getBoundingClientRect();
          s.dispatchEvent(new PointerEvent('pointerdown', {
            bubbles: true, cancelable: true, clientX: r.left + r.width * 0.5, clientY: r.top + r.height / 2 }));
          document.dispatchEvent(new PointerEvent('pointerup', { bubbles: true, cancelable: true }));
          return true;
        })()""")
        time.sleep(0.4)
        out["scrub_head_pct"] = ev(ws, """(() => {
          const h = document.querySelector('.warp-scrub-head');
          return h ? parseFloat(h.style.left) : null;
        })()""")
        # The canvas must fill its lane; otherwise the quad renders small while the
        # % positioned handles spread across the (larger) lane.
        out["lane_rect"] = ev(ws, "(() => { const r = document.querySelector('.warp-lane').getBoundingClientRect(); return {w: Math.round(r.width), h: Math.round(r.height)}; })()")
        out["canvas_rect"] = ev(ws, "(() => { const r = document.querySelector('.warp-canvas').getBoundingClientRect(); return {w: Math.round(r.width), h: Math.round(r.height)}; })()")
        out["errors"] = ev(ws, "window.__errs")

        lane = out["lane_rect"] or {}
        canv = out["canvas_rect"] or {}
        canvas_fills = (abs(lane.get("w", 0) - canv.get("w", -99)) <= 2
                        and abs(lane.get("h", 0) - canv.get("h", -99)) <= 2)
        out["canvas_fills_lane"] = canvas_fills
        lane_aspect = lane.get("w", 0) / lane.get("h", 1) if lane.get("h") else 0
        out["lane_aspect"] = round(lane_aspect, 3)
        out["lane_is_16_9"] = abs(lane_aspect - 16 / 9) < 0.15

        live = out["live"] or {}
        commit = out["commit"] or {}
        corners_live = live.get("corners")
        corners_commit = ((commit.get("cue") or {}).get("params") or {}).get("corners")

        out["PASS"] = (
            out["selected_playhead"] == "c2"
            and out["warp_tab_opened"] is True
            and out["handle_count"] == 4
            and live.get("cmd") == "set_corner_pin_live"
            and live.get("cue_id") == "c2"
            and isinstance(corners_live, list) and len(corners_live) == 4
            and commit.get("cmd") == "edit_cue"
            and isinstance(corners_commit, list) and len(corners_commit) == 4
            and out["preview_toggled"] is True
            and out["transport_present"] is True
            and out["playpause_before"] == "Play/true"   # icon + title (paused)
            and out["playpause_after"] == "Pause/true"   # icon + title (playing)
            and isinstance(out["scrub_head_pct"], (int, float))
            and 40 <= out["scrub_head_pct"] <= 60
            and out["canvas_fills_lane"] is True
            and out["lane_is_16_9"] is True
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
