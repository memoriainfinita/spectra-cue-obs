# Multi-selección fase 2: la selección en el panel — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que el operador pueda seleccionar varias cues y borrarlas, moverlas y colorearlas en bloque, de punta a punta, usando los comandos plurales que la fase 1 dejó construidos.

**Architecture:** La lógica vive en un módulo puro nuevo, `selection.mjs`, sin Preact ni DOM, igual que `dnd_drop.mjs`. `app.js` solo traduce eventos de ratón y teclado a llamadas de ese módulo y redibuja. El conjunto se guarda en `uiState`, no en `store`, porque no viene del servidor. El playhead no cambia: sigue siendo el ancla y lo que dispara GO.

**Tech Stack:** Preact + htm por CDN local, módulos ES nativos, `node --test` para los módulos puros, sondas CDP en Python contra `dev_server.py`.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md` (v3).
- Fase 1 (`a607823`…`eab496b`) ya dejó en el bridge: `remove_cues`, `move_cues`, `edit_cues`,
  `add_cues`, `color_cue` con `cue_ids`, y el campo `cause` (`select` / `advance`) en
  `playhead_moved`. `dev_server.py` los replica todos.
- Tests de UI: `cd host/data/ui` + `node --test *.test.mjs`. **Pasarle el directorio en vez del glob
  falla.** Baseline: **220 tests en 29 archivos**.
- Sondas: una cada vez, nunca encadenadas en un solo comando (carrera por el puerto `:9333`).
  El `dev_server` escucha en **`:8765`**; `:9333` es el puerto CDP.
- Toda sonda arranca su propio `dev_server` (regla de s85).
- `tools/debug/negcheck.py <sha> <sonda> [rutas]` para la comprobación en negativo; se niega a
  arrancar si la ruta a retroceder tiene cambios sin commitear.
- Sin colores ni variables CSS nuevas: hay deuda abierta de hexes fuera del sistema y este trabajo no
  la engorda.
- Comentarios de código en inglés y sin nombres de producto de terceros.
- Commits en inglés, uno por task.

## Estructura de archivos

| Archivo | Responsabilidad |
|---|---|
| `host/data/ui/selection.mjs` **(nuevo)** | Gestos, normalización, reconciliación y colapso. Puro |
| `host/data/ui/selection.test.mjs` **(nuevo)** | Sus tests |
| `host/data/ui/dnd_drop.mjs` | Gana `computeMultiMove` junto a `computeMove` |
| `host/data/ui/app.js` | `uiState.selection`, gestos de fila, teclado, toolbar, arrastre |
| `host/data/ui/styles.css` | Una regla: la fila seleccionada |
| `tools/debug/probe_multiselect.py` **(nuevo)** | Sonda CDP offline, 13 comprobaciones |

---

### Task 1: `selection.mjs` — el modelo y los gestos de ratón

**Files:**
- Create: `host/data/ui/selection.mjs`
- Test: `host/data/ui/selection.test.mjs`

**Interfaces:**
- Produces:
  - `emptySelection()` → `{ anchor: null, ids: [] }`
  - `selectOne(sel, id)` → `{ anchor: id, ids: [id] }`
  - `toggleOne(sel, id)` → añade o quita; el ancla pasa a la última tocada
  - `selectRange(sel, visibleIds, id)` → rango del ancla a `id` en orden visible
  - `isSelected(sel, id)` → boolean

`visibleIds` es siempre el array de ids en orden visible, el que produce `currentFlatCues`
(`app.js:900`), que ya respeta los grupos plegados. El módulo **no** conoce el show.

- [ ] **Step 1: Escribir los tests que fallan**

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { emptySelection, selectOne, toggleOne, selectRange, isSelected } from "./selection.mjs";

const VIS = ["a", "b", "c", "d", "e"];

test("an empty selection has no anchor", () => {
  assert.deepEqual(emptySelection(), { anchor: null, ids: [] });
});

test("a plain click replaces the whole selection", () => {
  const sel = selectOne(selectRange(selectOne(emptySelection(), "a"), VIS, "d"), "c");
  assert.deepEqual(sel, { anchor: "c", ids: ["c"] });
});

test("ctrl-click adds and the anchor follows", () => {
  const sel = toggleOne(selectOne(emptySelection(), "a"), "d");
  assert.equal(sel.anchor, "d");
  assert.deepEqual(sel.ids, ["a", "d"]);
});

test("ctrl-click on a selected cue removes it", () => {
  const sel = toggleOne(toggleOne(selectOne(emptySelection(), "a"), "d"), "a");
  assert.deepEqual(sel.ids, ["d"]);
});

test("ctrl-click never empties the selection", () => {
  // The anchor is what the inspector, waveform and warp read; with nothing
  // selected the panel would have no cue to show.
  const sel = toggleOne(selectOne(emptySelection(), "a"), "a");
  assert.deepEqual(sel.ids, ["a"]);
});

test("shift-click takes the range in visible order both ways", () => {
  const down = selectRange(selectOne(emptySelection(), "b"), VIS, "d");
  assert.deepEqual(down.ids, ["b", "c", "d"]);
  assert.equal(down.anchor, "b", "the anchor stays put so the range can be redrawn");
  const up = selectRange(selectOne(emptySelection(), "d"), VIS, "b");
  assert.deepEqual(up.ids, ["b", "c", "d"]);
});

test("shift-click replaces the previous range instead of growing it", () => {
  const first = selectRange(selectOne(emptySelection(), "b"), VIS, "e");
  const second = selectRange(first, VIS, "c");
  assert.deepEqual(second.ids, ["b", "c"]);
});

test("isSelected answers for members and non-members", () => {
  const sel = selectRange(selectOne(emptySelection(), "b"), VIS, "c");
  assert.equal(isSelected(sel, "c"), true);
  assert.equal(isSelected(sel, "e"), false);
});
```

