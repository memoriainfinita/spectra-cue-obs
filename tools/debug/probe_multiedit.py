# SPDX-License-Identifier: GPL-3.0
# Offline probe of the multi-cue inspector (phase 3), against the dev_server fake.
#
# What this measures: that the header names the set, that a field shared by the
# whole set shows its value while a field they disagree on shows the mixed
# marker and refuses to commit until it is touched, that one field edit leaves
# as a single edit_cues carrying every selected id, that a type parameter goes
# out as params_patch so each cue keeps the params it does not share, that a
# set of mixed types offers exactly the keys its types declare the same way,
# that types agreeing on nothing have no type section at all, and that the cue
# number still edits the anchor alone.
#
# What it does NOT measure:
#   - Undo grouping. dev_server's undo is canned (it answers a label and leaves
#     the snapshot alone), so an undo check here would measure the fixture and
#     not the product -- the s86 trap. The one-undo-per-plural-edit claim is
#     owned by the host test "edit_cues applies the same patch to every cue".
#   - The bridge's own validation of edit_cues. Host tests own that.
#   - Two real panels sharing a bridge. That is the live smoke.
#
# The fixture has to be prepared before anything is measured: its three audio
# cues share target, volume and armed, so "each cue kept its own value" and
# "the checkbox is indeterminate" would pass against any code at all. Check 0
# asserts the preparation actually took, and the probe stops if it did not.
#
# Note on the fixture, learned the hard way: the descriptor property with key
# "file" edits cue.target, NOT params.file (inspector.js, isTarget). The per-cue
# key this probe watches survive a shared edit is therefore media_in_ms, a real
# params key, and the shared edit is made on rate.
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

# The three audio cues the probe drives. c1 is top level; g1a and g1b hang off
# the group g1, which the fixture leaves expanded.
TRIO = ["c1", "g1a", "g1b"]

