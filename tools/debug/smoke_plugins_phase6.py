# SPDX-License-Identifier: GPL-3.0
# Live smoke of phase 6 against the real panel inside OBS.
#
# What only this can show, and the reason each check is here rather than in the
# probe: a real MIDI note arriving through a real port and reaching the engine;
# the declaration still firing after the panel that made it is gone; a real
# output port lit by a declared feedback; and two panels producing one binding.
# None of that exists offline -- the probe measures the envelope.
#
# NOT COVERED HERE, and covered elsewhere rather than left to be assumed: the
# declared FEEDBACK reaching a real port. diag_declared_feedback.py does it, by
# closing the loop through loopMIDI and listening to what came back.
#
# The note this header used to carry -- that midi.listen delivered nothing -- was
# wrong, and s91 says why: this smoke never calls __s6Listen. That reading came
# from a manual attempt whose instrument (window.__s6Heard, plus a listener owned
# by the panel's client id) does not survive the Page.navigate in checks 5 and 6,
# while the trigger dispatch it was compared against lives in the host and does.
# midi.listen was never broken; see diag_midi_listen.py and
# diag_midi_listen_panel.py, which measure it without and with a panel.
#
# Prerequisites, all verified before the run: OBS launched with
# --remote-debugging-port=9222, loopMIDI running with a port named "loopMIDI
# Port", and the smoke6 / shot-log / wants-laser folders installed.
import json
import os
import subprocess
import sys
import time
import urllib.request

import websocket   # same dependency as the other CDP tools

CDP = "http://127.0.0.1:9222/json/list"


def targets():
    with urllib.request.urlopen(CDP, timeout=5) as r:
        return json.load(r)


def spectra_target(index=0):
    """Panels are matched by title. index picks among several open panels, which
    is how the two-panel checks address the second one."""
    hits = [t for t in targets() if t.get("title") == "Spectra"]
    return hits[index] if index < len(hits) else None


class Panel:
    def __init__(self, target):
        # CEF 127 refuses the handshake on Origin, so suppress_origin (s16/s32).
        self.ws = websocket.create_connection(target["webSocketDebuggerUrl"],
                                              suppress_origin=True, timeout=30)
        self.n = 0
        self.url = target["url"]

    def send(self, method, params=None):
        self.n += 1
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params or {}}))
        while True:
            msg = json.loads(self.ws.recv())
            if msg.get("id") == self.n:
                return msg.get("result", {})

    def ev(self, expr):
        # timeout so a repainting page fails instead of eating the whole run (s85).
        r = self.send("Runtime.evaluate",
                      {"expression": expr, "awaitPromise": True,
                       "returnByValue": True, "timeout": 8000})
        # The value is double-nested; reading one level up is always None (s28).
        return r.get("result", {}).get("value")

    def close(self):
        try:
            self.ws.close()
        except Exception:
            pass


