# SPDX-License-Identifier: GPL-3.0
# Offline probe: the focus ring exists, the custom dropdown is operable from the
# keyboard without leaking keys to the global handler, and no native <select>
# is left anywhere in the panel.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# key + code, because the component reads e.key and the global handler reads
# e.code. Omitting code would make the "no playhead move" check pass for the
# wrong reason.
KEY_CODE = {
    "ArrowDown": "ArrowDown", "ArrowUp": "ArrowUp",
    "Enter": "Enter", "Home": "Home", "End": "End",
}

# The Continue dropdown, found by its label rather than by ordinal position:
# which dropdown comes first inside .insp-fields depends on the cue type and on
# whether the fades have a duration.
DD = ("[...document.querySelectorAll('.inspector label')]"
      ".find(l => l.textContent.startsWith('Continue'))?.querySelector('.dd-btn')")


def press(ws, key):
    """Focus the Continue dropdown and dispatch a real bubbling keydown.

    Returns 'ok' only if the element actually took focus: a collapsed <details>
    keeps its children in the DOM, where focus() is a no-op but dispatchEvent
    still works, so without this check the whole probe passes on a hidden
    control.
    """
    code = KEY_CODE[key]
    return ev(ws, f"""(() => {{
      const el = {DD};
      if (!el) return 'no element';
      el.focus();
      if (document.activeElement !== el) return 'not focusable';
      el.dispatchEvent(new KeyboardEvent('keydown', {{
        key: {key!r}, code: {code!r}, bubbles: true, cancelable: true }}));
      return 'ok';
    }})()""")


def main():
    server = subprocess.Popen(
        [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--lang=en-US",
        "--no-first-run", "--no-default-browser-check",
        URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        # Chrome is launched with the URL, so the first load beats
        # setCacheDisabled and a stale strings.json fails in confusing ways.
        ev(ws, "window.__stale = true")
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(100):   # the old document still has rows: wait for the new one
            if ev(ws, "window.__stale !== true") is True:
                break
            time.sleep(0.05)
        time.sleep(1.5)
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"

        # 1. The global focus rule is live. Asserting merely "an outline exists"
        #    proves nothing: Chrome draws its own :focus-visible ring by
        #    default, so that check passes with or without our stylesheet
        #    (verified against the pre-change code). The exact width and colour
        #    of our rule are what distinguish it.
        outline = ev(ws, """(() => {
          const b = document.querySelector('.transport button');
          b.focus();
          const s = getComputedStyle(b);
          return s.outlineWidth + ' ' + s.outlineColor;
        })()""")
        assert outline == "2px rgb(122, 167, 255)", f"not our focus ring: {outline!r}"

        # 2. Not a single native <select> is left in the panel.
        n = ev(ws, "document.querySelectorAll('select').length")
        assert n == 0, f"{n} native selects in the main view"

        # 3. Select a cue and unfold Behavior: the section starts collapsed and
        #    <details> keeps its children in the DOM, where they are findable
        #    but not focusable.
        ev(ws, "document.querySelector('tr.cue').click(); true")
        time.sleep(0.6)
        opened = ev(ws, """(() => {
          const s = [...document.querySelectorAll('.inspector summary')]
            .find(x => x.textContent.trim() === 'Behavior');
          if (!s) return 'no section';
          if (!s.parentElement.open) s.click();
          return s.parentElement.open ? 'open' : 'still closed';
        })()""")
        assert opened == "open", f"Behavior section: {opened}"
        time.sleep(0.4)

        # 4. The inspector's dropdowns announce themselves.
        aria = ev(ws, f"""(() => {{
          const b = {DD};
          return b ? b.getAttribute('aria-haspopup') + '/' + b.getAttribute('aria-expanded') : 'none';
        }})()""")
        assert aria == "listbox/false", f"dropdown not announced: {aria}"

        # 5. ArrowDown opens the list from the keyboard, on a genuinely focused
        #    control.
        assert press(ws, "ArrowDown") == "ok", "the Continue dropdown never took focus"
        time.sleep(0.4)
        state = ev(ws, f"""(() => {{
          const b = {DD};
          return b.getAttribute('aria-expanded') + '/' + document.querySelectorAll('.dd-item').length;
        }})()""")
        assert state.startswith("true/") and not state.endswith("/0"), \
            f"ArrowDown did not open the list: {state}"

        # 6. The key never reaches the global handler. This is the whole point
        #    of stopPropagation: without it the playhead walks the list with
        #    the user.
        before = ev(ws, "(document.querySelector('tr.cue.playhead')||{}).dataset?.cueId || ''")
        assert press(ws, "ArrowDown") == "ok", "lost focus between key presses"
        time.sleep(0.4)
        after = ev(ws, "(document.querySelector('tr.cue.playhead')||{}).dataset?.cueId || ''")
        assert before == after, f"the playhead moved on an arrow key: {before} -> {after}"

        # 7. The active option walked with the arrows. The fixture cue carries
        #    next_action "do_nothing", which is index 0, so opening lands on 0
        #    and one more ArrowDown must reach 1.
        idx = ev(ws, """(() => {
          const items = [...document.querySelectorAll('.dd-item')];
          return items.findIndex(i => i.classList.contains('kbd'));
        })()""")
        assert idx > 0, f"the keyboard-active option did not move: {idx}"

        # 8. aria-activedescendant names that option.
        named = ev(ws, f"""(() => {{
          const id = {DD}.getAttribute('aria-activedescendant');
          const el = id ? document.getElementById(id) : null;
          return !!el && el.classList.contains('kbd');
        }})()""")
        assert named, "aria-activedescendant does not name the active option"

        # 9. Enter commits: the list closes and an edit_cue goes out. The value
        #    is index 1, different from the cue's current do_nothing, so the
        #    component's "same value, no command" guard does not swallow it.
        ev(ws, "window.__posts = []; true")
        ev(ws, """(() => {
          const f = window.fetch;
          window.fetch = (u, o) => { if (o && o.body) window.__posts.push(o.body); return f(u, o); };
          return true;
        })()""")
        assert press(ws, "Enter") == "ok", "lost focus before committing"
        time.sleep(0.8)
        closed = ev(ws, "document.querySelectorAll('.dd-item').length === 0")
        assert closed, "Enter did not close the list"
        posts = ev(ws, "window.__posts.join('|')")
        assert "trigger_after_postwait" in posts, f"Enter committed nothing: {posts}"

        # 10. The settings dialog (feedback rows) is free of native selects too.
        assert ev(ws, "!!document.querySelector('.net-btn') && "
                      "(document.querySelector('.net-btn').click(), true)"), "no Settings button"
        time.sleep(0.8)
        n = ev(ws, "document.querySelectorAll('select').length")
        assert n == 0, f"{n} native selects in the settings dialog"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
