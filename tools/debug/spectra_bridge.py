# SPDX-License-Identifier: GPL-3.0
"""The panel's own connection to a live host, for scripts that drive OBS.

Two pieces. `Panel` is the CDP connection to the panel inside OBS, which is
where the bridge token lives (`window.SPECTRA_TOKEN`); every request goes out
as a fetch from that page, exactly as the panel's own code does. `ObsCap` calls
the `obs` capability through it, which is the same path a plugin takes.

Before this existed the scripts here talked to obs-websocket on 4455 to create
and remove sources: a second server, enabled by hand and running without
authentication, for something the host can do itself.
"""
import json
import urllib.request

import websocket

SNAP = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return {buses: ((s.show || {}).buses) || [], live: (s.live || []).map(l => l.cue_id)};
})()"""

CMD = """(async (payload) => {
  const r = await fetch('/api/cmd', {method:'POST',
    headers:{'content-type':'application/json','x-spectra-token':window.SPECTRA_TOKEN},
    body: payload});
  return {status: r.status, body: await r.text()};
})(%s)"""


class Panel:
    def __init__(self, port=9222):
        t = next(x for x in json.load(urllib.request.urlopen(
            f"http://127.0.0.1:{port}/json/list", timeout=8)) if x.get("title") == "Spectra")
        self.ws = websocket.create_connection(t["webSocketDebuggerUrl"], timeout=120,
                                              suppress_origin=True)
        self.n = 0

    def ev(self, expr):
        self.n += 1
        cur = self.n
        self.ws.send(json.dumps({"id": cur, "method": "Runtime.evaluate",
                                 "params": {"expression": expr, "returnByValue": True,
                                            "awaitPromise": True, "timeout": 20000}}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("id") == cur:
                r = m.get("result", {})
                if "exceptionDetails" in r:
                    raise RuntimeError(str(r["exceptionDetails"])[:300])
                return r.get("result", {}).get("value")

    def snap(self):
        """Buses and live cue ids, which is all the panel snapshot projects.

        It came back here after being dropped when the two probes' connections
        were merged: run_suite reads the buses off it to resolve each one's
        derivation path, and a batch cannot start without that. Nothing offline
        noticed, because the only thing that calls it needs a live OBS -- which
        is what test_spectra_bridge now guards against without one.
        """
        return self.ev(SNAP)

    def cmd(self, payload):
        r = self.ev(CMD % json.dumps(json.dumps(payload)))
        body = json.loads(r["body"]) if isinstance(r, dict) and r.get("body") else {}
        if not body.get("ok"):
            raise RuntimeError(f"{payload.get('cmd')} refused: {r}")
        return body


class ObsCap:
    """The `obs` capability, called the way a plugin calls it.

    A refusal is raised rather than returned: these scripts build a rig out of
    several calls, and one that silently did nothing leaves a take that looks
    like a measurement and is not.
    """

    def __init__(self, panel, plugin="debug-script", client="debug-script"):
        self.panel = panel
        self.plugin = plugin
        self.client = client

    def call(self, method, **args):
        body = self.panel.cmd({"cmd": "plugin_call", "capability": "obs",
                               "client": self.client, "plugin": self.plugin,
                               "method": method, "args": args})
        return body.get("result") or {}

    def enumerate(self):
        return self.call("enumerate")

    def source_names(self):
        env = self.enumerate()
        names = set(env.get("audio_sources") or [])
        for sources in (env.get("scene_sources") or {}).values():
            names.update(sources)
        return names
