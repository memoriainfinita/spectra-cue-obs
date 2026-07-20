# Cue-Add Icon Palette Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the toolbar's add-cue dropdown with a palette of 5 type icons that add a cue on click (after the selection) and add at a dropped position when dragged into the cue list.

**Architecture:** UI-only, no C++ / bridge. Reuse `cue_icons.mjs` `ICONS` for the glyphs and the move-cue drag machinery (`onRowPointerDown` pattern, `dropZoneFor`, `drop-<zone>` painting) for the drag. Extract `resolveDropTarget` from `computeMove` so the palette drop and the move share the same location math. `add_cue` already accepts `type`/`mode`/`location`.

**Tech Stack:** Preact + htm, pure `.mjs` + `node:test`, `dev_server.py`, Chrome headless CDP probe.

## Global Constraints

- UI-only. Touch only `host/data/ui/**` plus `tools/debug/` for the probe. No C++, no bridge, no `dev_server.py` change (the fixture already has all needed rows).
- SPDX header on every new file: `// SPDX-License-Identifier: GPL-3.0` (JS) / `# SPDX-License-Identifier: GPL-3.0` (Python).
- No product names ("QLab" etc.) in code or comments; docs may use them.
- Group is a `timeline` group on create (mode changed later in the inspector). `group` is not a descriptor — the palette appends it explicitly.
- Dropping outside any row creates nothing.
- Node test run: `node --test host/data/ui/*.test.mjs` (a glob — `node --test <dir>` does not discover on Node 24).
- Deploy is copy-only (UI files to the installed plugin dir) + relaunch OBS. No DLL rebuild.

---

### Task 1: `resolveDropTarget` — extract the shared location math

**Files:**
- Modify: `host/data/ui/dnd_drop.mjs` (`computeMove` at `:46-73`)
- Test: `host/data/ui/dnd_drop.test.mjs`

**Interfaces:**
- Produces: `resolveDropTarget(show, overId, zone) -> {list_id, parent_id, index} | null`. `into` requires the over cue be a group (else null); `before`/`after` use the over cue's parent and index. No move-only guards.
- `computeMove` keeps its signature and behavior, now built on `resolveDropTarget`.

- [ ] **Step 1: Write the failing tests**

Add to `host/data/ui/dnd_drop.test.mjs` (update the import line to include `resolveDropTarget`):

```js
import { findCue, isSelfOrDescendant, computeMove, resolveDropTarget } from "./dnd_drop.mjs";
```

Append these tests:

```js
test("resolveDropTarget: before/after use the over cue's parent and index", () => {
  assert.deepEqual(resolveDropTarget(show, "c2", "before"), { list_id: "L", parent_id: "", index: 1 });
  assert.deepEqual(resolveDropTarget(show, "c2", "after"),  { list_id: "L", parent_id: "", index: 2 });
});
test("resolveDropTarget: into a group appends as last child", () => {
  assert.deepEqual(resolveDropTarget(show, "g1", "into"), { list_id: "L", parent_id: "g1", index: 2 });
});
test("resolveDropTarget: into a non-group is null", () => {
  assert.equal(resolveDropTarget(show, "c1", "into"), null);
});
test("resolveDropTarget: nested child keeps its parent", () => {
  assert.deepEqual(resolveDropTarget(show, "c3", "before"), { list_id: "L", parent_id: "g1", index: 0 });
});
```

- [ ] **Step 2: Run the tests to verify they fail**

Run: `node --test host/data/ui/dnd_drop.test.mjs`
Expected: FAIL — `resolveDropTarget` is not exported.

- [ ] **Step 3: Extract `resolveDropTarget` and rebuild `computeMove` on it**

In `host/data/ui/dnd_drop.mjs`, add the new export and refactor `computeMove` (replace the whole `computeMove` body `:46-73`):

