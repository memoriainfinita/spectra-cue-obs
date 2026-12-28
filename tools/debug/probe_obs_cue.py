# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the OBS cue inspector + palette:
#   - the add palette shows an obs icon (button[data-type="obs"] with an svg)
#   - selecting the seeded obs cue (o1) shows its inspector obs section
#     (the .obs-refresh button renders only for obs cues)
#   - the cuelist Target cell of o1 shows the compound label "Main"
#     (obsTargetLabel; the target lives in params, not cue.target)
#   - default action set_scene shows exactly 1 custom dropdown (scene) and the
#     obs target fields are custom .dd, never a native <select> (only the action
#     enum is a native select in the obs section)
#   - driving the action <select> to show_source POSTS edit_cue (UI commit path)
#     and the section then shows 2 dropdowns (scene + source: show_when + the
#     scene->source dependency both react)
#   - action rec_start hides every obs target field (0 dropdowns)
#   - no page errors
# Starts its own dev_server (fresh SNAPSHOT) and Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9347
PROFILE = os.path.join(HERE, "cdp_profile_obs")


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


def poll(ws, expr, want, t=6):
    end = time.time() + t
    last = None
    while time.time() < end:
        last = ev(ws, expr)
        if last == want:
            return True
        time.sleep(0.1)
    print(f"poll timeout: {expr} -> {last!r} (wanted {want!r})")
    return False


# Post a command like the panel does (token header), from the page context.
POST = ("(async (cmd) => { const r = await fetch('/api/cmd', {method:'POST', "
        "headers:{'X-Spectra-Token':window.SPECTRA_TOKEN,'Content-Type':'application/json'}, "
        "body: JSON.stringify(cmd)}); return r.ok; })")

# The obs inspector section = the <details> that holds the refresh button.
SEC = "document.querySelector('.inspector .obs-refresh').closest('details')"


# The action is the section's first dropdown: open it and take an option by label.
def pick_action(ws, label):
    ev(ws, f"{SEC}.querySelector('.dd-btn').click()")
    poll(ws, f"{SEC}.querySelectorAll('.dd-item').length > 0", True)
    ev(ws, f"[...{SEC}.querySelectorAll('.dd-item')]"
           f".find(b => b.textContent.trim() === {json.dumps(label)}).click()")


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
            if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
                break
            time.sleep(0.1)
        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")
        time.sleep(0.3)

        out = {}
        # 1. palette shows an obs icon.
        out["palette_obs_icon"] = ev(ws,
            "!!document.querySelector('.cue-palette button[data-type=\"obs\"] svg')")

        # 2. select the obs cue -> its inspector section renders (.obs-refresh).
        ev(ws, f"{POST}({{cmd:'select', cue_id:'o1'}})")
        out["obs_section_shown"] = poll(ws,
            "!!document.querySelector('.inspector .obs-refresh')", True)

        # 3. Target cell of o1 shows the compound label from params.
        out["target_label"] = ev(ws,
            "document.querySelector('tr.cue[data-cue-id=\"o1\"] td.target').textContent.trim()")

        # 4. default set_scene: two custom dropdowns, action and scene. No native
        #    select anywhere: interacting with one inside OBS's CEF corrupts the DOM.
        out["default_dd_count"] = ev(ws, f"{SEC}.querySelectorAll('.dd').length")
        out["section_native_selects"] = ev(ws, f"{SEC}.querySelectorAll('select').length")

        # 5. pick show_source: the panel posts edit_cues and the section shows
        #    three dropdowns (action, scene, source).
        pick_action(ws, "Show source")
        out["posted_edit_cues"] = poll(ws,
            "(async () => (await (await fetch('/api/lastpost')).json()).cmd)()", "edit_cues")
        out["posted_action"] = ev(ws,
            "(async () => (await (await fetch('/api/lastpost')).json()).params_patch.action)()")
        out["show_source_dd_count"] = poll(ws, f"{SEC}.querySelectorAll('.dd').length", 3)

        # 6. rec_start hides every obs target field.
        pick_action(ws, "Start recording")
        out["rec_start_dd_count"] = poll(ws, f"{SEC}.querySelectorAll('.dd').length", 1)

        out["errors"] = ev(ws, "window.__errs")

        out["PASS"] = (
            out["palette_obs_icon"]
            and out["obs_section_shown"]
            and out["target_label"] == "Main"
            and out["default_dd_count"] == 2
            and out["section_native_selects"] == 0
            and out["posted_edit_cues"]
            and out["posted_action"] == "show_source"
            and out["show_source_dd_count"]
            and out["rec_start_dd_count"]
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
