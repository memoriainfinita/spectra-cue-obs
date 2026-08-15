# SPDX-License-Identifier: GPL-3.0
# Live smoke of the serial capability against the real panel inside OBS.
#
# What only this can show. host/tests/test_serial_capability.cpp already covers
# serial_capability.cpp whole -- 23 test cases against a fake seam -- so nothing
# here re-measures that. Everything below the seam, real_serial_port.cpp, had
# never run once before this file existed: CreateFileA on \\.\COMn, the DCB and
# COMMTIMEOUTS, the overlapped reader thread, the overlapped write, the
# destructor's CancelIoEx + join, and the SERIALCOMM + SetupAPI enumeration.
#
# Two of the checks are NOT what the TODO asked for, and the reason is worth
# keeping. It asked to provoke "busy" with a second open: that never reaches
# Win32, because serial_capability.cpp:151 answers busy from its own table
# first, and the fake already covers it. The Win32 branch only opens when
# ANOTHER PROCESS holds the port, and then the shape is different -- open
# succeeds and the failure arrives later as a closed event. Check 4 does it that
# way.
#
# Prerequisites, all verified before the run: OBS launched with
# --remote-debugging-port=9222, com0com installed with a COM4 <-> COM5 pair,
# and serial-live-plugin installed under the plugin config directory.
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request

import websocket   # same dependency as the other CDP tools

CDP = "http://127.0.0.1:9222/json/list"
HERE = os.path.dirname(os.path.abspath(__file__))
FAR_END = os.path.join(HERE, "serial_far_end.ps1")

NEAR = "COM4"       # the port the host opens
FAR = "COM5"        # the other end of the com0com pair
ABSENT = "COM9"     # a well-formed path with no device behind it


def targets():
    with urllib.request.urlopen(CDP, timeout=5) as r:
        return json.load(r)


def spectra_target():
    hits = [t for t in targets() if t.get("title") == "Spectra"]
    return hits[0] if hits else None


class Panel:
    def __init__(self, target):
        # CEF 127 refuses the handshake on Origin, so suppress_origin (s16/s32).
        self.ws = websocket.create_connection(target["webSocketDebuggerUrl"],
                                              suppress_origin=True, timeout=40)
        self.n = 0
        self.url = target["url"]

    def send(self, method, params=None):
        self.n += 1
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params or {}}))
        while True:
            msg = json.loads(self.ws.recv())
            if msg.get("id") == self.n:
                return msg.get("result", {})

    def ev(self, expr, timeout_ms=20000):
        # 20 s, not the usual 8: check 6 deliberately holds the caller for the
        # host's whole write timeout, and 8 s would time out the instrument
        # rather than measure the product.
        r = self.send("Runtime.evaluate",
                      {"expression": expr, "awaitPromise": True,
                       "returnByValue": True, "timeout": timeout_ms})
        return r.get("result", {}).get("value")

    def close(self):
        try:
            self.ws.close()
        except Exception:
            pass


class FarEnd:
    """The other end of the wire, held open across the host's actions."""

    def __init__(self):
        self.p = subprocess.Popen(
            ["pwsh", "-NoProfile", "-NonInteractive", "-File", FAR_END],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, text=True, bufsize=1)

    def do(self, cmd):
        self.p.stdin.write(cmd + "\n")
        self.p.stdin.flush()
        line = self.p.stdout.readline()
        return line.strip() if line else "(sin respuesta)"

    def bytes_on(self, port):
        r = self.do("read " + port)
        if not r.startswith("BYTES"):
            return r
        rest = r[len("BYTES"):].strip()
        return [int(x) for x in rest.split(",")] if rest else []

    def stop(self):
        try:
            self.do("quit")
            self.p.wait(timeout=5)
        except Exception:
            try:
                self.p.kill()
            except Exception:
                pass


def lan_ip():
    """The Tailscale address, read live rather than pinned: s101 pinned one and
    it had gone link-local."""
    out = subprocess.run(
        ["pwsh", "-NoProfile", "-NonInteractive", "-Command",
         "(Get-NetIPAddress -AddressFamily IPv4 | "
         " Where-Object { $_.IPAddress -like '100.*' } | "
         " Select-Object -First 1 -ExpandProperty IPAddress)"],
        capture_output=True, text=True, timeout=30)
    return out.stdout.strip()


