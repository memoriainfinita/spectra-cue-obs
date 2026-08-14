# Inspector agrupado + choke group (slice de UX, plan 3 de 6) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Repartir los ~15 campos planos del inspector en cinco grupos con jerarquía, subir la sección del tipo al segundo puesto, recordar qué grupos dejaste plegados, y convertir `choke_group` de entero desnudo en un desplegable legible.

**Architecture:** Dos módulos puros nuevos —`choke_groups.mjs` para las opciones de choke y la extensión de `layout.mjs` para el estado plegado— y una reorganización de `inspector.js` en la que `BasicsTab` se parte en tres funciones de campos y las secciones pasan a ser `<details>` controlados.

**Tech Stack:** Preact + htm sin bundler, `node --test` para lo puro, sonda CDP contra `host/tools/dev_server.py`.

## Global Constraints

- Sección 3 del spec `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md`.
- **Sin hooks de preact.**
- **Ningún cambio en el modelo.** `choke_group` sigue siendo un entero en el que 0 significa "ninguno";
  no se toca el core.
- **Los `<select>` nativos que quedan en el inspector NO se migran aquí.** Eso es el plan 6, y allí está
  bloqueado por el teclado del `Dropdown`. Este plan solo mueve campos de sitio.
- Todo archivo nuevo lleva `// SPDX-License-Identifier: GPL-3.0` en la primera línea.
- Comentarios de código en inglés, sin nombres de producto de terceros.
- Tests de UI: `cd host/data/ui` y `node --test *.test.mjs` (el glob, no el directorio).
- Baseline de partida: **135 tests en 19 archivos**.

---

### Task 1: Opciones de choke group

**Files:**
- Create: `host/data/ui/choke_groups.mjs`
- Test: `host/data/ui/choke_groups.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `chokeOptions(show, current) -> [{ value, kind }]` con `kind` en `"none" | "group" | "new"`.

El módulo no devuelve etiquetas: las cadenas se resuelven en `inspector.js`, que es quien tiene `S`.

- [ ] **Step 1: Write the failing test**

`host/data/ui/choke_groups.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { chokeOptions } from "./choke_groups.mjs";

const show = (cues) => ({ lists: [{ id: "L", cues }] });
const cue = (id, choke, children) => ({ id, choke_group: choke, children });

test("an empty show offers None and the first group", () => {
  assert.deepEqual(chokeOptions(show([]), 0),
    [{ value: 0, kind: "none" }, { value: 1, kind: "new" }]);
});

test("used groups are listed in ascending order, without repeats", () => {
  const s = show([cue("a", 2), cue("b", 1), cue("c", 2), cue("d", 0)]);
  assert.deepEqual(chokeOptions(s, 0), [
    { value: 0, kind: "none" },
    { value: 1, kind: "group" },
    { value: 2, kind: "group" },
    { value: 3, kind: "new" },
  ]);
});

test("groups inside nested children count too", () => {
  const s = show([cue("g", 0, [cue("a", 5), cue("h", 0, [cue("b", 7)])])]);
  assert.deepEqual(chokeOptions(s, 0).map((o) => o.value), [0, 5, 7, 8]);
});

test("the new group is always one past the highest used", () => {
  const s = show([cue("a", 4)]);
  const opts = chokeOptions(s, 0);
  assert.deepEqual(opts[opts.length - 1], { value: 5, kind: "new" });
});

test("the current value is offered even if no cue carries it", () => {
  const opts = chokeOptions(show([]), 9);
  assert.deepEqual(opts, [
    { value: 0, kind: "none" },
    { value: 9, kind: "group" },
    { value: 10, kind: "new" },
  ]);
});

