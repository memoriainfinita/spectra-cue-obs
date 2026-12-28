# SPDX-License-Identifier: GPL-3.0
# Offline probe: the four panel-visible halves of the notice defects (s97
# inventory). The fifth, the obs cue failures, is host-side and lives in the
# live smoke -- no fixture here can make libobs lose a scene.
#
#   1. The copy failure notice is an error: it is still on screen after the 3 s
#      that used to erase it.
#   2. A rejected Settings command says so, naming the action and the reason.
#      (Rejection is forced by replacing fetch for /api/cmd; the page is
#      reloaded afterwards, and the probe checks fetch is native again -- the
#      s95 lesson about a probe leaving its sabotage behind.)
#   3. Settings -> Triggers warns when the host could not open the OSC port,
#      naming the port, and says nothing when it could.
#   4. Browse in the inspector is disabled off loopback, and says why. Through
#      127.0.0.1 it stays live. Same shape as probe_file_buttons_lan.py: the
#      panel decides by location.hostname, so 127.0.0.2 is a client from
#      elsewhere without putting the fixture on the network.
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, URL, cdp, ev, send, wait_port

# Its own profile dir: the two phases start Chrome twice, and a profile
# still held by the first instance makes the second one exit at once.
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile_notices")

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REMOTE_URL = "http://127.0.0.2:8765/"

FAILS = []


def check(name, cond, detail=""):
    if cond:
        print(f"PASS  {name}")
    else:
        print(f"FAIL  {name}  {detail}")
        FAILS.append(name)


def wait_ready(ws, tries=50):
    for _ in range(tries):
        if ev(ws, "!!document.querySelector('.transport .go')"):
            return True
        time.sleep(0.2)
    return False


def open_settings(ws, section):
    ev(ws, """
      (() => {
        const b = [...document.querySelectorAll('.transport button')]
          .find(b => b.textContent.trim().toLowerCase() === 'settings');
        if (b) b.click();
        return true;
      })()
    """)
    ev(ws, """
      (() => {
        const n = [...document.querySelectorAll('.set-nav-item')]
          .find(b => b.textContent.trim().toLowerCase() === '%s');
        if (n) n.click();
        return true;
      })()
    """ % section)
    time.sleep(0.4)


def notice(ws):
    return ev(ws, "(document.querySelector('.notice')?.textContent || '')") or ""


def wait_port_free(host, port, t=15):
    # The second phase reuses the CDP port. Starting Chrome again while the old
    # listener is still up gets a socket that resets mid-answer, which reads
    # like a broken product and is not one.
    import socket as _s
    end = time.time() + t
    while time.time() < end:
        try:
            _s.create_connection((host, port), 0.3).close()
            time.sleep(0.3)
        except OSError:
            return True
    return False


