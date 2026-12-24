# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the OSC output cue UI:
#   - select osc1 (type "osc"): the inspector renders the osc fields
#     (destination dropdown, address input, args editor .osc-args)
#   - clicking "+ arg" commits edit_cue whose params.args gained one entry,
#     and an .osc-arg-row appears
#   - the OSC bottom tab exists; "Add destination" posts add_osc_destination
#     and, after the snapshot refetch, an .osc-dest-row appears
#   - a direct edit_cue setting destination/address/args round-trips into the
#     snapshot (inspector reflects it)
#   - no page errors
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9371
PROFILE = os.path.join(HERE, "cdp_profile_osc_cue")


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


def click_text(ws, selector, text):
    return ev(ws, f"""(() => {{
      const b = [...document.querySelectorAll({json.dumps(selector)})]
        .find(e => e.textContent.trim() === {json.dumps(text)});
      if (!b) return {{err: 'no-el'}};
      b.click(); return true;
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
            "--window-size=1400,1400", "--no-first-run", "--no-default-browser-check",
            URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})

        out = {}
        nav_fresh(ws, "osc1")

        # 1: the osc inspector fields render.
        out["has_args_editor"] = ev(ws, "!!document.querySelector('.osc-args')")
        out["has_add_arg_btn"] = ev(ws, "!!document.querySelector('.osc-arg-add')")
        out["dest_field_present"] = ev(
            ws, "[...document.querySelectorAll('.insp-body label, label')]"
                ".some(l => l.textContent.includes('Destination'))")

        # 2: "+ arg" commits edit_cue with a one-entry args array; a row appears.
        ev(ws, "document.querySelector('.osc-arg-add').click()")
        time.sleep(0.3)
        lp = lastpost()
        args = (((lp.get("cue") or {}).get("params")) or {}).get("args")
        out["add_arg_cmd"] = lp.get("cmd")
        out["add_arg_len"] = len(args) if isinstance(args, list) else None
        out["arg_rows_after"] = ev(ws, "document.querySelectorAll('.osc-arg-row').length")

        # 3: OSC tab exists; "Add destination" posts add_osc_destination and a row
        #    appears after the snapshot refetch.
        out["osc_tab_present"] = ev(
            ws, "[...document.querySelectorAll('.bottom-tabs button')]"
                ".some(b => b.textContent.trim() === 'OSC')")
        click_text(ws, ".bottom-tabs button", "OSC")
        time.sleep(0.2)
        click_text(ws, ".osc-dests button", "Add destination")
        time.sleep(0.4)
        lp = lastpost()
        out["add_dest_cmd"] = lp.get("cmd")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.osc-dest-row').length") >= 1:
                break
            time.sleep(0.1)
        out["dest_rows_after"] = ev(ws, "document.querySelectorAll('.osc-dest-row').length")

        # 4: a direct edit_cue with full params round-trips into the snapshot.
        post({"cmd": "edit_cue", "cue": {"id": "osc1", "type": "osc",
              "params": {"destination": "osc-dest-1", "address": "/scene/3/go",
                         "args": [{"type": "i", "value": 3}, {"type": "f", "value": 0.5},
                                  {"type": "T"}]}}})
        time.sleep(0.2)
        snap = json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/snapshot"))
        cue = None
        for lst in snap["show"]["lists"]:
            for c in lst["cues"]:
                if c.get("id") == "osc1":
                    cue = c
        p = (cue or {}).get("params", {})
        out["roundtrip_address"] = p.get("address")
        out["roundtrip_args_len"] = len(p.get("args", [])) if isinstance(p.get("args"), list) else None
        out["roundtrip_dest"] = p.get("destination")

        out["errors"] = ev(ws, "window.__errs") or []
        out["PASS"] = (
            out["has_args_editor"] is True
            and out["has_add_arg_btn"] is True
            and out["dest_field_present"] is True
            and out["add_arg_cmd"] == "edit_cue"
            and out["add_arg_len"] == 1
            and out["arg_rows_after"] == 1
            and out["osc_tab_present"] is True
            and out["add_dest_cmd"] == "add_osc_destination"
            and out["dest_rows_after"] >= 1
            and out["roundtrip_address"] == "/scene/3/go"
            and out["roundtrip_args_len"] == 3
            and out["roundtrip_dest"] == "osc-dest-1"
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
