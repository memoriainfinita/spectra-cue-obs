# SPDX-License-Identifier: GPL-3.0
# Attach CDP to the LIVE OBS Spectra CEF panel (:9222) and reproduce the
# create-image sequence, capturing any exception thrown mid-render — the
# real environment the offline probes can't replicate.
import json, urllib.request, websocket, time

def target():
    d = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json", timeout=3))
    for t in d:
        if t.get("title") == "Spectra" and t["url"].startswith("http://127.0.0.1"):
            return t["webSocketDebuggerUrl"]
    raise SystemExit("Spectra panel not found")

ws = websocket.create_connection(target(), max_size=None, suppress_origin=True)
_id = [0]
exceptions = []

def send(method, params=None, wait=True):
    _id[0] += 1; mid = _id[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    if not wait: return None
    while True:
        msg = json.loads(ws.recv())
        if msg.get("method") == "Runtime.exceptionThrown":
            d = msg["params"]["exceptionDetails"]
            exceptions.append(d.get("exception", {}).get("description") or d.get("text"))
        if msg.get("id") == mid:
            return msg

def ev(expr):
    r = send("Runtime.evaluate", {"expression": expr, "awaitPromise": True,
                                  "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("exception", {}).get("description")}
    return res.get("result", {}).get("value")

send("Runtime.enable")
# error collector inside the page
ev("""(() => {
  if (window.__errs) return true;
  window.__errs = [];
  window.addEventListener('error', (e) => window.__errs.push(
    'error: ' + (e.message||'') + ' @ ' + (e.filename||'').split('/').pop() + ':' + (e.lineno||'')
    + (e.error && e.error.stack ? ' || ' + e.error.stack.split('\\n').slice(0,5).join(' <- ') : '')));
  window.addEventListener('unhandledrejection', (e) => window.__errs.push(
    'reject: ' + (e.reason && e.reason.stack ? e.reason.stack.split('\\n').slice(0,5).join(' <- ') : String(e.reason))));
  const ce = console.error; console.error = (...a) => { window.__errs.push('cerr: ' + a.map(String).join(' ')); ce(...a); };
  return true;
})()""")

def click_hdr(txt):
    return ev("""(() => { const b=[...document.querySelectorAll('.ab-header button')]
      .find(x=>x.textContent.trim()===%s); if(b){b.click();return true;} return false; })()""" % json.dumps(txt))

out = {}
out["show_name"] = ev("(document.querySelector('.show-name')||{}).textContent")
out["initial_pages"] = ev("document.querySelectorAll('.ab-pages > button:not(.ab-addpage)').length")
out["initial_filled"] = ev("document.querySelectorAll('.ab-cell.filled').length")
out["initial_addpage"] = ev("document.querySelectorAll('.ab-addpage').length")

# 1) enter Edit
click_hdr("Edit"); time.sleep(0.4)
out["after_edit_addpage"] = ev("document.querySelectorAll('.ab-addpage').length")

# 2) find first empty cell's + and click it
out["create_click"] = ev("""(() => {
  const c=[...document.querySelectorAll('.ab-cell')].find(x=>x.querySelector('.ab-create'));
  if(!c) return 'no-empty-cell';
  window.__cell = c.dataset.r + ',' + c.dataset.c;
  c.querySelector('.ab-create').click(); return 'ok@'+window.__cell;
})()""")
time.sleep(0.4)

# 3) pick image in the select
out["type_pick"] = ev("""(() => {
  const sel=document.querySelector('select.ab-typepick');
  if(!sel) return 'no-select';
  sel.value='image'; sel.dispatchEvent(new Event('change',{bubbles:true})); return 'ok';
})()""")
# wait for show_edited resync
time.sleep(1.2)
out["filled_after_create"] = ev("document.querySelectorAll('.ab-cell.filled').length")
out["server_buttons"] = ev("""(async () => { try {
  const r = await fetch('/api/snapshot', {headers:{'X-Spectra-Token': window.SPECTRA_TOKEN}});
  const j = await r.json(); return (j.show.button_layout||[]).length;
} catch(e){ return 'fetch-fail: '+e; } })()""")

# 4) mykl's sequence: Play, then Edit again
click_hdr("Play"); time.sleep(0.3)
click_hdr("Edit"); time.sleep(0.4)
out["addpage_after_second_edit"] = ev("document.querySelectorAll('.ab-addpage').length")
out["total_nodes"] = ev("document.querySelectorAll('*').length")

out["errors"] = ev("window.__errs")
out["cdp_exceptions"] = exceptions
print(json.dumps(out, indent=2, ensure_ascii=False))
ws.close()
