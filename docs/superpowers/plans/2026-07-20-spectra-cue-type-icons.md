# Cue-Type Icons Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a leftmost icon column to the cue list, one monochrome icon per row keyed to the cue's base type (audio, video, image, control, group).

**Architecture:** UI-only, no C++ / bridge changes. A pure module `cue_icons.mjs` maps a cue to a type key and holds the inline Lucide SVG dictionary; `app.js` renders an icon `<td>` as the first cell of every `CueRow`; the color stripe moves onto that cell. A CDP probe against `dev_server` verifies it offline.

**Tech Stack:** Preact + htm (browser ES modules), pure `.mjs` modules with `node:test`, Python `dev_server.py` for offline UI, Chrome headless CDP probe.

## Global Constraints

- UI-only. Do NOT touch C++ (`core/`, `host/src/`) or the bridge. Only `host/data/ui/**`, plus `host/tools/dev_server.py` and `tools/debug/` for offline verification.
- SPDX header on every new file: `// SPDX-License-Identifier: GPL-3.0` (JS) / `# SPDX-License-Identifier: GPL-3.0` (Python).
- No product names (e.g. "QLab") in code or code comments; docs may use them.
- Icons monochrome: every SVG uses `viewBox="0 0 24 24"`, `fill="none"`, `stroke="currentColor"` so it inherits the row text color. No per-type color.
- Base type only — 5 icons + a generic fallback. No subtype icons (group mode, control action).
- Node test run (no package.json; Node's built-in runner): `node --test host/data/ui/<file>.test.mjs`.
- Deploy is copy-only (UI files to the installed plugin dir) + relaunch OBS. No DLL rebuild — this slice touches no compiled code.

---

### Task 1: `cue_icons.mjs` — pure type→icon mapping + SVG dictionary

**Files:**
- Create: `host/data/ui/cue_icons.mjs`
- Test: `host/data/ui/cue_icons.test.mjs`

**Interfaces:**
- Produces: `iconForCue(cue, descriptors) -> string` (a key: `"audio" | "video" | "image" | "control" | "group" | "unknown"`, or a descriptor-supplied key when present). `ICONS: Record<string, string>` mapping each key to an inline SVG string.
- Consumes: nothing (pure).

Mapping order (from the spec): descriptor `icon` override → group by `group_mode` → base `cue.type` → generic fallback. Groups have no descriptor, so `descriptors["group"]?.icon` is `undefined` and they fall to the `group_mode` branch.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/cue_icons.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { iconForCue, ICONS } from "./cue_icons.mjs";

const D = { audio: {}, video: {}, image: {}, control: {} }; // descriptors, no icon field

test("base types map to their own key", () => {
  assert.equal(iconForCue({ type: "audio", group_mode: "none" }, D), "audio");
  assert.equal(iconForCue({ type: "video", group_mode: "none" }, D), "video");
  assert.equal(iconForCue({ type: "image", group_mode: "none" }, D), "image");
  assert.equal(iconForCue({ type: "control", group_mode: "none" }, D), "control");
});

test("any cue with a group mode maps to group, regardless of type", () => {
  assert.equal(iconForCue({ type: "group", group_mode: "timeline" }, D), "group");
  assert.equal(iconForCue({ type: "audio", group_mode: "playlist" }, D), "group");
});

test("descriptor icon override wins over type and group", () => {
  const d = { audio: { icon: "waveform2" } };
  assert.equal(iconForCue({ type: "audio", group_mode: "none" }, d), "waveform2");
});

test("unknown type falls back to 'unknown'", () => {
  assert.equal(iconForCue({ type: "midi", group_mode: "none" }, D), "unknown");
  assert.equal(iconForCue({ type: "audio", group_mode: "none" }, {}), "audio"); // no descriptors ok
});

test("ICONS has an SVG for every key the mapper can return", () => {
  for (const k of ["audio", "video", "image", "control", "group", "unknown"]) {
    assert.ok(ICONS[k] && ICONS[k].includes("<svg"), `missing ICON ${k}`);
    assert.ok(ICONS[k].includes('stroke="currentColor"'), `ICON ${k} not currentColor`);
  }
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `node --test host/data/ui/cue_icons.test.mjs`
Expected: FAIL — `Cannot find module ./cue_icons.mjs`.

- [ ] **Step 3: Write the implementation**

Create `host/data/ui/cue_icons.mjs`. The SVG paths are Lucide glyphs (ISC): `audio-lines`, `film`, `image`, `sliders-horizontal`, `folder`, `circle`. If a glyph looks wrong at 16px during the smoke, copy the exact path from lucide.dev by that icon name — the test covers the mapping and the wrapper, not the path data, so glyph tweaks need no test change.

```js
// SPDX-License-Identifier: GPL-3.0
// Pure map from a cue to a base-type icon key, plus the inline SVG dictionary.
// No Preact, no DOM. Base type only; groups win by group_mode. A cue-type may
// one day declare its own icon via its descriptor (descriptors[type].icon) —
// that override is honored here so the UI needs no change when it arrives.

const KNOWN = new Set(["audio", "video", "image", "control"]);

export function iconForCue(cue, descriptors = {}) {
  const desc = descriptors[cue.type];
  if (desc && desc.icon) return desc.icon;
  if (cue.group_mode && cue.group_mode !== "none") return "group";
  if (KNOWN.has(cue.type)) return cue.type;
  return "unknown";
}

// 16px line icons, monochrome via currentColor. Lucide (ISC).
const svg = (inner) =>
  `<svg viewBox="0 0 24 24" width="16" height="16" fill="none" ` +
  `stroke="currentColor" stroke-width="2" stroke-linecap="round" ` +
  `stroke-linejoin="round">${inner}</svg>`;

export const ICONS = {
  audio: svg('<path d="M2 10v3"/><path d="M6 6v11"/><path d="M10 3v18"/>' +
             '<path d="M14 8v7"/><path d="M18 5v13"/><path d="M22 10v3"/>'),
  video: svg('<rect width="18" height="18" x="3" y="3" rx="2"/>' +
             '<path d="M7 3v18"/><path d="M3 7.5h4"/><path d="M3 12h18"/>' +
             '<path d="M3 16.5h4"/><path d="M17 3v18"/><path d="M17 7.5h4"/>' +
             '<path d="M17 16.5h4"/>'),
  image: svg('<rect width="18" height="18" x="3" y="3" rx="2" ry="2"/>' +
             '<circle cx="9" cy="9" r="2"/>' +
             '<path d="m21 15-3.086-3.086a2 2 0 0 0-2.828 0L6 21"/>'),
  control: svg('<line x1="21" x2="14" y1="4" y2="4"/><line x1="10" x2="3" y1="4" y2="4"/>' +
               '<line x1="21" x2="12" y1="12" y2="12"/><line x1="8" x2="3" y1="12" y2="12"/>' +
               '<line x1="21" x2="16" y1="20" y2="20"/><line x1="12" x2="3" y1="20" y2="20"/>' +
               '<line x1="14" x2="14" y1="2" y2="6"/><line x1="8" x2="8" y1="10" y2="14"/>' +
               '<line x1="16" x2="16" y1="18" y2="22"/>'),
  group: svg('<path d="M20 20a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-7.9a2 2 0 0 1-1.69-.9' +
             'L9.6 3.9A2 2 0 0 0 7.93 3H4a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2Z"/>'),
  unknown: svg('<circle cx="12" cy="12" r="10"/>'),
};
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `node --test host/data/ui/cue_icons.test.mjs`
Expected: PASS (5 tests).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/cue_icons.mjs host/data/ui/cue_icons.test.mjs
git commit -m "feat(ui): pure cue-type icon mapping + inline SVG dictionary"
```

---

### Task 2: Render the icon column in `app.js` + CSS

**Files:**
- Modify: `host/data/ui/app.js` (import at top ~line 13; `<thead>` at `app.js:474-478`; `CueRow` number cell at `app.js:408-409`)
- Modify: `host/data/ui/styles.css` (`tr.cue.running td:first-child` at `:37`; add `.cue-icon` rules)

**Interfaces:**
- Consumes: `iconForCue`, `ICONS` from Task 1; `st.descriptors` (already on the store, used at `app.js:152`, `inspector.js:305`).
- Produces: an icon `<td class="cue-icon" data-icon="<key>">` as the first cell of every cue row (the `data-icon` attribute is what the Task 4 probe reads).

- [ ] **Step 1: Add the import**

In `host/data/ui/app.js`, after the existing `.mjs` imports (near line 16), add:

```js
import { iconForCue, ICONS } from "/cue_icons.mjs";
```

- [ ] **Step 2: Prepend the header cell**

In `app.js:474-478`, add an empty leading `<th>` (no string — matches the trailing `<th></th>`):

```js
    <thead><tr>
      <th></th>
      <th>${S.col_number}</th><th>${S.col_name}</th>
      <th>${S.col_prewait}</th><th>${S.col_duration}</th>
      <th>${S.col_postwait}</th><th>${S.col_next}</th>
      <th>${S.col_target}</th><th></th>
    </tr></thead>
```

- [ ] **Step 3: Add the icon cell as the first cell of `CueRow`, and move the color stripe onto it**

In `CueRow` (`app.js`), compute the key near the top of the component body (after `const color = ...` at `:374`):

```js
  const iconKey = iconForCue(cue, st.descriptors);
```

Then in the returned markup, insert the icon `<td>` as the FIRST cell, immediately after the opening `<tr ...>` (before the number `EditCell` at `:408`):

```js
      <td class="cue-icon" data-icon=${iconKey} title=${iconKey}
        style=${color ? `border-left:3px solid ${color}` : ""}
        dangerouslySetInnerHTML=${{ __html: ICONS[iconKey] || ICONS.unknown }}></td>
```

Note: this is the first use of `dangerouslySetInnerHTML` in the app code (Preact supports it — it lives in `vendor/preact.mjs`). It is the standard way to inject an SVG string. If the icon fails to render, the Task 2 sanity check and the Task 4 probe (`every_row_has_svg`) catch it immediately.

And REMOVE the now-duplicated stripe from the number cell — change `app.js:408-409` from:

```js
      <${EditCell} cue=${cue} field="number" start=${cue.number}
        tdStyle=${color ? `border-left:3px solid ${color}` : ""}
```

to (drop the `tdStyle` line entirely):

```js
      <${EditCell} cue=${cue} field="number" start=${cue.number}
```

- [ ] **Step 4: Fix the running-row selector and add icon-cell CSS**

In `host/data/ui/styles.css`, the running highlight currently targets the first cell (`:37`):

```css
tr.cue.running td:first-child { color: var(--running); font-weight: 700; }
```

Change it to target the number cell, now the SECOND cell, so the number keeps the highlight (not the icon):

```css
tr.cue.running td:nth-child(2) { color: var(--running); font-weight: 700; }
```

Then add, after the `.indent` rule (`:71`):

```css
td.cue-icon { width: 1%; padding: 4px 6px; color: var(--dim); white-space: nowrap; }
td.cue-icon svg { display: block; }
```

- [ ] **Step 5: Manual sanity check against `dev_server`**

Run: `python host/tools/dev_server.py` (in one shell), open `http://127.0.0.1:8765/` in a browser.
Expected: leftmost narrow column shows an icon per row; audio rows a waveform, `Titles` (video) a filmstrip, `Scene` (group) a folder, `Fade out intro` (control) sliders; the color stripe is at the row's left edge; no console errors.
Stop the dev_server afterward.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): cue-list icon column (leftmost, stripe moved onto it)"
```

---

### Task 3: Add an `image` cue to the `dev_server` fixture

**Files:**
- Modify: `host/tools/dev_server.py` (the `SNAPSHOT` cue list `L`, cues end around `:74-78`)

**Interfaces:**
- Produces: a fifth top-level cue `i1` (number "5", type "image") so the probe can assert all five type icons. The four existing types (audio `c1`, video `c2`, group `g1` + audio children `g1a`/`g1b`, control `f1`) are already present.

- [ ] **Step 1: Add the image cue**

In `host/tools/dev_server.py`, in the `L` list's `cues` array, after the control cue `f1` (its closing `}]}` around `:78-79`), append an image cue. The exact field set matches the sibling leaf cues (`c1`/`c2`): no `duration_ms` (durations live in `SNAPSHOT["durations"]`, not on the cue), no `notes`, `color` omitted (only `c1` sets one). Insert with a leading comma, like `f1` and `g1` do:

```python
                 ,{"id": "i1", "number": "5", "name": "Logo still", "type": "image",
                  "target": "image/logo.png", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "none",
                  "children": [], "params": {}}
