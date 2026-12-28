# SPDX-License-Identifier: GPL-3.0
# CDP probe that drives the UPDATE path in a SINGLE page load (no fresh nav),
# which is where keyless Preact reconciliation breaks. Reproduces both bugs:
#   BUG2: toggling Edit/Play duplicates the add-page + button.
#   BUG1: creating a button does not refresh live after show_edited resync.
import json, subprocess, time, urllib.request, socket, sys, os
import websocket

CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9333
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile")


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
    ws = websocket.create_connection(page["webSocketDebuggerUrl"], max_size=None)
    # Belt and braces with the per-evaluate timeout below: if the renderer is
    # wedged hard enough not to answer at all, recv would block for ever and the
    # probe would look like it is still working.
    ws.settimeout(30.0)
    return ws


_id = [0]
def send(ws, method, params=None):
    _id[0] += 1
    mid = _id[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == mid:
            return msg


def ev(ws, expr):
    # awaitPromise + returnByValue; value is at result.result.value
    #
    # timeout: a render loop in the page never answers, and without this the
    # probe hangs instead of failing -- it burns the whole run and says nothing
    # about which check was the one that broke (s85, the plugin view boundary).
    r = send(ws, "Runtime.evaluate", {
        "expression": expr, "awaitPromise": True, "returnByValue": True,
        "timeout": 8000})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text"),
                "d": res["exceptionDetails"].get("exception", {}).get("description")}
    return res.get("result", {}).get("value")


def open_settings(ws, section):
    """Open the settings dialog and pick a section by its navigation label."""
    return ev(ws, """(async () => {
      const by = (sel, t) => [...document.querySelectorAll(sel)]
        .find(b => b.textContent.trim() === t);
      if (!document.querySelector('.set-nav')) by('.transport button', 'Settings').click();
      for (let i = 0; i < 40 && !document.querySelector('.set-nav'); i++)
        await new Promise(r => setTimeout(r, 50));
      const item = by('.set-nav-item', %s);
      if (!item) return false;
      item.click();
      return true;
    })()""" % json.dumps(section))


def close_settings(ws):
    ev(ws, """(() => {
      const b = [...document.querySelectorAll('.modal-buttons button')]
        .find(x => x.textContent.trim() === 'Close');
      if (b) b.click();
      return true;
    })()""")


