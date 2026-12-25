# Layout Ergonomics Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Paneles inspector e inferior redimensionables y ocultables, target legible por ambos extremos, y drag & drop de cues para reordenar y (des)anidar de grupos — todo UI-only.

**Architecture:** Preferencias de layout en `localStorage` (clave `spectra.layout`), aplicadas como CSS custom properties (`--inspector-w`, `--bottom-h`) sobre `.app`. Dos módulos puros node-testables (`layout.mjs`, `dnd_drop.mjs`) concentran la lógica; `app.js` cablea divisores pointer-based, toggles y drag & drop. Sin C++ ni rebuild de dll.

**Tech Stack:** Preact + htm (sin build), ES modules servidos por el bridge. Verificación offline: `node --test`, `node --check`, y sonda CDP (headless Chrome) contra `host/tools/dev_server.py`, afirmando comandos emitidos vía `GET /api/lastpost`.

## Global Constraints

- Cabecera SPDX en cada archivo nuevo: `// SPDX-License-Identifier: GPL-3.0`.
- Sin nombres de producto (QLab, etc.) en el código; en docs sí vale.
- Módulos puros sin Preact ni DOM: node-testables con `node:test` + `node:assert/strict`.
- El backend `move_cue` NO se toca: `MoveCueCommand::apply` quita-y-luego-inserta (`core/include/spectra/commands.h:81-84`); el `index` se interpreta en la lista ya sin la cue arrastrada.
- Un solo `move_cue` por gesto de arrastre (un undo por gesto).
- Persistir tamaños solo al soltar el divisor, no en cada frame.
- Defaults (tamaños actuales): inspector 320px, bottom 220px, ambos visibles.

---

## File Structure

- Create: `host/data/ui/layout.mjs` — puro: defaults, parse/serialize de la clave localStorage, clamps de tamaño.
- Create: `host/data/ui/layout.test.mjs` — tests node de `layout.mjs`.
- Create: `host/data/ui/dnd_drop.mjs` — puro: `findCue`, `isSelfOrDescendant`, `computeMove` (destino + off-by-one + guard).
- Create: `host/data/ui/dnd_drop.test.mjs` — tests node de `dnd_drop.mjs`.
- Modify: `host/data/ui/app.js` — carga/guardado de layout; divisores; toggles; middle-ellipsis en target; wiring de drag & drop.
- Modify: `host/data/ui/styles.css` — divisores, panel inferior con altura propia, target dos spans, clases de drop.
- Create: `docs/archive/smoke-test-layout-ergonomics.md` — checklist del smoke manual en OBS.
- Create (scratchpad, no commit): `scratchpad/cdp.mjs`, `scratchpad/probe_*.mjs` — sonda CDP.

---

## Task 1: `layout.mjs` (módulo puro de persistencia y clamps)

**Files:**
- Create: `host/data/ui/layout.mjs`
- Test: `host/data/ui/layout.test.mjs`

**Interfaces:**
- Produces:
  - `LAYOUT_KEY: string` = `"spectra.layout"`
  - `LAYOUT_DEFAULTS: { inspectorWidth:number, bottomHeight:number, inspectorHidden:boolean, bottomHidden:boolean }`
  - `clampInspectorWidth(w:number, windowWidth?:number): number`
  - `clampBottomHeight(h:number): number`
  - `parseLayout(raw:string|null): {inspectorWidth,bottomHeight,inspectorHidden,bottomHidden}`
  - `serializeLayout(layout): string`

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/layout.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { LAYOUT_DEFAULTS, clampInspectorWidth, clampBottomHeight, parseLayout, serializeLayout } from "./layout.mjs";