```

`i1` has no `SNAPSHOT["durations"]` entry, so its row renders with no progress bar (fine — the probe checks the icon, not a bar). Leave `durations`, `live`, `playheads`, `broken` untouched.

- [ ] **Step 2: Verify the fixture loads**

Run: `python host/tools/dev_server.py` then in another shell:
`curl -s http://127.0.0.1:8765/api/snapshot` and confirm the JSON parses and contains `"id": "i1"` with `"type": "image"`.
Stop the dev_server.

- [ ] **Step 3: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(ui): dev_server fixture gains an image cue for the icon probe"
```

---

### Task 4: CDP probe `probe_cue_icons.py`

**Files:**
- Create: `tools/debug/probe_cue_icons.py`

**Interfaces:**
- Consumes: the `data-icon` attribute on `td.cue-icon` (Task 2), the widened fixture (Task 3).
- Produces: an offline pass/fail probe (exit 0/1) printing a JSON report.

- [ ] **Step 1: Write the probe**

Create `tools/debug/probe_cue_icons.py` (modeled on `tools/debug/probe_active_cues.py` — same server/Chrome scaffolding, `REPO` is two `dirname` levels up from `tools/debug`):

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the cue-list type-icon column:
#   - a leading empty <th> is present (one more column header than before)
#   - every cue row has a td.cue-icon holding an <svg>
#   - each row's data-icon matches its type: c1 audio, c2 video, i1 image,
#     f1 control, g1 group; the group's child g1a shows its own type (audio)
#   - the icon svg uses currentColor (monochrome)
#   - no page errors
# Starts its own dev_server (fresh SNAPSHOT) and Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9341
PROFILE = os.path.join(HERE, "cdp_profile_icons")


def wait_port(host, port, t=10):
    end = time.time() + t
    while time.time() < end:
        try:
            socket.create_connection((host, port), 0.3).close(); return True
        except OSError:
            time.sleep(0.1)
    return False


def cdp():
    targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json"))
    page = next(t for t in targets if t["type"] == "page")
    return websocket.create_connection(page["webSocketDebuggerUrl"], max_size=None)


_id = [0]
def send(ws, method, params=None):
    _id[0] += 1; mid = _id[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == mid:
            return msg


def ev(ws, expr):
    r = send(ws, "Runtime.evaluate", {
        "expression": expr, "awaitPromise": True, "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text")}
    return res.get("result", {}).get("value")


def main():
    server = subprocess.Popen([sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = None
    try:
        assert wait_port("127.0.0.1", 8765), "dev_server did not start"
        chrome = subprocess.Popen([
            CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
            "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
            "--window-size=1400,1400", "--no-first-run", "--no-default-browser-check",
            URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(80):
            if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
                break
            time.sleep(0.1)
        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")
        time.sleep(0.3)

        out = {}
        out["header_has_icon_col"] = ev(ws, "document.querySelectorAll('.cuelist thead th').length === 9")
        out["every_row_has_svg"] = ev(ws,
            "[...document.querySelectorAll('.cuelist tbody tr.cue')].every(r => !!r.querySelector('td.cue-icon svg'))")
        out["icons"] = ev(ws, """(() => {
          const pick = id => {
            const r = document.querySelector(`tr.cue[data-cue-id="${id}"]`);
            const c = r && r.querySelector('td.cue-icon');
            return c ? c.getAttribute('data-icon') : null;
          };
          return { c1: pick('c1'), c2: pick('c2'), i1: pick('i1'),
                   f1: pick('f1'), g1: pick('g1'), g1a: pick('g1a') };
        })()""")
        out["svg_current_color"] = ev(ws,
            "document.querySelector('td.cue-icon svg').getAttribute('stroke') === 'currentColor'")
        out["errors"] = ev(ws, "window.__errs")

        out["PASS"] = (
            out["header_has_icon_col"]
            and out["every_row_has_svg"]
            and out["icons"] == {"c1": "audio", "c2": "video", "i1": "image",
                                 "f1": "control", "g1": "group", "g1a": "audio"}
            and out["svg_current_color"]
            and not out["errors"]
        )
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
    finally:
        if chrome is not None:
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
```

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_cue_icons.py`
Expected: JSON with `"PASS": true` (header has 9 columns, every row has an svg, the six `data-icon` values match, `stroke=currentColor`, no errors). Exit 0.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_cue_icons.py
git commit -m "test(ui): CDP probe for the cue-type icon column"
```

