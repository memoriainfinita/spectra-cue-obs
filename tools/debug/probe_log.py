# SPDX-License-Identifier: GPL-3.0
# Offline probe: an error toast stays until dismissed, the Log tab records real
# events with their cue name, and the progress ticks never reach the buffer.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def emit(ws, event):
    """Inject one SSE event through the dev-only command."""
    ev(ws, "fetch('/api/cmd',{method:'POST',"
           "headers:{'Content-Type':'application/json','X-Spectra-Token':window.SPECTRA_TOKEN},"
           "body:JSON.stringify({cmd:'_emit_event',event:" + event + "})}).then(()=>true)")


def main():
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
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        # Chrome is launched with the URL, so the first load beats
        # setCacheDisabled and a stale strings.json fails in confusing ways.
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"

        # 1. The sidebar offers a third tab.
        tabs = ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
                      ".map(b => b.textContent).join('|')")
        assert tabs.endswith("|Log"), f"no Log tab: {tabs}"

        # 2. The progress ticks are running (the fixture drives c1) but the
        # buffer stays empty: the filter is what is being checked here.
        ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
               ".find(b => b.textContent === 'Log').click(); true")
        time.sleep(1.5)
        rows = ev(ws, "document.querySelectorAll('.log-row').length")
        assert rows == 0, f"progress ticks reached the log: {rows} rows"
        empty = ev(ws, "!!document.querySelector('.log-body .sidebar-empty')")
        assert empty, "empty log shows no placeholder"

        # 3. A real event lands, resolved to the cue's number and name.
        emit(ws, "{type:'cue_started',cue_id:'c1'}")
        time.sleep(0.8)
        first = ev(ws, "document.querySelector('.log-row .log-what').textContent")
        assert "Intro" in first, f"cue not resolved in the log: {first}"
        kind = ev(ws, "document.querySelector('.log-row .log-type').textContent")
        assert kind == "Started", f"event type not translated: {kind}"

        # 4. Newest first: the second event must sit above the first.
        emit(ws, "{type:'transport_paused'}")
        time.sleep(0.8)
        order = ev(ws, "[...document.querySelectorAll('.log-row .log-type')]"
                       ".map(e => e.textContent).join(',')")
        assert order == "Transport paused,Started", f"log is not newest-first: {order}"

        # 5. An error event: sticky toast, error styling, and a red log row.
        emit(ws, "{type:'cue_error',cue_id:'c1',message:'connection refused'}")
        time.sleep(0.8)
        cls = ev(ws, "(document.querySelector('.notice')||{}).className || ''")
        assert "error" in cls, f"error toast is not styled as an error: '{cls}'"
        logged = ev(ws, "!!document.querySelector('.log-row.error')")
        assert logged, "error event did not reach the log"
        # The info toast clears after 3 s; this one must outlive that.
        time.sleep(4.0)
        still = ev(ws, "!!document.querySelector('.notice')")
        assert still, "error toast self-cleared like an info notice"

        # 6. Dismiss closes it.
        ev(ws, "document.querySelector('.notice-dismiss').click(); true")
        time.sleep(0.5)
        gone = ev(ws, "!document.querySelector('.notice')")
        assert gone, "dismiss did not close the error toast"

        # 7. Clear empties the buffer.
        ev(ws, "document.querySelector('.log-header button').click(); true")
        time.sleep(0.5)
        left = ev(ws, "document.querySelectorAll('.log-row').length")
        assert left == 0, f"Clear left {left} rows"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


main()