def main():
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
        # wait for the app + panel to render
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.ab-panel')"):
                break
            time.sleep(0.1)

        # install an error collector to catch throws mid-render (the 2be25ed class)
        ev(ws, """(() => {
          window.__errs = [];
          window.addEventListener('error', (e) => window.__errs.push(
            'error: ' + (e.message||'') + ' @ ' + (e.filename||'') + ':' + (e.lineno||'')
            + (e.error && e.error.stack ? '\\n' + e.error.stack.split('\\n').slice(0,4).join('\\n') : '')));
          window.addEventListener('unhandledrejection', (e) => window.__errs.push(
            'reject: ' + (e.reason && e.reason.stack ? e.reason.stack.split('\\n').slice(0,4).join('\\n') : e.reason)));
          const ce = console.error;
          console.error = (...a) => { window.__errs.push('console.error: ' + a.map(String).join(' ')); ce(...a); };
          return true;
        })()""")

        out = {}

        # ---- BUG2: toggle Edit/Play repeatedly, count .ab-addpage each Edit ----
        def click_by_text(txt):
            return ev(ws, f"""(() => {{
              const b = [...document.querySelectorAll('.ab-header button')]
                .find(x => x.textContent.trim() === {json.dumps(txt)});
              if (b) {{ b.click(); return true; }} return false;
            }})()""")

        addpage_counts = []
        for i in range(6):
            click_by_text("Edit")
            time.sleep(0.15)
            n = ev(ws, "document.querySelectorAll('.ab-addpage').length")
            addpage_counts.append(n)
            click_by_text("Play")
            time.sleep(0.15)
        out["addpage_counts_per_edit_toggle"] = addpage_counts

        # Now the sequence the report implies: in Edit, CLICK add-page (server
        # round-trip -> show_edited -> resync -> pages array grows), recount;
        # then toggle Play/Edit and recount. This exercises the pages array
        # growing next to the keyless addpage button.
        click_by_text("Edit")
        time.sleep(0.2)
        addpage_after_click = []
        page_btn_counts = []
        for i in range(3):
            ev(ws, """(() => {
              const b = document.querySelector('.ab-addpage');
              if (b) b.click(); return !!b;
            })()""")
            time.sleep(0.4)  # wait for show_edited resync
            addpage_after_click.append(ev(ws, "document.querySelectorAll('.ab-addpage').length"))
            page_btn_counts.append(ev(ws, "document.querySelectorAll('.ab-pages > button:not(.ab-addpage)').length"))
        out["addpage_after_each_addpage_click"] = addpage_after_click
        out["page_number_btns"] = page_btn_counts
        out["server_pages"] = json.load(urllib.request.urlopen(
            "http://127.0.0.1:8765/api/snapshot"))["show"]["button_pages"]
        # toggle after having added pages
        toggle_after = []
        for i in range(4):
            click_by_text("Play"); time.sleep(0.15)
            click_by_text("Edit"); time.sleep(0.15)
            toggle_after.append(ev(ws, "document.querySelectorAll('.ab-addpage').length"))
        out["addpage_after_toggles_post_add"] = toggle_after
        out["BUG2_reproduced"] = (any(n != 1 for n in addpage_counts)
                                  or any(n != 1 for n in addpage_after_click)
                                  or any(n != 1 for n in toggle_after))

        # ---- BUG1: create a button, check the cell goes filled after resync ----
        click_by_text("Edit")
        time.sleep(0.15)
        out["filled_before"] = ev(ws, "document.querySelectorAll('.ab-cell.filled').length")
        # click a + on a known-empty cell (page0 r0c1 is empty in the fixture)
        clicked = ev(ws, """(() => {
          const cell = [...document.querySelectorAll('.ab-cell')]
            .find(c => c.dataset.r === '0' && c.dataset.c === '1');
          if (!cell) return 'no-cell';
          const b = cell.querySelector('.ab-create');
          if (!b) return 'no-create-btn';
          b.click(); return 'ok';
        })()""")
        out["create_click"] = clicked
        time.sleep(0.15)
        # the type picker (plain buttons since the CEF select fix) should now be
        # in that cell; click the 'image' type button
        picked = ev(ws, """(() => {
          const cell = [...document.querySelectorAll('.ab-cell')]
            .find(c => c.dataset.r === '0' && c.dataset.c === '1');
          const pick = cell && cell.querySelector('.ab-typepick');
          if (!pick) return 'no-typepick';
          const b = [...pick.querySelectorAll('button.ab-type')]
            .find(x => x.dataset.type === 'image');
          if (!b) return 'no-image-btn';
          b.click(); return 'ok';
        })()""")
        out["type_pick"] = picked
        # wait for show_edited -> resync -> applySnapshot -> render
        filled_live = None
        for _ in range(40):
            time.sleep(0.1)
            filled_live = ev(ws, "document.querySelectorAll('.ab-cell.filled').length")
            if filled_live and filled_live >= (out["filled_before"] or 0) + 1:
                break
        out["filled_after_live"] = filled_live
        # is the target cell actually showing as filled in the DOM?
        out["target_cell_state"] = ev(ws, """(() => {
          const cell = [...document.querySelectorAll('.ab-cell')]
            .find(c => c.dataset.r === '0' && c.dataset.c === '1');
          if (!cell) return 'gone';
          return { cls: cell.className,
                   hasCreate: !!cell.querySelector('.ab-create'),
                   hasName: !!cell.querySelector('.ab-name'),
                   html: cell.innerHTML.slice(0, 120) };
        })()""")
        # confirm the snapshot really has 3 buttons (server mutated + emitted)
        snap = json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/snapshot"))
        out["server_button_count"] = len(snap["show"]["button_layout"])
        out["BUG1_reproduced"] = (filled_live or 0) < (out["filled_before"] or 0) + 1

        # after create: drive a few more renders (toggle) to expose accumulation
        for _ in range(3):
            click_by_text("Play"); time.sleep(0.15)
            click_by_text("Edit"); time.sleep(0.15)
        out["addpage_after_create_toggles"] = ev(ws, "document.querySelectorAll('.ab-addpage').length")
        out["total_dom_nodes"] = ev(ws, "document.querySelectorAll('*').length")
        out["errors"] = ev(ws, "window.__errs")

        print(json.dumps(out, indent=2))
    finally:
        # kill only THIS chrome's process tree (never all chrome.exe)
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
