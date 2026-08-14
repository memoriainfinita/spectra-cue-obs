# Active Cues (sidebar slice 3) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fill the sidebar's "Active Cues" tab with a live view of running cues — light hierarchy, per-cue transport (pause/resume/stop/scrub + remaining time), global pause/resume/stop, and click-to-select — reusing only existing commands and snapshot data.

**Architecture:** New pure module `active_cues.mjs` flattens `(show, live)` into ordered rows covering both cue lists and button-set embedded cues. `sidebar.js` renders header + rows from that module, posting existing bridge commands. `dev_server.py` gains live-mutating command handlers so an offline CDP probe can exercise the tab. No core, bridge, or persistence changes.

**Tech Stack:** Preact + htm (via `/vendor`), pure ES modules with `node:test`, Python `http.server` dev stand-in, Chrome headless CDP probe.

## Global Constraints

- UI-only: no edits under `core/`, `host/src/`, or show persistence. Only `host/data/ui/**` and `host/tools/dev_server.py` + a new probe.
- Every source file starts with `// SPDX-License-Identifier: GPL-3.0` (`.py`: `# SPDX-License-Identifier: GPL-3.0`).
- No product names (e.g. "QLab") in code or comments (docs are fine).
- Node UI suite is run with `node --test` from `host/data/ui/`; it currently passes 48 tests.
- Commands are posted via `postCmd(cmd, body)` from `/api.js`. Reuse existing commands only: `pause`, `resume`, `panic`, `pause_cue`, `resume_cue`, `stop_cue`, `seek_cue`, `select`, `set_active_list`.
- Sidebar tab does NOT auto-switch on GO (slice 1 sticky decision).

---

### Task 1: Pure `active_cues.mjs` — flatten live cues into ordered rows

**Files:**
- Create: `host/data/ui/active_cues.mjs`
- Test: `host/data/ui/active_cues.test.mjs`

**Interfaces:**
- Consumes: show JSON shape (`show.lists[].cues[]` with `children`; `show.button_sets[].layout[]` slots with `cue_ref` or embedded `cue`) and the store `live` map (`{ [cueId]: {state, paused, progress, position} }`).
- Produces:
  - `flattenActive(show, live)` → `Array<{cue, depth, listId|null}>` in show order. A cue is included iff `cue.id in live`. Group cues that are live get a row; their live descendants follow, `depth` incremented per real nesting level. Button-set embedded cues (slot has `cue`, not `cue_ref`) are appended after all list rows, `depth: 0`, `listId: null`. Slots with `cue_ref` are skipped (already covered by the list walk).
  - `listOfCue(show, id)` → owning `list.id` string, or `null` if the cue is not in any list (button-set embedded cue).

- [ ] **Step 1: Write the failing test**

```javascript
// host/data/ui/active_cues.test.mjs
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { flattenActive, listOfCue } from "./active_cues.mjs";

const show = {
  lists: [{
    id: "L", cues: [
      { id: "c1", number: "1", name: "Intro", children: [] },
      { id: "g1", number: "2", name: "Scene", group_mode: "timeline", children: [
        { id: "g1a", number: "2.1", name: "Bed", children: [] },
        { id: "g1b", number: "2.2", name: "Hit", children: [] },
      ] },
    ],
  }],
  button_sets: [{
    id: "SET1", layout: [
      { page: 0, row: 0, col: 0, cue_ref: "c1" },
      { page: 0, row: 1, col: 0, cue: { id: "own1", number: "9", name: "Blip", children: [] } },
    ],
  }],
};

test("flattenActive: only live cues, in show order", () => {
  const rows = flattenActive(show, { c1: {}, g1b: {} });
  assert.deepEqual(rows.map(r => r.cue.id), ["c1", "g1b"]);
});

test("flattenActive: live group nests live children with depth", () => {
  const rows = flattenActive(show, { g1: {}, g1a: {}, g1b: {} });
  assert.deepEqual(rows.map(r => [r.cue.id, r.depth]),
    [["g1", 0], ["g1a", 1], ["g1b", 1]]);
});

test("flattenActive: button-set embedded cue included, cue_ref skipped", () => {
  const rows = flattenActive(show, { own1: {} });
  assert.deepEqual(rows.map(r => r.cue.id), ["own1"]);
  assert.equal(rows[0].depth, 0);
  assert.equal(rows[0].listId, null);
});

test("flattenActive: empty live -> empty", () => {
  assert.deepEqual(flattenActive(show, {}), []);
});

test("listOfCue: list cue -> list id; button-set cue -> null", () => {
  assert.equal(listOfCue(show, "g1b"), "L");
  assert.equal(listOfCue(show, "own1"), null);
  assert.equal(listOfCue(show, "nope"), null);
});
```

