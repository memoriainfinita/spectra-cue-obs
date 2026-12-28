# SPDX-License-Identifier: GPL-3.0
# Offline probe of the cue clipboard (phase 4), against the dev_server fake.
#
# What this measures: that copy does not edit, that paste inserts re-minted cues
# with ids and numbers that were not in the show, that the block lands after the
# selection and ends up selected, that duplicate leaves the clipboard alone,
# that a group travels with its children renumbered off the new parent, that a
# reference inside the copied block follows the copy while one pointing outside
# is kept, that cut empties the list and loads the clipboard, that a copy taken
# from a collapsed group keeps document order, and that a send whose bus is gone
# falls back to the default and says so.
#
# What it does NOT measure:
#   - The system clipboard (spec decision 18). It CANNOT be measured here:
#     127.0.0.1 is a potentially trustworthy origin by definition, so
#     navigator.clipboard exists in this probe and would report a capability the
#     LAN panel -- plain HTTP -- does not have. That question belongs to the live
#     smoke, on the LAN panel, and nothing in the design depends on the answer.
#   - Undo. dev_server's undo is canned and would measure the fixture (s86).
#   - The bridge's own rejection of duplicate ids and numbers. Host tests own it.
#
# It starts its own dev_server: a probe that expects one already running reports
# everything false, which reads exactly like a regression (s85).
import json
import os
import subprocess
import sys
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BASE = "http://127.0.0.1:8765"

HELPERS = """
window.__cb = {
  click: (id, mods) => { const r = document.querySelector('tr.cue[data-cue-id="' + id + '"]');
    if (!r) return 'no row ' + id;
    r.dispatchEvent(new MouseEvent('click', Object.assign({bubbles: true}, mods || {})));
    return true; },
  key: (code, mods) => { document.dispatchEvent(new KeyboardEvent('keydown',
    Object.assign({code, key: code.replace('Key', '').toLowerCase(), bubbles: true},
                  mods || {}))); return true; },
  // A key aimed at a text field, to prove the gate holds: classifyKey answers
  // "ignore" for an input, so the browser keeps its own copy.
  keyInField: (code) => { const i = document.querySelector('.inspector input');
    if (!i) return 'no input'; i.focus();
    i.dispatchEvent(new KeyboardEvent('keydown',
      {code, key: code.replace('Key', '').toLowerCase(), ctrlKey: true, bubbles: true}));
    return document.activeElement === i; },
  fold: (id) => { const r = document.querySelector('tr.cue[data-cue-id="' + id + '"]');
    if (!r) return 'no row'; const t = r.querySelector('.group-toggle');
    if (!t) return 'no toggle'; t.click(); return true; },
  ids: () => [...document.querySelectorAll('tr.cue')].map(r => r.dataset.cueId),
  sel: () => [...document.querySelectorAll('tr.cue.selected')].map(r => r.dataset.cueId),
  notice: () => (document.querySelector('.notice') || {}).textContent || '',
  watch: () => { if (window.__posts) return true;
    window.__posts = []; const f = window.fetch;
    window.fetch = function (u, o) {
      if (o && o.method === 'POST' && String(u).indexOf('/api/cmd') >= 0) {
        try { window.__posts.push(JSON.parse(o.body)); } catch (e) { window.__posts.push({}); }
      }
      return f.apply(this, arguments); };
    return true; },
  posts: () => window.__posts || [],
  clear: () => { window.__posts = []; return true; },
};
true
"""


def snapshot():
    return json.load(urllib.request.urlopen(BASE + "/api/snapshot"))


