# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del panel inferior tras mover el inspector:
#   - el inspector vive en .bottom-panel, no en .main-row
#   - pestaña sticky: seleccionar una cue NO cambia de pestaña
#   - GO no cambia de pestaña
#   - entrar en Edit de Action Buttons enfoca Inspector
#
# La "otra pestaña" con la que se comprueba lo sticky era Buses, que el slice de
# UX se llevó del panel inferior en s78: desde entonces la sonda daba PASS false
# con el codigo correcto (arreglado s85). Ahora es la pestaña de un plugin, que
# es igual de incondicional que lo era Buses -- las tres fijas restantes
# (Timeline, Waveform, Warp) dependen de la cue seleccionada, asi que al cambiar
# de cue desaparecerian por contexto y eso no seria un fallo de stickiness.
# De paso cubre lo que ahora importa: un panel de plugin no se cierra solo
# porque el operador seleccione otra cue.
import json, subprocess, sys, time, urllib.request, socket, os
import websocket

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9334
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile")
OTHER_TAB = "Meter"   # the bottom view the probe-plugin fixture registers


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


def active_tab(ws):
    return ev(ws, "(document.querySelector('.bottom-tabs button.active')||{}).textContent")


def click_tab(ws, label):
    return ev(ws, f"""(() => {{
      const b = [...document.querySelectorAll('.bottom-tabs button')]
        .find(x => x.textContent.trim() === {json.dumps(label)});
      if (b) {{ b.click(); return true; }} return false;
    }})()""")


def select_row(ws, i):
    return ev(ws, f"""(() => {{
      const rows = document.querySelectorAll('.cuelist tbody tr');
      if (rows.length <= {i}) return false;
      rows[{i}].click(); return true;
    }})()""")


def main():
    # It used to expect a dev_server already running and said so nowhere, so a
    # plain run reported every check as false -- indistinguishable from a real
    # regression. It starts its own now, like every other probe here.
    server = subprocess.Popen(
        [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        # recargar sin caché (el cdp_profile puede servir JS viejo)
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        for _ in range(60):
            if ev(ws, "!!document.querySelector('.bottom-tabs')"):
                break
            time.sleep(0.1)

        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")

        # Una pestaña que no dependa de la cue seleccionada. La aporta un plugin
        # a través de las funciones de ciclo de vida que app.js exporta.
        ev(ws, "(async () => { const m = await import('/app.js');"
               "  return m.setPluginEnabled('probe-plugin', true); })()")
        time.sleep(0.6)

        out = {}
        # estructura
        out["inspector_in_bottom"] = ev(ws, "!!document.querySelector('.bottom-panel .inspector')")
        out["inspector_in_mainrow"] = ev(ws, "!!document.querySelector('.main-row .inspector')")
        out["tab_labels"] = ev(ws, "[...document.querySelectorAll('.bottom-tabs button')].map(b=>b.textContent.trim())")

        # sticky en la pestaña del plugin: seleccionar cue no cambia de pestaña
        click_tab(ws, OTHER_TAB); time.sleep(0.1)
        out["tab_after_other_click"] = active_tab(ws)
        select_row(ws, 0); time.sleep(0.2)
        out["tab_after_select_from_other"] = active_tab(ws)

        # GO no cambia de pestaña
        ev(ws, "(document.querySelector('.transport .go')||{}).click && document.querySelector('.transport .go').click()")
        time.sleep(0.2)
        out["tab_after_go_from_other"] = active_tab(ws)

        # sticky en Inspector + contenido sigue selección
        click_tab(ws, "Inspector"); time.sleep(0.1)
        out["tab_after_inspector_click"] = active_tab(ws)
        select_row(ws, 0); time.sleep(0.2)
        insp0 = ev(ws, "(document.querySelector('.bottom-panel .inspector')||{}).textContent")
        select_row(ws, 1); time.sleep(0.2)
        insp1 = ev(ws, "(document.querySelector('.bottom-panel .inspector')||{}).textContent")
        out["tab_still_inspector_after_selects"] = active_tab(ws)
        out["inspector_content_changed"] = (insp0 is not None and insp1 is not None and insp0 != insp1)

        # entrar en Edit de Action Buttons enfoca Inspector
        click_tab(ws, OTHER_TAB); time.sleep(0.1)
        ev(ws, """(() => {
          const b = [...document.querySelectorAll('.ab-header button')].find(x => x.textContent.trim() === 'Edit');
          if (b) b.click();
        })()""")
        time.sleep(0.2)
        out["tab_after_enter_edit"] = active_tab(ws)

        out["errors"] = ev(ws, "window.__errs")
        out["PASS"] = (
            out["inspector_in_bottom"] and not out["inspector_in_mainrow"]
            and out["tab_after_other_click"] == OTHER_TAB
            and out["tab_after_select_from_other"] == OTHER_TAB
            and out["tab_after_go_from_other"] == OTHER_TAB
            and out["tab_still_inspector_after_selects"] == "Inspector"
            and out["tab_after_enter_edit"] == "Inspector"
            and not out["errors"]
        )
        print(json.dumps(out, indent=2))
    finally:
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    main()