- [ ] **Step 2: Run test to verify it fails**

Run (from `host/data/ui/`): `node --test active_cues.test.mjs`
Expected: FAIL — cannot find module `./active_cues.mjs`.

- [ ] **Step 3: Write minimal implementation**

```javascript
// host/data/ui/active_cues.mjs
// SPDX-License-Identifier: GPL-3.0
// Pure flatten of running cues for the Active Cues sidebar tab: no Preact, no DOM.

export function flattenActive(show, live) {
  const rows = [];
  const walk = (cues, depth) => {
    for (const c of cues) {
      const isLive = !!live[c.id];
      if (isLive) rows.push({ cue: c, depth, listId: undefined });
      // Descend only under a live group, so a stopped group hides its subtree.
      if (isLive && c.children && c.children.length) walk(c.children, depth + 1);
    }
  };
  for (const l of (show.lists || [])) {
    const start = rows.length;
    walk(l.cues || [], 0);
    for (let i = start; i < rows.length; i++) rows[i].listId = l.id;
  }
  for (const set of (show.button_sets || [])) {
    for (const slot of (set.layout || [])) {
      if (slot.cue && live[slot.cue.id]) rows.push({ cue: slot.cue, depth: 0, listId: null });
    }
  }
  return rows;
}

export function listOfCue(show, id) {
  for (const l of (show.lists || [])) {
    const walk = (cues) => {
      for (const c of cues) {
        if (c.id === id) return true;
        if (walk(c.children || [])) return true;
      }
      return false;
    };
    if (walk(l.cues || [])) return l.id;
  }
  return null;
}
```

- [ ] **Step 4: Run test to verify it passes**

Run (from `host/data/ui/`): `node --test active_cues.test.mjs`
Expected: PASS — 5 tests.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/active_cues.mjs host/data/ui/active_cues.test.mjs
git commit -m "feat(ui): pure flattenActive/listOfCue for Active Cues tab"
```

---

### Task 2: Active Cues panel in `sidebar.js` (header + rows + controls)

**Files:**
- Modify: `host/data/ui/sidebar.js` (add imports, `ActiveCuesPanel`, wire the `active` tab branch at lines 98-99)
- Modify: `host/data/ui/strings.json` (add strings after `active_cues_soon` at line 88)

**Interfaces:**
- Consumes: `flattenActive` from Task 1; `formatMs` from `./timefmt.mjs`; `postCmd` from `/api.js` (already imported in sidebar.js); the `st` object already passed to `Sidebar` (`st.show`, `st.live`, `st.durations`, `st.activeListId`).
- Produces: `ActiveCuesPanel({ st })` rendered inside `Sidebar` when `tab === "active"`.

- [ ] **Step 1: Add strings**

Edit `host/data/ui/strings.json`. The line `"active_cues_soon": "Active Cues — coming soon",` (line 88) stays (harmless). Add immediately after it:

```json
  "active_none": "No active cues",
  "pause_all": "Pause All",
  "resume_all": "Resume All",
  "stop_all": "Stop All",
```

- [ ] **Step 2: Add imports at top of `sidebar.js`**

After the existing imports (line 4, `import { postCmd } from "/api.js";`), add:

```javascript
import { flattenActive } from "/active_cues.mjs";
import { formatMs } from "/timefmt.mjs";
```

(`listOfCue` stays in `active_cues.mjs` — it is exercised by the Task 1 test — but the panel does not need it: `flattenActive` already carries `listId` on each row.)

- [ ] **Step 3: Add the `ActiveCuesPanel` component**

Insert this above the `export function Sidebar` line (currently line 86) in `sidebar.js`:

```javascript
// Remaining time for a live cue: finite duration -> duration - elapsed; else the
// elapsed position (open-ended cue). Blank if neither is known.
function remainingLabel(cue, live, durations) {
  const dur = durations[cue.id];
  if (dur != null && live.position != null) return formatMs(Math.max(0, dur - live.position));
  if (dur != null && live.progress != null) return formatMs(Math.max(0, dur * (1 - live.progress)));
  if (live.position != null) return formatMs(live.position);
  return "";
}

