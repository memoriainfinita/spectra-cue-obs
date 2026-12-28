# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the cue-add icon palette:
#   - the toolbar shows 5 .pal-icon buttons (audio/video/image/control/group)
#   - clicking the audio icon posts add_cue(type=audio) after the selection (c1)
#   - dragging the video icon onto c1's top third posts add_cue(type=video)
#     before c1 (parent "", index 0)
#   - dragging the image icon onto c2's lower half posts add_cue after c2 (index 2)
#   - dragging onto g1's middle (a group) posts add_cue into g1 (parent g1)
#   - dropping outside any row posts no add_cue (marker survives)
# The dev_server's add_cue is canned, so we assert /api/lastpost, not the snapshot.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9343
PROFILE = os.path.join(HERE, "cdp_profile_palette")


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


# Drag palette icon of `dtype` onto row `cue_id` at vertical fraction `frac`.
def drag_icon_to_row(ws, dtype, cue_id, frac):
    ev(ws, f"""(() => {{
      const icon = document.querySelector('.pal-icon[data-type="{dtype}"]');
      const row = document.querySelector('tr.cue[data-cue-id="{cue_id}"]');
      const ir = icon.getBoundingClientRect(), rr = row.getBoundingClientRect();
      const y = rr.top + rr.height * {frac};
      const pe = (type, x, yy, target) => target.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: yy }}));
      pe('pointerdown', ir.left + ir.width/2, ir.top + ir.height/2, icon);
      pe('pointermove', rr.left + rr.width/2, y, document);
      pe('pointerup',   rr.left + rr.width/2, y, document);
      return true;
    }})()""")


def click_icon(ws, dtype):
    ev(ws, f"""(() => {{
      const icon = document.querySelector('.pal-icon[data-type="{dtype}"]');
      const ir = icon.getBoundingClientRect();
      const x = ir.left + ir.width/2, y = ir.top + ir.height/2;
      const pe = (type) => icon.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: y }}));
      pe('pointerdown'); pe('pointerup');
      return true;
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
        out["icon_count"] = ev(ws, "document.querySelectorAll('.cue-palette .pal-icon').length")
        out["icon_types"] = ev(ws, "[...document.querySelectorAll('.cue-palette .pal-icon')].map(b=>b.getAttribute('data-type'))")

        # Click c1's row so a palette click adds after it (top level, index 1).
        # The row and not a posted select: a select from another client moves the
        # playhead and leaves this panel's selection alone, on purpose.
        ev(ws, "document.querySelector('tr.cue[data-cue-id=\"c1\"]').click()")
        ph = None
        for _ in range(40):
            ph = ev(ws, "(() => { const r = document.querySelector('tr.cue.playhead'); return r ? r.getAttribute('data-cue-id') : null; })()")
            if ph == "c1":
                break
            time.sleep(0.1)
        out["selected_playhead"] = ph

        # click audio -> add after selection
        click_icon(ws, "audio"); time.sleep(0.3)
        out["click"] = lastpost()

        # drag video onto c1 top third -> before c1 (index 0)
        drag_icon_to_row(ws, "video", "c1", 0.15); time.sleep(0.3)
        out["drag_before"] = lastpost()

        # drag image onto c2 lower half -> after c2 (index 2)
        drag_icon_to_row(ws, "image", "c2", 0.85); time.sleep(0.3)
        out["drag_after"] = lastpost()

        # drag control onto g1 middle -> into g1 (parent g1)
        drag_icon_to_row(ws, "control", "g1", 0.5); time.sleep(0.3)
        out["drag_into"] = lastpost()

        # drop outside any row -> no add_cue. Seed a marker, then drag to (2,2).
        post({"cmd": "noop_marker"}); time.sleep(0.2)
        ev(ws, """(() => {
          const icon = document.querySelector('.pal-icon[data-type="audio"]');
          const ir = icon.getBoundingClientRect();
          const pe = (type, x, y, target) => target.dispatchEvent(new PointerEvent(type, {
            bubbles: true, cancelable: true, clientX: x, clientY: y }));
          pe('pointerdown', ir.left + ir.width/2, ir.top + ir.height/2, icon);
          pe('pointermove', 2, 2, document);
          pe('pointerup',   2, 2, document);
          return true;
        })()""")
        time.sleep(0.3)
        out["drop_outside"] = lastpost()
        out["errors"] = ev(ws, "window.__errs")

        def is_add(lp, typ, parent, index):
            return (lp.get("cmd") == "add_cue" and lp.get("type") == typ
                    and (lp.get("location") or {}).get("parent_id") == parent
                    and (lp.get("location") or {}).get("index") == index)

        out["PASS"] = (
            out["icon_count"] == 9
            and out["icon_types"] == ["audio", "video", "image", "control", "obs",
                                      "osc", "http", "midi", "group"]
            and out["selected_playhead"] == "c1"
            and is_add(out["click"], "audio", "", 1)
            and is_add(out["drag_before"], "video", "", 0)
            and is_add(out["drag_after"], "image", "", 2)
            and is_add(out["drag_into"], "control", "g1", 2)
            and out["drop_outside"].get("cmd") == "noop_marker"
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