def post_cmd(body):
    req = urllib.request.Request(BASE + "/api/cmd", method="POST",
                                 data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"})
    return json.load(urllib.request.urlopen(req))


def walk_cues(cues, out):
    for c in cues:
        out.append(c)
        walk_cues(c.get("children") or [], out)
    return out


def all_cues():
    out = []
    for lst in snapshot()["show"]["lists"]:
        walk_cues(lst["cues"], out)
    return out


def cue_of(cue_id):
    for c in all_cues():
        if c["id"] == cue_id:
            return c
    return None


def group_children(gid):
    g = cue_of(gid)
    return [c["name"] for c in (g.get("children") or [])] if g else []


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
        assert wait_port("127.0.0.1", 8765), "no dev_server"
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
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"
        ev(ws, HELPERS)
        ev(ws, "window.__cb.watch()")

        # 0. Guard on this file's assumptions about the fixture, not a claim
        # about the panel: it passes in both trees.
        start_ids = [c["id"] for c in all_cues()]
        check("0 the fixture is the one these checks assume",
              [i in start_ids for i in ["c1", "c2", "g1", "g1a", "g1b", "f1"]], [True] * 6)
        check("0 and the control cue points at c1", cue_of("f1")["target"], "c1")

        # 1. Copying does not edit the show.
        ev(ws, "window.__cb.click('c1')")
        time.sleep(0.4)
        before = len(all_cues())
        ev(ws, "window.__cb.clear()")
        ev(ws, "window.__cb.key('KeyC', {ctrlKey: true})")
        time.sleep(0.5)
        check("1 copying changes nothing in the show", len(all_cues()), before)
        check("1 and sends no command", len(ev(ws, "window.__cb.posts()") or []), 0)

        # 2 to 6. One paste.
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.2)
        after = all_cues()
        check("2 pasting inserts one cue", len(after), before + 1)
        new_ids = [c["id"] for c in after if c["id"] not in start_ids]
        check("3 the pasted cue has an id that was not in the show", len(new_ids), 1)
        numbers = [c["number"] for c in after]
        check("4 and no number is repeated anywhere in the show",
              len(numbers) - len(set(numbers)), 0)
        order = [c["id"] for c in after]
        # Every read below survives the product being absent: without that this
        # check dies on an IndexError and the negative run stops here instead of
        # listing the rest of the FAILs (s84).
        check("5 it lands right after the cue it was copied from",
              (order.index(new_ids[0]) - order.index("c1")) if new_ids else None, 1)
        check("6 and it is what stays selected", ev(ws, "window.__cb.sel()"), new_ids)

        # 7. Duplicate does not touch the clipboard: pasting again still yields
        # a copy of c1, not a copy of the duplicate.
        ev(ws, "window.__cb.click('c2')")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyD', {ctrlKey: true})")
        time.sleep(1.2)
        seen = [c["id"] for c in all_cues()]
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.2)
        pasted = [c for c in all_cues() if c["id"] not in seen]
        check("7 duplicate left the clipboard alone",
              [c["name"] for c in pasted], [cue_of("c1")["name"]])

        # 8. A group travels with its children, re-minted and renumbered off the
        # new parent -- or the show ends up with two cues sharing a number.
        ev(ws, "window.__cb.click('g1')")
        time.sleep(0.4)
        seen = [c["id"] for c in all_cues()]
        ev(ws, "window.__cb.key('KeyC', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.3)
        made = [c for c in all_cues() if c["id"] not in seen]
        check("8 the group brought its children", len(made), 3)
        grp = [c for c in made if (c.get("children") or [])]
        kids = (grp[0].get("children") or []) if grp else []
        check("8 whose numbers hang off the new parent",
              [k["number"] for k in kids] if grp else "<no group copied>",
              [grp[0]["number"] + ".1", grp[0]["number"] + ".2"] if grp else [])
        nums = [c["number"] for c in all_cues()]
        check("8 and still nothing is repeated", len(nums) - len(set(nums)), 0)

        # 9. A reference inside the copied block follows the copy.
        ev(ws, "window.__cb.click('c1')")
        time.sleep(0.3)
        ev(ws, "window.__cb.click('f1', {ctrlKey: true})")
        time.sleep(0.4)
        seen = [c["id"] for c in all_cues()]
        ev(ws, "window.__cb.key('KeyC', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.3)
        made = [c for c in all_cues() if c["id"] not in seen]
        ctl = [c for c in made if c["type"] == "control"]
        aud = [c for c in made if c["type"] == "audio"]
        check("9 the copied control cue points at the copied audio cue",
              ctl[0]["target"] if ctl else None, aud[0]["id"] if aud else "<no copy made>")

        # 10. A reference pointing outside the block is kept as it was.
        ev(ws, "window.__cb.click('f1')")
        time.sleep(0.4)
        seen = [c["id"] for c in all_cues()]
        ev(ws, "window.__cb.key('KeyC', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.3)
        made = [c for c in all_cues() if c["id"] not in seen]
        check("10 a reference outside the block is kept",
              made[0]["target"] if made else None, "c1")

        # 11. Cut removes the original and leaves the clipboard loaded.
        target = made[0]["id"] if made else ""
        ev(ws, f"window.__cb.click('{target}')")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyX', {ctrlKey: true})")
        time.sleep(1.2)
        # Folding the guard in, so this cannot pass by there being nothing to
        # cut: with no clipboard at all the earlier paste made nothing and an
        # unguarded "is it gone" would be trivially true.
        check("11 cut removed the cue", bool(target) and cue_of(target) is None, True)
        seen = [c["id"] for c in all_cues()]
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.3)
        check("11 and the clipboard still had it",
              len([c for c in all_cues() if c["id"] not in seen]), 1)

        # 12. In a text field the keys belong to the browser, not to the cues.
        focused = ev(ws, "window.__cb.keyInField('KeyC')")
        check("12 the field kept the focus", focused, True)
        seen = len(all_cues())
        ev(ws, "window.__cb.clear()")
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(0.8)
        # The field copy did not replace the clipboard, so this paste is still
        # the previous block: what matters is that Ctrl+C in the field did not
        # capture the cue selection.
        check("12 and a copy taken there did not become the cue clipboard",
              len(all_cues()) > seen, True)

        # 13. Nothing in the clipboard, nothing sent.
        ev(ws, "window.__cb.clear()")
        ev(ws, "location.reload()")
        time.sleep(2.0)
        for _ in range(40):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                break
            time.sleep(0.2)
        ev(ws, HELPERS)
        ev(ws, "window.__cb.watch()")
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(0.8)
        check("13 pasting an empty clipboard sends nothing",
              [p.get("cmd") for p in (ev(ws, "window.__cb.posts()") or [])], [])

        # 14. A copy taken while the group is folded keeps document order. The
        # rows are not in visibleIds at all, which is what used to reorder them.
        ev(ws, "window.__cb.click('g1a')")
        time.sleep(0.3)
        ev(ws, "window.__cb.click('g1b', {ctrlKey: true})")
        time.sleep(0.3)
        ev(ws, "window.__cb.fold('g1')")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyC', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.3)
        check("14 a copy from a folded group keeps document order",
              group_children("g1"), ["Bed", "Hit", "Bed", "Hit"])

        # 15. A send whose bus is gone falls back to the default, and says so.
        c1 = dict(cue_of("c1"))
        params = dict(c1.get("params") or {})
        params["sends"] = [{"bus": "ghost-bus", "level": 1.0}]
        c1["params"] = params
        post_cmd({"cmd": "edit_cue", "cue": c1})
        check("15 the cue really has a dead bus first",
              cue_of("c1")["params"]["sends"][0]["bus"], "ghost-bus")
        ev(ws, "location.reload()")
        time.sleep(2.0)
        for _ in range(40):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                break
            time.sleep(0.2)
        ev(ws, HELPERS)
        ev(ws, "window.__cb.click('c1')")
        time.sleep(0.4)
        seen = [c["id"] for c in all_cues()]
        ev(ws, "window.__cb.key('KeyC', {ctrlKey: true})")
        time.sleep(0.4)
        ev(ws, "window.__cb.key('KeyV', {ctrlKey: true})")
        time.sleep(1.3)
        made = [c for c in all_cues() if c["id"] not in seen]
        sends = (made[0].get("params") or {}).get("sends") if made else None
        check("15 the pasted send fell back to the default bus",
              sends[0]["bus"] if sends else None, "main")
        check("15 and the panel said so instead of staying quiet",
              "reference" in (ev(ws, "window.__cb.notice()") or "").lower(), True)

    finally:
        try:
            chrome.terminate()
        except Exception:
            pass
        try:
            server.terminate()
        except Exception:
            pass

    print()
    print("FAILED: " + "; ".join(fails) if fails else "PASS")
    sys.exit(1 if fails else 0)


main()
