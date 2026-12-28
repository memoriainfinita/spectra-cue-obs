# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the inspector "Choke group" field:
#   - selecting a leaf cue (c1) shows a "Choke group" label + dropdown
#   - selecting a group (g1) shows it too (field is not gated by type)
#   - taking "New group" on c1 posts edit_cues with patch.choke_group == 1
# We assert /api/lastpost, not the snapshot.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9344
PROFILE = os.path.join(HERE, "cdp_profile_choke")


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


# The inspector follows the active-list playhead; select moves it. Wait until
# the playhead row is `cue_id` so the inspector is showing that cue.
def select_and_wait(ws, cue_id):
    post({"cmd": "select", "cue_id": cue_id})
    for _ in range(40):
        ph = ev(ws, "(() => { const r = document.querySelector('tr.cue.playhead'); return r ? r.getAttribute('data-cue-id') : null; })()")
        if ph == cue_id:
            return True
        time.sleep(0.1)
    return False


# Field renders `id` as Preact's key, not an HTML id attribute, so the input is
# found via its label text. Returns true if a "Choke group" label wraps a dropdown
# in the currently shown inspector.
def choke_field_present(ws):
    return ev(ws, """(() => {
      const lab = [...document.querySelectorAll('.inspector label')]
        .find(l => l.textContent.includes('Choke group'));
      return !!(lab && lab.querySelector('.dd-btn'));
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
        send(ws, "Runtime.enable"); send(ws, "Page.enable")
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

        # 1. leaf cue c1: field present, once Behavior (collapsed by default) is open
        out["leaf_selected"] = select_and_wait(ws, "c1")
        ev(ws, """(() => {
          const d = [...document.querySelectorAll('.inspector details')]
            .find(d => d.querySelector('summary').textContent.trim() === 'Behavior');
          if (!d.open) d.querySelector('summary').click();
          return true;
        })()""")
        time.sleep(0.2)
        out["leaf_field"] = choke_field_present(ws)

        # 2. group g1: field present too (not gated by type)
        out["group_selected"] = select_and_wait(ws, "g1")
        out["group_field"] = choke_field_present(ws)

        # 3. take "New group" on c1 -> edit_cues with choke_group == 1
        assert select_and_wait(ws, "c1"), "c1 did not become the playhead for the commit step"
        ev(ws, """(async () => {
          const lab = [...document.querySelectorAll('.inspector label')]
            .find(l => l.textContent.includes('Choke group'));
          lab.querySelector('.dd-btn').click();
          await new Promise(r => setTimeout(r, 100));
          [...lab.querySelectorAll('.dd-item')]
            .find(b => b.textContent.trim() === 'New group (1)').click();
          return true;
        })()""")
        time.sleep(0.3)
        out["commit"] = lastpost()
        out["errors"] = ev(ws, "window.__errs")

        lp = out["commit"]
        out["PASS"] = (
            out["leaf_selected"] is True
            and out["leaf_field"] is True
            and out["group_selected"] is True
            and out["group_field"] is True
            and lp.get("cmd") == "edit_cues"
            and lp.get("cue_ids") == ["c1"]
            and (lp.get("patch") or {}).get("choke_group") == 1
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
