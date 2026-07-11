# SPDX-License-Identifier: GPL-3.0
# Live CDP listener on the OBS Spectra panel. Captures exceptions, console
# errors, and page navigations at the protocol level (survives reloads).
import json, urllib.request, websocket, time, sys

d = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json", timeout=3))
tgt = [t for t in d if t.get("title") == "Spectra" and t["url"].startswith("http://127.0.0.1")][0]
ws = websocket.create_connection(tgt["webSocketDebuggerUrl"], max_size=None, suppress_origin=True)
i = [0]
def send(method, params=None):
    i[0] += 1; ws.send(json.dumps({"id": i[0], "method": method, "params": params or {}}))

send("Runtime.enable")
send("Log.enable")
send("Page.enable")
# reinstall the in-page collector too
send("Runtime.evaluate", {"expression": """(() => {
  window.__errs = window.__errs || [];
  if (!window.__hooked) { window.__hooked = true;
    window.addEventListener('error', e => window.__errs.push('ERR '+(e.message||'')+' @ '+(e.filename||'').split('/').pop()+':'+e.lineno+(e.error&&e.error.stack?' || '+e.error.stack:'')));
    const ce=console.error; console.error=(...a)=>{window.__errs.push('CERR '+a.map(String).join(' '));ce(...a);};
  } return true; })()"""})

print("LISTENING — reproduce the bug now. Ctrl-C or 120s to stop.", flush=True)
end = time.time() + 120
ws.settimeout(2.0)
while time.time() < end:
    try:
        m = json.loads(ws.recv())
    except websocket.WebSocketTimeoutException:
        continue
    except Exception as e:
        print("recv end:", e, flush=True); break
    meth = m.get("method", "")
    p = m.get("params", {})
    if meth == "Runtime.exceptionThrown":
        det = p.get("exceptionDetails", {})
        exc = det.get("exception", {})
        print("\n### EXCEPTION:", exc.get("description") or det.get("text"), flush=True)
        for f in det.get("stackTrace", {}).get("callFrames", [])[:8]:
            print("    at %s (%s:%s)" % (f.get("functionName") or "?",
                  f.get("url","").split("/")[-1], f.get("lineNumber")), flush=True)
    elif meth == "Runtime.consoleAPICalled" and p.get("type") in ("error", "warning", "assert"):
        args = " ".join(str(a.get("value", a.get("description", ""))) for a in p.get("args", []))
        print("\n### CONSOLE.%s: %s" % (p.get("type").upper(), args), flush=True)
    elif meth == "Log.entryAdded":
        e = p.get("entry", {})
        if e.get("level") in ("error", "warning"):
            print("\n### LOG.%s: %s (%s)" % (e.get("level").upper(), e.get("text"), e.get("url","")), flush=True)
    elif meth == "Page.frameStartedNavigating" or meth == "Page.frameScheduledNavigation":
        print("\n### PAGE NAVIGATING:", p.get("url", p), flush=True)
    elif meth == "Page.loadEventFired":
        print("\n### PAGE RELOADED (loadEventFired)", flush=True)
print("DONE", flush=True)
ws.close()