```js
// Resolve a visual drop (over a row, in a zone) to an insert location. No move
// guards — used directly by the add-cue palette, and by computeMove underneath.
export function resolveDropTarget(show, overId, zone) {
  const over = locate(show, overId);
  const overCue = findCue(show, overId);
  if (!over || !overCue) return null;
  if (zone === "into") {
    if (!(overCue.group_mode && overCue.group_mode !== "none")) return null;
    return { list_id: over.listId, parent_id: overCue.id, index: (overCue.children || []).length };
  }
  return { list_id: over.listId, parent_id: over.parentId,
           index: zone === "after" ? over.index + 1 : over.index };
}

// Resolve a move: the shared insert location, plus move-only guards.
export function computeMove(show, dragId, overId, zone) {
  const src = locate(show, dragId);
  const dragCue = findCue(show, dragId);
  const target = resolveDropTarget(show, overId, zone);
  if (!src || !dragCue || !target) return null;

  const listId = target.list_id, parentId = target.parent_id;
  let index = target.index;

  // Can't drop a cue into itself or any of its descendants.
  if (isSelfOrDescendant(dragCue, parentId)) return null;
  // take_cue removes the dragged cue first: within the same parent, a target
  // strictly after the source shifts down by one.
  if (listId === src.listId && parentId === src.parentId && index > src.index) index -= 1;
  // No-op: landing back where it started.
  if (listId === src.listId && parentId === src.parentId && index === src.index) return null;

  return { list_id: listId, parent_id: parentId, index };
}
```

- [ ] **Step 4: Run the full dnd_drop suite**

Run: `node --test host/data/ui/dnd_drop.test.mjs`
Expected: PASS — the 4 new `resolveDropTarget` tests and all existing `computeMove` tests (the refactor must not change move behavior).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/dnd_drop.mjs host/data/ui/dnd_drop.test.mjs
git commit -m "refactor(ui): extract resolveDropTarget from computeMove"
```

---

### Task 2: The palette (markup + click + drag) in `app.js` + CSS

**Files:**
- Modify: `host/data/ui/app.js` (import `resolveDropTarget`; `Toolbar` dropdown at `:178-183`; add two top-level helpers near `onRowPointerDown` at `:48`)
- Modify: `host/data/ui/styles.css` (add `.cue-palette` rules)

**Interfaces:**
- Consumes: `ICONS` (already imported `:18`), `resolveDropTarget`, `locate` (`app.js:118`), `dropZoneFor` (`app.js:42`), `store`, `postCmd`.
- Produces: `.cue-palette` with 5 `.pal-icon` buttons carrying `data-type`; click adds after the selection, drag adds at the drop location.

- [ ] **Step 1: Add the import**

In `host/data/ui/app.js`, extend the dnd_drop import (`:16`):

```js
import { findCue, computeMove, resolveDropTarget } from "/dnd_drop.mjs";
```

- [ ] **Step 2: Add the two top-level helpers**

In `host/data/ui/app.js`, after `onRowPointerDown` (ends `:115`), add:

```js
// Add a cue of `type` (group carries a mode) after the current selection, or at
// the list end when nothing is selected. Mirrors the old Toolbar add().
function addCueOfType(type, mode) {
  const st = store.getState();
  const selId = st.playheads[st.activeListId];
  const sel = selId && st.show ? locate(st.show, selId) : null;
  const location = sel
    ? { list_id: sel.listId, parent_id: sel.parentId, index: sel.index + 1 }
    : undefined;
  postCmd("add_cue", { type, ...(mode ? { mode } : {}), ...(location ? { location } : {}) });
}

// Palette gesture: click (no drag) adds after the selection; a drag past the
// threshold paints the same before/after/into drop zones as a move and, on drop
// over a row, adds the cue at that location. Mirrors onRowPointerDown but posts
// add_cue instead of move_cue and starts from a palette icon.
function onPalettePointerDown(e, type, mode) {
  if (e.button !== 0) return;
  e.preventDefault();
  const startX = e.clientX, startY = e.clientY;
  let dragging = false;
  const move = (ev) => {
    if (!dragging) {
      if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < DRAG_THRESHOLD) return;
      dragging = true;
      document.body.classList.add("dragging");
    }
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const row = el && el.closest("tr.cue");
    if (row && row.dataset.cueId) {
      const over = findCue(store.getState().show, row.dataset.cueId);
      const zone = dropZoneFor(row.getBoundingClientRect(), ev.clientY,
                               over && over.group_mode && over.group_mode !== "none");
      uiState.drag = { addType: type, addMode: mode, overId: row.dataset.cueId, zone };
    } else {
      uiState.drag = { addType: type, addMode: mode, overId: null, zone: null };
    }
    draw(store.getState());
  };
  const up = (ev) => {
    cleanup();
    const d = uiState.drag;
    uiState.drag = null;
    if (!dragging) {
      addCueOfType(type, mode);          // a click
    } else if (d && d.overId) {
      const loc = resolveDropTarget(store.getState().show, d.overId, d.zone);
      if (loc) postCmd("add_cue", { type, ...(mode ? { mode } : {}), location: loc });
    }
    draw(store.getState());
  };
  function cleanup() {
    document.body.classList.remove("dragging");
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
  }
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}
```

- [ ] **Step 3: Replace the dropdown with the palette in `Toolbar`**

In `host/data/ui/app.js`, `Toolbar` still computes `types` and `groupModes`. Remove the `add`/`groupModes` machinery only if unused after this edit; keep `types`. Replace the `Dropdown` block (`:178-183`) with the palette. Also delete the now-unused `add`, `groupModes` locals and the `Dropdown` import if nothing else uses them (grep first — `Dropdown` is used by other panels, so keep the import; `add`/`groupModes` are Toolbar-local, remove them).

New palette markup (replaces the `<${Dropdown} id="add-cue" ... />`):

```js
    <div class="cue-palette">
      ${[...types.map((t) => ({ type: t, mode: null })),
         { type: "group", mode: "timeline" }].map(({ type, mode }) => html`
        <button class="pal-icon" title=${type} data-type=${type}
          onPointerDown=${(e) => onPalettePointerDown(e, type, mode)}
          dangerouslySetInnerHTML=${{ __html: ICONS[type] || ICONS.unknown }}></button>`)}
    </div>