- [ ] **Step 2: Ejecutar para verlos fallar**

```
cd host/data/ui
node --test selection.test.mjs
```

Esperado: **FAIL**, `Cannot find module './selection.mjs'`.

- [ ] **Step 3: Implementar**

```js
// SPDX-License-Identifier: GPL-3.0
// Pure cue-selection model: no Preact, no DOM, no knowledge of the show tree.
// The caller passes the ids in visible order; this file only manipulates sets.
//
// The anchor is the cue the playhead sits on and the one the inspector, the
// waveform and the warp editor read, so it is always a member and the set is
// never empty while anything is selected.

export function emptySelection() {
  return { anchor: null, ids: [] };
}

export function selectOne(sel, id) {
  return { anchor: id, ids: [id] };
}

export function toggleOne(sel, id) {
  if (sel.ids.includes(id)) {
    const ids = sel.ids.filter((x) => x !== id);
    if (ids.length === 0) return sel;   // never leave the panel with no cue
    return { anchor: ids[ids.length - 1], ids };
  }
  return { anchor: id, ids: [...sel.ids, id] };
}

export function selectRange(sel, visibleIds, id) {
  const from = visibleIds.indexOf(sel.anchor);
  const to = visibleIds.indexOf(id);
  if (from < 0 || to < 0) return selectOne(sel, id);
  const [lo, hi] = from <= to ? [from, to] : [to, from];
  // The anchor stays where it was: shift-clicking again must redraw the range
  // from the same end, not from wherever the last click landed.
  return { anchor: sel.anchor, ids: visibleIds.slice(lo, hi + 1) };
}

export function isSelected(sel, id) {
  return sel.ids.includes(id);
}
```

- [ ] **Step 4: Ejecutar y ver pasar**

```
cd host/data/ui
node --test selection.test.mjs
```

Esperado: **PASS**, 8 tests.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/selection.mjs host/data/ui/selection.test.mjs
git commit -m "feat(ui): pure selection model with the three mouse gestures"
```

---

### Task 2: Normalización, reconciliación y colapso

**Files:**
- Modify: `host/data/ui/selection.mjs`
- Test: `host/data/ui/selection.test.mjs`

**Interfaces:**
- Consumes: lo de la Task 1.
- Produces:
  - `normalize(sel, descendantsOf)` → quita ids que ya viajan dentro de otro seleccionado.
    `descendantsOf(id)` devuelve el array de ids que cuelgan de `id`, sin incluirlo.
  - `reconcile(sel, existingIds)` → intersecta con lo que existe; si el ancla desapareció, pasa al
    primer superviviente; si no queda nada, `emptySelection()`.
  - `onPlayheadMoved(sel, cueId, cause)` → con `cause === "advance"` colapsa a esa cue; con
    `"select"` deja el conjunto **intacto**.

- [ ] **Step 1: Escribir los tests que fallan**

```js
import { normalize, reconcile, onPlayheadMoved } from "./selection.mjs";

// group "g" holds "g1" and "g2"; everything else is a leaf
const KIDS = { g: ["g1", "g2"] };
const descendantsOf = (id) => KIDS[id] || [];

test("normalize drops children of a selected group", () => {
  const sel = { anchor: "g1", ids: ["g", "g1", "x"] };
  assert.deepEqual(normalize(sel, descendantsOf).ids, ["g", "x"]);
});

test("normalize moves the anchor when it was the pruned child", () => {
  const sel = { anchor: "g1", ids: ["g", "g1"] };
  assert.equal(normalize(sel, descendantsOf).anchor, "g");
});

