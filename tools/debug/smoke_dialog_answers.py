# SPDX-License-Identifier: GPL-3.0
"""Asserts the host never blocks a caller on a dialog that caller did not ask for.

Before this, two commands turned interactive without warning: open_show on a
show with a newer autosave popped a QMessageBox, and a plain save_show on a
never-saved show fell through to Save As. Either one left every loopback caller
that is not the person at the machine -- a probe, a script, a second panel --
waiting for a click. s105 measured one such wait past 120 s, the socket timeout.

What is checked here, all against the live bridge:

  1-3  open_show refuses with `autosave_newer` AT ONCE and honours the answer
       in both directions (the saved file, or the autosave).
  4    a plain save_show on a never-saved show answers `need_path` at once,
       with no dialog on screen.
  5    the panel catches that `need_path` and asks for Save As itself, which is
       what puts a real dialog up for the next check.
  6    a second dialog command, with that one up, gets `dialog_busy` instead of
       stacking a second modal.
  7    ConfirmModal renders a `choices` question (the shape the autosave
       question uses) as its own buttons plus Cancel.

The timing assertions are the point: every refusal must come back in under
`FAST_S`. A pass that took 30 s would mean the modal is still there.

Trap worth knowing before editing the selectors: the panel's Modal takes an `id`
prop but never renders it (modal.js: it feeds refFor, for focus). `#confirm`
matches nothing, and a probe written against it reads an empty list and calls it
a missing modal. Select on `.modal .modal-buttons button`.

Prerequisite: OBS running with --remote-debugging-port=9222 and the panel open.
Nothing in the repo is written: the fixture show lives in a temp folder, and the
session is left on a new empty show.

Usage:
  python smoke_dialog_answers.py
"""
import ctypes
import json
import os
import shutil
import tempfile
import time
import urllib.request

import websocket

FAST_S = 2.0          # a refusal slower than this means a modal is still up
AUTOSAVE_NAME = "AUTOSAVE-MARKER"
SAVED_NAME = "SAVED-MARKER"

CMD = """(async (payload) => {
  const t0 = performance.now();
  const r = await fetch('/api/cmd', {method:'POST',
    headers:{'content-type':'application/json','x-spectra-token':window.SPECTRA_TOKEN},
    body: payload});
  return {status: r.status, body: await r.text(), ms: performance.now() - t0};
})(%s)"""

