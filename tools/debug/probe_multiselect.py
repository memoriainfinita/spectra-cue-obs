# SPDX-License-Identifier: GPL-3.0
# Offline probe of multi-selection in the panel, against the dev_server fake.
#
# What this measures: the three mouse gestures, Ctrl+A, the row highlight as an
# exact computed colour, that Delete sends remove_cues and colour sends
# color_cue with cue_ids, that a playhead_moved caused by an advance collapses
# the set while one caused by a select leaves it alone, and that the set is
# reconciled against every id in the list and not only the visible ones.
#
# What it does NOT measure: the plural commands themselves (host tests own
# those; dev_server only imitates them), undo grouping, and anything about two
# real panels sharing a bridge. The cause rule is checked here by injecting the
# event; that a click in one panel really leaves the other's selection alone is
# the live smoke.
#
# It starts its own dev_server: a probe that expects one already running reports
# everything false, which reads exactly like a regression (s85).
#
# 18 of its 19 assertions fall against the pre-phase-2 code. The one that does
# not -- "the two rows measured are one odd and one even" -- is a guard on this
# file's own choice of fixture rows, not a claim about the panel, and passing in
# both trees is what it is supposed to do: it exists so that the colour check
# below cannot quietly measure a single parity, which is how the zebra defect
# reached a live smoke in the first place.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# --row is #23272f. The selected row mixes it 88% with white, the playhead 84%,
# so the two read apart. Asserting the exact value, not "some background": a
# missing rule leaves the row at --row and "has a background" would still pass.
# Chrome serialises a color-mix as color(srgb ...), not rgb(); those three
# numbers are #23272f mixed 88% with white (0.240784 * 255 = 61.4, and so on).
SELECTED_BG = "color(srgb 0.240784 0.254588 0.282196)"
PLAYHEAD_BG = "color(srgb 0.275294 0.288471 0.314824)"
ACCENT = "rgb(216, 165, 49)"

# Helpers installed in the page. Everything reads the DOM, which is the only
# thing that is on screen.
HELPERS = """
window.__ms = {
  ids: () => [...document.querySelectorAll('tr.cue')].map(r => r.dataset.cueId),
  sel: () => [...document.querySelectorAll('tr.cue.selected')].map(r => r.dataset.cueId),
  row: (id) => document.querySelector('tr.cue[data-cue-id="' + id + '"]'),
  click: (id, mods) => {
    const r = window.__ms.row(id);
    if (!r) return 'no row ' + id;
    r.dispatchEvent(new MouseEvent('click', Object.assign({bubbles: true}, mods || {})));
    return true;
  },
  key: (code, mods) => {
    document.dispatchEvent(new KeyboardEvent('keydown', Object.assign(
      {code, key: code === 'KeyA' ? 'a' : code, bubbles: true}, mods || {})));
    return true;
  },
  post: (cmd) => fetch('/api/cmd', {method: 'POST',
    headers: {'content-type': 'application/json',
              'x-spectra-token': window.SPECTRA_TOKEN || ''},
    body: JSON.stringify(cmd)}).then(r => r.json()),
  lastpost: () => fetch('/api/lastpost').then(r => r.json()),
  snapshot: () => fetch('/api/snapshot').then(r => r.json()),
};
true
"""


