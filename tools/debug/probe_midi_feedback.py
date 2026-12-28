# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the MIDI output + LED feedback UI:
#   - Settings has the MIDI section; "Add destination" posts add_midi_destination and
#     a row appears after the snapshot refetch
#   - selecting the midi cue shows its inspector with a midi_destination dropdown
#     and a midi_messages editor that adds a row
#   - Settings has the Feedback section; "Add feedback" posts add_feedback and a row
#     appears; removing it clears the row
#   - no page errors
# Starts its own dev_server (fresh SNAPSHOT) and headless Chrome.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import close_settings, open_settings

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9374
PROFILE = os.path.join(HERE, "cdp_profile_midi_fb")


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


def snapshot():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/snapshot"))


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

        # 1: Settings has the MIDI section, lists 0 destinations, Add creates one.
        out["midi_section_present"] = open_settings(ws, "MIDI")
        time.sleep(0.2)
        out["midi_panel"] = ev(ws, "!!document.querySelector('.midi-dests')")
        out["mdests_initial"] = ev(ws, "document.querySelectorAll('.midi-dest-row').length")
        click_text(ws, ".midi-dests button", "Add destination")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.midi-dest-row').length") >= 1:
                break
            time.sleep(0.1)
        out["mdests_after_add"] = ev(ws, "document.querySelectorAll('.midi-dest-row').length")
        out["mdest_in_snapshot"] = len(snapshot()["show"].get("midi_destinations", [])) == 1

        close_settings(ws)

        # 2: select the midi cue -> inspector shows destination dropdown + messages.
        # dev_server reflects select via the playhead, so the inspector shows midi1.
        urllib.request.urlopen(urllib.request.Request(
            "http://127.0.0.1:8765/api/cmd", data=json.dumps({"cmd": "select", "cue_id": "midi1"}).encode(),
            headers={"Content-Type": "application/json"}))
        click_text(ws, ".bottom-tabs button", "Inspector") if ev(
            ws, "[...document.querySelectorAll('.bottom-tabs button')].some(b=>b.textContent.trim()==='Inspector')") else None
        for _ in range(40):
            if ev(ws, "!!document.querySelector('.midi-messages')"):
                break
            time.sleep(0.1)
        out["inspector_dest_field"] = ev(
            ws, "!!document.querySelector('.midi-messages') && "
                "[...document.querySelectorAll('.inspector label')].some(l=>/Destination/.test(l.textContent))")
        out["inspector_messages_field"] = ev(ws, "!!document.querySelector('.midi-messages')")
        click_text(ws, ".midi-messages button", "+ message")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.midi-msg-row').length") >= 1:
                break
            time.sleep(0.1)
        out["msg_rows_after_add"] = ev(ws, "document.querySelectorAll('.midi-msg-row').length")

        # 3: Settings has the Feedback section; Add creates a row; Remove clears it.
        open_settings(ws, "Feedback")
        time.sleep(0.2)
        out["feedback_panel"] = ev(ws, "!!document.querySelector('.feedback-panel')")
        out["fb_initial"] = ev(ws, "document.querySelectorAll('.feedback-row').length")
        click_text(ws, ".feedback-panel button", "Add feedback")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.feedback-row').length") >= 1:
                break
            time.sleep(0.1)
        out["fb_after_add"] = ev(ws, "document.querySelectorAll('.feedback-row').length")
        out["fb_in_snapshot"] = len(snapshot()["show"].get("feedback", [])) == 1
        ev(ws, "document.querySelector('.feedback-row .bind-rm').click()")
        for _ in range(40):
            if ev(ws, "document.querySelectorAll('.feedback-row').length") == 0:
                break
            time.sleep(0.1)
        out["fb_after_remove"] = ev(ws, "document.querySelectorAll('.feedback-row').length")

        out["errors"] = ev(ws, "window.__errs") or []
        out["PASS"] = (
            out["midi_section_present"] is True
            and out["midi_panel"] is True
            and out["mdests_initial"] == 0
            and out["mdests_after_add"] == 1
            and out["mdest_in_snapshot"] is True
            and out["inspector_messages_field"] is True
            and out["msg_rows_after_add"] == 1
            and out["feedback_panel"] is True
            and out["fb_initial"] == 0
            and out["fb_after_add"] == 1
            and out["fb_in_snapshot"] is True
            and out["fb_after_remove"] == 0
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
