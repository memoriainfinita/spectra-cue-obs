# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del picker de curva de fade + envelope:
#   - instalar fade_in/fade_out con curva en c1 via edit_cue (fixture por defecto intacto)
#   - select c1 (audio): el panel inferior arranca en la pestana Inspector
#   - (Inspector) el Dropdown de curva de fade-in muestra la forma actual (Linear)
#   - (Inspector) elegir "Ease out" commitea edit_cue con fade_in.curve == "ease_out"
#   - (Waveform) abrir la pestana -> el canvas dibuja la envelope (hasEnvelope === "1")
#   - sin errores de pagina
# OJO: el panel inferior monta SOLO la pestana activa (Inspector | ... | Waveform son
# mutuamente excluyentes, app.js:579-585). El dropdown vive en Inspector; el canvas en
# Waveform. Por eso se comprueban en fases separadas.
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9341
PROFILE = os.path.join(HERE, "cdp_profile_fade_curve")

# c1 with a fade-in + fade-out carrying an explicit curve, installed via edit_cue
# (the dev_server reflects edits into its SNAPSHOT; the default fixture is untouched).
C1_FADED = {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
            "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
            "next_action": "do_nothing", "armed": True, "group_mode": "none",
            "color": 16746496, "children": [],
            "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0},
            "fade_in": {"duration_ms": 200, "curve": "linear"},
            "fade_out": {"duration_ms": 150, "curve": "linear"}}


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


def nav_fresh(ws, cue_id):
    # Install the faded c1 + select it server-side, then boot a fresh page so the
    # snapshot already carries the edit and the selection.
    post({"cmd": "edit_cue", "cue": json.loads(json.dumps(C1_FADED))})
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


def drag(ws, selector, dx):
    # Synthetic drag: pointerdown on the handle, pointermove + pointerup on window
    # at start+dx. First drag gesture per page delivers its pointerup (session-28).
    # The gap before the release is a hand's: the press posts a select of its own,
    # and with none the two requests can arrive in either order.
    return ev(ws, f"""(async () => {{
      const el = document.querySelector({json.dumps(selector)});
      if (!el) return {{err: 'no-el'}};
      const r = el.getBoundingClientRect();
      const y = r.top + r.height / 2, x0 = r.left + r.width / 2;
      const pd = (type, x, target) => target.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: y }}));
      pd('pointerdown', x0, el);
      pd('pointermove', x0 + {dx}, window);
      await new Promise(r => setTimeout(r, 150));
      pd('pointerup', x0 + {dx}, window);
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

        # Fresh load selects c1; the bottom panel defaults to the Inspector tab,
        # so the fade-curve dropdowns are mounted. Waveform is a SEPARATE tab
        # (only one bottom tab mounted at a time), opened after the inspector checks.
        nav_fresh(ws, "c1")

        # 1 (Inspector): the fade-in curve dropdown button shows the current shape
        # (Linear). The Dropdown's `id` prop is internal (not a DOM id), so target
        # it by its wrapping label text.
        out["fincurve_label"] = ev(
            ws, "(() => { const l = [...document.querySelectorAll('label')]"
                ".find(x => x.textContent.includes('Fade in curve'));"
                " return l ? l.querySelector('.dd-label').textContent.trim() : null; })()")

        # 2 (Inspector): choosing "Ease out" commits edit_cues with fade_in.curve.
        ev(ws, "(() => { const l = [...document.querySelectorAll('label')]"
               ".find(x => x.textContent.includes('Fade in curve'));"
               " l.querySelector('.dd-btn').click(); })()")
        time.sleep(0.1)
        ev(ws, "[...document.querySelectorAll('.dd-item')]"
               ".find(b => b.textContent.trim() === 'Ease out').click()")
        time.sleep(0.2)
        lp = lastpost()
        out["curve_lastpost"] = lp.get("cmd")
        out["curve_value"] = (lp.get("patch") or {}).get("fade_in", {}).get("curve")

        # 3 (Waveform): open the tab; the canvas draws the fade envelope.
        open_wf(ws)
        out["has_envelope"] = ev(ws, "document.querySelector('.wf-canvas').dataset.hasEnvelope")

        # 4 (Waveform): dragging the fade-in marker preserves the chosen curve
        # (ease_out set in phase 2) instead of resetting it to linear.
        drag(ws, ".wf-handle.wf-fadein", 60)
        time.sleep(0.3)
        lp = lastpost()
        out["drag_lastpost"] = lp.get("cmd")
        out["drag_curve"] = (lp.get("cue") or {}).get("fade_in", {}).get("curve")

        errs += ev(ws, "window.__errs") or []
        out["errors"] = errs
        out["PASS"] = (
            out["has_envelope"] == "1"
            and out["fincurve_label"] == "Linear"
            and out["curve_lastpost"] == "edit_cues"
            and out["curve_value"] == "ease_out"
            and out["drag_lastpost"] == "edit_cue"
            and out["drag_curve"] == "ease_out"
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