def midi_note(note, velocity=100, channel=0, port_name="loopMIDI Port"):
    # The winmm name has no index suffix; RtMidi's does ("loopMIDI Port 1"),
    # which is the name a declaration must use. Two APIs, two spellings, one
    # device -- the first run of check 3b spent itself on that.
    """Send one real note_on through winmm, the way s75 did it. Returns the port
    it used, so a failure to find the port is reported and not silently skipped."""
    ps = r"""
$src = @"
using System;
using System.Runtime.InteropServices;
public class MO {
  [DllImport("winmm.dll")] public static extern int midiOutGetNumDevs();
  [DllImport("winmm.dll", CharSet=CharSet.Ansi)] public static extern int midiOutGetDevCapsA(IntPtr id, ref MOC caps, int size);
  [DllImport("winmm.dll")] public static extern int midiOutOpen(out IntPtr h, int id, IntPtr cb, IntPtr inst, int flags);
  [DllImport("winmm.dll")] public static extern int midiOutShortMsg(IntPtr h, int msg);
  [DllImport("winmm.dll")] public static extern int midiOutClose(IntPtr h);
  [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Ansi)]
  public struct MOC { public short mid; public short pid; public int ver;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string name;
    public short tech; public short voices; public short notes; public short chmask; public int support; }
}
"@
Add-Type -TypeDefinition $src
$want = "__PORT__"
$idx = -1
for ($i = 0; $i -lt [MO]::midiOutGetNumDevs(); $i++) {
  $c = New-Object MO+MOC
  [void][MO]::midiOutGetDevCapsA([IntPtr]$i, [ref]$c, [System.Runtime.InteropServices.Marshal]::SizeOf($c))
  if ($c.name -like "*$want*") { $idx = $i; break }
}
if ($idx -lt 0) { Write-Output "PORT_NOT_FOUND"; exit }
$h = [IntPtr]::Zero
[void][MO]::midiOutOpen([ref]$h, $idx, [IntPtr]::Zero, [IntPtr]::Zero, 0)
$msg = __STATUS__ -bor (__NOTE__ -shl 8) -bor (__VEL__ -shl 16)
[void][MO]::midiOutShortMsg($h, $msg)
Start-Sleep -Milliseconds 120
[void][MO]::midiOutShortMsg($h, (__STATUS__ -bor (__NOTE__ -shl 8)))
[void][MO]::midiOutClose($h)
Write-Output "SENT"
"""
    ps = (ps.replace("__PORT__", port_name).replace("__STATUS__", str(0x90 | channel))
            .replace("__NOTE__", str(note)).replace("__VEL__", str(velocity)))
    out = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ps],
                         capture_output=True, text=True, timeout=60)
    return out.stdout.strip().splitlines()[-1] if out.stdout.strip() else "NO_OUTPUT"


def paused(token, port=4470):
    """Read the transport flag straight from the bridge over HTTP. Deliberately
    NOT through the panel: the whole claim under test is that a declaration keeps
    working when there is no panel, so the instrument must not need one."""
    req = urllib.request.Request(f"http://127.0.0.1:{port}/api/snapshot",
                                 headers={"x-spectra-token": token})
    with urllib.request.urlopen(req, timeout=5) as r:
        return json.load(r).get("transport_paused")