```

Then remove the `add` and `groupModes` locals from `Toolbar` (`:154`, `:155-160`). `S.add_cue` is now unused; leave it in `strings.json` (harmless).

- [ ] **Step 4: Add the CSS**

In `host/data/ui/styles.css`, after the `.toolbar` rules (near `:130`), add:

```css
.cue-palette { display: inline-flex; gap: 2px; align-items: center; }
.cue-palette .pal-icon { background: var(--row); color: var(--dim);
  border: 1px solid var(--border); border-radius: 3px; padding: 3px 5px;
  cursor: pointer; display: flex; }
.cue-palette .pal-icon:hover { color: var(--text); border-color: var(--accent); }
.cue-palette .pal-icon svg { display: block; }
body.dragging .cue-palette .pal-icon { cursor: grabbing; }
```

- [ ] **Step 5: Syntax check and manual sanity**

Run: `node --check host/data/ui/app.js` — expect "no output" (success).
Then `python host/tools/dev_server.py`, open `http://127.0.0.1:8765/`: the toolbar shows 5 icons instead of the dropdown; clicking one adds a cue; dragging one over the list paints the before/after/into lines. Stop the dev_server.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): cue-add icon palette (click + drag-to-position) replaces dropdown"
```

---

### Task 3: CDP probe `probe_cue_add_palette.py`

**Files:**
- Create: `tools/debug/probe_cue_add_palette.py`

**Interfaces:**
- Consumes: `.cue-palette .pal-icon[data-type]` (Task 2); `/api/lastpost` (dev_server, canned `add_cue` — verify the posted command, not a snapshot mutation).
- Produces: an offline pass/fail probe.

The probe starts its own dev_server (like `probe_cue_icons.py`) and synthesizes PointerEvents (like `probe_seek_row.py`). A helper seeds a marker command so "no post" can be detected. It selects `c1` first so a click adds after `c1` (top level, index 1).

- [ ] **Step 1: Write the probe**

Create `tools/debug/probe_cue_add_palette.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the cue-add icon palette:
#   - the toolbar shows 5 .pal-icon buttons (audio/video/image/control/group)
#   - clicking the audio icon posts add_cue(type=audio) after the selection (c1)
#   - dragging the video icon onto c1's top third posts add_cue(type=video)
#     before c1 (parent "", index 0)
#   - dragging the image icon onto c2's lower half posts add_cue after c2 (index 2)
#   - dragging onto g1's middle (a group) posts add_cue into g1 (parent g1)
#   - dropping outside any row posts no add_cue (marker survives)
# The dev_server's add_cue is canned, so we assert /api/lastpost, not the snapshot.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9343
PROFILE = os.path.join(HERE, "cdp_profile_palette")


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


def post(cmd):
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


def lastpost():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))


# Drag palette icon of `dtype` onto row `cue_id` at vertical fraction `frac`.
def drag_icon_to_row(ws, dtype, cue_id, frac):
    ev(ws, f"""(() => {{
      const icon = document.querySelector('.pal-icon[data-type="{dtype}"]');
      const row = document.querySelector('tr.cue[data-cue-id="{cue_id}"]');
      const ir = icon.getBoundingClientRect(), rr = row.getBoundingClientRect();
      const y = rr.top + rr.height * {frac};
      const pe = (type, x, yy, target) => target.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: yy }}));
      pe('pointerdown', ir.left + ir.width/2, ir.top + ir.height/2, icon);
      pe('pointermove', rr.left + rr.width/2, y, window);
      pe('pointerup',   rr.left + rr.width/2, y, window);
      return true;
    }})()""")