---

### Task 5: Full offline suite, regression probes, deploy + smoke

**Files:** none new — verification and deploy.

- [ ] **Step 1: Run the full node UI suite**

Run: `node --test host/data/ui/`
Expected: all `.test.mjs` pass (the existing suite plus `cue_icons.test.mjs`). No failures.

- [ ] **Step 2: Run the fixture-touching regression probes**

Task 3 widened the `dev_server` SNAPSHOT (a new row `i1`), so re-run the probes that assert against that fixture to prove nothing shifted:

Run each and confirm `"PASS": true` (all of these boot the same `dev_server` SNAPSHOT and assert against list `L`):
```
python tools/debug/probe_active_cues.py
python tools/debug/probe_sidebar_lists.py
python tools/debug/probe_seek_row.py
python tools/debug/probe_seek_ruler.py
python tools/debug/probe_inspector_bottom.py
python tools/debug/probe_cue_icons.py
```
If any regressed because of the added `i1` row, reconcile it (the added cue is a plain top-level leaf at the end of list `L`; probes are keyed by `data-cue-id`/number and select the seek bar by `.seektrack`/`.progress`, not by cell index, so they should be unaffected — but verify).

- [ ] **Step 3: Deploy UI files to the installed plugin (copy-only, no rebuild)**

The installed UI lives at `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`. Close OBS first is NOT required for UI files (only the DLL locks), but relaunch is needed to reload the panel. Copy the changed/new UI files:

```powershell
$dst = "$env:ProgramData\obs-studio\plugins\spectra-obs\data\ui"
Copy-Item host\data\ui\cue_icons.mjs $dst
Copy-Item host\data\ui\app.js       $dst
Copy-Item host\data\ui\styles.css   $dst
```

(`dev_server.py`, the `.test.mjs`, and the probe are NOT deployed — they are dev/test only. `strings.json` is unchanged.)

- [ ] **Step 4: Relaunch OBS and smoke**

Relaunch OBS (Steam). Open the Spectra panel. Confirm: leftmost icon column, correct icon per type (audio/video/image/control/group), children inside a group show their own-type icon, the color stripe sits at the row's left edge, icons are monochrome and legible at real size. Confirm the control glyph (`sliders-horizontal`) reads well; if not, swap the path in `cue_icons.mjs` (e.g. `settings` or `zap`) and re-copy the file.

- [ ] **Step 5: Await user smoke confirmation**

Do not mark the slice done until the user confirms the icons look right. Record the result in `state.md` History and tick the TODO.

## Self-Review

**Spec coverage:**
- 5 base-type icons, own key each → Task 1 (mapping) + Task 2 (render). Covered.
- Group by `group_mode`, children show own type → Task 1 (mapping test), Task 4 (probe `g1`=group, `g1a`=audio). Covered.
- Monochrome / `currentColor` → Task 1 (SVG wrapper + test asserts `currentColor`), Task 4 (probe asserts `stroke=currentColor`). Covered.
- Leftmost dedicated column, not indented, stripe at row edge → Task 2 (icon `<td>` first, stripe moved, running selector fixed). Covered.
- Descriptor `icon` override hook → Task 1 (mapping + test). Covered.
- Generic fallback for unknown types → Task 1 (`unknown` key + test). Covered.
- Inline SVG, Lucide, no dependency/route → Task 1 (inline dictionary). Covered.
- Probe fixture needs all five types + mixed group → Task 3 (adds `image`; others already present) + Task 4. Covered.
- UI-only, no C++/bridge → Global Constraints + Task 5 copy-only deploy. Covered.