test("clampInspectorWidth: absolute clamp 220..600", () => {
  assert.equal(clampInspectorWidth(100), 220);
  assert.equal(clampInspectorWidth(999), 600);
  assert.equal(clampInspectorWidth(400), 400);
});
test("clampInspectorWidth: window clamp keeps 320px for the cuelist", () => {
  // window 700 → inspector max = 700 - 320 = 380
  assert.equal(clampInspectorWidth(600, 700), 380);
  // narrow window can't go below the absolute min 220
  assert.equal(clampInspectorWidth(600, 400), 220);
});
test("clampBottomHeight: clamp 120..500", () => {
  assert.equal(clampBottomHeight(10), 120);
  assert.equal(clampBottomHeight(9999), 500);
  assert.equal(clampBottomHeight(300), 300);
});
test("parseLayout: null/garbage returns defaults", () => {
  assert.deepEqual(parseLayout(null), LAYOUT_DEFAULTS);
  assert.deepEqual(parseLayout("not json"), LAYOUT_DEFAULTS);
});
test("parseLayout: partial object fills + clamps", () => {
  const l = parseLayout(JSON.stringify({ inspectorWidth: 999, bottomHidden: true }));
  assert.equal(l.inspectorWidth, 600);
  assert.equal(l.bottomHeight, LAYOUT_DEFAULTS.bottomHeight);
  assert.equal(l.inspectorHidden, false);
  assert.equal(l.bottomHidden, true);
});
test("serializeLayout round-trips through parseLayout", () => {
  const l = { inspectorWidth: 400, bottomHeight: 300, inspectorHidden: true, bottomHidden: false };
  assert.deepEqual(parseLayout(serializeLayout(l)), l);
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL (`Cannot find module ./layout.mjs`).

- [ ] **Step 3: Write the implementation**

Create `host/data/ui/layout.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Pure layout persistence + size clamps: no Preact, no DOM, node-testable.

export const LAYOUT_KEY = "spectra.layout";
export const LAYOUT_DEFAULTS = {
  inspectorWidth: 320, bottomHeight: 220, inspectorHidden: false, bottomHidden: false,
};

const INSP_MIN = 220, INSP_MAX = 600, CUELIST_MIN = 320;
const BOTTOM_MIN = 120, BOTTOM_MAX = 500;

// Absolute clamp always; if windowWidth is given, also keep CUELIST_MIN free
// for the cue list (but never below the absolute minimum).
export function clampInspectorWidth(w, windowWidth) {
  let v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.inspectorWidth;
  v = Math.max(INSP_MIN, Math.min(INSP_MAX, v));
  if (Number.isFinite(windowWidth))
    v = Math.min(v, Math.max(INSP_MIN, windowWidth - CUELIST_MIN));
  return v;
}

export function clampBottomHeight(h) {
  const v = Number.isFinite(h) ? h : LAYOUT_DEFAULTS.bottomHeight;
  return Math.max(BOTTOM_MIN, Math.min(BOTTOM_MAX, v));
}

export function parseLayout(raw) {
  let o = {};
  if (raw) { try { o = JSON.parse(raw) || {}; } catch { o = {}; } }
  return {
    inspectorWidth: clampInspectorWidth(o.inspectorWidth),
    bottomHeight: clampBottomHeight(o.bottomHeight),
    inspectorHidden: o.inspectorHidden === true,
    bottomHidden: o.bottomHidden === true,
  };
}

export function serializeLayout(l) {
  return JSON.stringify({
    inspectorWidth: l.inspectorWidth, bottomHeight: l.bottomHeight,
    inspectorHidden: l.inspectorHidden, bottomHidden: l.bottomHidden,
  });
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS (6 tests).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "feat(ui): layout.mjs — layout persistence + size clamps"
```

---

## Task 2: Persistencia + inspector redimensionable

**Files:**
- Modify: `host/data/ui/app.js` (imports; `uiState.layout`; `setLayout`; `--inspector-w` en `.app`; divisor + resize; carga en `boot`)
- Modify: `host/data/ui/styles.css` (`.inspector` width por variable; `.col-divider`)
- Create (scratchpad): `scratchpad/cdp.mjs`, `scratchpad/probe_resize.mjs`

**Interfaces:**
- Consumes: `layout.mjs` (`LAYOUT_KEY`, `parseLayout`, `serializeLayout`, `clampInspectorWidth`)
- Produces (in `app.js`, used by Tasks 3–4): `uiState.layout`, `setLayout(patch, persist)`

- [ ] **Step 1: Extend imports and `uiState` in `app.js`**

Add to the import block (after the `timefmt.mjs` import, `app.js:9`):

```js
import { LAYOUT_KEY, LAYOUT_DEFAULTS, parseLayout, serializeLayout, clampInspectorWidth, clampBottomHeight } from "/layout.mjs";
```

Replace the `uiState` line (`app.js:14`):

```js
const uiState = { renumberOpen: false, bottomTab: "buses", zoom: 100, editing: null,
                  layout: { ...LAYOUT_DEFAULTS }, drag: null };
```

Add a setter next to the others (after `setZoom`, `app.js:18`):

```js
function setLayout(patch, persist) {
  Object.assign(uiState.layout, patch);
  if (persist) localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  draw(store.getState());
}
```

- [ ] **Step 2: Load persisted layout at boot**

In `boot()` (`app.js:427`), before `store.subscribe(draw);` add:

```js
  uiState.layout = parseLayout(localStorage.getItem(LAYOUT_KEY));
```

- [ ] **Step 3: Apply width variable and add the inspector divider in `App`**

Replace the `App` function (`app.js:346-358`) with:

```js
function onInspectorResizeDown(e) {
  e.preventDefault();
  const startX = e.clientX, startW = uiState.layout.inspectorWidth;
  const move = (ev) => setLayout({ inspectorWidth: clampInspectorWidth(startW + (startX - ev.clientX)) }, false);
  const up = () => {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  };
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

function App({ st }) {
  const L = uiState.layout;
  const effInspW = clampInspectorWidth(L.inspectorWidth, window.innerWidth);
  return html`<div class="app" style=${`--inspector-w:${effInspW}px;--bottom-h:${L.bottomHeight}px`}>
    <${Transport} st=${st} />
    <div class="main-row">
      <${CueList} st=${st} />
      ${L.inspectorHidden ? null : html`
        <div class="col-divider" onPointerDown=${onInspectorResizeDown}></div>
        <${Inspector} st=${st} store=${store} />`}
    </div>
    <${BottomPanel} st=${st} />
    <${ConfirmModal} st=${st} />
    <${RenumberModal} />
    <${Notice} st=${st} />
  </div>`;
}
```

- [ ] **Step 4: CSS — inspector width by variable + divider**

In `styles.css`, change `.inspector` width (`styles.css:76`) from `width: 320px;` to:

```css
.inspector { width: var(--inspector-w, 320px); flex: none; overflow-y: auto; background: var(--panel);
  border-left: 1px solid var(--border); padding: 10px 12px; }
```

Add after the `.inspector` rules:

```css
.col-divider { flex: none; width: 5px; cursor: ew-resize; background: transparent; }
.col-divider:hover { background: var(--accent); }
```

- [ ] **Step 5: Syntax gate**

Run: `node --check host/data/ui/app.js`
Expected: no output (exit 0).

- [ ] **Step 6: Create the reusable CDP client**

Create `scratchpad/cdp.mjs` (node 24 has global `fetch`/`WebSocket`; launch headless Chrome yourself before running probes):

```js
// SPDX-License-Identifier: GPL-3.0
// Minimal CDP client. Prereq: start dev_server and headless Chrome, e.g.
//   python host/tools/dev_server.py &
//   chrome --headless=new --remote-debugging-port=9222 --user-data-dir=... http://127.0.0.1:8765/ &
let _id = 0;
export async function connect(port = 9222) {
  const targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
  const page = targets.find((t) => t.type === "page");
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((r) => (ws.onopen = r));
  const pending = new Map();
  ws.onmessage = (m) => {
    const msg = JSON.parse(m.data);
    if (msg.id && pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); }
  };
  const send = (method, params = {}) => new Promise((res) => {
    const id = ++_id; pending.set(id, res); ws.send(JSON.stringify({ id, method, params }));
  });
  await send("Runtime.enable");
  // Evaluate an expression, awaiting promises, returning the JS value by JSON round-trip.
  const evalJs = async (expr) => {
    const r = await send("Runtime.evaluate",
      { expression: `JSON.stringify((async()=>{return (${expr})})())`, awaitPromise: true, returnByValue: true });
    // expr may be sync; wrap tolerates both. Parse the resolved JSON.
    const raw = r.result && r.result.value;
    return raw == null ? null : JSON.parse(raw);
  };
  const mouse = (type, x, y) => send("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: 1, clickCount: 1 });
  return { send, evalJs, mouse, close: () => ws.close() };
}
```

- [ ] **Step 7: Probe the inspector resize offline**

Create `scratchpad/probe_resize.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { connect } from "./cdp.mjs";
const c = await connect();
await c.send("Page.navigate", { url: "http://127.0.0.1:8765/" });
await new Promise((r) => setTimeout(r, 800));
// Grab the divider centre and the inspector's starting width.
const before = await c.evalJs(`(() => {
  const d = document.querySelector('.col-divider').getBoundingClientRect();
  const w = document.querySelector('.inspector').getBoundingClientRect().width;
  return { dx: d.x + d.width/2, dy: d.y + d.height/2, w };
})()`);
// Drag the divider 80px to the LEFT → inspector grows by ~80.
await c.mouse("mousePressed", before.dx, before.dy);
await c.mouse("mouseMoved", before.dx - 80, before.dy);
await c.mouse("mouseReleased", before.dx - 80, before.dy);
await new Promise((r) => setTimeout(r, 200));
const after = await c.evalJs(`(() => ({
  w: document.querySelector('.inspector').getBoundingClientRect().width,
  saved: JSON.parse(localStorage.getItem('spectra.layout')),
}))()`);
console.log(JSON.stringify({ before: before.w, after: after.w, saved: after.saved }));
c.close();
```

Run (after starting dev_server + headless Chrome):
`node scratchpad/probe_resize.mjs`
Expected: `after.w` ≈ `before.w + 80` (within a couple px), and `saved.inspectorWidth` equals the new width.

- [ ] **Step 8: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): resizable inspector + layout persistence in localStorage"
```

---

## Task 3: Panel inferior redimensionable (reestructura de altura)

**Files:**
- Modify: `host/data/ui/app.js` (`BottomPanel`: divisor superior; usa `--bottom-h`)
- Modify: `host/data/ui/styles.css` (`.bottom-panel` con altura propia; neutralizar `max-height` interiores; `.row-divider`)
- Create (scratchpad): `scratchpad/probe_bottom.mjs`

**Interfaces:**
- Consumes: `uiState.layout`, `setLayout`, `clampBottomHeight`, `LAYOUT_KEY`, `serializeLayout`

- [ ] **Step 1: Add the top divider + height wrapper in `BottomPanel`**

Replace the `BottomPanel` function (`app.js:330-344`) with:

```js
function onBottomResizeDown(e) {
  e.preventDefault();
  const startY = e.clientY, startH = uiState.layout.bottomHeight;
  const move = (ev) => setLayout({ bottomHeight: clampBottomHeight(startH + (startY - ev.clientY)) }, false);
  const up = () => {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  };
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

function BottomPanel({ st }) {
  const canTimeline = timelineAvailable(st);
  const tab = (uiState.bottomTab === "timeline" && canTimeline) ? "timeline" : "buses";
  return html`
    <div class="row-divider" onPointerDown=${onBottomResizeDown}></div>
    <div class="bottom-panel">
      <div class="bottom-tabs">
        <button class=${tab === "buses" ? "active" : ""}
          onClick=${() => setBottomTab("buses")}>${S.tab_buses}</button>
        ${canTimeline ? html`<button class=${tab === "timeline" ? "active" : ""}
          onClick=${() => setBottomTab("timeline")}>${S.tab_timeline}</button>` : null}
      </div>
      ${tab === "timeline"
        ? html`<${TimelinePanel} st=${st} zoom=${uiState.zoom} setZoom=${setZoom} />`
        : html`<${BusPanel} st=${st} />`}
    </div>`;
}
```

- [ ] **Step 2: CSS — bottom panel owns its height; inner content fills and scrolls**

In `styles.css`:

Add (near the `.bottom-tabs` rules):

```css
.row-divider { height: 5px; cursor: ns-resize; background: transparent; flex: none; }
.row-divider:hover { background: var(--accent); }
.bottom-panel { height: var(--bottom-h, 220px); display: flex; flex-direction: column;
  overflow: hidden; border-top: 1px solid var(--border); }
```

Change `.bus-panel` (`styles.css:104-105`) from `max-height: 220px; overflow-y: auto;` to fill:

```css
.bus-panel { background: var(--panel); padding: 6px 10px; flex: 1; min-height: 0; overflow-y: auto; }
```

Change `.timeline` (`styles.css:130`) to fill and `.tl-scroll` (`styles.css:133`) to drop its cap:

```css
.timeline { display: flex; flex-direction: column; flex: 1; min-height: 0; }
.tl-scroll { overflow-x: auto; overflow-y: auto; flex: 1; min-height: 0; }
```

- [ ] **Step 3: Syntax gate**

Run: `node --check host/data/ui/app.js`
Expected: exit 0.

- [ ] **Step 4: Probe the bottom resize offline**

Create `scratchpad/probe_bottom.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { connect } from "./cdp.mjs";
const c = await connect();
await c.send("Page.navigate", { url: "http://127.0.0.1:8765/" });
await new Promise((r) => setTimeout(r, 800));
const before = await c.evalJs(`(() => {
  const d = document.querySelector('.row-divider').getBoundingClientRect();
  const h = document.querySelector('.bottom-panel').getBoundingClientRect().height;
  return { dx: d.x + d.width/2, dy: d.y + d.height/2, h };
})()`);
await c.mouse("mousePressed", before.dx, before.dy);
await c.mouse("mouseMoved", before.dx, before.dy - 60);   // drag UP → panel grows
await c.mouse("mouseReleased", before.dx, before.dy - 60);
await new Promise((r) => setTimeout(r, 200));
const after = await c.evalJs(`(() => ({
  h: document.querySelector('.bottom-panel').getBoundingClientRect().height,
  saved: JSON.parse(localStorage.getItem('spectra.layout')).bottomHeight,
}))()`);
console.log(JSON.stringify({ before: before.h, after: after.h, saved: after.saved }));
c.close();
```

Run: `node scratchpad/probe_bottom.mjs`
Expected: `after.h` ≈ `before.h + 60`, `saved` equals the new height.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): resizable bottom panel with explicit height + inner fill"
```

---

## Task 4: Paneles ocultables (toggles en Transport)

**Files:**
- Modify: `host/data/ui/app.js` (`Transport`: dos toggles; `App`/`BottomPanel` ya condicionan por `hidden`)
- Modify: `host/data/ui/styles.css` (`.view-toggle.off` atenuado)
- Modify: locale strings (ver Step 2)
- Create (scratchpad): `scratchpad/probe_hide.mjs`

**Interfaces:**
- Consumes: `uiState.layout`, `setLayout`

- [ ] **Step 1: Add the two view toggles to `Transport`**

In `Transport` (`app.js:161-180`), insert before `<span class="file-group">` (`app.js:169`):

```js
    <span class="view-group">
      <button class=${"view-toggle " + (st && uiState.layout.inspectorHidden ? "off" : "on")}
        title=${S.toggle_inspector}
        onClick=${() => setLayout({ inspectorHidden: !uiState.layout.inspectorHidden }, true)}>${S.toggle_inspector}</button>
      <button class=${"view-toggle " + (uiState.layout.bottomHidden ? "off" : "on")}
        title=${S.toggle_bottom}
        onClick=${() => setLayout({ bottomHidden: !uiState.layout.bottomHidden }, true)}>${S.toggle_bottom}</button>
    </span>
```

- [ ] **Step 2: Gate `BottomPanel` on `bottomHidden`**

In `App` (edited in Task 3/2), replace the `<${BottomPanel} st=${st} />` line with:

```js
    ${uiState.layout.bottomHidden ? null : html`<${BottomPanel} st=${st} />`}
```

- [ ] **Step 3: Add strings**

Strings live in a single file `host/data/ui/strings.json`, served statically (the dev_server
serves it too, so the offline probe picks it up automatically — no separate fixture). Add two keys
next to `tab_buses`/`tab_timeline` (`strings.json:62-63`):

```json
  "tab_buses": "Buses",
  "tab_timeline": "Timeline",
  "toggle_inspector": "Inspector",
  "toggle_bottom": "Bottom panel",
```

(no locale `.ini` is involved for UI strings.)

- [ ] **Step 4: CSS — dim the "off" toggle**

Add to `styles.css` (near `.transport button`):

```css
.transport .view-group { display: inline-flex; gap: 6px; margin-left: 8px; }
.transport .view-toggle.off { opacity: 0.45; }
```

- [ ] **Step 5: Syntax gate**

Run: `node --check host/data/ui/app.js`
Expected: exit 0.

- [ ] **Step 6: Probe hide/show offline**

Create `scratchpad/probe_hide.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { connect } from "./cdp.mjs";
const c = await connect();
await c.send("Page.navigate", { url: "http://127.0.0.1:8765/" });
await new Promise((r) => setTimeout(r, 800));
const clickToggle = (i) => c.evalJs(`(() => {
  document.querySelectorAll('.view-toggle')[${i}].click(); return true; })()`);
const present = () => c.evalJs(`(() => ({
  inspector: !!document.querySelector('.inspector'),
  divider: !!document.querySelector('.col-divider'),
  bottom: !!document.querySelector('.bottom-panel'),
  saved: JSON.parse(localStorage.getItem('spectra.layout') || '{}'),
}))()`);
const start = await present();
await clickToggle(0);   // hide inspector
const afterInsp = await present();
await clickToggle(1);   // hide bottom
const afterBottom = await present();
console.log(JSON.stringify({ start, afterInsp, afterBottom }));
c.close();
```

Run: `node scratchpad/probe_hide.mjs`
Expected: `afterInsp.inspector === false` and `afterInsp.divider === false` and `afterInsp.saved.inspectorHidden === true`; `afterBottom.bottom === false` and `afterBottom.saved.bottomHidden === true`.

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css host/data/ui/strings.json
git commit -m "feat(ui): hideable inspector and bottom panels (view toggles)"
```

---

## Task 5: Target legible por ambos extremos (middle-ellipsis)

**Files:**
- Modify: `host/data/ui/app.js` (`CueRow`: markup del `td.target`)
- Modify: `host/data/ui/styles.css` (`td.target` flex + spans)
- Create (scratchpad): `scratchpad/probe_target.mjs`

- [ ] **Step 1: Replace the target cell markup in `CueRow`**

In `CueRow` (`app.js:287`), replace:

```js
      <td class="target">${cue.target || ""}</td>
```

with:

```js
      <td class="target">${targetSpans(cue.target || "")}</td>
```

Add this helper above `CueRow` (before `app.js:240`):

```js
// Middle-truncated path: start shrinks with ellipsis, last path segment stays
// pinned on the right. Non-path targets (no separator) fall back to plain ellipsis.
function targetSpans(target) {
  const i = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
  if (i < 0) return html`<span class="t-full">${target}</span>`;
  return html`<span class="t-start">${target.slice(0, i)}</span><span class="t-end">${target.slice(i)}</span>`;
}
```

- [ ] **Step 2: CSS — two-span middle ellipsis, narrower default**

Replace the `td.target` rule (`styles.css:47-49`) with:

```css
td.target { color: var(--dim); max-width: 150px; }
td.target { display: flex; }
td.target .t-start { flex: 0 1 auto; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
td.target .t-end { flex: 0 0 auto; white-space: nowrap; }
td.target .t-full { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
```

- [ ] **Step 3: Syntax gate**

Run: `node --check host/data/ui/app.js`
Expected: exit 0.

- [ ] **Step 4: Probe target rendering offline**

Create `scratchpad/probe_target.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { connect } from "./cdp.mjs";
const c = await connect();
await c.send("Page.navigate", { url: "http://127.0.0.1:8765/" });
await new Promise((r) => setTimeout(r, 800));
const out = await c.evalJs(`(() => {
  const t = document.querySelector('td.target');
  return { start: t.querySelector('.t-start')?.textContent,
           end: t.querySelector('.t-end')?.textContent,
           full: t.querySelector('.t-full')?.textContent };
})()`);
console.log(JSON.stringify(out));
c.close();
```

Run: `node scratchpad/probe_target.mjs`
Expected: for a path target, `start` = everything up to the last separator and `end` begins with that separator + filename (both non-empty); a non-path target reports `full` set and `start`/`end` null.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): middle-truncate target path (start + filename), narrower column"
```

---

## Task 6: `dnd_drop.mjs` (cálculo de destino del drop)

**Files:**
- Create: `host/data/ui/dnd_drop.mjs`
- Test: `host/data/ui/dnd_drop.test.mjs`

**Interfaces:**
- Produces:
  - `findCue(show, id): cue | null`
  - `isSelfOrDescendant(cue, id): boolean`
  - `computeMove(show, dragId, overId, zone): { list_id, parent_id, index } | null`
    - `zone` ∈ `"before" | "after" | "into"`; returns `null` on invalid drop (descendant guard) or no-op.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/dnd_drop.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { findCue, isSelfOrDescendant, computeMove } from "./dnd_drop.mjs";

// Top level: c1, c2, g1(timeline: c3, c4), c5
const show = { lists: [{ id: "L", cues: [
  { id: "c1", group_mode: "none", children: [] },
  { id: "c2", group_mode: "none", children: [] },
  { id: "g1", group_mode: "timeline", children: [
    { id: "c3", group_mode: "none", children: [] },
    { id: "c4", group_mode: "none", children: [] },
  ] },
  { id: "c5", group_mode: "none", children: [] },
] }] };

test("findCue walks nested groups", () => {
  assert.equal(findCue(show, "c4").id, "c4");
  assert.equal(findCue(show, "nope"), null);
});
test("isSelfOrDescendant", () => {
  assert.equal(isSelfOrDescendant(findCue(show, "g1"), "g1"), true);
  assert.equal(isSelfOrDescendant(findCue(show, "g1"), "c3"), true);
  assert.equal(isSelfOrDescendant(findCue(show, "g1"), "c1"), false);
});
test("reorder DOWN within top level applies off-by-one", () => {
  // Move c1 (index 0) to after c2 (index 1). Visual insert = 2; take_cue removes c1
  // first, so the emitted index is 1.
  assert.deepEqual(computeMove(show, "c1", "c2", "after"),
    { list_id: "L", parent_id: "", index: 1 });
});
test("reorder UP within top level: no off-by-one", () => {
  // Move c5 (index 3) to before c2 (index 1) → index 1, target before source.
  assert.deepEqual(computeMove(show, "c5", "c2", "before"),
    { list_id: "L", parent_id: "", index: 1 });
});
test("drop INTO a group appends as last child", () => {
  assert.deepEqual(computeMove(show, "c1", "g1", "into"),
    { list_id: "L", parent_id: "g1", index: 2 });
});
test("drop OUT of a group to top level", () => {
  // Move c3 to after g1 (top level index 2) → after g1 → index 3.
  assert.deepEqual(computeMove(show, "c3", "g1", "after"),
    { list_id: "L", parent_id: "", index: 3 });
});
test("descendant guard: group into its own child → null", () => {
  assert.equal(computeMove(show, "g1", "c3", "before"), null);
  assert.equal(computeMove(show, "g1", "g1", "into"), null);
});
test("no-op drop returns null", () => {
  // c1 dropped before c2 → visual index 1, same parent, > source 0 → -1 → 0 = source.
  assert.equal(computeMove(show, "c1", "c2", "before"), null);
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node --test host/data/ui/dnd_drop.test.mjs`
Expected: FAIL (`Cannot find module ./dnd_drop.mjs`).

- [ ] **Step 3: Write the implementation**

Create `host/data/ui/dnd_drop.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Pure drop-target calculation for cue drag & drop: no Preact, no DOM.

export function findCue(show, id) {
  for (const l of show.lists) {
    const walk = (cues) => {
      for (const c of cues) {
        if (c.id === id) return c;
        const hit = walk(c.children || []);
        if (hit) return hit;
      }
      return null;
    };
    const hit = walk(l.cues);
    if (hit) return hit;
  }
  return null;
}

// { listId, parentId, index } of id, or null.
function locate(show, id) {
  for (const l of show.lists) {
    const walk = (cues, parentId) => {
      for (let i = 0; i < cues.length; i++) {
        if (cues[i].id === id) return { listId: l.id, parentId, index: i };
        const hit = walk(cues[i].children || [], cues[i].id);
        if (hit) return hit;
      }
      return null;
    };
    const hit = walk(l.cues, "");
    if (hit) return hit;
  }
  return null;
}

export function isSelfOrDescendant(cue, id) {
  if (!cue) return false;
  if (cue.id === id) return true;
  for (const ch of cue.children || []) if (isSelfOrDescendant(ch, id)) return true;
  return false;
}

// Resolve a visual drop (over a row, in a zone) to a move_cue location, applying
// the take-then-insert off-by-one and the descendant/no-op guards.
export function computeMove(show, dragId, overId, zone) {
  const src = locate(show, dragId);
  const over = locate(show, overId);
  const dragCue = findCue(show, dragId);
  const overCue = findCue(show, overId);
  if (!src || !over || !dragCue || !overCue) return null;

  let listId, parentId, index;
  if (zone === "into") {
    if (!(overCue.group_mode && overCue.group_mode !== "none")) return null;
    listId = over.listId; parentId = overCue.id; index = (overCue.children || []).length;
  } else {
    listId = over.listId; parentId = over.parentId;
    index = zone === "after" ? over.index + 1 : over.index;
  }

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

- [ ] **Step 4: Run test to verify it passes**

Run: `node --test host/data/ui/dnd_drop.test.mjs`
Expected: PASS (8 tests).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/dnd_drop.mjs host/data/ui/dnd_drop.test.mjs
git commit -m "feat(ui): dnd_drop.mjs — drop-target calc with off-by-one + descendant guard"
```

---

## Task 7: Cablear el drag & drop en la lista

**Files:**
- Modify: `host/data/ui/app.js` (import; `onRowPointerDown`; `suppressClick`; `CueRow` `<tr>` attrs; escape-cancel)
- Modify: `host/data/ui/styles.css` (`.drop-before/.drop-after/.drop-into`)
- Create (scratchpad): `scratchpad/probe_dnd.mjs`

**Interfaces:**
- Consumes: `dnd_drop.mjs` (`findCue`, `computeMove`), `uiState.drag`

- [ ] **Step 1: Import and add the drag machinery in `app.js`**

Add to the import block:

```js
import { findCue, computeMove } from "/dnd_drop.mjs";
```

Add module-level state and the pointer handler (after `setLayout`, near `app.js:18`):

```js
let suppressClick = false;   // set after a real drag so the trailing click skips select
const DRAG_THRESHOLD = 4;

function dropZoneFor(rect, clientY, isGroup) {
  const rel = (clientY - rect.top) / rect.height;
  if (isGroup) return rel < 0.34 ? "before" : rel > 0.66 ? "after" : "into";
  return rel < 0.5 ? "before" : "after";
}

function onRowPointerDown(e, cue) {
  if (e.button !== 0) return;
  if (e.target.closest(".actions, .group-toggle, input, select, .cell-edit")) return;
  const startX = e.clientX, startY = e.clientY;
  let dragging = false;
  const move = (ev) => {
    if (!dragging) {
      if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < DRAG_THRESHOLD) return;
      dragging = true;
    }
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const row = el && el.closest("tr.cue");
    if (row && row.dataset.cueId) {
      const over = findCue(store.getState().show, row.dataset.cueId);
      const zone = dropZoneFor(row.getBoundingClientRect(), ev.clientY,
                               over && over.group_mode && over.group_mode !== "none");
      uiState.drag = { id: cue.id, overId: row.dataset.cueId, zone };
    } else {
      uiState.drag = { id: cue.id, overId: null, zone: null };
    }
    draw(store.getState());
  };
  const cancel = () => { cleanup(); uiState.drag = null; draw(store.getState()); };
  const up = () => {
    cleanup();
    const d = uiState.drag;
    uiState.drag = null;
    if (dragging && d && d.overId) {
      const target = computeMove(store.getState().show, d.id, d.overId, d.zone);
      if (target) {
        suppressClick = true;
        setTimeout(() => (suppressClick = false), 0);   // don't let the flag stick
        postCmd("move_cue", { cue_id: d.id, location: target });
      }
    }
    draw(store.getState());
  };
  const onKey = (ke) => { if (ke.key === "Escape") cancel(); };
  function cleanup() {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    document.removeEventListener("keydown", onKey);
  }
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
  document.addEventListener("keydown", onKey);
}
```

- [ ] **Step 2: Wire the `<tr>` in `CueRow`**

In `CueRow`, replace the opening `<tr ...>` (`app.js:256`) with:

```js
    <tr class=${cls + (uiState.drag && uiState.drag.overId === cue.id ? " drop-" + uiState.drag.zone : "")}
      style=${rowStyle} data-cue-id=${cue.id}
      onPointerDown=${(e) => onRowPointerDown(e, cue)}
      onClick=${() => { if (suppressClick) return; postCmd("select", { cue_id: cue.id }); }}>
```

- [ ] **Step 3: CSS — drop indicators**

Add to `styles.css`:

```css
tr.cue.drop-before td { box-shadow: inset 0 2px 0 0 var(--accent); }
tr.cue.drop-after td { box-shadow: inset 0 -2px 0 0 var(--accent); }
tr.cue.drop-into td { background: color-mix(in srgb, var(--accent) 22%, transparent); }
```

- [ ] **Step 4: Syntax gate**

Run: `node --check host/data/ui/app.js`
Expected: exit 0.

- [ ] **Step 5: Probe drag & drop offline (asserts the emitted command)**

Create `scratchpad/probe_dnd.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { connect } from "./cdp.mjs";
const c = await connect();
await c.send("Page.navigate", { url: "http://127.0.0.1:8765/" });
await new Promise((r) => setTimeout(r, 800));
const lastPost = () => fetch("http://127.0.0.1:8765/api/lastpost").then((r) => r.json());
// Drag row 0 (c1) onto the lower half of row 1 (c2) → reorder down.
const rects = await c.evalJs(`(() => {
  const rows = [...document.querySelectorAll('tr.cue')];
  return rows.map((r) => { const b = r.getBoundingClientRect();
    return { id: r.dataset.cueId, x: b.x + 20, top: b.y, h: b.height }; });
})()`);
const from = rects[0], to = rects[1];
await c.mouse("mousePressed", from.x, from.top + from.h / 2);
await c.mouse("mouseMoved", to.x, to.top + to.h * 0.7);    // lower half → "after"
await c.mouse("mouseMoved", to.x, to.top + to.h * 0.7);
await c.mouse("mouseReleased", to.x, to.top + to.h * 0.7);
await new Promise((r) => setTimeout(r, 150));
console.log("reorder:", JSON.stringify(await lastPost()));
c.close();
```

Run: `node scratchpad/probe_dnd.mjs`
Expected: the last post is `{"cmd":"move_cue","cue_id":"c1","location":{"list_id":"L","parent_id":"","index":1}}` (index 1 = off-by-one applied). Extend the probe with an "into g1" drag (drop on the middle of the group header) and assert `parent_id:"g1"`.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): drag & drop cues to reorder and (un)nest, with drop indicator"
```

---

## Task 8: Smoke checklist + pasada de verificación completa

**Files:**
- Create: `docs/archive/smoke-test-layout-ergonomics.md`

- [ ] **Step 1: Full offline pass**

Start `python host/tools/dev_server.py` and headless Chrome, then run all probes in order:

```bash
node --test host/data/ui/layout.test.mjs host/data/ui/dnd_drop.test.mjs
node scratchpad/probe_resize.mjs
node scratchpad/probe_bottom.mjs
node scratchpad/probe_hide.mjs
node scratchpad/probe_target.mjs
node scratchpad/probe_dnd.mjs
```

Expected: node suites PASS; each probe prints the expected values from its task.

- [ ] **Step 2: Write the smoke checklist**

Create `docs/archive/smoke-test-layout-ergonomics.md`:

```markdown
# Smoke test — layout ergonomics (sesión 27)

UI-only; copiar `host/data/ui/` a `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`
y relanzar OBS (cierre limpio). Verificar en el panel Spectra:

- [ ] Arrastrar el divisor izquierdo del inspector: la lista y el inspector se reparten el ancho.
- [ ] Arrastrar el divisor superior del panel inferior: crece/mengua; buses y timeline hacen scroll dentro.
- [ ] Toggle "Inspector": oculta y muestra el panel lateral; el divisor desaparece con él.
- [ ] Toggle "Bottom panel": oculta y muestra el panel inferior.
- [ ] Cerrar y relanzar OBS: tamaños y visibilidad se conservan (persistencia localStorage del panel CEF).
- [ ] Target de un audio: se ven principio y final de la ruta (ellipsis en medio); columna más estrecha.
- [ ] Arrastrar una cue arriba/abajo: línea indicadora entre filas; al soltar reordena.
- [ ] Arrastrar una cue sobre la cabecera de un grupo: entra dentro del grupo.
- [ ] Arrastrar una cue de dentro de un grupo a una posición de nivel superior: sale del grupo.
- [ ] Un solo undo deshace cada arrastre completo.
- [ ] Arrastre no dispara sobre botones de fila (▶/❚❚/■) ni sobre el chevron de grupo; el doble-click de edición sigue funcionando.
```

- [ ] **Step 3: Commit**

```bash
git add docs/archive/smoke-test-layout-ergonomics.md
git commit -m "docs: smoke checklist for layout ergonomics"
```

- [ ] **Step 4: Deploy + user smoke**

Copy `host/data/ui/` to the installed plugin's `data\ui\`, relaunch OBS (I close/relaunch OBS myself), and hand the checklist to the user for the manual pass.

---

## Self-Review notes

- **Spec coverage:** persistencia (T1-T2), inspector resize (T2), bottom resize + reestructura (T3), ocultables (T4), target middle-ellipsis + fallback + más estrecho (T5), off-by-one + guard + modelo B (T6-T7), exclusión de hijos interactivos + umbral (T7), límite dev_server / assert por `/api/lastpost` (T7), localStorage CEF solo en smoke (T8). Todos los puntos del spec tienen tarea.
- **Clamp de ventana:** implementado en `clampInspectorWidth(w, windowWidth)` (T1) y aplicado en `App` con `window.innerWidth` (T2).
- **Strings (T4 Step 3):** fuente verificada — único `host/data/ui/strings.json`, servido estático (también por el dev_server); sin `.ini` de locale para la UI.