def click_icon(ws, dtype):
    ev(ws, f"""(() => {{
      const icon = document.querySelector('.pal-icon[data-type="{dtype}"]');
      const ir = icon.getBoundingClientRect();
      const x = ir.left + ir.width/2, y = ir.top + ir.height/2;
      const pe = (type) => icon.dispatchEvent(new PointerEvent(type, {{
        bubbles: true, cancelable: true, clientX: x, clientY: y }}));
      pe('pointerdown'); pe('pointerup');
      return true;
    }})()""")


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
        send(ws, "Runtime.enable"); send(ws, "Page.enable")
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
        out["icon_count"] = ev(ws, "document.querySelectorAll('.cue-palette .pal-icon').length")
        out["icon_types"] = ev(ws, "[...document.querySelectorAll('.cue-palette .pal-icon')].map(b=>b.getAttribute('data-type'))")

        # select c1 so a click adds after it (top level, index 1). Wait for the
        # SSE resync to move the playhead in the UI before clicking (a fixed sleep
        # is flaky — the click's location depends on the reflected playhead).
        post({"cmd": "select", "cue_id": "c1"})
        ph = None
        for _ in range(40):
            ph = ev(ws, "(() => { const r = document.querySelector('tr.cue.playhead'); return r ? r.getAttribute('data-cue-id') : null; })()")
            if ph == "c1":
                break
            time.sleep(0.1)
        out["selected_playhead"] = ph

        # click audio -> add after selection
        click_icon(ws, "audio"); time.sleep(0.3)
        out["click"] = lastpost()

        # drag video onto c1 top third -> before c1 (index 0)
        drag_icon_to_row(ws, "video", "c1", 0.15); time.sleep(0.3)
        out["drag_before"] = lastpost()

        # drag image onto c2 lower half -> after c2 (index 2)
        drag_icon_to_row(ws, "image", "c2", 0.85); time.sleep(0.3)
        out["drag_after"] = lastpost()

        # drag control onto g1 middle -> into g1 (parent g1)
        drag_icon_to_row(ws, "control", "g1", 0.5); time.sleep(0.3)
        out["drag_into"] = lastpost()

        # drop outside any row -> no add_cue. Seed a marker, then drag to (2,2).
        post({"cmd": "noop_marker"}); time.sleep(0.2)
        ev(ws, """(() => {
          const icon = document.querySelector('.pal-icon[data-type="audio"]');
          const ir = icon.getBoundingClientRect();
          const pe = (type, x, y, target) => target.dispatchEvent(new PointerEvent(type, {
            bubbles: true, cancelable: true, clientX: x, clientY: y }));
          pe('pointerdown', ir.left + ir.width/2, ir.top + ir.height/2, icon);
          pe('pointermove', 2, 2, window);
          pe('pointerup',   2, 2, window);
          return true;
        })()""")
        time.sleep(0.3)
        out["drop_outside"] = lastpost()
        out["errors"] = ev(ws, "window.__errs")

        def is_add(lp, typ, parent, index):
            return (lp.get("cmd") == "add_cue" and lp.get("type") == typ
                    and (lp.get("location") or {}).get("parent_id") == parent
                    and (lp.get("location") or {}).get("index") == index)

        out["PASS"] = (
            out["icon_count"] == 5
            and out["icon_types"] == ["audio", "video", "image", "control", "group"]
            and out["selected_playhead"] == "c1"
            and is_add(out["click"], "audio", "", 1)
            and is_add(out["drag_before"], "video", "", 0)
            and is_add(out["drag_after"], "image", "", 2)
            and is_add(out["drag_into"], "control", "g1", 2)
            and out["drop_outside"].get("cmd") == "noop_marker"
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

Run: `python tools/debug/probe_cue_add_palette.py`
Expected: JSON with `"PASS": true` (5 icons in order; click after c1; drags resolve before/after/into; drop-outside leaves the marker; no errors). Exit 0.

If `is_add(out["drag_into"], ...)` fails on index, print `out["drag_into"]` and confirm g1 has 2 children (`g1a`,`g1b`) → into index is 2; adjust only if the fixture changed.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_cue_add_palette.py
git commit -m "test(ui): CDP probe for the cue-add icon palette"
```

---

### Task 4: Full suite, deploy + smoke

**Files:** none new.

- [ ] **Step 1: Full node UI suite**

Run: `node --test host/data/ui/*.test.mjs`
Expected: all pass (dnd_drop with the new tests included).

- [ ] **Step 2: Regression probe for the drag it shares machinery with**

The palette reuses the row drag/drop-zone code; confirm moving cues still works. This probe needs an external dev_server (it does not start its own):

```
python host/tools/dev_server.py   # in one shell (background)
python tools/debug/probe_seek_row.py
python tools/debug/probe_cue_add_palette.py
```
Expect both `"PASS": true`. Then stop the dev_server. (`probe_cue_add_palette` also starts its own server, so run it after stopping the shared one, or on its own.)

- [ ] **Step 3: Deploy UI files (copy-only, no rebuild)**

```powershell
$dst = "$env:ProgramData\obs-studio\plugins\spectra-obs\data\ui"
Copy-Item host\data\ui\dnd_drop.mjs $dst
Copy-Item host\data\ui\app.js       $dst
Copy-Item host\data\ui\styles.css   $dst
```
(`dnd_drop.test.mjs`, the probe, and `dev_server.py` are not deployed.)

- [ ] **Step 4: Relaunch OBS and smoke**

Relaunch OBS (Steam). In the Spectra panel: the toolbar shows the 5 icons; clicking one adds a cue after the selection; dragging one into the list shows the before/after/into lines and drops the new cue there; group adds a timeline group. Confirm it reads clearly.

- [ ] **Step 5: Await user smoke confirmation**

Do not mark done until the user confirms. Record in `state.md` History and tick the TODO.

## Self-Review

**Spec coverage:**
- Palette replaces dropdown, 5 icons from `ICONS`, group appended → Task 2. Covered.
- Click adds after selection (or list end) → Task 2 `addCueOfType` + Task 3 assertion. Covered.
- Drag adds at before/after/into position → Task 2 `onPalettePointerDown` + Task 3 drag assertions. Covered.
- Drop outside cancels → Task 2 (`up` only posts when `d.overId`) + Task 3 drop-outside assertion. Covered.
- DRY `resolveDropTarget` shared with `computeMove` → Task 1. Covered.
- Verify via `/api/lastpost` (canned add_cue) → Task 3. Covered.
- Click vs drag by 4px threshold → Task 2. Covered.
- UI-only, no backend → Global Constraints; no `dev_server.py` change. Covered.

**Placeholder scan:** No TBD/TODO; every step has full code.

**Type consistency:** `resolveDropTarget(show, overId, zone) → {list_id, parent_id, index}` used identically in Task 1 (`computeMove`, tests) and Task 2 (`onPalettePointerDown` drop). `onPalettePointerDown(e, type, mode)` and `addCueOfType(type, mode)` signatures consistent between Task 2 definition and its call sites. `data-type` attribute consistent between Task 2 (markup) and Task 3 (probe selectors). Palette order `[audio, video, image, control, group]` matches the Task 3 `icon_types` assertion (the dev_server `DESCRIPTORS` defines them audio, video, image, control at `dev_server.py:105/115/134/146`; the probe is offline so this order holds).

## Gap-check (2026-07-20)

Plan verified against the live toolbar / dnd / dev_server code:

1. **Probe playhead wait (fixed).** The probe posted `select c1` then used a fixed sleep; the
   click's location depends on the playhead being reflected in the UI first. Replaced with a
   wait loop on `tr.cue.playhead[data-cue-id=c1]` (the `select` handler bumps `GENERATION` →
   SSE `show_edited` → UI resync, `dev_server.py:338-345`) and added `selected_playhead == "c1"`
   to PASS.
2. **`LAST_POST` / endpoints (verified, no change).** `do_POST` sets `LAST_POST = cmd` for any
   path (`dev_server.py:330`) and `/api/lastpost` returns it (`:272`); posting to `/api/cmd`
   works, and the UI's own `postCmd("add_cue")` populates it too (same path `probe_seek_row`
   relies on).
3. **`Dropdown` import kept (verified).** Used in `app.js` (the Next-action cell), `inspector.js`
   and `buses.js`; only the Toolbar `add`/`groupModes` locals and the add-cue `Dropdown` instance
   are removed.
4. **`DESCRIPTORS` order (verified).** audio/video/image/control at `dev_server.py:105/115/134/146`
   in that order → `icon_types` assertion holds offline. (Real OBS order is validated visually in
   the smoke, not asserted.)
5. **`select` propagation (verified).** `select` reflects the playhead and bumps `GENERATION`
   (`dev_server.py:338-345`), so the UI moves the playhead over SSE — the basis for finding 1.
