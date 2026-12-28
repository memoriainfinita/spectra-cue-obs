# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del editor de onda (pestana Waveform):
#   - select c1 (audio) -> boton "Waveform" en .bottom-tabs; select g1 (grupo) -> sin boton
#   - abrir la pestana -> tras decode async, .wf-canvas + los 4 .wf-handle renderizan
#   - arrastrar .wf-in a la derecha  -> edit_cue con params.media_in_ms > 0
#   - arrastrar .wf-out a la izquierda -> edit_cue con params.media_out_ms menor que el eje del archivo
#   - arrastrar .wf-fadein a la derecha -> edit_cue con fade_in.duration_ms > 0
#   - clicar a media onda en .wf-lane -> seek_cue con position_ms > 0
#   - sin errores de pagina
# Chrome headless SI tiene AudioContext/decodeAudioData: valida logica de
# trim/fade/seek y render, NO el codec del CEF de OBS (eso es el smoke, Task 9).
# Trampa sesion 28: headless solo entrega el pointerup del primer gesto por
# pagina -> Page.navigate fresco antes de cada gesto de arrastre.
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9339
PROFILE = os.path.join(HERE, "cdp_profile_waveform")

# Clean baseline for c1 (no media_in_ms, no fades) so each gesture is independent
# of the previous edit_cue the dev_server persisted into its SNAPSHOT.
BASE_C1 = {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
           "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
           "next_action": "do_nothing", "armed": True, "group_mode": "none",
           "color": 16746496, "children": [],
           "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0}}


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


def has_wf_tab(ws):
    return ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
                  ".some(b => b.textContent.trim() === 'Waveform')")


def nav_fresh(ws, cue_id, reset=False):
    # Reset c1 + select the target cue server-side, then boot a fresh page so the
    # snapshot already carries the selection. Fresh page = the pointerup trap resets.
    if reset:
        post({"cmd": "edit_cue", "cue": json.loads(json.dumps(BASE_C1))})
    post({"cmd": "select", "cue_id": cue_id})
    # Fresh page load: re-fetches the snapshot (with the new selection) AND resets
    # the headless pointerup queue (session-28 trap) so each drag delivers its up.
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
    # Click the Waveform tab and wait for the async decode to paint the handles.
    ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
           ".find(b => b.textContent.trim() === 'Waveform').click()")
    for _ in range(80):
        if ev(ws, "document.querySelectorAll('.wf-handle').length") == 4:
            break
        time.sleep(0.1)


# Dispatch a synthetic drag: pointerdown on `selector`, then pointermove +
# pointerup at (start + dx) on window. Mirrors the seek-row probe. Returns the
# start x so callers can debug.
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
      pd('pointermove', x0 + {dx}, window);
      await new Promise(r => setTimeout(r, 150));
      pd('pointerup', x0 + {dx}, window);
      return {{ x0 }};
    }})()""")


def click_lane_mid(ws):
    return ev(ws, """(() => {
      const lane = document.querySelector('.wf-lane');
      const c = document.querySelector('.wf-canvas');
      const r = lane.getBoundingClientRect();
      const x = r.left + r.width / 2, y = r.top + r.height / 2;
      const pd = (type, tgt) => tgt.dispatchEvent(new PointerEvent(type, {
        bubbles: true, cancelable: true, clientX: x, clientY: y }));
      pd('pointerdown', c);
      pd('pointerup', window);
      return { x };
    })()""")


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

        # A1: c1 (audio) has the tab; g1 (group) does not.
        nav_fresh(ws, "c1", reset=True)
        out["tab_for_audio"] = has_wf_tab(ws)
        nav_fresh(ws, "g1")
        out["tab_for_group"] = has_wf_tab(ws)

        # A2: opening the tab paints the canvas + 4 handles after the async decode.
        nav_fresh(ws, "c1", reset=True)
        open_wf(ws)
        out["canvas_present"] = ev(ws, "!!document.querySelector('.wf-canvas')")
        out["handle_count"] = ev(ws, "document.querySelectorAll('.wf-handle').length")
        errs += ev(ws, "window.__errs") or []

        # A3: drag in-point right -> media_in_ms > 0.
        nav_fresh(ws, "c1", reset=True); open_wf(ws)
        drag(ws, ".wf-handle.wf-in", 100); time.sleep(0.3)
        lp = lastpost()
        out["in_lastpost"] = lp.get("cmd")
        out["in_media"] = (lp.get("cue") or {}).get("params", {}).get("media_in_ms")
        errs += ev(ws, "window.__errs") or []

        # A4: drag out-point left -> media_out_ms below the file axis (~500ms fixture).
        nav_fresh(ws, "c1", reset=True); open_wf(ws)
        drag(ws, ".wf-handle.wf-out", -100); time.sleep(0.3)
        lp = lastpost()
        out["out_lastpost"] = lp.get("cmd")
        out["out_duration"] = (lp.get("cue") or {}).get("params", {}).get("media_out_ms")
        errs += ev(ws, "window.__errs") or []

        # A5: drag fade-in right -> fade_in.duration_ms > 0.
        nav_fresh(ws, "c1", reset=True); open_wf(ws)
        drag(ws, ".wf-handle.wf-fadein", 100); time.sleep(0.3)
        lp = lastpost()
        out["fadein_lastpost"] = lp.get("cmd")
        out["fadein_ms"] = (lp.get("cue") or {}).get("fade_in", {}).get("duration_ms")
        errs += ev(ws, "window.__errs") or []

        # A6: click mid-lane -> seek_cue with position_ms > 0.
        nav_fresh(ws, "c1", reset=True); open_wf(ws)
        click_lane_mid(ws); time.sleep(0.3)
        lp = lastpost()
        out["seek_lastpost"] = lp.get("cmd")
        out["seek_pos"] = lp.get("position_ms")
        errs += ev(ws, "window.__errs") or []

        out["errors"] = errs
        out["PASS"] = (
            out["tab_for_audio"] is True
            and out["tab_for_group"] is False
            and out["canvas_present"] is True
            and out["handle_count"] == 4
            and out["in_lastpost"] == "edit_cue" and (out["in_media"] or 0) > 0
            and out["out_lastpost"] == "edit_cue" and (out["out_duration"] or 1e9) < 500
            and out["fadein_lastpost"] == "edit_cue" and (out["fadein_ms"] or 0) > 0
            and out["seek_lastpost"] == "seek_cue" and (out["seek_pos"] or 0) > 0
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