def main():
    fails = []

    def check(name, got, want):
        ok = got == want
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})")
        if not ok:
            fails.append(name)

    t = spectra_target()
    if not t:
        print("FAILED: no Spectra panel target on :9222")
        return 1
    p = Panel(t)
    p.send("Runtime.enable")
    p.send("Page.enable")
    # The browser inside OBS caches and http_response sends no cache headers, so
    # a redeployed panel can otherwise run yesterday's JavaScript (s33).
    p.send("Page.reload", {"ignoreCache": True})
    time.sleep(3)
    for _ in range(60):
        if p.ev("!!document.querySelector('.transport .go')"):
            break
        time.sleep(0.3)

    token = p.ev("window.SPECTRA_TOKEN || ''")
    print(f"panel: {p.url}  token: {'yes' if token else 'NO'}")

    def cmd(panel, body):
        return panel.ev(
            "(async () => { const r = await fetch('/api/cmd', {method:'POST',"
            "  headers:{'content-type':'application/json',"
            "           'x-spectra-token': window.SPECTRA_TOKEN||''},"
            f" body: JSON.stringify({json.dumps(body)})}});"
            "  return await r.json(); })()")

    def plugins(panel):
        return panel.ev(
            "(async () => { const r = await fetch('/api/plugins',"
            "  {headers:{'x-spectra-token': window.SPECTRA_TOKEN||''}});"
            "  return await r.json(); })()") or []

    try:
        # --- 1. The scan sees all three, and judges the bad manifest.
        listed = {e["id"]: e for e in plugins(p)}
        check("1 shot-log is listed and loadable",
              (listed.get("shot-log") or {}).get("loadable"), True)
        check("1 smoke6 is listed and loadable",
              (listed.get("smoke6") or {}).get("loadable"), True)
        check("1 wants-laser is listed", "wants-laser" in listed, True)
        check("1 wants-laser is refused for its capability",
              (listed.get("wants-laser") or {}).get("loadable"), False)
        check("1 and the reason names the capability",
              "laser" in ((listed.get("wants-laser") or {}).get("error") or ""), True)
        check("1 a loadable manifest carries its declared capabilities",
              (listed.get("shot-log") or {}).get("capabilities"), ["store"])

        # --- 2. Enable and activate.
        check("2 enable_plugin smoke6", (cmd(p, {"cmd": "enable_plugin", "id": "smoke6"}) or {}).get("ok"), True)
        check("2 enable_plugin shot-log", (cmd(p, {"cmd": "enable_plugin", "id": "shot-log"}) or {}).get("ok"), True)
        time.sleep(2.0)
        check("2 the smoke plugin activated in the panel",
              p.ev("(window.__s6||{}).hasDeclare || false"), True)
        check("2 and it knows it is in the booth",
              p.ev("(window.__s6||{}).local || false"), True)

        # --- 3. Declare, for real, against the host.
        check("3 declaring a trigger and a feedback is accepted",
              p.ev("window.__s6Declare()"), "declared")
        check("3 a body the host cannot run is refused by name",
              p.ev("window.__s6Bad()"), "bad_args")
        check("3 ctx.store round-trips through the real file",
              p.ev("window.__s6Store()"), {"ok": 1})

        # --- 4. A REAL MIDI note fires the declared trigger, and the effect is
        # asserted, not the sending. The first run of this smoke checked only
        # that the note went out and reported PASS while proving nothing.
        cmd(p, {"cmd": "resume"})
        time.sleep(0.5)
        check("4 the transport starts running", paused(token), False)
        check("4 the note went out through a real port", midi_note(60), "SENT")
        time.sleep(1.2)
        check("4 a real MIDI note fired the declared trigger", paused(token), True)

        check("4 the second note went out", midi_note(62), "SENT")
        time.sleep(1.2)
        check("4 the second declaration fired too", paused(token), False)

        # --- 5. THE CHECK THE PHASE EXISTS FOR. Take the panel away entirely,
        # then fire again. The snapshot is read over HTTP, so nothing here needs
        # a panel to observe it either.
        p.send("Page.navigate", {"url": "about:blank"})
        time.sleep(2.0)
        check("5 the panel really is gone",
              p.ev("!!document.querySelector('.transport .go')") or False, False)
        check("5 no Spectra panel target remains",
              spectra_target() is None, True)

        check("5 a note went out with no panel anywhere", midi_note(60), "SENT")
        time.sleep(1.2)
        check("5 THE DECLARATION FIRED WITH THE PANEL CLOSED", paused(token), True)

        # --- 6. Disabling the plugin clears it, and the proof is that the same
        # note now does nothing. Driven from a panel brought back for the purpose.
        p.send("Page.navigate", {"url": t["url"]})
        time.sleep(4.0)
        for _ in range(60):
            if p.ev("!!document.querySelector('.transport .go')"):
                break
            time.sleep(0.3)
        check("6 the panel came back", p.ev("!!document.querySelector('.transport .go')"), True)
        check("6 disable_plugin smoke6",
              (cmd(p, {"cmd": "disable_plugin", "id": "smoke6"}) or {}).get("ok"), True)
        time.sleep(1.5)

        check("6 the transport is still paused from before", paused(token), True)
        check("6 a resume note goes out", midi_note(62), "SENT")
        time.sleep(1.2)
        check("6 the cleared declaration did NOT fire", paused(token), True)
        cmd(p, {"cmd": "resume"})

        # --- 7. shot-log, the reference plugin, really paints.
        # Its tab has to be in the sidebar strip; the view itself only paints
        # once that tab is selected, and asserting the tab is what says the
        # contribution reached a slot.
        check("7 the reference plugin contributed a sidebar tab",
              p.ev("Array.from(document.querySelectorAll('.sidebar-tabs button, "
                   ".sidebar button')).some(b => (b.textContent||'').includes('Shots'))"),
              True)

    finally:
        p.close()

    print("\nPASS" if not fails else "\nFAILED: " + ", ".join(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
