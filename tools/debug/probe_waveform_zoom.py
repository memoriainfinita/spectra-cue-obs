# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the waveform panel's zoom + scroll:
#   - wheel over .wf-lane -> the [viewStart,viewEnd] window narrows (zoom in)
#   - the .wf-zoom-in button narrows it further, centered
#   - dragging .wf-scroll-thumb moves viewStart, constant span
#   - seek while zoomed -> seek_cue with a position inside the visible window
#   - reset: select another cue and come back -> full view [0, ~fileMs]
# Starts its own dev_server (500 ms stereo fixture) and Chrome headless, with its
# own profile and port so as not to collide with other probes.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9342
PROFILE = os.path.join(HERE, "cdp_profile_zoom")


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


def boot(ws, stereo):
    post({"cmd": "select", "cue_id": "c1"})
    ev(ws, f"localStorage.setItem('spectra.layout', JSON.stringify({{waveformStereo:{str(stereo).lower()}}}))")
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


def open_wf(ws):
    ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
           ".find(b => b.textContent.trim() === 'Waveform').click()")
    for _ in range(80):
        if ev(ws, "document.querySelector('.wf-canvas') && "
                  "document.querySelector('.wf-canvas').dataset.channels === '2'"):
            break
        time.sleep(0.1)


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

        boot(ws, False)
        open_wf(ws)

        def view():
            # Defensive: the canvas re-mounts briefly on selection change; return
            # (None, None) rather than crashing on int(None).
            if not ev(ws, "!!document.querySelector('.wf-canvas')"):
                return (None, None)
            return (int(ev(ws, "document.querySelector('.wf-canvas').dataset.viewStart")),
                    int(ev(ws, "document.querySelector('.wf-canvas').dataset.viewEnd")))

        # NOTE: the dev_server fixture WAV is 500 ms, so fileMs == ~500 here even
        # though SNAPSHOT.durations["c1"] == 83500 (outMs clamps to the file axis).
        out = {}
        s0, e0 = view()                       # full view [0, ~500]
        out["full"] = [s0, e0]

        # Wheel zoom-in over the lane center -> span shrinks.
        ev(ws, "(() => { const l = document.querySelector('.wf-lane');"
               " const r = l.getBoundingClientRect();"
               " l.dispatchEvent(new WheelEvent('wheel', {deltaY:-100,"
               " clientX:r.left+r.width/2, clientY:r.top+r.height/2, bubbles:true, cancelable:true})); })()")
        for _ in range(40):
            if (view()[1] - view()[0]) < (e0 - s0):
                break
            time.sleep(0.05)
        s1, e1 = view()
        out["after_wheel"] = [s1, e1]

        # Zoom-in button shrinks further, centered.
        ev(ws, "document.querySelector('.wf-zoom-in').click()")
        time.sleep(0.2)
        s2, e2 = view()
        out["after_plus"] = [s2, e2]

        def thumb_left():
            return float(ev(ws, "parseFloat(document.querySelector('.wf-scroll-thumb').style.left) || 0"))

        # Drag the scroll thumb right -> startMs increases, span unchanged, and the
        # thumb itself moves right (its left% tracks startMs on the file axis).
        span2 = e2 - s2
        thumb0 = thumb_left()
        ev(ws, "(() => { const t = document.querySelector('.wf-scroll-thumb');"
               " const r = t.getBoundingClientRect();"
               " const cx = r.left + r.width/2, cy = r.top + r.height/2;"
               " t.dispatchEvent(new PointerEvent('pointerdown', {clientX:cx, clientY:cy, bubbles:true, button:0}));"
               " window.dispatchEvent(new PointerEvent('pointermove', {clientX:cx+120, clientY:cy, bubbles:true}));"
               " window.dispatchEvent(new PointerEvent('pointerup', {clientX:cx+120, clientY:cy, bubbles:true})); })()")
        time.sleep(0.2)
        s3, e3 = view()
        thumb1 = thumb_left()
        out["after_scroll"] = [s3, e3]
        out["thumb"] = [thumb0, thumb1]

        # Seek while zoomed -> seek_cue position lands inside the CURRENT window
        # (s3,e3, after the scroll), not the pre-scroll window.
        ev(ws, "(() => { const l = document.querySelector('.wf-lane');"
               " const r = l.getBoundingClientRect();"
               " const cx = r.left + r.width*0.5, cy = r.top + r.height/2;"
               " l.dispatchEvent(new PointerEvent('pointerdown', {clientX:cx, clientY:cy, bubbles:true, button:0}));"
               " window.dispatchEvent(new PointerEvent('pointerup', {clientX:cx, clientY:cy, bubbles:true})); })()")
        time.sleep(0.2)
        last = json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))
        out["seek"] = last
        seek_ms = last.get("position_ms", -1) if last.get("cmd") == "seek_cue" else -1

        # Reset: select a different cue then back -> full view again.
        post({"cmd": "select", "cue_id": "c2"})
        time.sleep(0.2)
        post({"cmd": "select", "cue_id": "c1"})
        for _ in range(40):
            if view() == (s0, e0):
                break
            time.sleep(0.05)
        s4, e4 = view()
        out["after_reset"] = [s4, e4]

        errs = ev(ws, "window.__errs") or []
        out["errors"] = errs
        out["PASS"] = (
            (e1 - s1) < (e0 - s0)                      # wheel zoomed in
            and (e2 - s2) < (e1 - s1)                  # + button zoomed further
            and s3 > s2 and abs((e3 - s3) - span2) <= 2  # scroll moved, span kept
            and thumb1 > thumb0                          # thumb tracks startMs (not pinned at 0)
            and s3 <= seek_ms <= e3 and last.get("cmd") == "seek_cue"  # seek inside current window
            and (s4, e4) == (s0, e0)                   # reset to full
            and not errs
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