test("normalize leaves a child selected without its group alone", () => {
  const sel = { anchor: "g1", ids: ["g1", "x"] };
  assert.deepEqual(normalize(sel, descendantsOf).ids, ["g1", "x"]);
});

test("reconcile drops ids the show no longer has", () => {
  const sel = { anchor: "a", ids: ["a", "b", "c"] };
  assert.deepEqual(reconcile(sel, ["a", "c"]).ids, ["a", "c"]);
});

test("reconcile rehomes the anchor when it was deleted elsewhere", () => {
  const sel = { anchor: "b", ids: ["a", "b"] };
  const out = reconcile(sel, ["a"]);
  assert.equal(out.anchor, "a");
  assert.deepEqual(out.ids, ["a"]);
});

test("reconcile empties when nothing survives", () => {
  assert.deepEqual(reconcile({ anchor: "b", ids: ["b"] }, ["z"]), emptySelection());
});

test("an advance collapses the selection to the new playhead", () => {
  const sel = { anchor: "a", ids: ["a", "b", "c"] };
  assert.deepEqual(onPlayheadMoved(sel, "d", "advance"), { anchor: "d", ids: ["d"] });
});

test("a select from another panel leaves this panel's selection alone", () => {
  // The whole point of the cause field: an operator clicking a row in the booth
  // must not wipe the work of whoever is editing on the LAN panel.
  const sel = { anchor: "a", ids: ["a", "b", "c"] };
  assert.deepEqual(onPlayheadMoved(sel, "d", "select"), sel);
});
```

- [ ] **Step 2: Ejecutar para verlos fallar**

```
cd host/data/ui
node --test selection.test.mjs
```

Esperado: **FAIL**, las tres funciones no están exportadas.

- [ ] **Step 3: Implementar**

```js
// A group carries its children, so a list holding both is incoherent. The panel
// never builds one, but the same rule runs in the bridge for callers that can.
export function normalize(sel, descendantsOf) {
  const owned = new Set();
  for (const id of sel.ids) for (const d of descendantsOf(id)) owned.add(d);
  const ids = sel.ids.filter((id) => !owned.has(id));
  if (ids.length === 0) return emptySelection();
  return { anchor: ids.includes(sel.anchor) ? sel.anchor : ids[0], ids };
}

// show_edited arrives with no id and the panel answers with a full resync, so
// there is no delta to apply: the set is intersected with what the new snapshot
// actually holds. Without this, a cue deleted from the other panel stays in the
// set and the next command sends a ghost id to the host.
export function reconcile(sel, existingIds) {
  const alive = new Set(existingIds);
  const ids = sel.ids.filter((id) => alive.has(id));
  if (ids.length === 0) return emptySelection();
  return { anchor: ids.includes(sel.anchor) ? sel.anchor : ids[0], ids };
}

// Only an advance collapses. A select is someone moving the standby cue --
// possibly on another panel -- and must not touch this panel's working set.
export function onPlayheadMoved(sel, cueId, cause) {
  if (cause !== "advance") return sel;
  return selectOne(sel, cueId);
}
```

- [ ] **Step 4: Ejecutar y ver pasar**

```
cd host/data/ui
node --test selection.test.mjs
```

Esperado: **PASS**, 16 tests.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/selection.mjs host/data/ui/selection.test.mjs
git commit -m "feat(ui): selection normalisation, reconciliation and advance collapse"
```

---

### Task 3: `computeMultiMove`

**Files:**
- Modify: `host/data/ui/dnd_drop.mjs`
- Test: `host/data/ui/dnd_drop.test.mjs`

**Interfaces:**
- Consumes: `resolveDropTarget`, `isSelfOrDescendant`, `locate` (ya en el archivo).
- Produces: `computeMultiMove(show, ids, overId, zone)` → `{ list_id, parent_id, index }` o `null`.
  El índice se cuenta **sobre el árbol ya sin las cues movidas**, que es lo que
  `MoveCuesCommand` espera (fase 1, verificado en `test_plural_commands.cpp`).

- [ ] **Step 1: Escribir los tests que fallan**

El archivo **no tiene constructores de show**: usa un único `const show` a nivel de módulo
(`dnd_drop.test.mjs:6-14`) con `c1, c2, g1(timeline: c3, c4), c5`. Reusar ese, no inventar helpers.

