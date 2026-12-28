# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the waveform panel's mono/channels toggle:
#   - select c1 (audio), waveformStereo=false -> canvas.dataset.view == "mono",
#     dataset.channels == "2" (the dev_server fixture is stereo)
#   - click .wf-toggle -> repaint with dataset.view == "split", channels == "2"
#   - the .wf-toggle button exists and is not disabled (channels >= 2)
#   - no page errors
# Starts its own dev_server (stereo fixture) and Chrome headless, with its own
# profile and port so as not to collide with probe_waveform.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9341
PROFILE = os.path.join(HERE, "cdp_profile_stereo")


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


def boot(ws, stereo):
    # Set the layout flag in localStorage, select c1 server-side, then load a
    # fresh page so the snapshot carries the selection and the app reads the flag.
    post({"cmd": "select", "cue_id": "c1"})
    ev(ws, f"localStorage.setItem('spectra.layout', JSON.stringify({{waveformStereo:{str(stereo).lower()}}}))")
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
        if ev(ws, "document.querySelector('.wf-canvas') && "
                  "document.querySelector('.wf-canvas').dataset.channels === '2'"):
            break
        time.sleep(0.1)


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

        # Phase 1: mono view (flag false) over a stereo file.
        boot(ws, False)
        open_wf(ws)
        out["view_mono"] = ev(ws, "document.querySelector('.wf-canvas').dataset.view")
        out["channels_mono"] = ev(ws, "document.querySelector('.wf-canvas').dataset.channels")
        out["toggle_present"] = ev(ws, "!!document.querySelector('.wf-toggle')")
        out["toggle_enabled"] = ev(ws, "!document.querySelector('.wf-toggle').disabled")
        errs += ev(ws, "window.__errs") or []

        # Phase 2: click the toggle -> split view repaints.
        ev(ws, "document.querySelector('.wf-toggle').click()")
        for _ in range(80):
            if ev(ws, "document.querySelector('.wf-canvas').dataset.view") == "split":
                break
            time.sleep(0.1)
        out["view_split"] = ev(ws, "document.querySelector('.wf-canvas').dataset.view")
        out["channels_split"] = ev(ws, "document.querySelector('.wf-canvas').dataset.channels")
        errs += ev(ws, "window.__errs") or []

        out["errors"] = errs
        out["PASS"] = (
            out["view_mono"] == "mono"
            and out["channels_mono"] == "2"
            and out["toggle_present"] is True
            and out["toggle_enabled"] is True
            and out["view_split"] == "split"
            and out["channels_split"] == "2"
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
