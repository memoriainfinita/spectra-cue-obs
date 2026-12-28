# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) de Button Sets (slice 2b):
#   - la seccion Button Sets del sidebar muestra "Set 1" activa
#   - el panel de botones refleja el set activo (celdas llenas + paginas de SET1)
#   - "+ New Set" crea "Set 2" que pasa a activa; el panel queda vacio (1 pagina)
#   - clicar la fila "Set 1" postea set_active_set y el panel vuelve a su grid
#   - drag de una fila de set sobre otra postea reorder_set (via /api/lastpost)
#   - borrar el segundo set lo quita; con un solo set la X queda deshabilitada
#   - sin errores de pagina
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9336
PROFILE = os.path.join(HERE, "cdp_profile_sets")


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


def lastpost():
    return json.load(urllib.request.urlopen(URL + "api/lastpost"))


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
            # wait for the snapshot to populate the set rows, not just the static tabs
            if ev(ws, "!!document.querySelector('.set-row')"):
                break
            time.sleep(0.1)

        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")

        out = {}
        # 1. seccion Button Sets con "Set 1" activa
        out["sets_initial"] = ev(ws, "[...document.querySelectorAll('.set-row .list-name')].map(b=>b.textContent.trim())")
        out["active_initial"] = ev(ws, "(document.querySelector('.set-row.active .list-name')||{}).textContent")
        out["del_disabled_single"] = ev(ws, "(() => { const b=document.querySelector('.set-row .list-del'); return !!(b && b.disabled); })()")

        # 2. el panel refleja SET1: 2 celdas llenas, 2 paginas
        out["filled_set1"] = ev(ws, "document.querySelectorAll('.ab-cell.filled').length")
        out["pages_set1"] = ev(ws, "document.querySelectorAll('.ab-pages button:not(.ab-addpage)').length")

        # 3. + New Set -> "Set 2" activa, panel vacio con 1 pagina
        click_text(ws, ".sidebar-new", "+ New Set"); time.sleep(0.4)
        out["sets_after_add"] = ev(ws, "[...document.querySelectorAll('.set-row .list-name')].map(b=>b.textContent.trim())")
        out["active_after_add"] = ev(ws, "(document.querySelector('.set-row.active .list-name')||{}).textContent")
        out["filled_set2"] = ev(ws, "document.querySelectorAll('.ab-cell.filled').length")
        out["pages_set2"] = ev(ws, "document.querySelectorAll('.ab-pages button:not(.ab-addpage)').length")

        # 4. clicar "Set 1" -> set_active_set, el panel recupera su grid
        ev(ws, "document.querySelectorAll('.set-row')[0].click()"); time.sleep(0.4)
        out["post_activate"] = lastpost()
        out["active_after_click_first"] = ev(ws, "(document.querySelector('.set-row.active .list-name')||{}).textContent")
        out["filled_back"] = ev(ws, "document.querySelectorAll('.ab-cell.filled').length")

        # 5. drag "Set 2" sobre "Set 1" -> postea reorder_set
        ev(ws, """(() => {
          const rows = document.querySelectorAll('.set-row');
          const dt = new DataTransfer();
          rows[1].dispatchEvent(new DragEvent('dragstart', { bubbles: true, dataTransfer: dt }));
          rows[0].dispatchEvent(new DragEvent('drop', { bubbles: true, dataTransfer: dt }));
          return true;
        })()"""); time.sleep(0.4)
        out["post_reorder"] = lastpost()
        out["sets_after_reorder"] = ev(ws, "[...document.querySelectorAll('.set-row .list-name')].map(b=>b.textContent.trim())")

        # 6. borrar "Set 2" (ahora primera fila) -> queda solo "Set 1", X deshabilitada
        ev(ws, """(() => {
          const row = [...document.querySelectorAll('.set-row')]
            .find(r => r.textContent.includes('Set 2'));
          row.querySelector('.list-del').click(); return true;
        })()"""); time.sleep(0.4)
        out["sets_after_del"] = ev(ws, "[...document.querySelectorAll('.set-row .list-name')].map(b=>b.textContent.trim())")
        out["del_disabled_after"] = ev(ws, "(() => { const b=document.querySelector('.set-row .list-del'); return !!(b && b.disabled); })()")

        out["errors"] = ev(ws, "window.__errs")
        out["PASS"] = (
            out["sets_initial"] == ["Set 1"]
            and out["active_initial"] == "Set 1"
            and out["del_disabled_single"]
            and out["filled_set1"] == 2 and out["pages_set1"] == 2
            and out["sets_after_add"] == ["Set 1", "Set 2"]
            and out["active_after_add"] == "Set 2"
            and out["filled_set2"] == 0 and out["pages_set2"] == 1
            and out["post_activate"].get("cmd") == "set_active_set"
            and out["active_after_click_first"] == "Set 1"
            and out["filled_back"] == 2
            and out["post_reorder"].get("cmd") == "reorder_set"
            and out["sets_after_reorder"] == ["Set 2", "Set 1"]
            and out["sets_after_del"] == ["Set 1"]
            and out["del_disabled_after"]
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
