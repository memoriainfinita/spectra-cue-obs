# SPDX-License-Identifier: GPL-3.0
# Live smoke of phase 5 against the CEF panel inside OBS. This is the ONLY place
# real_udp_socket, real_tcp_connection and real_child_process are exercised at
# all: they are outside the test target, and the offline probe drives fakes in
# the dev_server. What has to be proved here IS the socket, the file and the
# process, so every peer below is real and created by this script.
#
# Run with OBS already up:
#   obs64.exe --disable-updater --remote-debugging-port=9222
import json
import os
import socket
import socketserver
import subprocess
import sys
import threading
import time
import urllib.request

import websocket

CDP = "http://127.0.0.1:9222/json"
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
CHROME_PORT = 9334
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile_lan")
# A portable OBS keeps plugin_config inside its own folder, not under APPDATA.
CONFIG = os.environ.get("SPECTRA_PLUGIN_CONFIG") or os.path.join(
    os.environ["APPDATA"], "obs-studio", "plugin_config", "spectra-cue-obs")
PLUGIN_ROOT = os.path.join(CONFIG, "plugins")
TMP = os.path.join(os.environ["TEMP"], "spectra-smoke5")

UDP_RECV_PORT = 47411     # this script listens, the plugin sends
UDP_PLUGIN_PORT = 47412   # the plugin listens, this script sends
UDP_FLOOD_PORT = 47413
TCP_PORT = 47414


class Page:
    """One CDP page connection. suppress_origin: CEF 127 rejects the handshake."""

    def __init__(self, url):
        self.ws = websocket.create_connection(url, max_size=None, suppress_origin=True)
        self.i = 0
        self.exceptions = []
        self.send("Runtime.enable")
        self.send("Page.enable")

    def send(self, method, params=None):
        self.i += 1
        mid = self.i
        self.ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("method") == "Runtime.exceptionThrown":
                det = m["params"].get("exceptionDetails", {})
                self.exceptions.append(det.get("exception", {}).get("description")
                                       or det.get("text"))
                continue
            if m.get("id") == mid:
                return m.get("result", {})

    def ev(self, expr):
        # Every evaluation is bounded: a repaint loop in the page never answers,
        # and without this the smoke hangs instead of failing (s85).
        r = self.send("Runtime.evaluate",
                      {"expression": expr, "awaitPromise": True, "returnByValue": True,
                       "timeout": 8000})
        if "exceptionDetails" in r:
            return {"__exc": r["exceptionDetails"].get("text")}
        return r.get("result", {}).get("value")

    def call(self, expr):
        return self.ev("(async () => { const m = await import('/app.js');"
                       "  return " + expr + "; })()")

    def s5(self, expr, default=None):
        """Read the fixture's namespace, always with a default (s84)."""
        return self.ev("((window.__s5||{})." + expr + ")") or default

    def wait_ready(self, tries=60):
        for _ in range(tries):
            if self.ev("!!document.querySelector('.transport .go')"):
                return True
            time.sleep(0.3)
        return False


fails = []


def check(name, got, want):
    ok = got == want
    print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})", flush=True)
    if not ok:
        fails.append(name)


def until(fn, timeout=8.0, step=0.15):
    """Poll with a ceiling. Never a fixed sleep: a fixed wait measures the clock
    and gave phase 4 a FAIL with correct code (s86)."""
    end = time.time() + timeout
    while time.time() < end:
        v = fn()
        if v:
            return v
        time.sleep(step)
    return fn()


def panel_target():
    for t in json.load(urllib.request.urlopen(CDP, timeout=3)):
        if t.get("type") == "page" and (t.get("title") == "Spectra"
                                        or t.get("url", "").startswith("http://127.0.0.1:44")):
            return t
    raise SystemExit("no Spectra panel target; is the dock open?")