HELPERS = """
window.__me = {
  click: (id, mods) => { const r = document.querySelector('tr.cue[data-cue-id="' + id + '"]');
    if (!r) return 'no row ' + id;
    r.dispatchEvent(new MouseEvent('click', Object.assign({bubbles: true}, mods || {})));
    return true; },
  header: () => (document.querySelector('.insp-header') || {}).textContent || '',
  // Open a collapsed inspector section through its own summary click, which is
  // the gesture the panel implements; a control inside a folded <details> is in
  // the DOM but not reachable (s81).
  open: (title) => { const d = [...document.querySelectorAll('.inspector details')]
      .find(x => ((x.querySelector('summary') || {}).textContent || '').trim() === title);
    if (!d) return 'no section ' + title;
    if (!d.open) d.querySelector('summary').click();
    return true; },
  label: (prefix) => [...document.querySelectorAll('.inspector label')]
      .find(x => (x.textContent || '').indexOf(prefix) === 0) || null,
  input: (prefix) => { const l = window.__me.label(prefix); return l ? l.querySelector('input') : null; },
  read: (prefix) => { const i = window.__me.input(prefix);
    return i ? {value: i.value, ph: i.placeholder || '', mixed: i.className.indexOf('mixed') >= 0,
                ind: i.indeterminate === true} : null; },
  type: (prefix, v) => { const i = window.__me.input(prefix);
    if (!i) return 'no field ' + prefix;
    i.focus(); i.value = v; i.blur(); return true; },
  blurOnly: (prefix) => { const i = window.__me.input(prefix);
    if (!i) return 'no field ' + prefix;
    i.focus(); i.blur(); return true; },
  ddLabel: (prefix) => { const l = window.__me.label(prefix);
    if (!l) return null;
    const b = l.querySelector('.dd-label'); return b ? b.textContent : null; },
  ddPick: (prefix, text) => { const l = window.__me.label(prefix);
    if (!l) return 'no label ' + prefix;
    const btn = l.querySelector('.dd-btn'); if (!btn) return 'no dropdown';
    btn.click();
    const opt = [...l.querySelectorAll('.dd-item')].find(x => (x.textContent || '').trim() === text);
    if (!opt) return 'no option ' + text;
    opt.click(); return true; },
  sections: () => [...document.querySelectorAll('.inspector summary')]
      .map(x => (x.textContent || '').trim()),
  // The fields of one section, by its summary text: what a mixed selection
  // offers is the whole point, so the check reads the list and not a count.
  fields: (title) => { const d = [...document.querySelectorAll('.inspector details')]
      .find(x => ((x.querySelector('summary') || {}).textContent || '').trim() === title);
    if (!d) return 'no section ' + title;
    return [...d.querySelectorAll('label')].map(x => (x.childNodes[0] || {}).textContent || ''); },
  typeNotice: () => !!document.querySelector('.insp-type-mixed'),
  // Every POST body this page sends, so a check can count them and read them.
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


def post_cmd(body):
    req = urllib.request.Request(BASE + "/api/cmd", method="POST",
                                 data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"})
    return json.load(urllib.request.urlopen(req))


def snapshot():
    return json.load(urllib.request.urlopen(BASE + "/api/snapshot"))


def find_cue(cues, cue_id):
    for c in cues:
        if c["id"] == cue_id:
            return c
        hit = find_cue(c.get("children") or [], cue_id)
        if hit:
            return hit
    return None


def cue_of(cue_id):
    snap = snapshot()
    for lst in snap["show"]["lists"]:
        hit = find_cue(lst["cues"], cue_id)
        if hit:
            return hit
    return None


def prepare():
    """Differentiate the three audio cues. Without this, checks 10 to 12 would
    assert that three identical values stayed identical, which any code passes.

    Uses edit_cue, the singular command, on purpose: preparing with the very
    feature under test would make the negative check fail in setup instead of
    in the checks that matter."""
    for cue_id, media_in in zip(TRIO, [100, 200, 500]):
        c = dict(cue_of(cue_id))
        params = dict(c.get("params") or {})
        params["media_in_ms"] = media_in
        params["rate"] = 1.0
        c["params"] = params
        post_cmd({"cmd": "edit_cue", "cue": c})
    # A disagreement for the checkbox and one for the dropdown.
    c = dict(cue_of("g1b"))
    c["armed"] = False
    c["next_action"] = "trigger_after_end"
    post_cmd({"cmd": "edit_cue", "cue": c})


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
        prepare()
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
        ev(ws, "window.__me.watch()")

        # 0. The preparation took. This is a guard on this file's own fixture
        # work, not a claim about the panel: it passes in both trees, and it is
        # here so the checks below cannot quietly measure identical values.
        prepared = [cue_of(i)["params"].get("media_in_ms") for i in TRIO]
        check("0 the three cues were given different params", prepared, [100, 200, 500])
        check("0 and one of them was disarmed", cue_of("g1b")["armed"], False)

        # 1. One cue selected: the header still names that cue.
        ev(ws, "window.__me.click('c1')")
        time.sleep(0.5)
        check("1 one cue keeps the single header", ev(ws, "window.__me.header()"),
              "1 · Intro music")

        # 2. Three selected: the header counts them instead of naming one.
        ev(ws, "window.__me.click('g1a', {ctrlKey: true})")
        time.sleep(0.3)
        ev(ws, "window.__me.click('g1b', {ctrlKey: true})")
        time.sleep(0.6)
        check("2 three cues are announced as a set", ev(ws, "window.__me.header()"),
              "3 cues selected")

        # 3. A value the whole set shares is shown, not blanked: the mixed state
        # must not swallow agreement.
        ev(ws, "window.__me.open('Timing')")
        time.sleep(0.3)
        check("3 a shared value is shown plainly",
              ev(ws, "window.__me.read('Post-wait')"),
              {"value": "0s", "ph": "", "mixed": False, "ind": False})

        # 4. A value they disagree on reads as mixed: blank, marked, dashed.
        check("4 a value they disagree on reads mixed",
              ev(ws, "window.__me.read('Pre-wait')"),
              {"value": "", "ph": "—", "mixed": True, "ind": False})

        # 5. Touching nothing writes nothing. Without this guard, tabbing
        # through a mixed field would clear it on every cue in the set.
        ev(ws, "window.__me.clear()")
        ev(ws, "window.__me.blurOnly('Pre-wait')")
        time.sleep(0.6)
        check("5 an untouched mixed field commits nothing",
              len(ev(ws, "window.__me.posts()") or []), 0)

        # 6. One edit leaves as ONE command carrying ALL the selected ids.
        ev(ws, "window.__me.clear()")
        ev(ws, "window.__me.type('Pre-wait', '2s')")
        time.sleep(0.8)
        posts = ev(ws, "window.__me.posts()") or []
        edits = [p for p in posts if p.get("cmd") == "edit_cues"]
        check("6 the edit leaves as one plural command", len(edits), 1)
        check("6 and it carries every selected id",
              sorted(edits[0].get("cue_ids", [])) if edits else [], sorted(TRIO))
        check("6 with the value in the patch",
              edits[0].get("patch") if edits else {}, {"pre_wait_ms": 2000})

        # 7. And the show really changed, on all three.
        check("7 all three cues took the value",
              [cue_of(i)["pre_wait_ms"] for i in TRIO], [2000, 2000, 2000])

        # 8. A cue outside the selection is untouched: the command must not
        # reach past the set. (Undo grouping is a host test; see the header.)
        check("8 a cue outside the set is untouched", cue_of("c2")["pre_wait_ms"], 500)

        # 9. A dropdown they disagree on shows the marker, and picking applies
        # to the whole set.
        ev(ws, "window.__me.open('Behavior')")
        time.sleep(0.4)
        check("9 a mixed dropdown shows the marker",
              ev(ws, "window.__me.ddLabel('Continue')"), "—")
        ev(ws, "window.__me.ddPick('Continue', 'Auto-continue')")
        time.sleep(0.8)
        check("9 and picking one applies it to all three",
              [cue_of(i)["next_action"] for i in TRIO],
              ["trigger_after_postwait"] * 3)

        # 10. A checkbox they disagree on is indeterminate, which is the only
        # honest third state a checkbox has.
        check("10 a mixed checkbox is indeterminate",
              ev(ws, "window.__me.read('Armed')"),
              {"value": "on", "ph": "", "mixed": False, "ind": True})

        # 11. A type parameter goes out as params_patch, never as a whole
        # params object: the whole object would carry the anchor's other keys.
        ev(ws, "window.__me.open('audio')")
        time.sleep(0.4)
        ev(ws, "window.__me.clear()")
        ev(ws, "window.__me.type('Speed', '1.5')")
        time.sleep(0.8)
        posts = [p for p in (ev(ws, "window.__me.posts()") or [])
                 if p.get("cmd") == "edit_cues"]
        check("11 a type parameter goes out as a params merge",
              posts[0].get("params_patch") if posts else None, {"rate": 1.5})
        check("11 and never as a whole params object",
              "params" in (posts[0].get("patch") or {}) if posts else True, False)

        # 12. The consequence, and the reason the merge exists: each cue keeps
        # the params the set does not share.
        check("12 every cue kept its own media in-point",
              [cue_of(i)["params"]["media_in_ms"] for i in TRIO], [100, 200, 500])
        check("12 while the shared key changed on all of them",
              [cue_of(i)["params"]["rate"] for i in TRIO], [1.5, 1.5, 1.5])

        # 13. Mixed types offer what their descriptors agree on: same key, same
        # kind, same constraints. Asserting the exact list of fields, not a
        # count: the keys that must NOT be there (video's geometry, and a file
        # picker whose filters differ per type) are the point of the rule.
        ev(ws, "window.__me.click('c1')")
        time.sleep(0.3)
        ev(ws, "window.__me.click('c2', {ctrlKey: true})")   # Audio + Video
        time.sleep(0.6)
        check("13 an audio+video set has a type section named after both",
              ev(ws, "window.__me.sections()"),
              ["Identity", "Audio + Video", "Timing", "Behavior"])
        ev(ws, "window.__me.open('Audio + Video')")
        time.sleep(0.3)
        # Media out is derived from media_in_ms, so it rides along; play_count
        # and loop_count are hidden by show_when, which reads the anchor's loop
        # and matches neither value while the anchor has no loop of its own.
        check("13 offering only the keys both types declare the same way",
              ev(ws, "window.__me.fields('Audio + Video')"),
              ["Sends", "Volume", "Loop",
               "Speed (1 = normal; pitch shifts)", "Media in (ms)", "Media out (ms)"])
        check("13 and no notice, because there is something to edit",
              ev(ws, "window.__me.typeNotice()"), False)

        # 13b. The same rule over another pair: video and image share geometry
        # and nothing else. Without it this would read as an audio/video
        # special case.
        ev(ws, "window.__me.click('c2')")
        time.sleep(0.3)
        ev(ws, "window.__me.click('i1', {ctrlKey: true})")   # Video + Image
        time.sleep(0.6)
        ev(ws, "window.__me.open('Video + Image')")
        time.sleep(0.3)
        check("13b a video+image set offers the geometry they share",
              ev(ws, "window.__me.fields('Video + Image')"),
              ["X (px)", "Y (px)", "Scale (x)", "Rotation (deg)", "Opacity (0-1)",
               "Anchor", "Fill mode"])

        # 13c. Types that agree on nothing still have no type section, and the
        # panel says why. Asserting the whole list of sections: with the anchor
        # being either cue, "no audio section" would pass without measuring.
        ev(ws, "window.__me.click('c1')")
        time.sleep(0.3)
        ev(ws, "window.__me.click('osc1', {ctrlKey: true})")   # audio + osc
        time.sleep(0.6)
        check("13c a set with nothing in common has no type section",
              ev(ws, "window.__me.sections()"), ["Identity", "Timing", "Behavior"])
        check("13c and says why", ev(ws, "window.__me.typeNotice()"), True)

        # 14. The cue number stays a one-cue edit even with a set selected:
        # numbers are unique per show. Back to c1+c2, whose anchor is c2: the
        # checks above left another pair selected.
        ev(ws, "window.__me.click('c1')")
        time.sleep(0.3)
        ev(ws, "window.__me.click('c2', {ctrlKey: true})")
        time.sleep(0.6)
        ev(ws, "window.__me.open('Identity')")
        time.sleep(0.3)
        ev(ws, "window.__me.clear()")
        ev(ws, "window.__me.type('Number', '7')")
        time.sleep(0.8)
        posts = ev(ws, "window.__me.posts()") or []
        check("14 the number goes out as a singular edit",
              [p.get("cmd") for p in posts], ["edit_cue"])
        check("14 and only the anchor changed",
              [cue_of("c2")["number"], cue_of("c1")["number"]], ["7", "1"])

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