test("a missing or malformed show does not throw", () => {
  assert.deepEqual(chokeOptions(null, 0), [{ value: 0, kind: "none" }, { value: 1, kind: "new" }]);
  assert.deepEqual(chokeOptions({}, 0), [{ value: 0, kind: "none" }, { value: 1, kind: "new" }]);
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd host/data/ui && node --test choke_groups.test.mjs`
Expected: FAIL, `ERR_MODULE_NOT_FOUND`.

- [ ] **Step 3: Write minimal implementation**

`host/data/ui/choke_groups.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Choke group options for the inspector. The model keeps an integer where 0
// means "no group"; this turns that into something pickable: the groups already
// in use, plus one free slot so a new group never needs typing a number.
//
// Labels are not built here: the caller owns the strings.

function collect(cues, out) {
  for (const c of cues || []) {
    const g = Number(c && c.choke_group);
    if (Number.isFinite(g) && g > 0) out.add(g);
    collect(c && c.children, out);
  }
}

export function chokeOptions(show, current) {
  const used = new Set();
  for (const list of (show && show.lists) || []) collect(list.cues, used);
  const cur = Number(current);
  if (Number.isFinite(cur) && cur > 0) used.add(cur);
  const groups = [...used].sort((a, b) => a - b);
  const next = groups.length ? groups[groups.length - 1] + 1 : 1;
  return [
    { value: 0, kind: "none" },
    ...groups.map((value) => ({ value, kind: "group" })),
    { value: next, kind: "new" },
  ];
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd host/data/ui && node --test choke_groups.test.mjs`
Expected: PASS, 6 casos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/choke_groups.mjs host/data/ui/choke_groups.test.mjs
git commit -m "feat(ui): choke group options from the groups already in use"
```

---

### Task 2: El plegado del inspector se recuerda

**Files:**
- Modify: `host/data/ui/layout.mjs:5-10` (defaults), `host/data/ui/layout.mjs:34-55` (parse/serialize)
- Modify: `host/data/ui/layout.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `LAYOUT_DEFAULTS.inspectorSections`, y `parseLayout`/`serializeLayout` conservando ese campo.

`parseLayout` y `serializeLayout` enumeran sus campos uno a uno, así que el campo nuevo hay que
declararlo en los dos sitios o se pierde al guardar.

- [ ] **Step 1: Write the failing tests**

Añadir a `host/data/ui/layout.test.mjs`:

```js
test("parseLayout: secciones del inspector por defecto, behavior plegado", () => {
  const l = parseLayout(null);
  assert.deepEqual(l.inspectorSections,
    { identity: true, type: true, timing: true, behavior: false, buttons: true });
});

test("parseLayout: respeta las secciones guardadas y descarta claves desconocidas", () => {
  const raw = JSON.stringify({ inspectorSections: { timing: false, behavior: true, nope: true } });
  const l = parseLayout(raw);
  assert.equal(l.inspectorSections.timing, false);
  assert.equal(l.inspectorSections.behavior, true);
  assert.equal(l.inspectorSections.identity, true);   // ausente -> default
  assert.equal("nope" in l.inspectorSections, false);
});

test("parseLayout: un valor no booleano cae al default de esa sección", () => {
  const raw = JSON.stringify({ inspectorSections: { timing: "yes", behavior: 1 } });
  const l = parseLayout(raw);
  assert.equal(l.inspectorSections.timing, true);
  assert.equal(l.inspectorSections.behavior, false);
});

test("serializeLayout: las secciones sobreviven al round-trip", () => {
  const l = parseLayout(null);
  l.inspectorSections.behavior = true;
  l.inspectorSections.timing = false;
  const back = parseLayout(serializeLayout(l));
  assert.equal(back.inspectorSections.behavior, true);
  assert.equal(back.inspectorSections.timing, false);
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui && node --test layout.test.mjs`
Expected: FAIL, `inspectorSections` es `undefined`.

- [ ] **Step 3: Extend the defaults and the sanitiser**

En `host/data/ui/layout.mjs`, añadir a `LAYOUT_DEFAULTS`:

```js
  // Which inspector sections are open. Behavior starts collapsed: it holds the
  // fields you set once and forget. Persisted, or collapsing it would be undone
  // by the next repaint.
  inspectorSections: { identity: true, type: true, timing: true, behavior: false, buttons: true },
```

Añadir debajo de los clamps:

```js
// Only known sections survive, and only as booleans: the value comes from
// localStorage, which anything can write.
export function clampInspectorSections(o) {
  const src = o && typeof o === "object" ? o : {};
  const out = {};
  for (const [k, def] of Object.entries(LAYOUT_DEFAULTS.inspectorSections))
    out[k] = typeof src[k] === "boolean" ? src[k] : def;
  return out;
}
```

En `parseLayout`, añadir al objeto devuelto:

```js
    inspectorSections: clampInspectorSections(o.inspectorSections),
```

En `serializeLayout`, añadir al objeto serializado:

```js
    inspectorSections: l.inspectorSections,
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `cd host/data/ui && node --test layout.test.mjs`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "feat(ui): remember which inspector sections are open"
```

---

### Task 3: El inspector en cinco grupos

**Files:**
- Modify: `host/data/ui/inspector.js:64-147` (`BasicsTab`), `host/data/ui/inspector.js:429-471` (`Inspector`)

**Interfaces:**
- Consumes: nada nuevo.
- Produces: `Inspector({ st, store, abSelected, sections, onToggleSection })`.

- [ ] **Step 1: Split BasicsTab into three field groups**

Sustituir la función `BasicsTab` entera por estas tres. El contenido de cada campo se mantiene
literal; lo único que cambia es en qué función vive.

```js
function IdentityFields({ cue }) {
  return html`<div class="insp-fields">
    <label>${S.f_number}<${Field} id=${cue.id + ":number"} value=${cue.number}
      onCommit=${(v) => commit(cue, { number: v })} /></label>
    <label>${S.f_name}<${Field} id=${cue.id + ":name"} value=${cue.name}
      onCommit=${(v) => commit(cue, { name: v })} /></label>
    <label>${S.f_notes}<${Field} id=${cue.id + ":notes"} value=${cue.notes}
      onCommit=${(v) => commit(cue, { notes: v })} /></label>
    <label>${S.f_color}<input type="color" key=${cue.id + ":color:" + cue.color}
      value=${"#" + (cue.color || 0).toString(16).padStart(6, "0")}
      onChange=${(e) => commit(cue, { color: parseInt(e.target.value.slice(1), 16) })} /></label>
  </div>`;
}

function TimingFields({ cue }) {
  const showFades = (!cue.group_mode || cue.group_mode === "none") && cue.type !== "control";
  return html`<div class="insp-fields">
    <label>${S.f_prewait}<${TimeField} id=${cue.id + ":pre"}
      valueMs=${cue.pre_wait_ms}
      onCommit=${(ms) => commit(cue, { pre_wait_ms: ms == null ? 0 : ms })} /></label>
    <label>${S.f_duration}<${TimeField} id=${cue.id + ":dur"}
      valueMs=${cue.duration_ms}
      onCommit=${(ms) => {
        const patch = { ...cue };
        if (ms != null) patch.duration_ms = ms; else delete patch.duration_ms;
        postCmd("edit_cue", { cue: patch });
      }} /></label>
    <label>${S.f_postwait}<${TimeField} id=${cue.id + ":post"}
      valueMs=${cue.post_wait_ms}
      onCommit=${(ms) => commit(cue, { post_wait_ms: ms == null ? 0 : ms })} /></label>
    ${showFades ? html`
      <label>${S.f_fade_in}<${TimeField} id=${cue.id + ":fin"}
        valueMs=${cue.fade_in ? cue.fade_in.duration_ms : null}
        onCommit=${(ms) => {
          const patch = { ...cue };
          if (ms != null && ms > 0)
            patch.fade_in = { duration_ms: ms,
              ...(cue.fade_in?.curve ? { curve: cue.fade_in.curve } : {}) };
          else delete patch.fade_in;   // absent key = no fade (cue_from_json)
          postCmd("edit_cue", { cue: patch });
        }} /></label>
      ${cue.fade_in && cue.fade_in.duration_ms > 0 ? html`
        <label>${S.f_fade_in_curve}<${Dropdown} id=${cue.id + ":fincurve"}
          value=${cue.fade_in.curve?.shape || "linear"} options=${curveOptions()}
          onChange=${(shape) => postCmd("edit_cue", { cue: { ...cue,
            fade_in: { duration_ms: cue.fade_in.duration_ms, curve: shape } } })} /></label>` : null}
      <label>${S.f_fade_out}<${TimeField} id=${cue.id + ":fout"}
        valueMs=${cue.fade_out ? cue.fade_out.duration_ms : null}
        onCommit=${(ms) => {
          const patch = { ...cue };
          if (ms != null && ms > 0)
            patch.fade_out = { duration_ms: ms,
              ...(cue.fade_out?.curve ? { curve: cue.fade_out.curve } : {}) };
          else delete patch.fade_out;
          postCmd("edit_cue", { cue: patch });
        }} /></label>
      ${cue.fade_out && cue.fade_out.duration_ms > 0 ? html`
        <label>${S.f_fade_out_curve}<${Dropdown} id=${cue.id + ":foutcurve"}
          value=${cue.fade_out.curve?.shape || "linear"} options=${curveOptions()}
          onChange=${(shape) => postCmd("edit_cue", { cue: { ...cue,
            fade_out: { duration_ms: cue.fade_out.duration_ms, curve: shape } } })} /></label>` : null}` : null}
  </div>`;
}

function BehaviorFields({ cue, st }) {
  return html`<div class="insp-fields">
    <label>${S.f_next}<select value=${cue.next_action}
      onChange=${(e) => commit(cue, { next_action: e.target.value })}>
      ${["do_nothing", "trigger_after_postwait", "trigger_after_end"].map((v) =>
        html`<option value=${v}>${S["na_" + v] || v.replaceAll("_", " ")}</option>`)}
    </select></label>
    <label>${S.f_retrigger}<select value=${cue.retrigger}
      onChange=${(e) => commit(cue, { retrigger: e.target.value })}>
      ${["restart", "new_instance", "ignore"].map((v) => html`<option value=${v}>${v}</option>`)}
    </select></label>
    <label>${S.f_armed}<input type="checkbox" checked=${cue.armed !== false}
      onChange=${(e) => commit(cue, { armed: e.target.checked })} /></label>
    <${ChokeField} cue=${cue} st=${st} />
    ${cue.group_mode && cue.group_mode !== "none" ? html`<label>${S.f_group_mode}
      <select value=${cue.group_mode}
        onChange=${(e) => commit(cue, { group_mode: e.target.value })}>
        ${["timeline", "start_first_enter", "start_first_exit", "playlist"].map((v) =>
          html`<option value=${v}>${v.replaceAll("_", " ")}</option>`)}
      </select></label>` : null}
    ${cue.group_mode === "playlist" ? html`
      <label>${S.f_playlist_repeat}<input type="checkbox" class="pl-repeat"
        checked=${cue.playlist_repeat === true}
        onChange=${(e) => commit(cue, { playlist_repeat: e.target.checked })} /></label>
      <label>${S.f_playlist_shuffle}<input type="checkbox" class="pl-shuffle"
        checked=${cue.playlist_shuffle === true}
        onChange=${(e) => commit(cue, { playlist_shuffle: e.target.checked })} /></label>` : null}
  </div>`;
}
```

`ChokeField` se escribe en la Task 4. Hasta entonces la Task 3 no compila sola: **ejecutar la Task 4
antes de probar en el navegador**. El orden es deliberado — partir los campos y cambiar el widget de
choke en el mismo commit mezclaría dos cambios que se revisan distinto.

- [ ] **Step 2: Rewrite the Inspector shell**

Sustituir el `return` de `Inspector` (y su firma) por:

```js
export function Inspector({ st, store, abSelected, sections, onToggleSection }) {
```

y, manteniendo intacto todo el cálculo de `cue`, `slot`, `desc`, `isGroup` y `abSection`:

Primero, **a ámbito de módulo** (junto a las demás funciones de `inspector.js`, nunca dentro de
`Inspector`):

```js
// Module scope on purpose: a component defined inside a render function gets a
// new identity on every draw, and preact would unmount and remount the whole
// <details> subtree each time -- losing focus mid-typing in any field inside.
//
// The open state is driven entirely from props: the summary click is cancelled
// and the toggle reported instead. Using the native <details> toggle event would
// be the obvious route, but no other DOM event in this codebase goes through an
// on* prop that preact has to lower-case into a non-bubbling listener, and a
// silent miss there would mean the collapsed state simply never persists.
function Section({ id, title, open, onToggle, children }) {
  const isOpen = open !== false;
  return html`<details open=${isOpen}>
    <summary onClick=${(e) => { e.preventDefault(); onToggle && onToggle(id, !isOpen); }}>
      ${title}</summary>${children}
  </details>`;
}
```

Y el `return` de `Inspector`:

```js
  const open = sections || {};
  return html`<div class="inspector">
    <div class="insp-header">${cue.number} · ${cue.name || cue.type}</div>
    <${Section} id="identity" title=${S.insp_identity}
      open=${open.identity} onToggle=${onToggleSection}>
      <${IdentityFields} cue=${cue} /><//>
    ${!isGroup && desc ? html`<${Section} id="type" title=${cue.type}
      open=${open.type} onToggle=${onToggleSection}>
      <div class="insp-fields">
        ${desc.properties.filter((p) => propVisible(cue, p)).map((p) =>
          html`<${TypeField} cue=${cue} prop=${p} buses=${st.show.buses || []}
                             st=${st} store=${store} />`)}
        ${desc.properties.some((p) => p.key === "media_in_ms")
          ? html`<${MediaOutField} cue=${cue} st=${st} />` : null}
        ${cue.type === "obs" ? html`<button class="obs-refresh"
          onClick=${() => store.refreshObsEnv && store.refreshObsEnv()}>${S.obs_refresh || "Refresh OBS"}</button>` : null}
      </div><//>` : null}
    <${Section} id="timing" title=${S.insp_timing}
      open=${open.timing} onToggle=${onToggleSection}>
      <${TimingFields} cue=${cue} /><//>
    <${Section} id="behavior" title=${S.insp_behavior}
      open=${open.behavior} onToggle=${onToggleSection}>
      <${BehaviorFields} cue=${cue} st=${st} /><//>
    ${slot ? html`<${Section} id="buttons" title=${S.panel_buttons}
      open=${open.buttons} onToggle=${onToggleSection}>${abSection}<//>` : null}
  </div>`;
```

La sección Buttons va **la última**, como fija la tabla del spec. Hoy `abSection` se pinta la primera;
el cambio es deliberado.

`abSection` deja de traer su propio `<details>`, porque ahora lo envuelve `Section`. Sustituir su
definición por:

```js
  const abSection = slot ? html`<div class="insp-fields insp-ab">
      <div>${slot.cue_ref ? (S.btn_ref || "Reference") : (S.btn_owned || "Owned")}</div>
      <label>${S.btn_key}<input class="ab-key-capture" value=${slot.key || ""} readonly
        onKeyDown=${(e) => {
          if (e.key === " " || e.key === "Escape") return;   // reserved / cancel
          e.preventDefault();
          postCmd("set_button", { action: "set_key", page: slot.page, row: slot.row, col: slot.col, key: e.key });
        }} /></label>
      <button onClick=${() => postCmd("set_button", { action: "remove", page: slot.page, row: slot.row, col: slot.col })}>${S.btn_remove}</button>
    </div>` : null;
```

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/inspector.js
git commit -m "refactor(ui): inspector in five sections with the type section second"
```

---

### Task 4: Choke group como desplegable

**Files:**
- Modify: `host/data/ui/inspector.js` (imports y `ChokeField`)

**Interfaces:**
- Consumes: `chokeOptions` de `/choke_groups.mjs`.
- Produces: `ChokeField({ cue, st })`.

- [ ] **Step 1: Add the import**

```js
import { chokeOptions } from "/choke_groups.mjs";
```

- [ ] **Step 2: Write ChokeField**

Añadir junto a las demás funciones de campo de `inspector.js`:

```js
// Choke group: an integer in the model, a pick list here. "New group" offers the
// first free number so creating one never means typing a number that might
// already be taken.
function ChokeField({ cue, st }) {
  const current = cue.choke_group || 0;
  const label = (o) => {
    if (o.kind === "none") return S.choke_none || "None";
    if (o.kind === "new") return (S.choke_new || "New group") + " (" + o.value + ")";
    return (S.choke_group_n || "Group") + " " + o.value;
  };
  const options = chokeOptions(st.show, current)
    .map((o) => ({ value: String(o.value), label: label(o) }));
  return html`<label>${S.f_choke_group}<${Dropdown} id=${cue.id + ":choke"}
    value=${String(current)} options=${options}
    onChange=${(v) => commit(cue, { choke_group: parseInt(v, 10) || 0 })} /></label>`;
}
```

El `Dropdown` trabaja con cadenas, de ahí el `String()` a la ida y el `parseInt` a la vuelta.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/inspector.js
git commit -m "feat(ui): choke group is a pick list instead of a bare integer"
```

---

### Task 5: Cadenas, estilos y cableado

**Files:**
- Modify: `host/data/ui/strings.json`, `host/data/ui/styles.css`, `host/data/ui/app.js`

**Interfaces:**
- Consumes: `Inspector` con la firma nueva.
- Produces: nada.

- [ ] **Step 1: Add the strings**

Junto a las claves `tab_*` de `host/data/ui/strings.json`:

```json
  "insp_identity": "Identity",
  "insp_timing": "Timing",
  "insp_behavior": "Behavior",
  "choke_none": "None",
  "choke_group_n": "Group",
  "choke_new": "New group",
```

Y **borrar `"tab_basics"`** (`strings.json:58`): era el título de la sección Basics, que deja de
existir. Verificado que su único uso era `inspector.js:458`, la línea que sustituye la Task 3.

- [ ] **Step 2: Style the section headers**

Añadir al final de `host/data/ui/styles.css`:

```css
/* Section headers carry the hierarchy the flat field grid never had. */
.inspector summary { font-weight: 600; color: var(--text); padding: 3px 0;
  border-bottom: 1px solid var(--border); margin-bottom: 8px; }
.inspector details[open] > summary { margin-bottom: 8px; }
```

- [ ] **Step 3: Pass the sections through**

En `host/data/ui/app.js`, en la llamada al `Inspector` dentro de `BottomPanel`:

```js
        : html`<${Inspector} st=${st} store=${store} abSelected=${abSel}
            sections=${uiState.layout.inspectorSections}
            onToggleSection=${(id, isOpen) => setLayout(
              { inspectorSections: { ...uiState.layout.inspectorSections, [id]: isOpen } }, true)} />`}
```

`setLayout(patch, true)` persiste en `localStorage`, que es lo que hace que el plegado sobreviva al
repintado siguiente.

- [ ] **Step 4: Verify the JSON parses**

Run: `cd host/data/ui && node -e "console.log(Object.keys(require('./strings.json')).length + ' keys')"`
Expected: **180** claves (175 + 6 nuevas − 1 borrada).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/strings.json host/data/ui/styles.css host/data/ui/app.js
git commit -m "feat(ui): wire inspector sections and their persisted state"
```

---

### Task 6: Sonda CDP

**Files:**
- Create: `tools/debug/probe_inspector_groups.py`

**Interfaces:**
- Consumes: los ayudantes de `tools/debug/probe.py`. No reescribirlos.
- Produces: nada.

- [ ] **Step 1: Write the probe**

`tools/debug/probe_inspector_groups.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe: the inspector is grouped, the type section is second, the
# collapsed state persists, and choke group is a pick list.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main():
    server = subprocess.Popen(
        [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--no-first-run", "--no-default-browser-check",
        URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        send(ws, "Page.reload", {"ignoreCache": True})
        time.sleep(1.5)
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"

        # Select the first cue so the inspector has something to show.
        ev(ws, "document.querySelector('tr.cue').click(); true")
        time.sleep(0.8)

        # 1. Sections and their order. The first fixture cue is c1, type "audio"
        # and not a group (dev_server.py), so the type section must be titled
        # "audio" and must sit second -- asserted positively, not by elimination.
        titles = ev(ws, "[...document.querySelectorAll('.inspector summary')]"
                        ".map(e => e.textContent.trim().toLowerCase()).join(',')")
        assert titles.split(",") == ["identity", "audio", "timing", "behavior"], \
            f"unexpected sections or order: {titles}"

        # 2. Behavior starts collapsed, the rest open.
        state = ev(ws, """
          Object.fromEntries([...document.querySelectorAll('.inspector details')]
            .map(d => [d.querySelector('summary').textContent.trim().toLowerCase(), d.open]))
        """)
        assert state.get("behavior") is False, f"behavior should start collapsed: {state}"
        assert state.get("identity") is True, f"identity should start open: {state}"

        # 3. Opening Behavior persists to localStorage.
        ev(ws, """
          [...document.querySelectorAll('.inspector details')]
            .find(d => d.querySelector('summary').textContent.trim().toLowerCase() === 'behavior')
            .querySelector('summary').click(); true
        """)
        time.sleep(0.5)
        saved = ev(ws, "JSON.parse(localStorage.getItem('spectra.layout') || '{}')"
                       ".inspectorSections.behavior")
        assert saved is True, f"opening Behavior was not persisted: {saved}"

        # 4. Choke group is a dropdown offering None and a new group.
        assert ev(ws, "!!document.querySelector('.inspector .dd-btn')") is True, \
            "no dropdown in the inspector"
        opened = ev(ws, """
          (() => {
            const labels = [...document.querySelectorAll('.inspector label')];
            const l = labels.find(l => /choke/i.test(l.textContent));
            if (!l) return 'no choke label';
            const b = l.querySelector('.dd-btn');
            if (!b) return 'choke is not a dropdown';
            b.click();
            return [...document.querySelectorAll('.dd-item')].map(i => i.textContent.trim()).join(',');
          })()
        """)
        assert isinstance(opened, str) and "None" in opened, f"choke options wrong: {opened}"
        assert "New group" in opened, f"no new-group option: {opened}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
```

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_inspector_groups.py`
Expected: `PROBE OK`.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_inspector_groups.py
git commit -m "test(ui): CDP probe for the grouped inspector and choke picker"
```

---

### Task 7: Suite, despliegue y smoke

- [ ] **Step 1: Run the whole UI suite**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: PASS. **145 tests en 20 archivos** (135 + 6 de `choke_groups` + 4 nuevos de `layout`).

- [ ] **Step 2: Archive and deploy**

```bash
mkdir -p .archive/deploy-backups/2026-08-01-ui-inspector
for f in app.js inspector.js layout.mjs layout.test.mjs strings.json styles.css; do
  cp "/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui/$f" \
     ".archive/deploy-backups/2026-08-01-ui-inspector/$f"
done
for f in app.js inspector.js layout.mjs layout.test.mjs choke_groups.mjs \
         choke_groups.test.mjs strings.json styles.css; do
  cp "host/data/ui/$f" "/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui/$f"
done
```

- [ ] **Step 3: Reload the panel and smoke**

1. Seleccionar una cue de audio: el inspector muestra Identity, la sección del tipo, Timing y Behavior,
   en ese orden, con Behavior plegado.
2. Abrir Behavior, cambiar de cue y volver: sigue abierto. Recargar el panel: sigue abierto.
3. Choke group es un desplegable con None y "New group (1)". Elegir "New group (1)" y comprobar que en
   otra cue aparece ya "Group 1" además de "New group (2)".
4. Seleccionar una celda de Action Button: aparece la sección Buttons.
5. Un grupo (cue con `group_mode`) muestra Group mode dentro de Behavior y no muestra fades en Timing.

- [ ] **Step 4: Update state.md and commit**

Entrada en **History** y marcar el plan 3 en el TODO del slice. Commit aparte del código.

---

## Self-Review

**Cobertura de la sección 3 del spec.** Cinco grupos: Task 3. Sección del tipo en segundo lugar: Task 3,
verificado por la sonda. Plegado recordado en `localStorage` junto al layout: Tasks 2 y 5. Choke group
como desplegable con None + grupos usados + nuevo: Tasks 1 y 4.

**Consistencia de tipos.** `chokeOptions(show, current)` devuelve `{value, kind}` en la Task 1 y así se
consume en la Task 4. `Inspector` gana `sections` y `onToggleSection` en la Task 3 y los recibe en la
Task 5. `clampInspectorSections` se declara y se usa dentro de la Task 2.

**Dependencia interna.** La Task 3 referencia `ChokeField`, que escribe la Task 4: entre ambas el panel
no carga. Es deliberado para que cada commit tenga un tema, pero **no probar en navegador hasta acabar
la Task 4**.