```js
test("a multi move counts the target index without the moved cues", () => {
  // c1 c2 g1(c3 c4) c5 ; move c1 and c2 after g1 -> they land before c5
  assert.deepEqual(computeMultiMove(show, ["c1", "c2"], "g1", "after"),
                   { list_id: "L", parent_id: "", index: 1 });
});

test("a multi move that reproduces the current order is a no-op", () => {
  assert.equal(computeMultiMove(show, ["c1", "c2"], "g1", "before"), null);
});

test("a non-contiguous block moving to the front is not a no-op", () => {
  // The trap: c1 already sits at 0, so an index comparison would call this a
  // no-op, but [c1,c2,g1,c5] becoming [c1,g1,c2,c5] is a real change.
  const r = computeMultiMove(show, ["c1", "g1"], "c2", "before");
  assert.deepEqual(r, { list_id: "L", parent_id: "", index: 0 });
});

test("a multi move into one of the moved groups is refused", () => {
  assert.equal(computeMultiMove(show, ["g1", "c1"], "g1", "into"), null);
});

test("a multi move is refused when the target is inside a moved group", () => {
  assert.equal(computeMultiMove(show, ["g1"], "c3", "after"), null);
});
```

**Antes de dar por buenos los índices esperados, calcularlos a mano sobre ese fixture concreto**: el
número que aquí aparece es el que sale de contar sobre el árbol ya sin las cues movidas, y una
aserción copiada sin comprobar es lo que convierte un test en decorado.

El tercer y cuarto casos son los que distinguen esta función de `computeMove`: con varias cues, el
destino puede caer dentro de **cualquiera** de ellas, no solo de la arrastrada.

- [ ] **Step 2: Ejecutar para verlos fallar**

```
cd host/data/ui
node --test dnd_drop.test.mjs
```

- [ ] **Step 3: Implementar**

```js
// Multi-cue sibling of computeMove. The index is expressed against the tree
// WITHOUT the moved cues, because that is what MoveCuesCommand inserts into:
// counting against the current tree would shift the block by however many of
// the moved cues sat before the target.
export function computeMultiMove(show, ids, overId, zone) {
  if (!ids || ids.length === 0) return null;
  if (ids.includes(overId) && zone !== "into") return null;   // dropping on itself
  const target = resolveDropTarget(show, overId, zone);
  if (!target) return null;

  // The destination must not live inside any of the moved cues.
  for (const id of ids) {
    const cue = findCue(show, id);
    if (isSelfOrDescendant(cue, target.parent_id)) return null;
    if (isSelfOrDescendant(cue, overId) && cue.id !== overId) return null;
    if (cue.id === overId) return null;
  }

  // Count how many moved cues sit before the target among its siblings.
  let index = target.index;
  for (const id of ids) {
    const loc = locate(show, id);
    if (!loc) continue;
    if (loc.listId === target.list_id && loc.parentId === target.parent_id
        && loc.index < target.index) index -= 1;
  }

  // No-op detection has to compare the resulting order, not indices. Comparing
  // the insert index against the first cue's old index gets a non-contiguous
  // selection wrong: moving a and c of [a,b,c,d,e] to before b computes index 0
  // and a sat at 0, yet the result [a,c,b,d,e] is a real change.
  const siblings = siblingIds(show, target.list_id, target.parent_id);
  if (siblings) {
    const without = siblings.filter((x) => !ids.includes(x));
    const after = [...without.slice(0, index), ...ids, ...without.slice(index)];
    const same = after.length === siblings.length
      && after.every((x, k) => x === siblings[k]);
    if (same) return null;
  }
  return { list_id: target.list_id, parent_id: target.parent_id, index };
}
```

`locate` es privada en el archivo y esta función vive en el mismo módulo, así que se usa
directamente. Hace falta un ayudante más, también privado:

```js
// Ids of the sibling array a location points at, or null if it does not exist.
function siblingIds(show, listId, parentId) {
  const list = show.lists.find((l) => l.id === listId);
  if (!list) return null;
  if (!parentId) return list.cues.map((c) => c.id);
  const parent = findCue(show, parentId);
  return parent ? (parent.children || []).map((c) => c.id) : null;
}
```

- [ ] **Step 4: Ejecutar y ver pasar**

```
cd host/data/ui
node --test dnd_drop.test.mjs
```

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/dnd_drop.mjs host/data/ui/dnd_drop.test.mjs
git commit -m "feat(ui): computeMultiMove resolves a block drop"
```

---

### Task 4: Cablear el conjunto en `app.js` y pintarlo

**Files:**
- Modify: `host/data/ui/app.js` (`uiState`, `CueRow`, `draw`, `onEvent`, `resync`)
- Modify: `host/data/ui/styles.css`

**Interfaces:**
- Consumes: `selection.mjs` entero.
- Produces: `uiState.selection`, y las funciones internas `selectedIds()` y `visibleIds(st)`, que
  usan las tasks 5-8.

- [ ] **Step 1: Añadir el estado y los ayudantes**

En `app.js`, importar:

```js
import { emptySelection, selectOne, toggleOne, selectRange, isSelected,
         normalize, reconcile, onPlayheadMoved } from "/selection.mjs";