def start_chrome(url):
    return subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def dev_server(env_extra=None, bind="127.0.0.1"):
    env = dict(os.environ, SPECTRA_DEV_BIND=bind)
    env.update(env_extra or {})
    return subprocess.Popen(
        [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)


def phase_local(ws):
    # 1. The copy failure waits to be dismissed.
    open_settings(ws, "network")
    rows = ev(ws, "document.querySelectorAll('.net-url-row').length || 0") or 0
    if rows < 1:
        check("1 copy failure notice survives 3 s", False, "no URL row to copy from")
    else:
        ev(ws, """
          (() => {
            Object.defineProperty(navigator, 'clipboard',
                                  { value: undefined, configurable: true });
            document.execCommand = () => false;
            return true;
          })()
        """)
        assert ev(ws, "navigator.clipboard === undefined") is True, \
            "could not take the clipboard away; the probe would measure nothing"
        ev(ws, "document.querySelector('.net-url-row button').click(); true")
        time.sleep(0.6)
        early = notice(ws)
        assert "could not copy" in early.lower(), \
            f"the copy failure never appeared at all: {early!r}"
        time.sleep(3.4)          # past the 3 s that clears an info notice
        late = notice(ws)
        check("1 copy failure notice is still there after 3 s",
              "could not copy" in late.lower(), f"after={late!r}")
        ev(ws, "document.querySelector('.notice-dismiss')?.click(); true")
        time.sleep(0.3)

    # 2. A rejected Settings command names the action and the reason.
    open_settings(ws, "buses")
    before = ev(ws, "document.querySelectorAll('.bus-row').length || 0") or 0
    ev(ws, """
      (() => {
        window.__realFetch = window.fetch;
        window.fetch = (u, o) => String(u).includes('/api/cmd')
          ? Promise.resolve(new Response(
              JSON.stringify({ ok: false, error: 'bus limit reached' }),
              { status: 200, headers: { 'Content-Type': 'application/json' } }))
          : window.__realFetch(u, o);
        return true;
      })()
    """)
    ev(ws, """
      (() => {
        const b = [...document.querySelectorAll('.bus-panel-header button')][0];
        if (b) b.click();
        return true;
      })()
    """)
    time.sleep(0.8)
    msg = notice(ws)
    check("2a a rejected Settings command says the panel could not do it",
          "could not add the bus" in msg.lower(), f"notice={msg!r}")
    check("2b ...and repeats the host's reason",
          "bus limit reached" in msg.lower(), f"notice={msg!r}")
    after = ev(ws, "document.querySelectorAll('.bus-row').length || 0") or 0
    check("2c the rejected command really did nothing", after == before,
          f"before={before} after={after}")
    # Undo the sabotage: the dock inherits whatever the probe leaves behind.
    ev(ws, "window.__stale = true")
    send(ws, "Page.reload", {"ignoreCache": True})
    for _ in range(100):   # the old document still has rows: wait for the new one
        if ev(ws, "window.__stale !== true") is True:
            break
        time.sleep(0.05)
    time.sleep(1.5)
    assert wait_ready(ws), "panel never came back after the reload"
    check("2d the probe left fetch native again",
          ev(ws, "String(window.fetch).includes('[native code]')") is True,
          ev(ws, "String(window.fetch).slice(0, 60)"))

    # 4a. Browse is live for the panel on the machine that runs OBS.
    open_settings(ws, "network")   # close nothing: the dialog is modal, so leave it
    ev(ws, "document.querySelector('.modal-close')?.click(); true")
    time.sleep(0.3)
    return browse_state(ws)


BROWSE = """
  (() => {
    const cue = document.querySelector('.cuelist .cue');
    if (cue) cue.click();
    return true;
  })()
"""

BROWSE_READ = """
  (() => {
    const b = [...document.querySelectorAll('.file-field button')][0];
    return b ? JSON.stringify({ disabled: b.disabled === true, title: b.title || '' })
             : JSON.stringify({ missing: true });
  })()
"""


def browse_state(ws):
    ev(ws, BROWSE)
    time.sleep(0.5)
    return json.loads(ev(ws, BROWSE_READ) or "{}")


def main():
    servers = [dev_server(bind="127.0.0.1"), dev_server(bind="127.0.0.2")]
    chrome = start_chrome(URL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        assert wait_ready(ws), "panel never rendered the transport"

        local_browse = phase_local(ws)
        assert not local_browse.get("missing"), \
            "no file field in the inspector; the probe would measure nothing"
        check("4a Browse is live on the machine that runs OBS",
              local_browse.get("disabled") is False, f"{local_browse}")

        # 3. The OSC banner, off and on. Needs its own server: the state is read
        # once per connect, and the fixture decides it from the environment.
        open_settings(ws, "control")
        assert ev(ws, "!!document.querySelector('.triggers')") is True, \
            "the triggers section never rendered; 3a would pass measuring nothing"
        quiet = ev(ws, "(document.querySelector('.tg-warning')?.textContent || '')") or ""
        check("3a no warning when the host opened the OSC port", quiet == "",
              f"warning={quiet!r}")
    finally:
        # terminate() returns before the process is gone, and the second phase
        # reuses both the profile directory and the CDP port. Chrome started on
        # a profile the dying instance still holds exits immediately, which
        # reads as "no CDP port" and has nothing to do with the panel.
        chrome.terminate()
        try:
            chrome.wait(timeout=20)
        except subprocess.TimeoutExpired:
            chrome.kill()
            chrome.wait(timeout=10)
        for s in servers:
            s.terminate()
        assert wait_port_free("127.0.0.1", PORT), "CDP port never freed"

    # 3b/3c and 4b: a fixture whose OSC input is down, and a client from
    # elsewhere. Fresh servers and a fresh browser: the panel asks for the host
    # status on connect, so the answer has to be there before the page opens.
    servers = [dev_server({"SPECTRA_DEV_OSC_DOWN": "9000"}, bind="127.0.0.1"),
               dev_server({"SPECTRA_DEV_OSC_DOWN": "9000"}, bind="127.0.0.2")]
    chrome = start_chrome(URL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port (second run)"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        assert wait_ready(ws), "panel never rendered the transport (second run)"

        open_settings(ws, "control")
        assert ev(ws, "!!document.querySelector('.triggers')") is True, \
            "the triggers section never rendered; 3b would fail measuring nothing"
        warn = ev(ws, "(document.querySelector('.tg-warning')?.textContent || '')") or ""
        check("3b the panel warns that OSC input is off",
              "osc input is off" in warn.lower(), f"warning={warn!r}")
        check("3c ...and names the port that is taken", "9000" in warn, f"warning={warn!r}")

        # 4b. The same panel reached as a client from elsewhere.
        send(ws, "Page.navigate", {"url": REMOTE_URL})
        time.sleep(1.5)
        assert wait_ready(ws), "panel never rendered through 127.0.0.2"
        assert ev(ws, "location.hostname") == "127.0.0.2", \
            "not served through the non-local hostname; the probe would measure the dock"
        remote = browse_state(ws)
        assert not remote.get("missing"), "no file field through 127.0.0.2"
        check("4b Browse is disabled for a panel from elsewhere",
              remote.get("disabled") is True, f"{remote}")
        check("4c ...and says why", "inside OBS" in (remote.get("title") or ""),
              f"{remote}")

        print(f"\n{'PROBE OK' if not FAILS else 'PROBE FAILED: ' + ', '.join(FAILS)}")
        raise SystemExit(1 if FAILS else 0)
    finally:
        chrome.terminate()
        for s in servers:
            s.terminate()


if __name__ == "__main__":
    main()