def main():
    fails = []

    def check(name, got, want):
        ok = got == want
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})")
        if not ok:
            fails.append(name)

    def check_that(name, got, predicate, why):
        ok = predicate(got)
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} ({why})")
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
    port = t["url"].split("//", 1)[1].split("/", 1)[0].split(":")[-1]
    print(f"panel: {p.url}  token: {'yes' if token else 'NO'}  bridge port: {port}")

    def cmd(body):
        return p.ev(
            "(async () => { const r = await fetch('/api/cmd', {method:'POST',"
            "  headers:{'content-type':'application/json',"
            "           'x-spectra-token': window.SPECTRA_TOKEN||''},"
            f" body: JSON.stringify({json.dumps(body)})}});"
            "  return await r.json(); })()")

    far = FarEnd()
    try:
        # --- 0. The plugin has to be there and loadable before anything else.
        listed = p.ev(
            "(async () => { const r = await fetch('/api/plugins',"
            "  {headers:{'x-spectra-token': window.SPECTRA_TOKEN||''}});"
            "  return await r.json(); })()") or []
        entry = next((e for e in listed if e.get("id") == "serial-live-plugin"), {})
        check("0 the fixture is listed and loadable", entry.get("loadable"), True)
        check("0 and it declares the serial capability",
              entry.get("capabilities"), ["serial"])
        check("0 enable_plugin",
              (cmd({"cmd": "enable_plugin", "id": "serial-live-plugin"}) or {}).get("ok"), True)
        time.sleep(2.0)
        check("0 the fixture activated in the panel",
              p.ev("typeof window.__slList === 'function'"), True)

        # --- 1. list, against a machine whose ports are known. Both name paths
        # are exercised: COM3 and COM4 are in the Ports device class and get a
        # friendly name from SetupAPI; CNCA0 is in com0com's own class and must
        # fall back to its path (real_serial_port.cpp:193).
        got = p.ev("window.__slList()") or {}
        ports = {e["path"]: e["name"] for e in (got.get("ports") or [])}
        print(f"    list returned: {json.dumps(ports, ensure_ascii=False)}")
        check_that("1 COM3 carries its SetupAPI friendly name",
                   ports.get("COM3"), lambda v: bool(v) and v != "COM3",
                   "want a friendly name, not the bare path")
        check_that("1 COM4 carries the com0com friendly name",
                   ports.get("COM4"), lambda v: bool(v) and "com0com" in (v or ""),
                   "want the device's own name")
        check("1 CNCA0 falls back to its path for a name",
              ports.get("CNCA0"), "CNCA0")

        # --- 2. THE INCONSISTENCY. list offers CNCA0; open refuses it, because
        # valid_com_path (serial_capability.cpp:18) demands COM + digits. The
        # capability advertises a port it will not open.
        check("2 opening a port that list offered is refused",
              p.ev("window.__slOpen({path:'CNCA0'})"), "ERR:bad_args")

        # --- 3. not_found: a well-formed path with no device. open SUCCEEDS and
        # the failure arrives as an event, which is the shape the fake covers
        # but no live run had ever produced.
        p.ev("window.__slReset()")
        ref = p.ev(f"window.__slOpen({{path:'{ABSENT}'}}, 'absent')")
        check_that("3 open of an absent port is accepted up front",
                   ref, lambda v: isinstance(v, str) and not v.startswith("ERR:"),
                   "want a minted ref, the failure comes later")
        time.sleep(1.0)
        evs = p.ev("window.__slTake()") or []
        check("3 and the device reports not_found by event",
              [e for e in evs if e.get("event") == "closed"],
              [{"event": "closed", "error": "not_found"}])

        # --- 4. busy, the Win32 branch: another process holds the port first.
        check("4 the far end takes the port first", far.do(f"open {FAR}"), f"OPENED {FAR}")
        p.ev("window.__slReset()")
        ref = p.ev(f"window.__slOpen({{path:'{FAR}'}}, 'taken')")
        check_that("4 open of a taken port is accepted up front",
                   ref, lambda v: isinstance(v, str) and not v.startswith("ERR:"),
                   "the table is free, the device is not")
        time.sleep(1.0)
        evs = p.ev("window.__slTake()") or []
        check("4 and the OS refusal arrives as busy",
              [e for e in evs if e.get("event") == "closed"],
              [{"event": "closed", "error": "busy"}])

        # --- 5. Real bytes, both directions, over a real pair.
        p.ev("window.__slReset()")
        ref = p.ev(f"window.__slOpen({{path:'{NEAR}', baud:115200}}, 'port')")
        check_that("5 the host opened the near end", ref,
                   lambda v: isinstance(v, str) and not v.startswith("ERR:"), "want a ref")
        time.sleep(1.0)
        evs = p.ev("window.__slTake()") or []
        check("5 the port announced itself open", evs, [{"event": "open"}])

        wrote = p.ev("window.__slWrite([83,80,69,67])") or {}
        check("5 the host's write was accepted", wrote.get("ok"), True)
        time.sleep(0.5)
        check("5 HOST -> DEVICE: the bytes reached the far end",
              far.bytes_on(FAR), [83, 80, 69, 67])

        far.do(f"write {FAR} OK")
        time.sleep(1.0)
        evs = p.ev("window.__slTake()") or []
        check("5 DEVICE -> HOST: the bytes reached the plugin",
              [e for e in evs if e.get("event") == "data"],
              [{"event": "data", "data": [79, 75]}])

        # --- 6. The write timeout, and what it costs the Qt thread.
        # caps_.dispatch runs inline on the Qt thread (bridge_server.cpp:294),
        # with no engine_.post, so a blocked write blocks the whole bridge. The
        # comment at real_serial_port.cpp:22-24 claims a bound; this measures it.
        check("6 the host lets go of the near end", p.ev("window.__slClose('port')"), "closed")
        time.sleep(0.5)
        check("6 the far end raises RTS first", far.do(f"rts {FAR} 1"), "RTS 1")
        p.ev("window.__slReset()")
        ref = p.ev(f"window.__slOpen({{path:'{NEAR}', baud:115200, flow:'hardware'}}, 'port')")
        check_that("6 reopened with hardware flow control", ref,
                   lambda v: isinstance(v, str) and not v.startswith("ERR:"), "want a ref")
        time.sleep(1.0)
        check("6 the far end drops RTS, so the near end's CTS goes low",
              far.do(f"rts {FAR} 0"), "RTS 0")
        time.sleep(0.3)

        # A cheap request is fired 200 ms into the write. If the bridge really
        # is held, it cannot answer until the write gives up.
        blocked = p.ev(
            "(async () => {"
            "  const t0 = performance.now();"
            "  const w = window.__slWrite([66,76,79,67,75,69,68]);"
            "  await new Promise(r => setTimeout(r, 200));"
            "  const t1 = performance.now();"
            "  const r = await fetch('/api/host_status',"
            "    {headers:{'x-spectra-token': window.SPECTRA_TOKEN||''}});"
            "  await r.json();"
            "  const statusMs = Math.round(performance.now() - t1);"
            "  const wr = await w;"
            "  return {write: wr, statusMs};"
            "})()") or {}
        wr = blocked.get("write") or {}
        print(f"    write: {json.dumps(wr)}   concurrent /api/host_status: "
              f"{blocked.get('statusMs')} ms")
        check("6 the write reports timeout, not closed", wr.get("error"), "timeout")
        check_that("6 and it took about the documented 2 s bound",
                   wr.get("ms"), lambda v: isinstance(v, int) and 1800 <= v <= 4000,
                   "kWriteConstMs is 2000 plus 1 ms/byte")
        check_that("6 THE BRIDGE WAS HELD while the write blocked",
                   blocked.get("statusMs"), lambda v: isinstance(v, int) and v >= 1000,
                   "a free bridge answers this in milliseconds")

        check("6 raising RTS again lets the port work", far.do(f"rts {FAR} 1"), "RTS 1")

        # --- 7. The batching claim. real_serial_port.cpp:17-19 says reads end on
        # a short gap because ending on the first byte would emit "thousands of
        # events a second". Nothing had ever tested that: check 5 sent four bytes.
        # A burst is what tells the two apart.
        check("7 the host lets go before reconfiguring",
              p.ev("window.__slClose('port')"), "closed")
        time.sleep(0.5)
        p.ev("window.__slReset()")
        ref = p.ev(f"window.__slOpen({{path:'{NEAR}', baud:115200}}, 'port')")
        check_that("7 reopened without flow control", ref,
                   lambda v: isinstance(v, str) and not v.startswith("ERR:"), "want a ref")
        time.sleep(1.0)
        p.ev("window.__slTake()")
        burst = "U" * 200
        check(f"7 the far end sends {len(burst)} bytes at once",
              far.do(f"write {FAR} {burst}"), f"WROTE {len(burst)}")
        time.sleep(1.5)
        evs = [e for e in (p.ev("window.__slTake()") or []) if e.get("event") == "data"]
        total = sum(len(e.get("data") or []) for e in evs)
        print(f"    burst arrived as {len(evs)} event(s), {total} bytes")
        check("7 every byte of the burst arrived", total, len(burst))
        check_that("7 and they were batched, not one event per byte",
                   len(evs), lambda v: 1 <= v <= 8,
                   f"one per byte would be {len(burst)}")

        # --- 8. A failed open leaves the path held in the capability's table.
        # do_open registers the port before opening it (serial_capability.cpp:158)
        # and the closed event only sets opened=false (:128) -- the row stays. So
        # the device being free again is not enough; the plugin has to close a ref
        # whose open never succeeded, and the only thing it was told was "closed".
        check("8 the far end releases the port", far.do(f"close {FAR}"), f"CLOSED {FAR}")
        check("8 the device is genuinely free now", far.do(f"tryopen {FAR}"), "TRYOPEN ok")
        check("8 but the host still refuses it, from its own table",
              p.ev(f"window.__slOpen({{path:'{FAR}'}}, 'again')"), "ERR:busy")
        check("8 closing the ref whose open had failed",
              p.ev("window.__slClose('taken')"), "closed")
        got = p.ev(f"window.__slOpen({{path:'{FAR}'}}, 'again')")
        check_that("8 and only then is the free device openable", got,
                   lambda v: isinstance(v, str) and not v.startswith("ERR:"),
                   "want a ref: the row, not the device, was the obstacle")
        p.ev("window.__slClose('again')")

        # --- 9. Disabling the plugin must close the handle. Asserted from
        # outside the panel, by another process taking the port -- and both
        # states are asserted, because a port that was never held would pass a
        # check that only looked at the second one.
        check("9 while the plugin holds it, nobody else can open it",
              far.do(f"tryopen {NEAR}"), "TRYOPEN denied")
        check("9 disable_plugin",
              (cmd({"cmd": "disable_plugin", "id": "serial-live-plugin"}) or {}).get("ok"), True)
        time.sleep(2.0)
        check("9 AFTER DISABLING, the handle is really released",
              far.do(f"tryopen {NEAR}"), "TRYOPEN ok")

        # --- 10. serial is loopback-only (bridge_routes.cpp allow-list), and the
        # refusal happens before dispatch (bridge_server.cpp:273-279). Asked from
        # the machine's LAN address, so the peer is genuinely not loopback.
        ip = lan_ip()
        if not ip:
            print("SKIP 10 no 100.x address: Tailscale is not up, so the 403 "
                  "cannot be asked for from a non-loopback peer")
            fails.append("10 skipped (no LAN address)")
        else:
            body = json.dumps({"cmd": "plugin_call", "client": "smoke",
                               "plugin": "serial-live-plugin", "capability": "serial",
                               "method": "list", "args": {}}).encode()
            req = urllib.request.Request(f"http://{ip}:{port}/api/cmd", data=body,
                                         headers={"content-type": "application/json",
                                                  "x-spectra-token": token})
            try:
                with urllib.request.urlopen(req, timeout=10) as r:
                    got = (r.getcode(), r.read().decode())
            except urllib.error.HTTPError as e:
                got = (e.code, e.read().decode())
            print(f"    from {ip}: {got}")
            check("10 serial from a LAN peer is refused 403", got[0], 403)
            check_that("10 and the reason names the rule", got[1],
                       lambda v: "local only" in v, "want the host's own words")

    finally:
        far.stop()
        p.close()

    print("\nPASS" if not fails else "\nFAILED: " + ", ".join(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
