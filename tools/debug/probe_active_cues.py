# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del panel Active Cues del sidebar:
#   - la pestana Active Cues muestra la cabecera Pause/Resume/Stop All y filas .ac-row
#   - hierarchy: g1 (grupo) con g1a/g1b indentadas + c1 al nivel raiz
#   - filas con barra: c1/g1a/g1b arrastrable (duracion finita), g1 visual-only (.loop)
#   - pausar una cue conmuta el boton a play y aplica .paused
#   - Stop en una cue quita su fila
#   - clicar una fila mueve el playhead de la cuelist (select)
#   - Stop All vacia la lista -> estado "No active cues", botones deshabilitados
#   - sin errores de pagina
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9337
PROFILE = os.path.join(HERE, "cdp_profile_active")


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


def click_text(ws, selector, label):
    return ev(ws, f"""(() => {{
      const b = [...document.querySelectorAll({json.dumps(selector)})]
        .find(x => x.textContent.trim() === {json.dumps(label)});
      if (b) {{ b.click(); return true; }} return false;
    }})()""")


def post(cmd):   # drive the dev_server directly (installs the live hierarchy)
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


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
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        for _ in range(80):
            # wait for the snapshot to populate the cuelist, not just the static tabs
            if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
                break
            time.sleep(0.1)
        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")

        # Install a live hierarchy at runtime (default fixture keeps g1 stopped for
        # the seek probes). c1 leaf + group g1 with children g1a/g1b.
        post({"cmd": "_set_live", "entries": [
            {"cue_id": "c1"}, {"cue_id": "g1"}, {"cue_id": "g1a"}, {"cue_id": "g1b"}]})
        time.sleep(0.5)

        out = {}
        # switch to the Active Cues tab
        click_text(ws, ".sidebar-tabs button", "Active Cues"); time.sleep(0.4)

        out["header_labels"] = ev(ws, "[...document.querySelectorAll('.ac-header button')].map(b=>b.textContent.trim())")
        out["header_enabled"] = ev(ws, "[...document.querySelectorAll('.ac-header button')].every(b=>!b.disabled)")
        out["row_ids"] = ev(ws, "[...document.querySelectorAll('.ac-row .ac-num')].map(b=>b.textContent.trim())")
        # hierarchy: the two children carry a nonzero indent, top-level cues zero
        out["indents"] = ev(ws, "[...document.querySelectorAll('.ac-row')].map(r=>parseInt(r.querySelector('.ac-indent').style.width)||0)")
        # g1 (indefinite group) has a visual-only .loop track; finite leaves do not
        out["group_track_loop"] = ev(ws, """(() => {
          const rows=[...document.querySelectorAll('.ac-row')];
          const g=rows.find(r=>r.querySelector('.ac-num').textContent.trim()==='3');
          return !!(g && g.querySelector('.ac-track.loop')); })()""")

        # pause the first row (c1) -> button flips to play, row gets .paused
        ev(ws, "document.querySelectorAll('.ac-row')[0].querySelectorAll('.ac-btn')[0].click()"); time.sleep(0.4)
        out["first_paused_class"] = ev(ws, "document.querySelectorAll('.ac-row')[0].classList.contains('paused')")
        out["first_btn_is_play"] = ev(
            ws, "(() => { const b = document.querySelectorAll('.ac-row')[0]"
                ".querySelectorAll('.ac-btn')[0];"
                " return /play|resume/i.test(b.title) && !!b.querySelector('svg'); })()")

        # click a list row (c1) -> moves the cuelist playhead to it
        ev(ws, "document.querySelectorAll('.ac-row')[0].click()"); time.sleep(0.4)
        out["playhead_after_click"] = ev(ws, "(() => { const r=document.querySelector('tr.cue.playhead'); return r ? r.getAttribute('data-cue-id') : null; })()")

        # stop the first visible row -> it disappears
        rows_before = ev(ws, "document.querySelectorAll('.ac-row').length")
        ev(ws, "document.querySelectorAll('.ac-row')[0].querySelectorAll('.ac-btn')[1].click()"); time.sleep(0.4)
        out["rows_dropped_on_stop"] = ev(ws, "document.querySelectorAll('.ac-row').length") < rows_before

        # Stop All -> empty state, header disabled
        click_text(ws, ".ac-header button", "Stop All"); time.sleep(0.4)
        out["empty_after_stopall"] = ev(ws, "!!document.querySelector('.ac-body .sidebar-empty')")
        out["header_disabled_empty"] = ev(ws, "[...document.querySelectorAll('.ac-header button')].every(b=>b.disabled)")

        out["errors"] = ev(ws, "window.__errs")
        out["PASS"] = (
            out["header_labels"] == ["Pause All", "Resume All", "Stop All"]
            and out["header_enabled"]
            and out["row_ids"] == ["1", "3", "3.1", "3.2"]
            and out["indents"] == [0, 0, 14, 14]
            and out["group_track_loop"]
            and out["first_paused_class"] and out["first_btn_is_play"]
            and out["playhead_after_click"] == "c1"
            and out["rows_dropped_on_stop"]
            and out["empty_after_stopall"] and out["header_disabled_empty"]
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