```

En `uiState` (`app.js:71-77`), añadir `selection: emptySelection()`.

Y junto a `currentFlatCues` (`app.js:900`):

```js
// Ids of the active list in visible order: what the range gesture walks.
// Collapsed groups hide their children here, on purpose: a range follows what
// the operator can see.
function visibleIds(st) { return currentFlatCues(st).map((c) => c.id); }

// Every id in the active list, collapsed or not. reconcile() must use THIS and
// never visibleIds: a cue selected and then hidden by collapsing its group is
// still in the show, and intersecting against the visible ones would drop it
// from the set on the next resync, silently.
function allCueIds(st) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  const out = [];
  const walk = (cues) => cues.forEach((c) => { out.push(c.id); walk(c.children || []); });
  if (list) walk(list.cues);
  return out;
}

// The set the plural commands are given: normalised, so a group never travels
// next to its own children.
function selectedIds(st) {
  const kids = (id) => {
    const cue = st.show ? findCue(st.show, id) : null;
    const out = [];
    const walk = (cs) => cs.forEach((c) => { out.push(c.id); walk(c.children || []); });
    if (cue) walk(cue.children || []);
    return out;
  };
  return normalize(uiState.selection, kids).ids;
}
```

- [ ] **Step 2: Mantenerlo sincronizado con el servidor**

En `resync()` (`app.js:963`), tras `store.applySnapshot(snap)` y el replay de eventos:

```js
    // The snapshot is the only news of what still exists: show_edited carries
    // no id, so there is no delta to apply.
    const st = store.getState();
    uiState.selection = reconcile(uiState.selection, allCueIds(st));
    if (uiState.selection.ids.length === 0) {
      const ph = st.playheads[st.activeListId];
      if (ph) uiState.selection = selectOne(uiState.selection, ph);
    }
```

En `onEvent` (`app.js:977`), antes de que el evento llegue al store:

```js
  if (ev.type === "playhead_moved") {
    uiState.selection = onPlayheadMoved(uiState.selection, ev.cue_id, ev.cause);
  }
  if (ev.type === "active_list_changed" || ev.type === "show_loaded") {
    uiState.selection = emptySelection();
  }
```

- [ ] **Step 3: Pintar la fila**

En `CueRow` (`app.js:608`), añadir la clase:

```js
  const selected = isSelected(uiState.selection, cue.id);
  const cls = ["cue", isPlayhead ? "playhead" : "", live ? "running" : "",
               paint ? "colored" : "", selected ? "selected" : ""].join(" ");
```

En `styles.css`, junto a la regla de `.playhead` (`:50`):

```css
/* Selection is the background lift; the playhead keeps the accent outline, so
   the two read apart: the outline says what GO fires, the lift says what an
   edit will touch. Same colour-mix trick, so a coloured cue keeps its colour. */