def sel(ws):
    """The selected ids as the DOM shows them. Never bare: with no product at
    all this must list FAILs rather than die on a TypeError (s84)."""
    return ev(ws, "(window.__ms ? window.__ms.sel() : [])") or []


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
    fails = []

    def check(name, got, want):
        ok = got == want
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})")
        if not ok:
            fails.append(name)

    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        # Chrome is launched with the URL, so the first load beats
        # setCacheDisabled and stale files fail in confusing ways.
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
        ev(ws, HELPERS)

        # 1. A plain click leaves exactly one cue in the set.
        ev(ws, "window.__ms.click('c2')")
        time.sleep(0.4)
        check("1 a click selects one row", sel(ws), ["c2"])

        # 2. Ctrl+click adds, and both are the expected ids.
        ev(ws, "window.__ms.click('i1', {ctrlKey: true})")
        time.sleep(0.4)
        check("2 ctrl-click adds the second row", sel(ws), ["c2", "i1"])

        # 3. Ctrl+click on a selected row removes it.
        ev(ws, "window.__ms.click('i1', {ctrlKey: true})")
        time.sleep(0.4)
        check("3 ctrl-click removes it again", sel(ws), ["c2"])

        # 4. And it never empties the set: the anchor is what the inspector,
        # the waveform and the warp editor read.
        ev(ws, "window.__ms.click('c2', {ctrlKey: true})")
        time.sleep(0.4)
        check("4 ctrl-click never empties the set", sel(ws), ["c2"])

        # 5. Shift+click takes the range in visible order, anchor included.
        ev(ws, "window.__ms.click('c1')")
        time.sleep(0.4)
        ev(ws, "window.__ms.click('g1', {shiftKey: true})")
        time.sleep(0.4)
        check("5 shift-click takes the range", sel(ws), ["c1", "c2", "g1"])

        # 6. The highlight is the exact mix, and the playhead keeps its accent
        # outline so the two states read apart. c2 is selected and is not the
        # anchor, so it carries the selection colour and nothing else.
        # Both parities, on purpose: the zebra rule carries an :nth-child(),
        # which makes it more specific than the state rules, and with it in the
        # way the lift showed on every other row only. Measuring one row passes
        # over that -- it is how the defect reached a live smoke.
        parity = ev(ws, "['c2','g1'].map(id => [...window.__ms.row(id).parentNode.children]"
                        ".indexOf(window.__ms.row(id)) % 2)")
        check("6 the two rows measured are one odd and one even",
              sorted(parity or []), [0, 1])
        bgs = ev(ws, "['c2','g1'].map(id => getComputedStyle(window.__ms.row(id))"
                     ".backgroundColor)")
        check("6 both selected rows wear the exact mix", bgs, [SELECTED_BG, SELECTED_BG])
        shadow = ev(ws, "getComputedStyle(window.__ms.row('c1').querySelector('td'))"
                        ".boxShadow || ''")
        check("6 the playhead keeps its accent outline", ACCENT in (shadow or ""), True)
        # And the playhead's own lift survives the zebra on an odd row.
        ev(ws, "window.__ms.click('g1')")
        time.sleep(0.5)
        check("6 the playhead lift survives on an odd row",
              ev(ws, "getComputedStyle(window.__ms.row('g1')).backgroundColor"),
              PLAYHEAD_BG)

        # 7. Ctrl+A marks every cue of the active list.
        ev(ws, "window.__ms.key('KeyA', {ctrlKey: true})")
        time.sleep(0.4)
        check("7 ctrl-A marks the whole visible list",
              sel(ws), ev(ws, "window.__ms.ids()") or [])

        # 8. Delete with two marked sends remove_cues with both ids. Read from
        # the server, not the UI: the UI would agree with itself.
        ev(ws, "window.__ms.click('c2')")
        time.sleep(0.3)
        ev(ws, "window.__ms.click('i1', {ctrlKey: true})")
        time.sleep(0.3)
        ev(ws, "window.__ms.key('Delete')")
        time.sleep(0.8)
        last = ev(ws, "window.__ms.lastpost()") or {}
        check("8 Delete sends remove_cues", last.get("cmd"), "remove_cues")
        check("8 with both ids", last.get("cue_ids"), ["c2", "i1"])
        check("8 and both rows are gone",
              [i for i in (ev(ws, "window.__ms.ids()") or []) if i in ("c2", "i1")], [])

        # 9. Colouring with two marked sends cue_ids, and both rows are painted.
        ev(ws, "window.__ms.click('f1')")
        time.sleep(0.3)
        ev(ws, "window.__ms.click('o1', {ctrlKey: true})")
        time.sleep(0.5)
        ev(ws, "document.querySelectorAll('.color-swatch')[1].click(); true")
        time.sleep(0.9)
        last = ev(ws, "window.__ms.lastpost()") or {}
        check("9 colour sends color_cue with a list", last.get("cue_ids"), ["f1", "o1"])
        painted = ev(ws, "['f1','o1'].map(id => (window.__ms.row(id) || {})"
                         ".getAttribute && (window.__ms.row(id).getAttribute('style')||'')"
                         ".includes('--cue-bg: #9d3f4e'))")
        check("9 and both rows wear the colour", painted, [True, True])

        # 10. An advance collapses the set to the new playhead.
        ev(ws, "window.__ms.click('f1')")
        time.sleep(0.3)
        ev(ws, "window.__ms.click('o1', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__ms.post({cmd: '_emit_event', event: "
                "{type: 'playhead_moved', list_id: 'L', cue_id: 'g1a', cause: 'advance'}})")
        time.sleep(0.8)
        # Asserting the cue it collapsed TO, not merely that the old members
        # left: an empty expectation is also what a panel with no selection at
        # all answers, so it would pass against code that has none of this.
        check("10 an advance collapses the set to the new playhead", sel(ws), ["g1a"])

        ev(ws, "window.__ms.click('f1')")
        time.sleep(0.3)
        ev(ws, "window.__ms.click('o1', {ctrlKey: true})")
        time.sleep(0.4)

        # 11. A select does not: this is the whole reason the cause field
        # exists, and the only way to check the two-panel case offline.
        ev(ws, "window.__ms.post({cmd: '_emit_event', event: "
                "{type: 'playhead_moved', list_id: 'L', cue_id: 'g1a', cause: 'select'}})")
        time.sleep(0.8)
        check("11 a select leaves the set alone", sel(ws), ["f1", "o1"])

        # 12. A cue deleted from elsewhere leaves the set on the next resync.
        # remove_cues, not remove_cue: the fake only implements the plural one,
        # and the singular would silently do nothing and pass the check for the
        # wrong reason.
        ev(ws, "window.__ms.post({cmd: 'remove_cues', cue_ids: ['o1']})")
        time.sleep(0.3)
        ev(ws, "window.__ms.post({cmd: '_emit_event', event: {type: 'show_edited'}})")
        time.sleep(1.0)
        check("12 a cue deleted elsewhere leaves the set", sel(ws), ["f1"])

        # 13. Two children marked, their group folded, a resync, and unfolded
        # again: still marked. Measures that the reconciliation walks every id
        # and not the visible ones, which would evaporate the set on the fold
        # without saying anything.
        ev(ws, "window.__ms.click('g1a')")
        time.sleep(0.3)
        ev(ws, "window.__ms.click('g1b', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__ms.row('g1').querySelector('.group-toggle').click(); true")
        time.sleep(0.5)
        ev(ws, "window.__ms.post({cmd: '_emit_event', event: {type: 'show_edited'}})")
        time.sleep(1.0)
        ev(ws, "window.__ms.row('g1').querySelector('.group-toggle').click(); true")
        time.sleep(0.6)
        check("13 a folded group does not evaporate the set", sel(ws), ["g1a", "g1b"])

        # 14. The range gesture does not also drag a text selection across the
        # list. Asserting the computed property, not document.getSelection():
        # a synthetic click never creates one, so that reading would be empty
        # with and without the rule and would pass over the defect.
        check("14 rows do not take a text selection",
              ev(ws, "getComputedStyle(window.__ms.row('g1a')).userSelect"), "none")
        # And a cell being edited still does: the rule must not reach inside.
        ev(ws, "window.__ms.row('g1a').querySelector('td.editable')"
                ".dispatchEvent(new MouseEvent('dblclick', {bubbles: true})); true")
        time.sleep(0.5)
        check("14 but an editing cell still does",
              ev(ws, "(() => { const i = document.querySelector('tr.cue input.cell-edit');"
                     "  return i ? getComputedStyle(i).userSelect : 'no input'; })()"), "text")

    finally:
        for p in (chrome, server):
            try:
                p.terminate()
            except Exception:
                pass
    print("\nPASS" if not fails else "\nFAILED: " + ", ".join(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
