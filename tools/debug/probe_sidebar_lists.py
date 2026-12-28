# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del sidebar de listas multiples:
#   - .sidebar vive en .main-row, con pestanas Lists & Carts / Active Cues
#   - la pestana Lists muestra la seccion Cue Lists (fila "Main" activa),
#     "+ New List", y la seccion Button Sets (filas .set-row, sonda propia)
#   - "+ New List" crea una segunda fila "Cue List 1" que pasa a activa
#   - clicar la primera fila reactiva su lista y la cuelist repinta sus cues
#   - el boton borrar (X) esta habilitado con >1 lista y quita la segunda
#   - el toggle Sidebar oculta/restaura .sidebar-col
#   - sin errores de pagina
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9335
PROFILE = os.path.join(HERE, "cdp_profile_sidebar")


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
            # wait for the snapshot to populate the list rows, not just the static tabs
            if ev(ws, "!!document.querySelector('.list-row')"):
                break
            time.sleep(0.1)

        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")

        out = {}
        # 1. estructura
        out["sidebar_in_mainrow"] = ev(ws, "!!document.querySelector('.main-row .sidebar')")
        out["tab_labels"] = ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')].map(b=>b.textContent.trim())")

        # 2. pestana Lists por defecto: secciones + fila Main activa + botones
        out["section_labels"] = ev(ws, "[...document.querySelectorAll('.sidebar-section-label')].map(b=>b.textContent.trim())")
        out["rows_initial"] = ev(ws, "[...document.querySelectorAll('.list-row:not(.set-row) .list-name')].map(b=>b.textContent.trim())")
        out["active_initial"] = ev(ws, "(document.querySelector('.list-row.active:not(.set-row) .list-name')||{}).textContent")
        out["new_list_present"] = ev(ws, "[...document.querySelectorAll('.sidebar-new')].some(b=>b.textContent.trim()==='+ New List')")
        out["new_set_present"] = ev(ws, "[...document.querySelectorAll('.sidebar-new')].some(b=>b.textContent.trim()==='+ New Set')")
        # borrar deshabilitado con una sola lista
        out["del_disabled_single"] = ev(ws, "(() => { const b=document.querySelector('.list-row:not(.set-row) .list-del'); return !!(b && b.disabled); })()")

        # 3. + New List -> segunda fila "Cue List 1" y pasa a activa
        click_text(ws, ".sidebar-new", "+ New List"); time.sleep(0.4)
        out["rows_after_add"] = ev(ws, "[...document.querySelectorAll('.list-row:not(.set-row) .list-name')].map(b=>b.textContent.trim())")
        out["active_after_add"] = ev(ws, "(document.querySelector('.list-row.active:not(.set-row) .list-name')||{}).textContent")

        # 4. clicar la primera fila -> reactiva su lista, cuelist repinta "Intro music"
        ev(ws, "document.querySelectorAll('.list-row:not(.set-row)')[0].click()"); time.sleep(0.4)
        out["active_after_click_first"] = ev(ws, "(document.querySelector('.list-row.active:not(.set-row) .list-name')||{}).textContent")
        out["cuelist_has_intro"] = ev(ws, "[...document.querySelectorAll('.cuelist tbody tr')].some(r=>r.textContent.includes('Intro music'))")

        # 5. borrar la segunda lista (habilitado con >1) -> reactiva vecina
        out["del_enabled_multi"] = ev(ws, "(() => { const b=document.querySelectorAll('.list-row:not(.set-row) .list-del')[1]; return !!(b && !b.disabled); })()")
        ev(ws, "document.querySelectorAll('.list-row:not(.set-row) .list-del')[1].click()"); time.sleep(0.4)
        out["rows_after_del"] = ev(ws, "[...document.querySelectorAll('.list-row:not(.set-row) .list-name')].map(b=>b.textContent.trim())")

        # 6. toggle Sidebar oculta/restaura .sidebar-col
        click_text(ws, ".view-group .view-toggle", "Sidebar"); time.sleep(0.3)
        out["sidebar_hidden"] = ev(ws, "!document.querySelector('.sidebar-col')")
        click_text(ws, ".view-group .view-toggle", "Sidebar"); time.sleep(0.3)
        out["sidebar_restored"] = ev(ws, "!!document.querySelector('.sidebar-col')")

        out["errors"] = ev(ws, "window.__errs")
        out["PASS"] = (
            out["sidebar_in_mainrow"]
            and out["tab_labels"] == ["Lists & Sets", "Active Cues", "Log"]
            and out["section_labels"] == ["Cue Lists", "Button Sets"]
            and out["rows_initial"] == ["Main"]
            and out["active_initial"] == "Main"
            and out["new_list_present"] and out["new_set_present"]
            and out["del_disabled_single"]
            and out["rows_after_add"] == ["Main", "Cue List 1"]
            and out["active_after_add"] == "Cue List 1"
            and out["active_after_click_first"] == "Main"
            and out["cuelist_has_intro"]
            and out["del_enabled_multi"]
            and out["rows_after_del"] == ["Main"]
            and out["sidebar_hidden"] and out["sidebar_restored"]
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