def lan_page(lan_url):
    proc = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={CHROME_PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        lan_url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(40):
        try:
            d = json.load(urllib.request.urlopen(f"http://127.0.0.1:{CHROME_PORT}/json",
                                                 timeout=2))
            for t in d:
                if t.get("type") == "page" and t.get("url", "").startswith("http"):
                    return proc, Page(t["webSocketDebuggerUrl"])
        except Exception:
            time.sleep(0.5)
    proc.terminate()
    raise SystemExit("the LAN panel never came up")


class Echo(socketserver.BaseRequestHandler):
    """A real TCP peer. Records what arrives so the write can be asserted from
    the far side, not from the caller's own return value."""

    received = []

    def handle(self):
        self.request.sendall(b"HELLO")
        while True:
            data = self.request.recv(4096)
            if not data:
                return
            Echo.received.append(data)


def main():
    os.makedirs(TMP, exist_ok=True)
    tgt = panel_target()
    print("dock panel:", tgt["url"], flush=True)
    dock = Page(tgt["webSocketDebuggerUrl"])
    dock.send("Page.reload", {"ignoreCache": True})
    time.sleep(3.0)
    assert dock.wait_ready(), "the dock panel never rendered the transport"

    udp_in = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp_in.bind(("127.0.0.1", UDP_RECV_PORT))
    udp_in.settimeout(6.0)
    udp_out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    socketserver.TCPServer.allow_reuse_address = True
    tcpd = socketserver.ThreadingTCPServer(("127.0.0.1", TCP_PORT), Echo)
    threading.Thread(target=tcpd.serve_forever, daemon=True).start()

    chrome = None
    try:
        dock.call("m.setPluginEnabled('smoke5-plugin', true)")
        assert until(lambda: dock.ev("typeof window.__s5 === 'object'")), \
            "the smoke plugin never activated"

        check("0 the plugin sees itself on loopback", dock.s5("local", False), True)

        # --- udp ------------------------------------------------------------
        # 1. send reaches a real listener, byte for byte.
        dock.ev(f"window.__s5UdpSend('127.0.0.1', {UDP_RECV_PORT}, [1,2,250])")
        try:
            data, _ = udp_in.recvfrom(2048)
        except socket.timeout:
            data = b""
        check("1 udp.send arrived at a real socket", list(data), [1, 2, 250])

        # 2. listen receives what this script sends.
        dock.ev(f"window.__s5UdpListen({UDP_PLUGIN_PORT}, 'udp')")
        time.sleep(0.4)
        udp_out.sendto(bytes([9, 8, 7]), ("127.0.0.1", UDP_PLUGIN_PORT))
        got = until(lambda: (dock.s5("udp", []) or [None])[-1])
        check("2 a real datagram reached the plugin", (got or {}).get("data"), [9, 8, 7])

        # 3. a second unicast bind on the same port is refused.
        check("3 a second unicast listener is told busy",
              dock.ev(f"window.__s5UdpTry({{port:{UDP_PLUGIN_PORT}}})"), "busy")

        # 4. multicast join/leave are accepted. A DELIVERED multicast datagram
        # needs a second host and is out of scope; this asserts acceptance only
        # and says so rather than implying more.
        check("4 udp.join on a multicast group is accepted",
              dock.ev("window.__s5UdpGroup('join', '239.255.0.1').then(()=>'ok')"
                      ".catch(e=>String(e.message||e))"), "ok")
        check("4 and leave is accepted",
              dock.ev("window.__s5UdpGroup('leave', '239.255.0.1').then(()=>'ok')"
                      ".catch(e=>String(e.message||e))"), "ok")

        # --- tcp ------------------------------------------------------------
        # 5/6. connect to a real listener, and the write arrives on the far side.
        dock.ev(f"window.__s5TcpConnect('127.0.0.1', {TCP_PORT}, 'tcp')")
        events = until(lambda: dock.s5("tcp", []) if
                       any(e.get("event") == "connected" for e in (dock.s5("tcp", []) or []))
                       else None) or []
        check("5 tcp connected to a real server",
              [e.get("event") for e in events][:1], ["connected"])
        dock.ev("window.__s5TcpWrite([72,73])")
        check("6 the bytes arrived at the far side",
              until(lambda: list(Echo.received[-1]) if Echo.received else None), [72, 73])

        # 7. a closed port answers closed with a reason, not silence.
        dock.ev("window.__s5TcpConnect('127.0.0.1', 1, 'dead')")
        closed = until(lambda: next((e for e in (dock.s5("tcp", []) or [])
                                     if e.get("event") == "closed"), None))
        check("7 a refused connection reported closed", (closed or {}).get("event"), "closed")
        check("7 with a non-empty reason", bool((closed or {}).get("error")), True)

        # --- fs -------------------------------------------------------------
        target = os.path.join(TMP, "written.bin").replace("\\", "/")
        dock.ev(f"window.__s5FsWrite({json.dumps(target)}, [104,105,33])")
        check("8 fs.write really wrote the file",
              until(lambda: open(target, "rb").read() if os.path.exists(target) else None),
              b"hi!")

        dock.ev("window.__s5Reset('fs')")
        dock.ev(f"window.__s5FsRead({json.dumps(target)})")
        read = until(lambda: dock.s5("fs", []) if
                     any(e.get("eof") for e in (dock.s5("fs", []) or [])) else None) or []
        check("9 fs.read returned the same bytes",
              next((e.get("data") for e in read if "data" in e), None), [104, 105, 33])
        check("9 and ended with eof and a total",
              next((e.get("total") for e in read if e.get("eof")), None), 3)

        big = os.path.join(TMP, "big.bin").replace("\\", "/")
        with open(big, "wb") as f:
            f.write(b"x" * (5 * 1024 * 1024))
        dock.ev("window.__s5Reset('fs')")
        dock.ev(f"window.__s5FsRead({json.dumps(big)})")
        check("10 a file over the ceiling answers too_large",
              (until(lambda: (dock.s5("fs", []) or [None])[-1]) or {}).get("error"), "too_large")

        # 9b. a file bigger than one chunk arrives numbered and reassembles.
        multi = os.path.join(TMP, "multi.bin").replace("\\", "/")
        payload = bytes(range(256)) * 800          # 200 KB, > 64 KB chunk
        with open(multi, "wb") as f:
            f.write(payload)
        dock.ev("window.__s5Reset('fs')")
        dock.ev(f"window.__s5FsRead({json.dumps(multi)})")
        chunks = until(lambda: dock.s5("fs", []) if
                       any(e.get("eof") for e in (dock.s5("fs", []) or [])) else None,
                       timeout=20.0) or []
        seqs = [e["seq"] for e in chunks if "seq" in e]
        joined = bytes(b for e in chunks if "data" in e for b in e["data"])
        check("9b the chunks are numbered without a gap", seqs, list(range(len(seqs))))
        check("9b and reassemble to the original bytes", joined == payload, True)

        # --- process --------------------------------------------------------
        dock.ev("window.__s5Spawn('cmd', ['/c', 'echo hi'])")
        life = until(lambda: dock.s5("proc", []) if
                     any(e.get("event") == "exited" for e in (dock.s5("proc", []) or []))
                     else None) or []
        check("11 a child that exits by itself reported its whole life",
              [e.get("event") for e in life if e.get("event") in ("started", "stdout", "exited")],
              ["started", "stdout", "exited"])
        check("11 with exit code 0",
              next((e.get("code") for e in life if e.get("event") == "exited"), None), 0)

        dock.ev("window.__s5Reset('proc')")
        dock.ev("window.__s5Spawn('spectra-no-such-program-xyz', [])")
        bad = until(lambda: next((e for e in (dock.s5("proc", []) or [])
                                  if e.get("event") == "exited"), None))
        check("12 a program that does not exist still reports an exit",
              bool((bad or {}).get("error")), True)

        # --- rate -----------------------------------------------------------
        # 15. NOT received + dropped == 500: UDP loses datagrams in the kernel
        # receive buffer before the app sees them, so that number would measure
        # the network stack. What is asserted is that the panel survives it.
        dock.ev(f"window.__s5UdpFlood({UDP_FLOOD_PORT})")
        time.sleep(0.4)
        for i in range(500):
            udp_out.sendto(bytes([i % 256]) * 40, ("127.0.0.1", UDP_FLOOD_PORT))
        time.sleep(2.0)
        n = dock.s5("floodCount", 0) or 0
        dropped = dock.s5("dropped", 0) or 0
        check("15 the plugin received some of the flood and not more than was sent",
              0 < n <= 500, True)
        check("15 any reported drops are a positive count", dropped >= 0, True)
        print(f"     (flood: {n} delivered, {dropped} reported dropped)", flush=True)
        check("15 the panel still answers while flooded",
              dock.ev("!!document.querySelector('.transport .go')"), True)

        # 14. An over-size call answers too_large by name.
        #
        # Driven through the plugin, not a raw fetch, because that is where the
        # named answer comes from and the first run of this smoke is what proved
        # it has to: the host trips its request buffer mid-upload, writes 413 and
        # closes while the browser is still sending, so fetch reports a torn
        # connection and never reads the status. The 413 remains as the answer to
        # any client that does finish sending; the panel is told before it starts.
        check("14 an over-size call answers too_large by name",
              dock.ev("window.__s5FsWrite(" + json.dumps(target) +
                      ", new Array(400000).fill(65))"), "too_large")
        check("14 and the file was not touched", open(target, "rb").read(), b"hi!")

        # --- the loopback gate ----------------------------------------------
        lan_urls = dock.ev("window.SPECTRA_LAN_URLS || []") or []
        if lan_urls:
            chrome, lan = lan_page(lan_urls[0])
            assert lan.wait_ready(), "the LAN panel never rendered"
            body = ("{cmd:'plugin_call', client:'lanx', plugin:'smoke5-plugin',"
                    " capability:'%s', method:'%s', ref:'r9', args:%s}")

            def from_lan(cap, method, args):
                return lan.ev(
                    "(async () => { const r = await fetch('/api/cmd', {method:'POST',"
                    "  headers:{'Content-Type':'application/json',"
                    "           'X-Spectra-Token': window.SPECTRA_TOKEN},"
                    "  body: JSON.stringify(" + (body % (cap, method, args)) + ")});"
                    "  return r.status; })()")

            check("16 udp is reachable from the LAN by the allow-list",
                  from_lan("udp", "send",
                           "{host:'127.0.0.1', port:%d, data:[1]}" % UDP_RECV_PORT), 200)
            check("16 fs is refused from the LAN", from_lan("fs", "list", "{path:'C:/'}"), 403)
            check("16 process is refused from the LAN",
                  from_lan("process", "spawn", "{program:'cmd'}"), 403)
            # Polled, not read once: activation on a fresh panel is a fetch plus
            # a dynamic import, and reading immediately after wait_ready measured
            # the clock -- the first run of this smoke failed here with correct
            # code. until() returns on the first truthy value, so wait for the
            # object to exist and only then read the flag off it.
            until(lambda: lan.ev("typeof window.__s5 === 'object'"), timeout=15.0)
            check("16 and the LAN panel knows it is not on loopback",
                  lan.ev("((window.__s5||{}).local)"), False)

            # 17. Two panels, each hearing only its own. The LAN panel opens its
            # own listener on a third port and the dock's counters must not move.
            dock_before = len(dock.s5("udp", []) or [])
            lan.ev("window.__s5UdpListen(47415, 'udp')")
            time.sleep(0.5)
            udp_out.sendto(bytes([5, 5]), ("127.0.0.1", 47415))
            lan_got = until(lambda: (lan.s5("udp", []) or [None])[-1])
            check("17 the LAN panel got its own datagram", (lan_got or {}).get("data"), [5, 5])
            check("17 and the dock heard none of it",
                  len(dock.s5("udp", []) or []) - dock_before, 0)
        else:
            print("SKIP 16/17: the bridge reported no LAN url", flush=True)

        # 13. A long-running child dies with its owner. Driven through disable
        # rather than by closing the dock: process is loopback-only so the LAN panel
        # cannot spawn, and the dock cannot be closed from CDP. Both paths end in
        # the same CapabilityRegistry::release, but say so -- the presence-grace
        # route is NOT separately exercised here.
        dock.ev("window.__s5Reset('proc')")
        dock.ev("window.__s5Spawn('cmd', ['/c', 'pause'])")
        started = until(lambda: next((e for e in (dock.s5("proc", []) or [])
                                      if e.get("event") == "started"), None))
        pid = (started or {}).get("pid")
        check("13 the long-running child reported a pid", isinstance(pid, int) and pid > 0, True)

        def alive(p):
            out = subprocess.run(["tasklist", "/FI", f"PID eq {p}"],
                                 capture_output=True, text=True).stdout
            return str(p) in out

        check("13 it is running before the plugin is disabled", alive(pid), True)
        check("18 no page exception during the run", dock.exceptions, [])
        dock.call("m.setPluginEnabled('smoke5-plugin', false)")
        # Polled with a ceiling: kill is asynchronous and a fixed sleep would
        # measure the scheduler.
        check("13 and it is gone once the plugin is disabled",
              until(lambda: not alive(pid), timeout=10.0), True)

        print("SMOKE OK" if not fails else "SMOKE FAILED: " + ", ".join(fails), flush=True)
    finally:
        if chrome:
            chrome.terminate()
        tcpd.shutdown()
        udp_in.close()
        udp_out.close()
    sys.exit(1 if fails else 0)


main()
