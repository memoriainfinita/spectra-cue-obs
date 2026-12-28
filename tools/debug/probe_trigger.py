# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of Settings -> Control (MIDI/OSC input bindings):
#   - the Control section exists and lists 0 bindings
#   - "Add binding" posts add_trigger; after the snapshot refetch a row appears
#   - Learn: clicking the row's learn button posts learn_start; after a simulated
#     capture the source updates (edit_trigger) and the button reflects the note
#   - Remove posts remove_trigger and the row disappears
#   - no page errors
# Starts its own dev_server (fresh SNAPSHOT) and headless Chrome.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import open_settings

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9372
PROFILE = os.path.join(HERE, "cdp_profile_trigger")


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


def snapshot():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/snapshot"))


def first_trigger():
    for t in snapshot()["show"].get("triggers", []):
        return t
    return None


def click_text(ws, selector, text):
    return ev(ws, f"""(() => {{
      const b = [...document.querySelectorAll({json.dumps(selector)})]
        .find(e => e.textContent.trim() === {json.dumps(text)});
      if (!b) return {{err: 'no-el'}};
      b.click(); return true;
    }})()""")


def nav(ws):
    ev(ws, "window.__stale = true")
    send(ws, "Page.reload", {"ignoreCache": True})
    for _ in range(100):   # the old document still has rows: wait for the new one
        if ev(ws, "window.__stale !== true") is True:
            break
        time.sleep(0.05)
    for _ in range(80):
        if ev(ws, "!!document.querySelector('.bottom-tabs')"):
            break
        time.sleep(0.1)
    ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")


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
        nav(ws)

        # 1: Settings has the Control section, lists 0 bindings.
        out["control_section_present"] = open_settings(ws, "Control")
        time.sleep(0.2)
        out["triggers_panel"] = ev(ws, "!!document.querySelector('.triggers')")
        out["rows_initial"] = ev(ws, "document.querySelectorAll('.trigger-row').length")

        # 2: "Add binding" posts add_trigger; a row appears after refetch.
        click_text(ws, ".triggers button", "Add binding")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.trigger-row').length") >= 1:
                break
            time.sleep(0.1)
        out["rows_after_add"] = ev(ws, "document.querySelectorAll('.trigger-row').length")
        out["trigger_in_snapshot"] = first_trigger() is not None

        # 3: Learn — click the row's learn button, inject a capture, expect the
        #    source to update to note 64 (E3) via edit_trigger.
        ev(ws, "document.querySelector('.trigger-row .tg-learn').click()")   # arms learn_start
        time.sleep(0.2)
        post({"cmd": "__inject_capture",
              "source": {"kind": "midi_note", "channel": 1, "number": 64, "address": ""}})
        captured = False
        for _ in range(50):
            t = first_trigger()
            if t and t.get("source", {}).get("number") == 64:
                captured = True
                break
            time.sleep(0.1)
        out["learn_updated_source"] = captured
        for _ in range(50):   # the server has the note before the panel repaints
            if "E3" in (ev(ws, "(document.querySelector('.trigger-row .tg-learn')||{}).textContent") or ""):
                break
            time.sleep(0.1)
        out["learn_button_text"] = ev(
            ws, "(document.querySelector('.trigger-row .tg-learn')||{}).textContent")

        # 4: Remove posts remove_trigger; the row disappears.
        ev(ws, "[...document.querySelectorAll('.trigger-row button')].pop().click()")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.trigger-row').length") == 0:
                break
            time.sleep(0.1)
        out["rows_after_remove"] = ev(ws, "document.querySelectorAll('.trigger-row').length")

        out["errors"] = ev(ws, "window.__errs") or []
        out["PASS"] = (
            out["control_section_present"] is True
            and out["triggers_panel"] is True
            and out["rows_initial"] == 0
            and out["rows_after_add"] == 1
            and out["trigger_in_snapshot"] is True
            and out["learn_updated_source"] is True
            and "E3" in (out["learn_button_text"] or "")
            and out["rows_after_remove"] == 0
            and not out["errors"]
        )
        print(json.dumps(out, indent=2))
        print("PROBE OK" if out["PASS"] else "PROBE FAIL")
        return 0 if out["PASS"] else 1
    finally:
        if chrome is not None:
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
