# SPDX-License-Identifier: GPL-3.0
# Verify the key fix in the LIVE OBS panel: reload (cache-bust), then drive
# Edit -> create image -> toggles, capturing any Preact insertBefore exception.
import json, urllib.request, websocket, time

d = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json", timeout=3))
tgt = [t for t in d if t.get("title") == "Spectra" and t["url"].startswith("http://127.0.0.1")][0]
ws = websocket.create_connection(tgt["webSocketDebuggerUrl"], max_size=None, suppress_origin=True)
i = [0]; excs = []
def send(method, params=None, wait=True):
    i[0] += 1; mid = i[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    if not wait: return
    while True:
        m = json.loads(ws.recv())
        if m.get("method") == "Runtime.exceptionThrown":
            det = m["params"]["exceptionDetails"]
            excs.append((det.get("exception", {}) or {}).get("description") or det.get("text"))
        if m.get("id") == mid:
            return m
def ev(expr):
    r = send("Runtime.evaluate", {"expression": expr, "awaitPromise": True, "returnByValue": True})
    return r.get("result", {}).get("result", {}).get("value")

send("Runtime.enable")
send("Page.enable")
send("Page.reload", {"ignoreCache": True})
time.sleep(2.5)
for _ in range(50):
    if ev("!!document.querySelector('.ab-panel')"): break
    time.sleep(0.1)
excs.clear()  # ignore anything before our clean run

out = {}
out["deployed_has_keys"] = ev("""(async()=>{const r=await fetch('/action_buttons.js');const t=await r.text();return t.includes('key=${cellKey}')&&t.includes('key="ab-addpage"');})()""")

def click_hdr(txt):
    return ev("""(()=>{const b=[...document.querySelectorAll('.ab-header button')].find(x=>x.textContent.trim()===%s);if(b){b.click();return true;}return false;})()""" % json.dumps(txt))

click_hdr("Edit"); time.sleep(0.3)
out["filled_before"] = ev("document.querySelectorAll('.ab-cell.filled').length")
ev("""(()=>{const c=[...document.querySelectorAll('.ab-cell')].find(x=>x.querySelector('.ab-create'));if(c)c.querySelector('.ab-create').click();})()""")
time.sleep(0.3)
out["pick"] = ev("""(()=>{const s=document.querySelector('select.ab-typepick');if(!s)return'no-select';s.value='image';s.dispatchEvent(new Event('change',{bubbles:true}));return'ok';})()""")
time.sleep(1.2)
out["filled_after"] = ev("document.querySelectorAll('.ab-cell.filled').length")

# toggle edit/play several times, watch addpage
counts = []
for _ in range(6):
    click_hdr("Play"); time.sleep(0.15)
    click_hdr("Edit"); time.sleep(0.15)
    counts.append(ev("document.querySelectorAll('.ab-addpage').length"))
out["addpage_after_toggles"] = counts
# add pages then toggle
click_hdr("Edit"); time.sleep(0.2)
for _ in range(3):
    ev("(()=>{const b=document.querySelector('.ab-addpage');if(b)b.click();})()"); time.sleep(0.5)
out["addpage_after_add"] = ev("document.querySelectorAll('.ab-addpage').length")
out["pages_now"] = ev("document.querySelectorAll('.ab-pages > button:not(.ab-addpage)').length")
out["total_nodes"] = ev("document.querySelectorAll('*').length")
out["exceptions"] = excs
print(json.dumps(out, indent=2, ensure_ascii=False))
ws.close()
