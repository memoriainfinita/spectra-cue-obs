# Listener v2: like obs_netlisten but ALSO captures /api/snapshot response
# BODIES (button_layout slot count), cache flags, and SSE messages as the
# panel's EventSource sees them. Survives reloads. Duration = argv[1] seconds.
import json, urllib.request, websocket, time, sys

d = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json", timeout=3))
tgt = [t for t in d if t.get("title") == "Spectra" and t["url"].startswith("http://127.0.0.1")][0]
ws = websocket.create_connection(tgt["webSocketDebuggerUrl"], max_size=None, suppress_origin=True)
i = [0]
def send(method, params=None):
    i[0] += 1; ws.send(json.dumps({"id": i[0], "method": method, "params": params or {}}))
    return i[0]

send("Network.enable")
send("Page.enable")
send("Runtime.enable")
send("Inspector.enable")

def ts():
    return time.strftime("%H:%M:%S") + (".%03d" % (time.time() % 1 * 1000))

snap_reqs = {}     # requestId -> True (snapshot requests awaiting body)
body_waits = {}    # cdp msg id -> requestId

print("LISTENING v2 — do ONE dropdown create now.", flush=True)
end = time.time() + (int(sys.argv[1]) if len(sys.argv) > 1 else 300)
ws.settimeout(2.0)
while time.time() < end:
    try:
        m = json.loads(ws.recv())
    except websocket.WebSocketTimeoutException:
        continue
    except Exception as e:
        print(ts(), "recv end:", e, flush=True); break
    meth = m.get("method", "")
    p = m.get("params", {})
    if m.get("id") in body_waits:
        rid = body_waits.pop(m["id"])
        body = m.get("result", {}).get("body", "")
        try:
            s = json.loads(body)
            slots = s.get("show", {}).get("button_layout", [])
            print(ts(), "SNAPBODY", rid[-6:], "slots=%d" % len(slots),
                  [f"{b.get('page')},{b.get('row')},{b.get('col')}" for b in slots], flush=True)
        except Exception:
            print(ts(), "SNAPBODY", rid[-6:], "unparseable len=%d" % len(body), flush=True)
        continue
    if meth == "Network.requestWillBeSent":
        r = p.get("request", {})
        url = r.get("url", "")
        if "/api/" in url:
            post = (r.get("postData") or "")[:100]
            print(ts(), "REQ", r.get("method"), url.split("/api/")[-1][:30],
                  p.get("requestId", "")[-6:], post, flush=True)
            if "/api/snapshot" in url:
                snap_reqs[p.get("requestId")] = True
    elif meth == "Network.responseReceived":
        u = p.get("response", {}).get("url", "")
        if "/api/" in u:
            resp = p.get("response", {})
            print(ts(), "RESP", resp.get("status"), u.split("/api/")[-1][:30],
                  p.get("requestId", "")[-6:],
                  "diskCache" if resp.get("fromDiskCache") else "",
                  "memCache" if resp.get("fromPrefetchCache") or resp.get("fromServiceWorker") else "",
                  flush=True)
    elif meth == "Network.loadingFinished":
        rid = p.get("requestId")
        if rid in snap_reqs:
            del snap_reqs[rid]
            mid = send("Network.getResponseBody", {"requestId": rid})
            body_waits[mid] = rid
    elif meth == "Network.eventSourceMessageReceived":
        data = (p.get("data") or "")[:120]
        if '"cue_progress"' not in data:
            print(ts(), "SSE>", data, flush=True)
    elif meth in ("Page.frameStartedNavigating", "Page.frameScheduledNavigation"):
        print(ts(), "NAVIGATING", p.get("url", ""), flush=True)
    elif meth == "Page.loadEventFired":
        print(ts(), "PAGE LOADED", flush=True)
    elif meth == "Inspector.targetCrashed":
        print(ts(), "### RENDERER CRASHED ###", flush=True)
    elif meth == "Runtime.exceptionThrown":
        det = p.get("exceptionDetails", {})
        exc = det.get("exception", {})
        print(ts(), "EXCEPTION:", (exc.get("description") or det.get("text", ""))[:200], flush=True)
print(ts(), "DONE", flush=True)
ws.close()