**Placeholder scan:** No TBD/TODO; every code step has full code. The only deferred detail is the exact Lucide path data, which is real glyph data with an explicit smoke-time swap instruction — the test asserts structure, not paths.

**Type consistency:** `iconForCue(cue, descriptors)` and `ICONS[key]` are used identically in Tasks 1, 2, 4. `data-icon` attribute name is consistent between Task 2 (render) and Task 4 (probe). Header column count 9 (Task 2 adds one to the existing 8) matches the probe assertion in Task 4.

## Gap-check (2026-07-20)

Plan verified against the live UI/dev_server code; findings:

1. **Fixture cue shape (fixed).** The plan's `image` cue carried `duration_ms`, `notes`, and
   `color`, which the real SNAPSHOT leaf cues (`c1`/`c2`) do not — durations live in
   `SNAPSHOT["durations"]`, not on the cue. Rewrote the Task 3 snippet to the real shape.
2. **`EditCell.tdStyle` is optional (verified, no change).** `app.js:290` destructures
   `tdStyle` and applies `style=${tdStyle || ""}`; dropping the line from the number cell
   leaves it `""`. Safe.
3. **`st.descriptors` initial value (verified, no change).** `store.js:24` seeds it to `{}`,
   never null, so `iconForCue(cue, st.descriptors)` always gets an object.
4. **`dangerouslySetInnerHTML` has no precedent in app code (noted).** Only present in
   `vendor/preact.mjs`. It is supported and standard for SVG injection; the sanity check and
   probe (`every_row_has_svg`) are the safety net. Added a note in Task 2.
5. **Regression scope widened.** All probes boot the same SNAPSHOT; expanded Task 5's
   regression list to the ones asserting against list `L` (seek row/ruler, inspector-bottom,
   sidebar, active-cues) since Task 3 adds a row. They key by id/number, not cell index.