// A row is scrubbable only with a finite duration; loops/open-ended show a
// visual-only bar (matches the cuelist row behavior).
function acSeekable(cue, durations) { return durations[cue.id] != null; }
function acPct(live) {
  return live && live.progress != null ? (live.progress * 100).toFixed(1) : "0";
}

function onActiveSeekDown(cue, durations) {
  return (e) => {
    const dur = durations[cue.id];
    if (dur == null) return;
    e.preventDefault(); e.stopPropagation();
    const track = e.currentTarget;
    const bar = track.querySelector(".progress");
    const rect = track.getBoundingClientRect();
    let ratio = 0;
    const move = (ev) => {
      ratio = Math.min(1, Math.max(0, (ev.clientX - rect.left) / rect.width));
      if (bar) bar.style.width = (ratio * 100).toFixed(1) + "%";
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: cue.id, position_ms: Math.round(ratio * dur) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
}

function ActiveCueRow({ row, st }) {
  const { cue, depth, listId } = row;
  const live = st.live[cue.id] || {};
  const paused = !!live.paused;
  const seekable = acSeekable(cue, st.durations);
  const selectRow = () => {
    // Button-set embedded cues are not in any list -> no playhead to move.
    if (listId === null) return;
    if (listId && listId !== st.activeListId) postCmd("set_active_list", { list_id: listId });
    postCmd("select", { cue_id: cue.id });
  };
  return html`<div class=${"ac-row" + (paused ? " paused" : "")} onClick=${selectRow}>
    <div class="ac-main">
      <span class="ac-indent" style=${`width:${depth * 14}px`}></span>
      <span class=${"ac-state" + (paused ? " paused" : " running")}></span>
      <span class="ac-num">${cue.number}</span>
      <span class="ac-name">${cue.name}</span>
      <span class="ac-remain">${remainingLabel(cue, live, st.durations)}</span>
      <button class="ac-btn" title=${paused ? S.resume : S.pause}
        onClick=${(e) => { e.stopPropagation();
          postCmd(paused ? "resume_cue" : "pause_cue", { cue_id: cue.id }); }}>
        ${paused ? "▶" : "⏸"}</button>
      <button class="ac-btn" title=${S.stop}
        onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}>⏹</button>
    </div>
    <div class=${"ac-track" + (seekable ? "" : " loop")}
      onPointerDown=${seekable ? onActiveSeekDown(cue, st.durations) : null}>
      <div class="progress" style=${`width:${acPct(live)}%`}></div>
    </div>
  </div>`;
}

export function ActiveCuesPanel({ st }) {
  const rows = flattenActive(st.show || { lists: [], button_sets: [] }, st.live || {});
  const anyLive = rows.length > 0;
  return html`<div class="sidebar-body ac-body">
    <div class="ac-header">
      <button disabled=${!anyLive} onClick=${() => postCmd("pause")}>${S.pause_all}</button>
      <button disabled=${!anyLive} onClick=${() => postCmd("resume")}>${S.resume_all}</button>
      <button disabled=${!anyLive} onClick=${() => postCmd("panic")}>${S.stop_all}</button>
    </div>
    ${anyLive
      ? rows.map((row) => html`<${ActiveCueRow} key=${row.cue.id} row=${row} st=${st} />`)
      : html`<div class="sidebar-empty">${S.active_none}</div>`}
  </div>`;
}
```

- [ ] **Step 4: Wire the panel into `Sidebar`**

Replace the `active` tab branch in `Sidebar` (currently lines 98-99):

```javascript
    ${tab === "active"
      ? html`<div class="sidebar-body sidebar-empty">${S.active_cues_soon}</div>`
```

with:

```javascript
    ${tab === "active"
      ? html`<${ActiveCuesPanel} st=${st} />`
```

- [ ] **Step 5: Run the node suite to confirm no regressions**

Run (from `host/data/ui/`): `node --test`
Expected: PASS — 53 tests (48 prior + 5 from Task 1). `sidebar.js` has no node test (DOM component); this step only guards the pure modules.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/sidebar.js host/data/ui/strings.json
git commit -m "feat(ui): Active Cues sidebar panel (transport + scrub + select)"
```

---

### Task 3: Styles for the Active Cues panel

**Files:**
- Modify: `host/data/ui/styles.css` (append after the sidebar block, around line 264)

**Interfaces:**
- Consumes: class names emitted in Task 2 (`ac-body`, `ac-header`, `ac-row`, `ac-main`, `ac-indent`, `ac-state`, `ac-num`, `ac-name`, `ac-remain`, `ac-btn`, `ac-track`). Reuses existing `.progress` rule.

- [ ] **Step 1: Append styles**

Add to `host/data/ui/styles.css` after the `.sidebar-new:disabled` rule (line 264):

```css
.ac-header { display: flex; gap: 4px; padding: 4px; }
.ac-header button { flex: 1; background: #2a2a2a; color: #ccc; border: 1px solid #444;
  padding: 5px; cursor: pointer; border-radius: 3px; font-size: 11px; }
.ac-header button:disabled { opacity: 0.4; cursor: default; }
.ac-row { padding: 3px 4px; border-radius: 3px; cursor: pointer; }
.ac-row:hover { background: #2a2a2a; }
.ac-row.paused { opacity: 0.7; }
.ac-main { display: flex; align-items: center; gap: 6px; }
.ac-indent { display: inline-block; flex: none; }
.ac-state { width: 8px; height: 8px; border-radius: 50%; flex: none; }
.ac-state.running { background: #3a5; }
.ac-state.paused { background: #cc3; }
.ac-num { color: #888; min-width: 24px; }
.ac-name { flex: 1; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.ac-remain { color: #aaa; font-variant-numeric: tabular-nums; font-size: 11px; }
.ac-btn { background: none; border: none; color: var(--dim); cursor: pointer; padding: 0 2px; }
.ac-btn:hover { color: var(--text); }
.ac-track { position: relative; height: 4px; margin: 3px 0 1px; background: #333;
  border-radius: 2px; cursor: pointer; }
.ac-track.loop { cursor: default; }
.ac-track .progress { position: absolute; left: 0; top: 0; bottom: 0; background: #3a5;
  border-radius: 2px; pointer-events: none; }
```

- [ ] **Step 2: Commit**

```bash
git add host/data/ui/styles.css
git commit -m "feat(ui): styles for Active Cues panel"
```

---

### Task 4: `dev_server.py` — reflect live-transport commands for the probe (isolated, no default-fixture change)

**Files:**
- Modify: `host/tools/dev_server.py` (add `TICK_IDS` global near `GENERATION` line 15; SSE ticker lines 277-281; `do_POST` handler chain after the `seek_cue` block line 336)

**Interfaces:**
- Consumes: existing `SNAPSHOT`, `LOCK`, `GENERATION`, command dispatch pattern.
- Produces: offline reflection of `pause_cue`/`resume_cue`/`stop_cue`/`pause`/`resume`/`panic` plus a dev-only `_set_live` command that the Task 5 probe uses to install its own live hierarchy at runtime — **so the default `SNAPSHOT` (`live=[g1b]`, `g1` stopped, ticker=`c1`) is left byte-identical and the manual seek probes (`probe_seek_row/ruler/armed`, which assume that default and do not start their own server) are unaffected.**

**Why not seed the hierarchy statically:** `probe_seek_armed` and `probe_seek_ruler` require `g1` to be a *stopped* timeline group (no playhead). Seeding `g1` live in the shared default would break them. And the hardcoded `c1` ticker resurrects any cue that a stop/panic removed from `live`, so the ticker must be driven off the live set. Both are solved without touching the default fixture.

- [ ] **Step 1: Add a `TICK_IDS` global (default preserves current behavior)**

After `GENERATION = 0 ...` (line 15) add:

```python
# Cue ids the SSE ticker drives with cue_progress. Defaults to the historical
# ["c1"] so every existing probe behaves identically; _set_live/transport
# handlers below rewrite it so stopped/paused cues are not resurrected by a tick.
TICK_IDS = ["c1"]
```

- [ ] **Step 2: Drive the ticker off `TICK_IDS`**

In `do_GET`'s SSE branch, change the ticker loop (line 277) from:

```python
                        for cid in ("c1",):
```

to:

```python
                        for cid in list(TICK_IDS):
```

Leave the `cue_progress` body (`list_id`/`progress`/`position`) unchanged. With the default `TICK_IDS=["c1"]` this is a no-op for existing probes.

- [ ] **Step 3: Add the transport + `_set_live` POST handlers**

In `do_POST`, add `TICK_IDS` to the `global` line (currently `global LAST_POST, GENERATION` near line 300) → `global LAST_POST, GENERATION, TICK_IDS`. Then, after the `elif cmd.get("cmd") == "seek_cue":` block (ends line 336) and before `elif cmd.get("cmd") == "add_list":` (line 337), insert:

```python
            elif cmd.get("cmd") == "_set_live":
                # Dev-only: install a live hierarchy for the Active Cues probe
                # without touching the default fixture. entries: [{cue_id,paused?}].
                entries = cmd.get("entries", [])
                SNAPSHOT["live"] = [{"cue_id": e["cue_id"], "state": "running",
                                     "paused": e.get("paused", False)} for e in entries]
                TICK_IDS[:] = [e["cue_id"] for e in entries
                               if not e.get("paused") and e["cue_id"] in SNAPSHOT["durations"]]
                GENERATION += 1
            elif cmd.get("cmd") in ("pause_cue", "resume_cue"):
                cid = cmd.get("cue_id", "")
                paused = cmd.get("cmd") == "pause_cue"
                for l in SNAPSHOT["live"]:
                    if l.get("cue_id") == cid:
                        l["paused"] = paused
                # A paused cue must not be re-ticked (a tick would reset it to running).
                if paused and cid in TICK_IDS:
                    TICK_IDS.remove(cid)
                elif not paused and cid not in TICK_IDS and cid in SNAPSHOT["durations"]:
                    TICK_IDS.append(cid)
                GENERATION += 1
            elif cmd.get("cmd") == "stop_cue":
                cid = cmd.get("cue_id", "")
                SNAPSHOT["live"] = [l for l in SNAPSHOT["live"] if l.get("cue_id") != cid]
                if cid in TICK_IDS:
                    TICK_IDS.remove(cid)
                GENERATION += 1
            elif cmd.get("cmd") in ("pause", "resume"):
                paused = cmd.get("cmd") == "pause"
                for l in SNAPSHOT["live"]:
                    l["paused"] = paused
                if paused:
                    TICK_IDS.clear()
                else:
                    TICK_IDS[:] = [l["cue_id"] for l in SNAPSHOT["live"]
                                   if l["cue_id"] in SNAPSHOT["durations"]]
                GENERATION += 1
            elif cmd.get("cmd") == "panic":
                SNAPSHOT["live"] = []
                TICK_IDS.clear()
                GENERATION += 1
```

Note: these handlers only fire when their command is posted. No existing probe posts `pause_cue`/`stop_cue`/`pause`/`panic`/`_set_live`, so they are inert for `probe_sidebar_lists`, `probe_button_sets`, and the seek probes.

- [ ] **Step 4: Verify `select` is already reflected**

Confirm the existing `elif cmd.get("cmd") == "select":` block (line 309) is present and sets `SNAPSHOT["playheads"]["L"]`. No change needed; read-only check.

- [ ] **Step 5: Smoke the dev_server boots**

Run: `python host/tools/dev_server.py` in the background, then
`curl -s -X POST -H "Content-Type: application/json" -d '{"cmd":"_set_live","entries":[{"cue_id":"c1"},{"cue_id":"g1"},{"cue_id":"g1a"},{"cue_id":"g1b"}]}' http://127.0.0.1:8765/api/cmd`
(the POST route; `do_POST` ignores the path and dispatches on `cmd`) returns `{"ok": true}` and prints `cmd:` to the server log. Then `curl -s -X POST -d '{"cmd":"panic"}' http://127.0.0.1:8765/api/cmd` also returns `{"ok": true}`. Stop the server.
Expected: no exception; `GENERATION` bumps on each.

- [ ] **Step 6: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(ui): dev_server reflects live transport via _set_live + TICK_IDS"
```

---

### Task 5: CDP probe `probe_active_cues.py`

**Files:**
- Create: `tools/debug/probe_active_cues.py`

**Interfaces:**
- Consumes: the running dev_server (Task 4) and the rendered Active Cues tab (Tasks 2-3). Models `tools/debug/probe_sidebar_lists.py` structure exactly (own dev_server, Chrome headless, `send`/`ev`/`click_text` helpers).

- [ ] **Step 1: Write the probe**

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del panel Active Cues del sidebar:
#   - la pestana Active Cues muestra la cabecera Pause/Resume/Stop All y filas .ac-row
#   - hierarchy: g1 (grupo) con g1a/g1b indentadas + c1 al nivel raiz
#   - filas con barra: c1/g1a/g1b arrastrable (duracion finita), g1 visual-only (.loop)
#   - pausar una cue conmuta el boton a play y aplica .paused
#   - Stop en una cue quita su fila
#   - clicar una fila mueve el playhead de la cuelist (select)
#   - Stop All vacia la lista -> estado "No active cues", botones deshabilitados
#   - sin errores de pagina
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9337
PROFILE = os.path.join(HERE, "cdp_profile_active")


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


def click_text(ws, selector, label):
    return ev(ws, f"""(() => {{
      const b = [...document.querySelectorAll({json.dumps(selector)})]
        .find(x => x.textContent.trim() === {json.dumps(label)});
      if (b) {{ b.click(); return true; }} return false;
    }})()""")


def post(cmd):   # drive the dev_server directly (installs the live hierarchy)
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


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
            # wait for the snapshot to populate the cuelist, not just the static tabs
            if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
                break
            time.sleep(0.1)
        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")

        # Install a live hierarchy at runtime (default fixture keeps g1 stopped for
        # the seek probes). c1 leaf + group g1 with children g1a/g1b.
        post({"cmd": "_set_live", "entries": [
            {"cue_id": "c1"}, {"cue_id": "g1"}, {"cue_id": "g1a"}, {"cue_id": "g1b"}]})
        time.sleep(0.5)

        out = {}
        # switch to the Active Cues tab
        click_text(ws, ".sidebar-tabs button", "Active Cues"); time.sleep(0.4)

        out["header_labels"] = ev(ws, "[...document.querySelectorAll('.ac-header button')].map(b=>b.textContent.trim())")
        out["header_enabled"] = ev(ws, "[...document.querySelectorAll('.ac-header button')].every(b=>!b.disabled)")
        out["row_ids"] = ev(ws, "[...document.querySelectorAll('.ac-row .ac-num')].map(b=>b.textContent.trim())")
        # hierarchy: the two children carry a nonzero indent, top-level cues zero
        out["indents"] = ev(ws, "[...document.querySelectorAll('.ac-row')].map(r=>parseInt(r.querySelector('.ac-indent').style.width)||0)")
        # g1 (indefinite group) has a visual-only .loop track; finite leaves do not
        out["group_track_loop"] = ev(ws, """(() => {
          const rows=[...document.querySelectorAll('.ac-row')];
          const g=rows.find(r=>r.querySelector('.ac-num').textContent.trim()==='3');
          return !!(g && g.querySelector('.ac-track.loop')); })()""")

        # pause the first row (c1) -> button flips to play, row gets .paused
        ev(ws, "document.querySelectorAll('.ac-row')[0].querySelectorAll('.ac-btn')[0].click()"); time.sleep(0.4)
        out["first_paused_class"] = ev(ws, "document.querySelectorAll('.ac-row')[0].classList.contains('paused')")
        out["first_btn_is_play"] = ev(ws, "document.querySelectorAll('.ac-row')[0].querySelectorAll('.ac-btn')[0].textContent.trim()==='▶'")

        # click a list row (c1) -> moves the cuelist playhead to it
        ev(ws, "document.querySelectorAll('.ac-row')[0].click()"); time.sleep(0.4)
        out["playhead_after_click"] = ev(ws, "(() => { const r=document.querySelector('tr.cue.playhead'); return r ? r.getAttribute('data-cue-id') : null; })()")

        # stop the first visible row -> it disappears
        rows_before = ev(ws, "document.querySelectorAll('.ac-row').length")
        ev(ws, "document.querySelectorAll('.ac-row')[0].querySelectorAll('.ac-btn')[1].click()"); time.sleep(0.4)
        out["rows_dropped_on_stop"] = ev(ws, "document.querySelectorAll('.ac-row').length") < rows_before

        # Stop All -> empty state, header disabled
        click_text(ws, ".ac-header button", "Stop All"); time.sleep(0.4)
        out["empty_after_stopall"] = ev(ws, "!!document.querySelector('.ac-body .sidebar-empty')")
        out["header_disabled_empty"] = ev(ws, "[...document.querySelectorAll('.ac-header button')].every(b=>b.disabled)")

        out["errors"] = ev(ws, "window.__errs")
        out["PASS"] = (
            out["header_labels"] == ["Pause All", "Resume All", "Stop All"]
            and out["header_enabled"]
            and out["row_ids"] == ["1", "3", "3.1", "3.2"]
            and out["indents"] == [0, 0, 14, 14]
            and out["group_track_loop"]
            and out["first_paused_class"] and out["first_btn_is_play"]
            and out["playhead_after_click"] == "c1"
            and out["rows_dropped_on_stop"]
            and out["empty_after_stopall"] and out["header_disabled_empty"]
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

Run: `python tools/debug/probe_active_cues.py`
Expected: prints JSON with `"PASS": true`, exit 0.

If `row_ids`/`indents` mismatch, the show order or hierarchy in `flattenActive` is wrong — fix Task 1, not the assertion. If `playhead_after_click` is null, verify the cuelist marks the playhead row with `tr.cue.playhead` + `data-cue-id` (it does — `app.js:403,369`); adjust the selector only if the real markup differs.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_active_cues.py
git commit -m "test(ui): CDP probe for Active Cues panel"
```

---

### Task 6: Deploy to the installed plugin + user smoke

**Files:**
- Copy (no source change): the 5 changed UI files to the installed `data\ui\`.

**Interfaces:**
- Consumes: `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\` (install target from state.md).

- [ ] **Step 1: Confirm the UI suite and probe are green**

Run (from `host/data/ui/`): `node --test` → 53 pass.
Run: `python tools/debug/probe_active_cues.py` → `"PASS": true`.
Run (regression): `python tools/debug/probe_sidebar_lists.py` and `python tools/debug/probe_button_sets.py` → both `"PASS": true`. These start their own dev_server with the **unchanged** default `SNAPSHOT` (Task 4 added only inert handlers + a `TICK_IDS` default of `["c1"]`), so no behavior changed for them; this run is a guard, not a reconciliation. The manual seek probes (`probe_seek_row/ruler/armed`) likewise see the default fixture unchanged.

- [ ] **Step 2: Copy the UI files to the installed plugin**

No plugin rebuild needed (UI-only; no `.dll` change). Copy these to `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`:
`active_cues.mjs`, `sidebar.js`, `strings.json`, `styles.css`. (`active_cues.test.mjs` is dev-only, do not deploy.)

```powershell
$dst = "$env:ProgramData\obs-studio\plugins\spectra-obs\data\ui"
foreach ($f in "active_cues.mjs","sidebar.js","strings.json","styles.css") {
  Copy-Item "host\data\ui\$f" "$dst\$f" -Force
}
```

- [ ] **Step 3: Relaunch OBS and hand off for smoke**

Relaunch OBS (Steam). Ask the user to smoke: open the show, GO some cues (including a group), switch the sidebar to Active Cues, and verify: rows appear with hierarchy, pause/resume toggles, scrub seeks, remaining time counts down, click selects the cue in the cuelist, Stop removes a row, and the three global buttons work. No commit for this task (deploy only).

- [ ] **Step 4: On smoke OK, record the slice**

Update `state.md`: tick slice 3 in the sidebar TODO, add a History entry for this session, note the slice-3 close and that the sidebar effort is complete. Commit `docs: record slice 3 execution (Active Cues)`.