tr.cue.selected { background: color-mix(in srgb, var(--cue-bg, var(--row)) 88%, #ffffff); }
```

Sin variables nuevas y sin `background` en línea, según la regla de s79.

- [ ] **Step 4: Comprobar que la suite de UI sigue verde**

```
cd host/data/ui
node --test *.test.mjs
```

Esperado: **220 + 16 = 236 tests**, sin fallos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): the panel holds a cue selection and paints it"
```

---

### Task 5: Los gestos de ratón en la fila

**Files:**
- Modify: `host/data/ui/app.js` (`CueRow`, `onRowPointerDown`)

**Interfaces:**
- Consumes: `selectedIds`, `visibleIds`, `selection.mjs`.

- [ ] **Step 1: Sustituir el `onClick` de la fila**

Hoy es (`app.js:642`) un `postCmd("select", ...)` seco. Pasa a:

```js
      onClick=${(e) => {
        if (suppressClick) return;
        if (uiState.abSelected) setUi({ abSelected: null });
        const st = store.getState();
        if (e.shiftKey) {
          uiState.selection = selectRange(uiState.selection, visibleIds(st), cue.id);
        } else if (e.ctrlKey || e.metaKey) {
          uiState.selection = toggleOne(uiState.selection, cue.id);
        } else {
          uiState.selection = selectOne(uiState.selection, cue.id);
        }
        // The anchor is the playhead: the host still owns it, and the inspector,
        // waveform and warp keep reading it exactly as before.
        postCmd("select", { cue_id: uiState.selection.anchor });
        if (cue.type === "obs") store.refreshObsEnv();
        draw(store.getState());
      }}```

- [ ] **Step 2: Arrastrar el bloque**

En `onRowPointerDown` (`app.js:~230`), antes de empezar el arrastre:

```js
  // Dragging a row that is not in the set resets the set to it: believing you
  // are dragging one cue and taking twelve is the worst accident here.
  if (!isSelected(uiState.selection, cue.id)) {
    uiState.selection = selectOne(uiState.selection, cue.id);
    postCmd("select", { cue_id: cue.id });
  }
```

y en el `up` que hoy postea `move_cue` (`app.js:255-261`):

```js
    if (dragging && d && d.overId) {
      const st = store.getState();
      const ids = selectedIds(st);
      const target = ids.length > 1
        ? computeMultiMove(st.show, ids, d.overId, d.zone)
        : computeMove(st.show, d.id, d.overId, d.zone);
      if (target) {
        suppressClick = true;
        setTimeout(() => (suppressClick = false), 0);
        if (ids.length > 1) postCmd("move_cues", { cue_ids: ids, location: target });
        else postCmd("move_cue", { cue_id: d.id, location: target });
      }
    }
```

Importar `computeMultiMove` junto a `computeMove`.

- [ ] **Step 3: Comprobar la suite de UI**

```
cd host/data/ui
node --test *.test.mjs
```

Esperado: 236 tests, sin fallos. Esta task no añade tests propios: lo que tiene lógica ya está
cubierto en `selection.test.mjs` y `dnd_drop.test.mjs`, y lo que queda es cableado que mide la sonda.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/app.js
git commit -m "feat(ui): ctrl and shift click, and dragging the whole selection"
```

---

### Task 6: Teclado

**Files:**
- Modify: `host/data/ui/app.js` (handler de `keydown`, `app.js:912-956`)

**Interfaces:**
- Consumes: `selectedIds`, `visibleIds`, `selection.mjs`.
- Produces: `deleteCues(st, ids)`, que la Task 7 vuelve a usar desde la toolbar.

- [ ] **Step 1: `deleteCues`, con el confirm en plural**

Sustituir `deleteCue` (`app.js:358-366`), que es lo que la tecla Delete llama hoy:

```js
// Shared by the toolbar and the Delete key. A playing cue asks first; with a
// block, "playing" means any of them, and the question says how many.
function deleteCues(st, ids) {
  const live = ids.filter((id) => st.live[id]);
  const send = () => (ids.length === 1
    ? postCmd("remove_cue", { cue_id: ids[0] })
    : postCmd("remove_cues", { cue_ids: ids }));
  if (live.length) {
    const message = live.length === 1
      ? S.confirm_delete_playing
      : (S.confirm_delete_playing_n || "").replace("{n}", String(live.length));
    store.setConfirm({ message, saveButton: false, action: send });
  } else {
    send();
  }
}
```

En `strings.json`, junto a `confirm_delete_playing`, añadir `confirm_delete_playing_n` con un `{n}`
dentro. **Leer el texto exacto de `confirm_delete_playing` antes de escribirla** y seguir su estilo,
en vez de inventar una voz nueva.

Actualizar el único llamante que queda de `deleteCue`, el botón de la toolbar (`app.js:373`), a
`deleteCues(st, [cue.id])`; la Task 7 lo pasa al conjunto.

- [ ] **Step 2: Delete sobre el conjunto**

Sustituir el bloque de `Delete` (`app.js:922-927`):

```js
  if (e.code === "Delete") {
    const st = store.getState();
    const ids = selectedIds(st);
    if (ids.length) deleteCues(st, ids);
    return;
  }
```

- [ ] **Step 3: Ctrl+A**

Junto al bloque de Ctrl+Z (`app.js:917`):

```js
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyA") {
    // Without preventDefault the browser also selects the page text.
    e.preventDefault();
    const st = store.getState();
    const ids = visibleIds(st);
    if (ids.length) {
      const keep = ids.includes(uiState.selection.anchor);
      uiState.selection = { anchor: keep ? uiState.selection.anchor : ids[0], ids };
      postCmd("select", { cue_id: uiState.selection.anchor });
      draw(st);
    }
    return;
  }
```

- [ ] **Step 4: Shift+flechas**

En el bloque de flechas (`app.js:947-955`), tras calcular `next`:

```js
    if (flat[next] && next !== cur) {
      if (e.shiftKey) {
        uiState.selection = selectRange(uiState.selection, visibleIds(st), flat[next].id);
        draw(st);
      } else {
        uiState.selection = selectOne(uiState.selection, flat[next].id);
      }
      postCmd("select", { cue_id: e.shiftKey ? uiState.selection.anchor : flat[next].id });
    }
```

Con shift el ancla no se mueve, así que el `select` que va al host repite el ancla: es lo correcto,
el playhead se queda en el extremo fijo del rango.

- [ ] **Step 5: Comprobar la suite de UI**

```
cd host/data/ui
node --test *.test.mjs
```

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/app.js
git commit -m "feat(ui): Delete, Ctrl+A and shift-arrows work on the selection"
```

---

### Task 7: La toolbar opera sobre el conjunto

**Files:**
- Modify: `host/data/ui/app.js` (`Toolbar`, `:368-390`)

**Interfaces:**
- Consumes: `deleteCues` (Task 6) y `selectedIds` (Task 4).

- [ ] **Step 1: El boton de borrar toma el conjunto**

En `Toolbar`, `del` pasa de `() => cue && deleteCues(st, [cue.id])` a
`() => deleteCues(st, selectedIds(st))`.

Subir/bajar/indentar/sacar se quedan **sobre el ancla** en esta fase: mover un bloque con esos
botones es un `move_cues` con destino calculado y merece su propia comprobacion. Es un limite
conocido, no un olvido; anotarlo en el commit. El arrastre si mueve el bloque entero (Task 5).

- [ ] **Step 2: Comprobar la suite de UI**

```
cd host/data/ui
node --test *.test.mjs
```

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/app.js
git commit -m "feat(ui): the toolbar delete button takes the whole selection"
```

---

### Task 8: Colorear el conjunto y añadir tras el último

**Files:**
- Modify: `host/data/ui/inspector.js` (el sitio que postea `color_cue`, `:84`)
- Modify: `host/data/ui/app.js` (`addCueOfType`, `:279-287`; paso de la prop en `:804`)

- [ ] **Step 1: El color va al conjunto**

`ColorField` (`inspector.js:86`) postea hoy `color_cue { cue_id }`. Pasa a mandar `cue_ids`.

El inspector no conoce `uiState`, así que la lista llega por prop — y **cruza un componente
intermedio**: la cadena real es `Inspector` (`:529`) → `IdentityFields` (`:101`) → `ColorField`
(`:109`). Hay que pasarla por los tres, y `app.js` la rellena donde monta el inspector (`:804`) con
`selectedIds(st)`.

En `ColorField`:

```js
function ColorField({ cue, selectedIds }) {
  // Colouring one cue is the same command with a one-element list, so there is
  // no second code path to keep in step.
  const ids = selectedIds && selectedIds.length ? selectedIds : [cue.id];
  const set = (color) => postCmd("color_cue", { cue_ids: ids, color });
```

El resto del componente no cambia. Ojo con el estado marcado de los botones (`cue.color === p.value`):
sigue leyendo el ancla, que es correcto — el swatch marcado es el de la cue del inspector.

- [ ] **Step 2: Añadir cue tras la última seleccionada**

En `addCueOfType` (`app.js:281`), `selId` pasa a ser la **última en orden visible** del conjunto:

```js
  const st = store.getState();
  const ids = selectedIds(st);
  const order = visibleIds(st);
  // After the last of the block, not after the anchor: adding in the middle of
  // what you just selected reads as a mistake.
  const selId = ids.length
    ? ids.slice().sort((a, b) => order.indexOf(a) - order.indexOf(b)).pop()
    : null;
```

- [ ] **Step 3: Comprobar la suite de UI**

```
cd host/data/ui
node --test *.test.mjs
```

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/app.js host/data/ui/inspector.js
git commit -m "feat(ui): colour the whole selection and add after its last cue"
```

---

### Task 9: Sonda CDP

**Files:**
- Create: `tools/debug/probe_multiselect.py`

**Interfaces:**
- Consumes: los cinco comandos plurales y el campo `cause` que `dev_server.py` replica desde la fase 1.

**Reglas que la sonda debe respetar** (cada una ha costado una sesión en este proyecto):
- Arranca **su propio** `dev_server` (`:8765`); el puerto CDP es `:9333`. No encadenar sondas.
- `--window-size 1400,1400`, o las filas caen fuera del `.cuelist`, que tiene scroll propio.
- El valor de `Runtime.evaluate` llega en `msg.result.result.value`, con `awaitPromise:true` y
  `returnByValue:true`.
- Headless entrega solo el **primer** `pointerup` por sesión de página: `Page.navigate` fresco antes
  de cada gesto de arrastre.
- Afirmar **valores exactos**, no presencia.
- Toda lectura de `window` con valor por defecto (`|| 0`), o la comprobación en negativo revienta con
  `TypeError` en vez de listar los FAIL.
- Cabecera al estilo de `probe_consistency.py`: qué mide y qué **no** mide.

- [ ] **Step 1: Escribir las trece comprobaciones**

1. Un click deja el conjunto en una cue: `.cue.selected` es exactamente 1.
2. Ctrl+click sobre otra fila deja 2, y son las dos esperadas por id.
3. Ctrl+click sobre una ya seleccionada la quita: vuelve a 1.
4. Ctrl+click sobre la última que queda **no** vacía el conjunto: sigue en 1.
5. Shift+click desde el ancla marca el rango completo, en orden visible.
6. El realce de la fila seleccionada es el **valor exacto** del `color-mix`, leído con
   `getComputedStyle`, y la fila del playhead conserva su contorno `--accent`.
7. Ctrl+A marca todas las de la lista activa.
8. Delete con dos marcadas manda **`remove_cues`** con los dos ids, leído del snapshot del
   `dev_server` y no de la UI.
9. Colorear con dos marcadas manda `color_cue` con `cue_ids`, y las dos filas quedan pintadas.
10. Un `playhead_moved` con `cause: "advance"` colapsa el conjunto a una sola fila.
11. Un `playhead_moved` con `cause: "select"` **no** toca el conjunto. Es la comprobación central de
    la decisión del `cause` y la única forma offline de probar el caso de dos paneles.
12. Tras un `show_edited` que borró una de las seleccionadas, el conjunto ya no la contiene: la
    reconciliación por intersección.
13. Seleccionar dos hijos de un grupo, **plegar el grupo**, provocar un resync y desplegarlo otra vez:
    los dos siguen marcados. Mide que la reconciliación usa `allCueIds` y no `visibleIds`; con
    `visibleIds` la selección se evapora al plegar, sin que nada lo diga.

- [ ] **Step 2: Ejecutarla**

```
python tools/debug/probe_multiselect.py
```

Esperado: 13/13.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_multiselect.py
git commit -m "test(probe): multi-selection gestures, painting and the cause rule"
```

---

### Task 10: Comprobación en negativo y cierre de la fase

**Files:**
- Modify: `state.md`

- [ ] **Step 1: Comprobación en negativo**

```
python tools/debug/negcheck.py <sha-anterior-a-la-fase-2> tools/debug/probe_multiselect.py host/data/ui
```

Retrocede **`host/data/ui`**, que es lo único que esta fase cambia. `host/tools/dev_server.py` y
`host/tools/fixtures/` son instrumento y **no se retroceden** (trampa de s81 y s88).

Anotar **cuántas de las 13 caen y cuáles no**. Una que pase en los dos árboles mide otra cosa: o se
afila o se documenta en la cabecera qué mide en realidad.

- [ ] **Step 2: Suites completas**

```
cd host/data/ui && node --test *.test.mjs
core\build\Debug\spectra-core-tests.exe
host\build\Debug\spectra-host-tests.exe
```

Esperado: UI por encima de 220; core **949/255** y host **2290/497** sin cambio, porque esta fase no
toca C++.

- [ ] **Step 3: Smoke en vivo en OBS, con dos paneles**

Compilar e instalar el dll, abrir el dock y un panel de LAN, y comprobar lo que solo se ve en vivo:

1. Marcar cinco cues en el panel de LAN, hacer click en una fila **desde el dock**, y ver que la
   selección de LAN **sigue entera**. Es la razón de ser del campo `cause`.
2. Con esas cinco marcadas, pulsar **GO** en el dock: la selección de LAN colapsa a la cue en standby.
3. Borrar un bloque de cinco: un solo Ctrl+Z lo devuelve entero **y en su orden**.
4. Arrastrar un bloque de tres: aterrizan juntas y en orden; un solo Ctrl+Z.
5. Colorear cinco de golpe y deshacer con una sola pulsación.
6. Borrar un bloque que incluya una cue **sonando**: el confirm dice cuántas y el audio para.

- [ ] **Step 4: Actualizar `state.md`**

Entrada en History con lo ocurrido, el resultado de la comprobación en negativo (cuántas cayeron), el
del smoke y los recuentos nuevos. Marcar la fase 2 como hecha en el TODO de multi-selección.

- [ ] **Step 5: Commit**

```bash
git add state.md
git commit -m "docs(state): multi-selection phase 2 done"
```

---

## Notas para quien ejecute

- **Nada de C++ en esta fase.** El backend ya está; si parece que falta un comando, mirar
  `bridge_commands.cpp` antes de añadir nada.
- **El playhead no se toca.** Sigue siendo del motor y sigue siendo el ancla; el inspector, la
  waveform, el warp y la timeline lo leen igual que antes. Si una task obliga a tocarlos, algo se ha
  desviado del spec.
- **Si una comprobación de la sonda pasa antes de implementar su task, parar.** Es el fallo más caro
  y más repetido de este proyecto: s85, s86, s90, y dos veces en la fase 1 de esta misma sesión.
- **Subir/bajar/indentar/sacar quedan sobre el ancla** (Task 7): límite conocido y anotado.