SNAP = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  return {name: (s.show || {}).name || null, path: s.show_path || null};
})()"""

fails = []


def check(label, got, want):
    ok = got == want
    print(f"{'PASS' if ok else 'FAIL'}  {label}: {got!r}" + ("" if ok else f" (want {want!r})"))
    if not ok:
        fails.append(label)


def check_fast(label, ms):
    ok = ms is not None and ms < FAST_S * 1000
    print(f"{'PASS' if ok else 'FAIL'}  {label}: {ms:.0f} ms" if ms is not None
          else f"FAIL  {label}: no timing")
    if not ok:
        fails.append(label)


class Panel:
    """One CDP connection to the live panel. Two are needed: a command that is
    waiting on a dialog holds its own websocket, so the second check needs its
    own line to the page."""

    def __init__(self, timeout=180):
        t = next(x for x in json.load(urllib.request.urlopen(
            "http://127.0.0.1:9222/json/list", timeout=8)) if x.get("title") == "Spectra")
        self.ws = websocket.create_connection(t["webSocketDebuggerUrl"], timeout=timeout,
                                              suppress_origin=True)
        self.n = 0

    def ev(self, expr, timeout_ms=170000):
        self.n += 1
        cur = self.n
        self.ws.send(json.dumps({"id": cur, "method": "Runtime.evaluate",
                                 "params": {"expression": expr, "returnByValue": True,
                                            "awaitPromise": True, "timeout": timeout_ms}}))
        while True:
            m = json.loads(self.ws.recv())
            if m.get("id") == cur:
                r = m.get("result", {})
                if "exceptionDetails" in r:
                    raise RuntimeError(str(r["exceptionDetails"])[:300])
                return r.get("result", {}).get("value")

    def cmd(self, payload, timeout_ms=170000):
        """Returns (body, ms). Never raises on a refusal: a refusal is the
        thing under test here."""
        r = self.ev(CMD % json.dumps(json.dumps(payload)), timeout_ms)
        body = json.loads(r["body"]) if isinstance(r, dict) and r.get("body") else {}
        return body, (r or {}).get("ms")

    def snap(self):
        return self.ev(SNAP)


def wait_for(read, timeout_s=20, poll_s=0.4):
    """Polls `read` until it returns something truthy, then returns it (or the
    last value on timeout, so the check that follows reports what it actually
    saw). Every wait here is by condition: a fixed sleep reported a failure the
    product did not have when the modal took a moment longer than the clock."""
    deadline = time.time() + timeout_s
    val = None
    while time.time() < deadline:
        val = read()
        if val:
            return val
        time.sleep(poll_s)
    return val


def obs_pid():
    for line in os.popen('tasklist /FI "IMAGENAME eq obs64.exe" /FO CSV /NH').read().splitlines():
        parts = [c.strip('"') for c in line.split('","')]
        if len(parts) > 1:
            return int(parts[1])
    raise RuntimeError("obs64.exe is not running")


def obs_dialogs(pid):
    """Visible dialog windows (class #32770) belonging to OBS. Filtered by pid
    on purpose: closing whatever modal happens to be on the desktop would reach
    outside the thing under test."""
    u = ctypes.windll.user32
    found = []

    def each(hwnd, _):
        buf = ctypes.create_unicode_buffer(64)
        u.GetClassNameW(hwnd, buf, 64)
        if buf.value == "#32770" and u.IsWindowVisible(hwnd):
            owner = ctypes.c_ulong()
            u.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
            if owner.value == pid:
                found.append(hwnd)
        return True

    proto = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    u.EnumWindows(proto(each), 0)
    return found


def wait_for_dialog(pid, timeout_s=10):
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        if obs_dialogs(pid):
            return True
        time.sleep(0.3)
    return False


def type_into_dialog(pid, text):
    """Puts a path in OBS's native file picker and confirms it, by message and
    not by keystroke. Keystrokes go wherever the focus is, and the first version
    of this lost them to the console window that launching PowerShell puts in
    front. WM_SETTEXT is marshalled across processes by the window manager, so
    this needs no focus at all and cannot type into the wrong window.
    """
    u = ctypes.windll.user32
    wins = obs_dialogs(pid)
    if not wins:
        raise RuntimeError("no dialog to type into")
    dlg = wins[0]
    edits = []

    def each(hwnd, _):
        buf = ctypes.create_unicode_buffer(64)
        u.GetClassNameW(hwnd, buf, 64)
        if buf.value == "Edit" and u.IsWindowVisible(hwnd):
            edits.append(hwnd)
        return True

    proto = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    u.EnumChildWindows(dlg, proto(each), 0)
    if not edits:
        raise RuntimeError("no filename field in the dialog")
    res = ctypes.c_ulong()
    u.SendMessageTimeoutW(edits[0], 0x000C, 0, ctypes.c_wchar_p(text),   # WM_SETTEXT
                          0x0002, 5000, ctypes.byref(res))
    time.sleep(0.4)
    u.PostMessageW(dlg, 0x0111, 1, 0)                                    # WM_COMMAND IDOK


def close_dialogs(pid, timeout_s=10):
    """Posts WM_CLOSE to OBS's dialogs. Without this the probe would need
    somebody to press Escape, which is the very situation it exists to prove is
    gone. Returns True once none are left."""
    for hwnd in obs_dialogs(pid):
        ctypes.windll.user32.PostMessageW(hwnd, 0x0010, 0, 0)   # WM_CLOSE
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        if not obs_dialogs(pid):
            return True
        time.sleep(0.3)
    return False


def make_fixture(p):
    """A show on disk with an autosave that is newer AND different, so the
    answer to the question can be told apart by what got loaded. Both names are
    written explicitly: a new show's name is empty, and an empty string is not
    something a check can tell apart from a field that never arrived."""
    tmp = tempfile.mkdtemp(prefix="spectra-dialog-smoke-")
    show = os.path.join(tmp, "fixture.spectra")
    body, _ = p.cmd({"cmd": "save_show", "path": show})
    if not body.get("ok"):
        raise RuntimeError(f"could not write the fixture: {body}")
    with open(show, encoding="utf-8") as f:
        doc = json.load(f)
    doc["name"] = SAVED_NAME
    with open(show, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=2)
    restore_autosave(show)
    return tmp, show, SAVED_NAME


def restore_autosave(show):
    """open_show does not consume the autosave, but saving does; rewrite it so
    each of the two answers is measured against the same fixture."""
    with open(show, encoding="utf-8") as f:
        doc = json.load(f)
    doc["name"] = AUTOSAVE_NAME
    with open(show + ".autosave", "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=2)
    os.utime(show + ".autosave", (time.time() + 5, time.time() + 5))


def main():
    pid = obs_pid()
    p = Panel()
    tmp, show, saved_name = make_fixture(p)
    print(f"fixture: {show} (saved name {saved_name!r}, autosave name {AUTOSAVE_NAME!r})")

    try:
        # 1. The refusal itself, and above all how fast it comes back.
        body, ms = p.cmd({"cmd": "open_show", "path": show, "force": True}, timeout_ms=150000)
        check("1 open_show refuses instead of opening a dialog", body.get("error"),
              "autosave_newer")
        check("1 the refusal hands back the path it resolved",
              (body.get("data") or {}).get("path"), show)
        check_fast("1 and it answers at once", ms)

        # 2. Answered `no`: the file that was named, not the interrupted edit.
        body, ms = p.cmd({"cmd": "open_show", "path": show, "force": True,
                          "from_autosave": False})
        check("2 from_autosave false is accepted", body.get("ok"), True)
        check("2 and loads the saved show", p.snap().get("name"), saved_name)
        check_fast("2 with no dialog in the way", ms)

        # 3. Answered `yes`: the autosave, told apart by its name.
        restore_autosave(show)
        body, ms = p.cmd({"cmd": "open_show", "path": show, "force": True,
                          "from_autosave": True})
        check("3 from_autosave true is accepted", body.get("ok"), True)
        check("3 and loads the autosave", p.snap().get("name"), AUTOSAVE_NAME)

        # 4. A plain save on a show with no path: answered, not turned into a
        #    Save As dialog behind the caller's back.
        p.cmd({"cmd": "new_show", "force": True})
        check("4 the session has no path now", p.snap().get("path"), None)
        body, ms = p.cmd({"cmd": "save_show"}, timeout_ms=150000)
        check("4 save_show says what it needs", body.get("error"), "need_path")
        check_fast("4 at once, with no dialog", ms)

        # 5-6. The panel is the one that asks. Clicking Save now must put a real
        #      Save As dialog up -- that is the panel catching need_path -- and
        #      with it up, a second dialog command must be refused rather than
        #      stacking a modal on top of it.
        second = Panel(timeout=60)
        p.ev("""(() => {
          const b = [...document.querySelectorAll('.file-group button')]
            .find(x => x.textContent.trim() === 'Save');
          if (!b) return 'no Save button';
          b.click();
          return 'clicked';
        })()""")
        check("5 the panel put a dialog up after need_path", wait_for_dialog(pid), True)
        body, ms = second.cmd({"cmd": "pick_file", "filters": ""}, timeout_ms=20000)
        check("6 a second dialog command is refused", body.get("error"), "dialog_busy")
        check_fast("6 and refused at once", ms)
        check("6 the dialog was closed again", close_dialogs(pid), True)
        second.ws.close()

        # 7-8. The whole chain, driven the way a person drives it: Open ->
        #      native picker -> the host finds a newer autosave -> the panel
        #      asks -> the answer goes back. Nothing here is stubbed, which is
        #      what the earlier checks cannot say about the panel's half.
        restore_autosave(show)
        p.ev("""(() => {
          const b = [...document.querySelectorAll('.file-group button')]
            .find(x => x.textContent.trim() === 'Open');
          if (!b) throw new Error('no Open button');
          b.click();
        })()""")
        check("7 Open put the native picker up", wait_for_dialog(pid), True)
        type_into_dialog(pid, show)
        # By condition, not by clock: the first version of this read the DOM two
        # seconds in, found nothing, and reported a failure the product did not
        # have -- the modal arrived a moment later.
        labels = wait_for(lambda: p.ev(
            """[...document.querySelectorAll('.modal .modal-buttons button')]
                 .map(b => b.textContent.trim())"""), timeout_s=20)
        check("7 the panel asks, with its own two answers plus Cancel", labels,
              ["Restore autosave", "Open the saved show", "Cancel"])

        p.ev("""(() => {
          const b = [...document.querySelectorAll('.modal .modal-buttons button')]
            .find(x => x.textContent.trim() === 'Restore autosave');
          if (!b) throw new Error('no Restore button');
          b.click();
        })()""")
        time.sleep(2.0)
        check("8 answering it loads the autosave", p.snap().get("name"), AUTOSAVE_NAME)
        check("8 and no dialog was left behind", obs_dialogs(pid), [])

    finally:
        # A dialog left up would wedge OBS for whoever comes next, and a probe
        # that fails halfway is exactly when one is left up.
        if obs_dialogs(pid):
            print(f"closing {len(obs_dialogs(pid))} dialog(s) left on screen")
            close_dialogs(pid)
        p.cmd({"cmd": "new_show", "force": True})
        shutil.rmtree(tmp, ignore_errors=True)
        print(f"fixture removed: {tmp}")

    print()
    print(f"{'FAILED: ' + ', '.join(fails) if fails else 'all checks passed'}")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
