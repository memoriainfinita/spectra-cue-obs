# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of loop points + devamp:
#   Phase A (waveform, c1 audio):
#     - Loop off -> the waveform does NOT draw .wf-loopstart/.wf-loopend
#     - edit_cue with loop:true + region -> .wf-loopstart and .wf-loopend appear
#     - dragging .wf-loopstart -> edit_cue with params.loop_start_ms
#     - dragging .wf-loopend   -> edit_cue with params.loop_end_ms
#   Phase B (Active Cues):
#     - a row with vamping:true shows the .ac-devamp button; one without it does not
#     - clicking .ac-devamp -> devamp_cue with its cue_id
#   - no page errors
# The default fixture is untouched (loop is switched on via edit_cue): probe_waveform
# still sees 4 handles. Session-28 trap: a fresh page load before each drag.
# Move and release are dispatched on document and bubble to window, where the
# panel listens.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9345
PROFILE = os.path.join(HERE, "cdp_profile_loop_devamp")

# Clean baseline for c1 (no region, no fades) so each gesture is independent.
BASE_C1 = {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
           "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
           "next_action": "do_nothing", "armed": True, "group_mode": "none",
           "color": 16746496, "children": [],
           "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0}}

# Same cue with Loop on and a region well inside the ~500ms file axis.
LOOP_C1 = json.loads(json.dumps(BASE_C1))
LOOP_C1["params"].update({"loop": True, "loop_start_ms": 120, "loop_end_ms": 360})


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


def nav_fresh(ws, cue_id, cue=None):
    # Optionally install a cue variant, select it, then boot a fresh page so the
    # snapshot carries the selection and the pointerup queue is reset (session 28).
    if cue is not None:
        post({"cmd": "edit_cue", "cue": json.loads(json.dumps(cue))})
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


def open_wf(ws, want_loop):
    # Click the Waveform tab; wait for the peaks. With Loop on, the loop
    # handles must appear; otherwise wait for the 4 trim/fade handles.
    ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
           ".find(b => b.textContent.trim() === 'Waveform').click()")
    for _ in range(80):
        if want_loop:
            if ev(ws, "!!document.querySelector('.wf-loopstart')"):
                break
        elif ev(ws, "document.querySelectorAll('.wf-handle').length") >= 4:
            break
        time.sleep(0.1)


# Synthetic drag: pointerdown on the handle, pointermove+up on document, from
# where they bubble to the panel's listeners on window.
def drag(ws, selector, dx):
    # The gap before the release is a hand's: the press posts a select of its own,
    # and with none the two requests can arrive in either order.
    return ev(ws, f"""(async () => {{
      const el = document.querySelector({json.dumps(selector)});
      if (!el) return {{err: 'no-el'}};
      const r = el.getBoundingClientRect();
      const y = r.top + r.height / 2;
      const x0 = r.left + r.width / 2;
      const pd = (type, x, target) => target.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: y }}));
      pd('pointerdown', x0, el);
      pd('pointermove', x0 + {dx}, document);
      await new Promise(r => setTimeout(r, 150));
      pd('pointerup', x0 + {dx}, document);
      return {{ x0 }};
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
        errs = []

        # A1: Loop off -> no loop handles.
        nav_fresh(ws, "c1", cue=BASE_C1); open_wf(ws, want_loop=False)
        out["no_loop_handles"] = ev(ws, "!document.querySelector('.wf-loopstart') "
                                        "&& !document.querySelector('.wf-loopend')")
        errs += ev(ws, "window.__errs") or []

        # A2: Loop on with a region -> both loop handles render.
        nav_fresh(ws, "c1", cue=LOOP_C1); open_wf(ws, want_loop=True)
        out["loop_handles"] = ev(ws, "!!document.querySelector('.wf-loopstart') "
                                     "&& !!document.querySelector('.wf-loopend')")
        errs += ev(ws, "window.__errs") or []

        # A3: drag loop-start right -> edit_cue with loop_start_ms.
        nav_fresh(ws, "c1", cue=LOOP_C1); open_wf(ws, want_loop=True)
        drag(ws, ".wf-loopstart", 40); time.sleep(0.3)
        lp = lastpost()
        out["loopstart_cmd"] = lp.get("cmd")
        out["loopstart_ms"] = (lp.get("cue") or {}).get("params", {}).get("loop_start_ms")
        errs += ev(ws, "window.__errs") or []

        # A4: drag loop-end left -> edit_cue with loop_end_ms.
        nav_fresh(ws, "c1", cue=LOOP_C1); open_wf(ws, want_loop=True)
        drag(ws, ".wf-loopend", -40); time.sleep(0.3)
        lp = lastpost()
        out["loopend_cmd"] = lp.get("cmd")
        out["loopend_ms"] = (lp.get("cue") or {}).get("params", {}).get("loop_end_ms")
        errs += ev(ws, "window.__errs") or []

        # B1: Active Cues -> vamping row shows the devamp button, non-vamping does not.
        post({"cmd": "_set_live", "entries": [
            {"cue_id": "c1", "vamping": True}, {"cue_id": "g1b"}]})
        time.sleep(0.4)
        ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
               ".find(b => b.textContent.trim() === 'Active Cues').click()")
        time.sleep(0.4)
        out["devamp_btn_counts"] = ev(ws, "document.querySelectorAll('.ac-devamp').length")

        # B2: click the devamp button -> devamp_cue with c1.
        ev(ws, "document.querySelector('.ac-devamp').click()"); time.sleep(0.3)
        lp = lastpost()
        out["devamp_cmd"] = lp.get("cmd")
        out["devamp_cue"] = lp.get("cue_id")
        errs += ev(ws, "window.__errs") or []

        out["errors"] = errs
        out["PASS"] = (
            out["no_loop_handles"] is True
            and out["loop_handles"] is True
            and out["loopstart_cmd"] == "edit_cue" and out["loopstart_ms"] is not None
            and out["loopend_cmd"] == "edit_cue" and out["loopend_ms"] is not None
            and out["devamp_btn_counts"] == 1
            and out["devamp_cmd"] == "devamp_cue" and out["devamp_cue"] == "c1"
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
