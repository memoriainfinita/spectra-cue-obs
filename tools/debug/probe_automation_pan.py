# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the pan automation lane on the waveform:
#   - select c1 (audio) and open the Waveform tab (peaks ready -> 4 wf-handles)
#   - a "Pan" wf-toggle exists; clicking it enters env mode on the pan lane
#     (canvas envPoints=0, no point spans yet, implicit center line)
#   - double-click empty lane adds a point -> edit_cue with params.automation
#     carrying a {target:"pan"} lane
#   - a second double-click adds another point (2 points)
#   - dragging the first point posts edit_cue whose pan lane[0] moved
#   - double-clicking a point removes it (edit_cue with one fewer point)
#   - no page errors
# The dev_server reflects edit_cue into its SNAPSHOT generically (_replace_cue).
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9362
PROFILE = os.path.join(HERE, "cdp_profile_automation_pan")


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


def pan_points(lp):
    autom = ((lp.get("cue") or {}).get("params") or {}).get("automation")
    if not isinstance(autom, list):
        return None
    for lane in autom:
        if isinstance(lane, dict) and lane.get("target") == "pan":
            return lane.get("points")
    return None


def nav_fresh(ws, cue_id):
    post({"cmd": "select", "cue_id": cue_id})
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
        if ev(ws, "document.querySelectorAll('.wf-handle').length") == 4:
            break
        time.sleep(0.1)


def dblclick(ws, selector, fx, fy):
    return ev(ws, f"""(() => {{
      const el = document.querySelector({json.dumps(selector)});
      if (!el) return {{err: 'no-el'}};
      const r = el.getBoundingClientRect();
      el.dispatchEvent(new MouseEvent('dblclick', {{ bubbles: true, cancelable: true,
        clientX: r.left + r.width * {fx}, clientY: r.top + r.height * {fy} }}));
      return true;
    }})()""")


def drag_point(ws, idx, fx, fy):
    # The gap before the release is a hand's: the press posts a select of its own,
    # and with none the two requests can arrive in either order.
    return ev(ws, f"""(async () => {{
      const pt = document.querySelector('.wf-env-pt[data-i="{idx}"]');
      const lane = document.querySelector('.wf-lane');
      if (!pt || !lane) return {{err: 'no-el'}};
      const pr = pt.getBoundingClientRect(), lr = lane.getBoundingClientRect();
      const tx = lr.left + lr.width * {fx}, ty = lr.top + lr.height * {fy};
      const pe = (type, x, y, target) => target.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: y }}));
      pe('pointerdown', pr.left + pr.width/2, pr.top + pr.height/2, pt);
      pe('pointermove', tx, ty, window);
      await new Promise(r => setTimeout(r, 150));
      pe('pointerup', tx, ty, window);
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
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})

        out = {}
        nav_fresh(ws, "c1")
        open_wf(ws)

        # 1: the Pan toggle exists; entering env mode shows the implicit center
        # line (envPoints=0) and no point spans yet.
        out["pan_toggle_present"] = ev(
            ws, "!![...document.querySelectorAll('.wf-toggle')].find(b => b.textContent.trim() === 'Pan')")
        ev(ws, "[...document.querySelectorAll('.wf-toggle')].find(b => b.textContent.trim() === 'Pan').click()")
        time.sleep(0.2)
        out["env_points_before"] = ev(ws, "document.querySelector('.wf-canvas').dataset.envPoints")
        out["spans_before"] = ev(ws, "document.querySelectorAll('.wf-env-pt').length")

        # 2: double-click empty lane -> add a point in the pan lane.
        dblclick(ws, ".wf-lane", 0.30, 0.30)
        time.sleep(0.3)
        lp = lastpost()
        env1 = pan_points(lp)
        out["add1_cmd"] = lp.get("cmd")
        out["add1_len"] = len(env1) if isinstance(env1, list) else None
        out["spans_after_add1"] = ev(ws, "document.querySelectorAll('.wf-env-pt').length")

        # 3: a second double-click adds another point.
        dblclick(ws, ".wf-lane", 0.70, 0.70)
        time.sleep(0.3)
        lp = lastpost()
        env2 = pan_points(lp)
        out["add2_len"] = len(env2) if isinstance(env2, list) else None
        out["spans_after_add2"] = ev(ws, "document.querySelectorAll('.wf-env-pt').length")
        before0 = env2[0] if isinstance(env2, list) and env2 else None

        # 4: drag the first point -> its position/value moves.
        drag_point(ws, 0, 0.50, 0.20)
        time.sleep(0.3)
        lp = lastpost()
        env3 = pan_points(lp)
        out["drag_cmd"] = lp.get("cmd")
        after0 = env3[0] if isinstance(env3, list) and env3 else None
        out["drag_moved"] = bool(before0 and after0 and (before0[0] != after0[0] or before0[1] != after0[1]))
        out["drag_len"] = len(env3) if isinstance(env3, list) else None

        # 5: double-click a point removes it.
        dblclick(ws, ".wf-env-pt[data-i=\"1\"]", 0.5, 0.5)
        time.sleep(0.3)
        lp = lastpost()
        env4 = pan_points(lp)
        out["del_cmd"] = lp.get("cmd")
        out["del_len"] = len(env4) if isinstance(env4, list) else None

        out["errors"] = ev(ws, "window.__errs") or []
        out["PASS"] = (
            out["pan_toggle_present"] is True
            and out["env_points_before"] == "0"
            and out["spans_before"] == 0
            and out["add1_cmd"] == "edit_cue"
            and out["add1_len"] == 1
            and out["spans_after_add1"] == 1
            and out["add2_len"] == 2
            and out["spans_after_add2"] == 2
            and out["drag_cmd"] == "edit_cue"
            and out["drag_moved"] is True
            and out["drag_len"] == 2
            and out["del_cmd"] == "edit_cue"
            and out["del_len"] == 1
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
