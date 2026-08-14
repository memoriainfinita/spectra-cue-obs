# Capa de consistencia: acciones de fila, iconos, contraste y edición en línea — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que la acción más directa sobre una cue deje de ser invisible hasta apuntarla, que ningún control dependa de la fuente del sistema para dibujarse, que lo atenuado siga siendo legible, y que se vea qué celdas se editan.

**Architecture:** Cuatro arreglos independientes que comparten un archivo nuevo. El único componente nuevo es un catálogo de iconos de interfaz (`ui_icons.mjs`), hermano de `cue_icons.mjs` pero separado: uno es el icono del *tipo* de cue, el otro son iconos de *acción y estado*, dos catálogos con ciclos de vida distintos. Lo demás es CSS y sustitución en los sitios de llamada. Sin C++, sin ruta nueva, sin recompilar el dll.

**Tech Stack:** Preact + htm sin build (módulos ES servidos tal cual), módulos puros `.mjs` testados con `node --test`, sonda CDP en Python contra `host/tools/dev_server.py`.

**Fase 7 de 7 del slice de UX, la que lo cierra.** Spec: `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md`, secciones 6 (A2), 10 (B4), 11 (B5) y 12 (C1); punto 8 del orden de implementación.

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo.
- Comentarios y código en inglés. Nunca nombres de productos de terceros en comentarios de código.
- Los módulos `.mjs` puros no importan Preact ni tocan el DOM: son testables con `node --test`.
- Todo texto visible sale de `strings.json`; ningún literal de interfaz en el `.js`.
- Los tests de UI se ejecutan desde `host/data/ui` con `node --test *.test.mjs` (pasarle el directorio falla).
- Baseline a superar, verificado en s81: UI **174 tests en 24 archivos**. Core y host no se tocan en esta fase.
- Un commit atómico por task, mensaje en inglés.
- Se trabaja en `master`, sin ramas.

## Decisiones tomadas al escribir el plan

- **El alcance de §10 es el inventario real, no el que listó el spec** (decisión del usuario). El spec nombró 4 sitios; el inventario son **17 solo para "eliminar", con tres grafías distintas**: `✕` en 9 (`app.js:537`, `app.js:679`, `buses.js:58`, `feedback.js:60`, `midi_destinations.js:28`, `osc_destinations.js:28`, `sidebar.js:48`, `sidebar.js:86`, `triggers.js:119`), ASCII `x` en 6 (`http_destinations.js:29`, `:37`, `inspector.js:355`, `:404`, `:428`, `:464`) y `×` en 2 (`action_buttons.js:132`, `:151`). Migrar 4 de 17 dejaría conviviendo SVG con tres glifos, peor que ahora.
- **La columna de estado también pasa a SVG** (decisión del usuario). El comentario de s79 (`app.js:535-536`) justificaba no meter los marcadores en `cue_icons.mjs` porque un estado no es un tipo de cue, y eso sigue siendo cierto: `ui_icons.mjs` es precisamente el catálogo hermano que faltaba. Ese comentario **se sustituye**, no se borra sin más.
- **El catálogo expone `icon(key, size)`, no cadenas fijas**, al contrario que `cue_icons.mjs`. Aquí hacen falta tres tamaños reales: 12 en la columna de estado (`font-size: 10px`), 14 en las acciones de fila y de Active Cues (`font-size: 11px`) y 16 donde acompaña a texto normal. Guardar tres cadenas por icono sería peor.
- **El caret del desplegable entra en §6, no en §10.** `.dd-cell .dd-caret { opacity: 0 }` (`styles.css:319`) lo deja invisible hasta el hover: es exactamente el defecto A2, en otro control. Y desde s81 el desplegable se opera con teclado, así que debe aparecer también **con el foco**, no solo con el ratón.
- **§11 se resuelve con `--dim`, que ya existe, sin variable nueva.** Medido con la misma aritmética WCAG de `cue_color.mjs`: `.transport .view-toggle.off` al 45% da un efectivo `#72757c` = **3.41:1** sobre `--panel`, y `.ab-cell.empty` al 50% deja el texto tenue en `#50545b` = **2.33:1** sobre `--bg`. Ambos por debajo de AA (4.5). `--dim` (`#8a8f99`) mide **4.61:1** sobre `--row` y **5.47:1** sobre `--bg`: pasa sin inventar nada.
- **Las opacidades de `:disabled` se quedan.** El spec §11 nombra dos casos y son los dos que atenúan *texto activo*. Un control deshabilitado atenuado es convención universal y no está en el encargo.
- **El cursor de texto de §12 es incondicional; el subrayado, solo al pasar por encima.** Un cursor solo se ve cuando el puntero ya está sobre la celda, así que condicionarlo al hover no cambia nada visible y sí lo haría imposible de comprobar desde la sonda.
- **El gesto de edición no cambia**: sigue siendo doble clic (spec §12).

Un límite conocido, escrito para que no se lea luego como defecto:

- **Los iconos no llevan texto alternativo propio.** Cada botón ya tiene su `title` desde `strings.json` (`S.play`, `S.stop`, `S.remove_list`…), que es lo que anuncia un lector de pantalla; el `<svg>` va con `aria-hidden="true"` para no duplicar el anuncio. Los pocos botones sin `title` hoy lo ganan en su task.

## File Structure

| Archivo | Responsabilidad |
|---|---|
| `host/data/ui/ui_icons.mjs` | **Nuevo.** Catálogo de iconos de acción y estado, con tamaño por llamada. |
| `host/data/ui/ui_icons.test.mjs` | **Nuevo.** Tests Node del anterior, incluida la correspondencia con `cue_status.mjs`. |
| `host/data/ui/app.js` | Columna de estado, plegado de grupo, acciones de fila, descarte del aviso. |
| `host/data/ui/sidebar.js` | Botones de Active Cues; eliminar lista y set. |
| `host/data/ui/dropdown.js` | El caret pasa a SVG. |
| `host/data/ui/inspector.js` | Eliminar send, argumento OSC, cabecera HTTP y mensaje MIDI. |
| `host/data/ui/action_buttons.js` | Los dos `×`. |
| `host/data/ui/buses.js`, `feedback.js`, `triggers.js`, `osc_destinations.js`, `midi_destinations.js`, `http_destinations.js` | Un botón de eliminar cada uno (dos en HTTP). |
| `host/data/ui/warp.js` | Play/pausa del preview. |
| `host/data/ui/styles.css` | §6 acciones y caret, §11 contraste medido, §12 pista de edición, tamaño de los SVG. |
| `host/data/ui/strings.json` | `title` para los botones que hoy no tienen. |
| `tools/debug/probe_consistency.py` | **Nuevo.** Sonda CDP offline de las cuatro secciones. |
| `documentation/manual/03-interface.md` | Describe los controles de fila. |

---

### Task 1: catálogo de iconos de interfaz

**Files:**
- Create: `host/data/ui/ui_icons.mjs`
- Test: `host/data/ui/ui_icons.test.mjs`

**Interfaces:**
- Consumes: `rowMarkers` de `cue_status.mjs` (solo en el test, para la comprobación de correspondencia).
- Produces: `icon(key, size = 14) -> string` (SVG en línea, `""` si la clave no existe) y `UI_ICON_KEYS` (array de claves). Las tasks 2-5 lo consumen.

- [ ] **Step 1: Write the failing test**

Crear `host/data/ui/ui_icons.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { icon, UI_ICON_KEYS } from "./ui_icons.mjs";
import { rowMarkers } from "./cue_status.mjs";

test("every icon renders monochrome inline svg", () => {
  for (const k of UI_ICON_KEYS) {
    const s = icon(k);
    assert.match(s, /^<svg /, k);
    assert.match(s, /viewBox="0 0 24 24"/, k);
    assert.match(s, /currentColor/, k);
    assert.match(s, /aria-hidden="true"/, k);
  }
});

test("the size argument reaches the markup", () => {
  assert.match(icon("play", 12), /width="12" height="12"/);
  assert.match(icon("play"), /width="14" height="14"/);   // default
});

test("an unknown key renders nothing rather than throwing", () => {
  assert.equal(icon("no_such_icon"), "");
  assert.equal(icon(undefined), "");
});

test("every status marker has an icon", () => {
  // A marker with no icon would render an empty cell: the row would claim
  // nothing is happening while a cue is live.
  const markers = rowMarkers({
    playhead: true, live: { paused: false }, broken: true, armed: false,
  }).concat(rowMarkers({ live: { paused: true } }));
  for (const m of markers) assert.notEqual(icon(m), "", m);
});

test("the action keys the components call all exist", () => {
  for (const k of ["play", "pause", "stop", "devamp", "remove",
                   "collapsed", "expanded", "caret"])
    assert.notEqual(icon(k), "", k);
});
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cd "host/data/ui" && node --test ui_icons.test.mjs
```

Esperado: FAIL, `Cannot find module ... ui_icons.mjs`.

- [ ] **Step 3: Write minimal implementation**

Crear `host/data/ui/ui_icons.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Interface icons: actions (play, stop, remove) and row states (running,
// paused, broken). Deliberately separate from cue_icons.mjs, which is the
// catalogue of cue *types*: the two have different lifecycles, and a state
// marker is not a cue type.
//
// Unlike cue_icons.mjs this exports a function rather than fixed strings,
// because the same icon is drawn at three sizes: 12 in the status column,
// 14 in the row and Active Cues buttons, 16 next to normal text.
//
// The svg carries aria-hidden: every button that uses one already has a title
// from strings.json, and announcing both would read the control twice.

const PATHS = {
  play: '<polygon points="6 3 20 12 6 21 6 3"/>',
  pause: '<rect x="6" y="4" width="4" height="16" rx="1"/>' +
         '<rect x="14" y="4" width="4" height="16" rx="1"/>',
  stop: '<rect x="5" y="5" width="14" height="14" rx="2"/>',
  // Devamp: leave the loop and run to the end -- skip-forward, not a loop glyph.
  devamp: '<polygon points="5 4 15 12 5 20 5 4"/><line x1="19" x2="19" y1="5" y2="19"/>',
  remove: '<line x1="18" x2="6" y1="6" y2="18"/><line x1="6" x2="18" y1="6" y2="18"/>',
  collapsed: '<polyline points="9 18 15 12 9 6"/>',
  expanded: '<polyline points="6 9 12 15 18 9"/>',
  caret: '<polyline points="6 9 12 15 18 9"/>',
  // Row states, in the order rowMarkers emits them.
  playhead: '<polygon points="6 3 20 12 6 21 6 3"/>',
  running: '<circle cx="12" cy="12" r="7" fill="currentColor" stroke="none"/>',
  paused: '<rect x="6" y="4" width="4" height="16" rx="1"/>' +
          '<rect x="14" y="4" width="4" height="16" rx="1"/>',
  broken: '<path d="M12 9v4"/><path d="M12 17h.01"/>' +
          '<path d="M10.29 3.86 1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86' +
          'a2 2 0 0 0-3.42 0z"/>',
  disarmed: '<circle cx="12" cy="12" r="8"/><line x1="6" x2="18" y1="18" y2="6"/>',
};

export const UI_ICON_KEYS = Object.keys(PATHS);

export function icon(key, size = 14) {
  const inner = PATHS[key];
  if (!inner) return "";
  return `<svg viewBox="0 0 24 24" width="${size}" height="${size}" fill="none" ` +
    `stroke="currentColor" stroke-width="2" stroke-linecap="round" ` +
    `stroke-linejoin="round" aria-hidden="true">${inner}</svg>`;
}
```

`play` y `playhead` comparten geometría a propósito: son el mismo signo con dos significados (una acción y un estado), y separarlos permite cambiar uno sin arrastrar el otro.

- [ ] **Step 4: Run test to verify it passes**

```bash
cd "host/data/ui" && node --test ui_icons.test.mjs
```

Esperado: PASS, 5 casos.

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos** (174/24 + 5/1).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/ui_icons.mjs host/data/ui/ui_icons.test.mjs
git commit -m "feat(ui): interface icon catalogue"
```

---

### Task 2: las acciones de fila y el caret dejan de esconderse

**Files:**
- Modify: `host/data/ui/styles.css:81-85` (`td.actions`), `:319-320` (`.dd-cell .dd-caret`)

**Interfaces:**
- Consumes: nada.
- Produces: controles de fila visibles siempre; la task 8 lo comprueba.

Spec §6: `td.actions button { visibility: hidden }` y visibles solo con `tr.cue:hover`. La acción más directa sobre una cue es invisible hasta apuntarla, y en táctil no hay hover.

- [ ] **Step 1: acciones de fila siempre visibles**

En `host/data/ui/styles.css`, sustituir las tres reglas de `td.actions` (líneas 81-85) por:

```css
td.actions { white-space: nowrap; text-align: right; }
/* Always visible, muted. Hidden-until-hover made the most direct action on a
   cue unreachable by touch and invisible to anyone not already pointing at the
   row. The colour derives from the row's own foreground so a coloured row
   recomputes it instead of falling back to the global --dim. */
td.actions button { background: none; border: none; color: var(--cue-fg-dim, var(--dim));
  cursor: pointer; font-size: 11px; padding: 0 3px; display: inline-flex;
  align-items: center; opacity: 0.75; }
td.actions button:hover:not(:disabled), td.actions button:focus-visible {
  opacity: 1; color: var(--cue-fg, var(--text)); }
td.actions button:disabled { opacity: 0.35; cursor: default; }
td.actions button svg { display: block; }
```

La opacidad que queda es la del **estado normal frente a hover**, no una atenuación de legibilidad: el color base ya es el `--cue-fg-dim` calculado, que la task 6 no toca.

- [ ] **Step 2: el caret aparece también con el foco**

En `host/data/ui/styles.css`, sustituir las dos reglas del caret en celda (líneas 319-320) por:

```css
/* The caret is the only hint that this cell opens a list. Since the dropdown
   is keyboard-operable it has to show on focus too, not just under the mouse. */
.dd-cell .dd-caret { opacity: 0.45; }
tr.cue:hover .dd-cell .dd-caret,
.dd-cell .dd-btn:focus-visible .dd-caret { opacity: 1; }
```

- [ ] **Step 3: comprobar que la suite sigue en verde**

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos**.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/styles.css
git commit -m "feat(ui): row actions and the cell caret stop hiding until hover"
```

---

### Task 3: la fila de cue pasa a SVG

**Files:**
- Modify: `host/data/ui/app.js:535-541` (`STATUS_GLYPH`/`STATUS_TITLE`), `:589-592` (columna de estado), `:599-601` (plegado), `:633-644` (acciones), `:679` (descarte del aviso)
- Modify: `host/data/ui/styles.css:62-64` (`td.cue-status`)

**Interfaces:**
- Consumes: `icon` de la task 1.
- Produces: cero glifos de texto en la fila de cue.

- [ ] **Step 1: importar el catálogo**

En `host/data/ui/app.js`, junto a la importación existente de `cue_icons.mjs`, añadir:

```js
import { icon } from "/ui_icons.mjs";
```

- [ ] **Step 2: la columna de estado**

Sustituir el bloque `STATUS_GLYPH`/`STATUS_TITLE` (líneas 535-541) por:

```js
// The markers are icons from ui_icons.mjs, not the cue-type catalogue: a state
// is not a cue type, which is why the two catalogues stay separate.
const STATUS_TITLE = {
  playhead: "st_playhead", running: "st_running", paused: "st_paused",
  broken: "badge_broken", disarmed: "badge_disarmed",
};
```

Y sustituir el render de la columna (líneas 589-592) por:

```js
      <td class="cue-status">${rowMarkers(
        { playhead: isPlayhead, live, broken: st.broken.has(cue.id), armed: cue.armed })
        .map((m) => html`<span key=${m} class=${"st st-" + m}
          title=${S[STATUS_TITLE[m]]}
          dangerouslySetInnerHTML=${{ __html: icon(m, 12) }}></span>`)}</td>
```

- [ ] **Step 3: el plegado de grupo**

Sustituir el `<span class="group-toggle">` (líneas 599-601) por:

```js
          ${isGroup ? html`<span class="group-toggle" title=${S.toggle_group}
              onClick=${(e) => { e.stopPropagation(); store.toggleCollapsed(cue.id); }}
              dangerouslySetInnerHTML=${{
                __html: icon(collapsed ? "collapsed" : "expanded", 12) }}></span>` : null}
```

- [ ] **Step 4: las acciones de fila**

Sustituir el contenido de `<td class="actions">` (líneas 633-644) por:

```js
      <td class="actions">
        ${!live
          ? html`<button title=${S.play}
              onClick=${(e) => { e.stopPropagation(); postCmd("play_cue", { cue_id: cue.id }); }}
              dangerouslySetInnerHTML=${{ __html: icon("play") }}></button>`
          : live.paused
            ? html`<button class="paused-on" title=${S.resume}
                onClick=${(e) => { e.stopPropagation(); postCmd("resume_cue", { cue_id: cue.id }); }}
                dangerouslySetInnerHTML=${{ __html: icon("play") }}></button>`
            : html`<button title=${S.pause}
                onClick=${(e) => { e.stopPropagation(); postCmd("pause_cue", { cue_id: cue.id }); }}
                dangerouslySetInnerHTML=${{ __html: icon("pause") }}></button>`}
        <button title=${S.stop} disabled=${!live}
          onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}
          dangerouslySetInnerHTML=${{ __html: icon("stop") }}></button>
      </td>
```

Un elemento con `dangerouslySetInnerHTML` **no puede llevar hijos**: por eso el `title` queda como atributo y el botón se cierra vacío.

- [ ] **Step 5: el descarte del aviso**

Sustituir el botón de la línea 679 por:

```js
          onClick=${() => store.dismissNotice()}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>`
```

Comprobar en el contexto que el `title` del botón sigue presente; si no lo tiene, añadir `title=${S.dismiss}` y la cadena en la task 5.

- [ ] **Step 6: alinear los iconos en la columna de estado**

En `host/data/ui/styles.css`, sustituir la regla `td.cue-status` (líneas 62-64) por:

```css
td.cue-status { width: 1%; padding: 4px 2px 4px 5px; white-space: nowrap;
  line-height: 1; }
td.cue-status .st { margin-right: 2px; display: inline-flex; vertical-align: middle; }
td.cue-status .st svg { display: block; }
.group-toggle svg { display: block; }
```

Desaparece `font-size: 10px`, que era el tamaño de los glifos: ahora el tamaño lo fija el atributo del `<svg>`.

- [ ] **Step 7: verificar**

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos**.

```bash
cd "host/data/ui" && node -e "const s=require('fs').readFileSync('app.js','utf8'); const g=[...'▶❚■▸▾✕○']; console.log(g.filter(c=>s.includes(c)))"
```

Esperado: `[]` — ningún glifo de esa familia queda en `app.js`. El `●` de `modified-dot` (`app.js:450`) **no** está en esa lista y se queda: es un indicador de "sin guardar" junto al nombre del show, no un control.

- [ ] **Step 8: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): cue row status, group toggle and actions become svg"
```

---

### Task 4: el sidebar pasa a SVG

**Files:**
- Modify: `host/data/ui/sidebar.js:46-48` (eliminar lista), `:84-86` (eliminar set), `:160-167` (botones de Active Cues)

**Interfaces:**
- Consumes: `icon` de la task 1.
- Produces: cero glifos de texto en el sidebar.

- [ ] **Step 1: importar el catálogo**

En `host/data/ui/sidebar.js`, tras las importaciones existentes, añadir:

```js
import { icon } from "/ui_icons.mjs";
```

- [ ] **Step 2: eliminar lista y set**

Sustituir el botón de la línea 46-48 por:

```js
    <button class="list-del" title=${S.remove_list} disabled=${!l.removable}
      onClick=${(e) => { e.stopPropagation();
        if (l.removable) postCmd("remove_list", { list_id: l.id }); }}
      dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
```

Y el de las líneas 84-86 por:

```js
    <button class="list-del" title=${S.remove_set} disabled=${!s.removable}
      onClick=${(e) => { e.stopPropagation();
        if (s.removable) postCmd("remove_set", { set_id: s.id }); }}
      dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
```

- [ ] **Step 3: los botones de Active Cues**

Sustituir los tres botones (líneas 160-167) por:

```js
      <button class="ac-btn" title=${paused ? S.resume : S.pause}
        onClick=${(e) => { e.stopPropagation();
          postCmd(paused ? "resume_cue" : "pause_cue", { cue_id: cue.id }); }}
        dangerouslySetInnerHTML=${{ __html: icon(paused ? "play" : "pause") }}></button>
      ${vamping && html`<button class="ac-btn ac-devamp" title=${S.devamp}
        onClick=${(e) => { e.stopPropagation(); postCmd("devamp_cue", { cue_id: cue.id }); }}
        dangerouslySetInnerHTML=${{ __html: icon("devamp") }}></button>`}
      <button class="ac-btn" title=${S.stop}
        onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}
        dangerouslySetInnerHTML=${{ __html: icon("stop") }}></button>
```

- [ ] **Step 4: alinear**

En `host/data/ui/styles.css`, tras la regla `.ac-btn:hover` (línea 384), añadir:

```css
.ac-btn { display: inline-flex; align-items: center; }
.ac-btn svg, .list-del svg { display: block; }
.list-del { display: inline-flex; align-items: center; }
```

- [ ] **Step 5: verificar**

```bash
cd "host/data/ui" && node -e "const s=require('fs').readFileSync('sidebar.js','utf8'); const g=[...'▶⏸⏹⤳✕']; console.log(g.filter(c=>s.includes(c)))"
```

Esperado: `[]`.

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos**.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/sidebar.js host/data/ui/styles.css
git commit -m "feat(ui): sidebar buttons become svg"
```

---

### Task 5: los 13 botones de eliminar restantes, el caret y el preview del warp

**Files:**
- Modify: `host/data/ui/dropdown.js:88` (caret), `inspector.js:355`, `:404`, `:428`, `:464`, `action_buttons.js:132`, `:151`, `buses.js:58`, `feedback.js:60`, `triggers.js:119`, `osc_destinations.js:28`, `midi_destinations.js:28`, `http_destinations.js:29`, `:37`, `warp.js:159`
- Modify: `host/data/ui/strings.json` (títulos que faltan)

**Interfaces:**
- Consumes: `icon` de la task 1.
- Produces: cero glifos de texto en toda la UI.

Es la task larga pero repetitiva: en cada archivo, importar `icon` y sustituir el contenido del botón. El patrón es siempre el mismo.

- [ ] **Step 1: el caret del desplegable**

En `host/data/ui/dropdown.js`, añadir la importación:

```js
import { icon } from "/ui_icons.mjs";
```

y sustituir el `<span class="dd-caret">▾</span>` (línea 88) por:

```js
      <span class="dd-label">${label}</span><span class="dd-caret"
        dangerouslySetInnerHTML=${{ __html: icon("caret", 12) }}></span>
```

- [ ] **Step 2: los cuatro del inspector**

En `host/data/ui/inspector.js`, añadir la importación `import { icon } from "/ui_icons.mjs";` y sustituir los cuatro botones. El de sends (línea 355):

```js
              <button class="send-rm" title=${S.remove} onClick=${() => rmRow(i)}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
```

El de argumentos OSC (línea 404):

```js
                onClick=${() => set(removeArg(args, i))} title=${S.remove}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
```

El de cabeceras HTTP (línea 428):

```js
                onClick=${() => set(removeHeader(headers, i))} title=${S.remove}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
```

El de mensajes MIDI (línea 464):

```js
                onClick=${() => set(removeMessage(msgs, i))} title=${S.remove}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
```

El `title="Remove send"` literal de la línea 355 **desaparece**: era el único texto de interfaz escrito en el `.js`, contra la regla del proyecto.

- [ ] **Step 3: los seis paneles de configuración**

En cada uno de `buses.js`, `feedback.js`, `triggers.js`, `osc_destinations.js`, `midi_destinations.js` y `http_destinations.js`: añadir `import { icon } from "/ui_icons.mjs";` y sustituir el contenido del botón de eliminar por el atributo, conservando su `onClick` y su `title` actuales. Donde no haya `title`, añadir `title=${S.remove}`.

Ejemplo, `buses.js:58`:

```js
      onClick=${() => postCmd("remove_bus", { bus_id: bus.id })} title=${S.remove}
      dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>` : null}
```

`http_destinations.js` tiene **dos**: el del destino (línea 29) y el de cada cabecera (línea 37).

- [ ] **Step 4: los dos de Action Buttons**

En `host/data/ui/action_buttons.js`, añadir la importación y sustituir los dos `×` (líneas 132 y 151) por el mismo patrón, con `title=${S.cancel}` en el de cancelar creación (línea 132) y `title=${S.btn_remove}` en el de quitar el botón (línea 151), que ya existe en `strings.json`.

- [ ] **Step 5: el play/pausa del warp**

En `host/data/ui/warp.js`, añadir la importación y sustituir la línea 159 por:

```js
      <button class="warp-playpause" title=${playing ? S.pause : S.play}
        onClick=${onPlayPause}
        dangerouslySetInnerHTML=${{ __html: icon(playing ? "pause" : "play", 12) }}></button>
```

- [ ] **Step 6: la única cadena que falta**

Verificado contra `strings.json`: `remove` (`:154`), `cancel` (`:44`), `dismiss` (`:46`), `btn_remove` (`:210`), `play` (`:35`), `stop` (`:36`) y `devamp` (`:37`) **ya existen**. Solo falta la del plegado. Añadir tras `"stop"` (línea 36):

```json
  "toggle_group": "Expand or collapse group",
```

- [ ] **Step 7: alineación común de los botones con icono**

En `host/data/ui/styles.css`, añadir una regla al final de la hoja:

```css
/* Any button whose whole content is an icon: keeps the glyph centred and stops
   the line-height of the surrounding text from stretching it. */
button svg { display: block; }
.send-rm, .warp-playpause { display: inline-flex; align-items: center;
  justify-content: center; }
```

- [ ] **Step 8: verificar que no queda ni un glifo**

```bash
cd "host/data/ui" && node - <<'EOF'
const fs = require("fs");
const glyphs = [..."▶❚■▸▾✕○⏸⏹⤳×"];
let bad = 0;
for (const f of fs.readdirSync(".").filter((x) => x.endsWith(".js"))) {
  const s = fs.readFileSync(f, "utf8");
  // only glyphs rendered as element content
  const re = new RegExp(">\\s*[" + glyphs.join("") + "]{1,2}\\s*<", "g");
  const hits = s.match(re);
  if (hits) { console.log(f, hits); bad += hits.length; }
}
// ASCII x used as a button label
for (const f of fs.readdirSync(".").filter((x) => x.endsWith(".js"))) {
  const hits = fs.readFileSync(f, "utf8").match(/>\s*x\s*<\/button>/g);
  if (hits) { console.log(f, "ascii-x", hits.length); bad += hits.length; }
}
console.log(bad === 0 ? "CLEAN" : "REMAINING " + bad);
EOF
```

Esperado: `CLEAN`.

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos**.

- [ ] **Step 9: Commit**

```bash
git add host/data/ui/
git commit -m "feat(ui): the remaining text glyphs become svg icons"
```

---

### Task 6: contraste medido

**Files:**
- Modify: `host/data/ui/styles.css:20` (`.transport .view-toggle.off`), `:272` (`.ab-cell.empty`)

**Interfaces:**
- Consumes: nada.
- Produces: cero atenuación por opacidad sobre texto activo. La task 8 lo comprueba.

Medido con la aritmética WCAG de `cue_color.mjs`: al 45%, `.view-toggle.off` deja el texto en un efectivo `#72757c` = **3.41:1** sobre `--panel`; `.ab-cell.empty` al 50% deja el texto tenue en `#50545b` = **2.33:1** sobre `--bg`. AA para texto normal es 4.5. `--dim` (`#8a8f99`) mide **4.61:1** sobre `--row` y **5.47:1** sobre `--bg`.

- [ ] **Step 1: el toggle apagado**

En `host/data/ui/styles.css`, sustituir la línea 20 por:

```css
/* An explicit colour instead of opacity: 0.45 over the row background left the
   label at 3.41:1, under the 4.5 floor. --dim measures 4.61:1 there. */
.transport .view-toggle.off { color: var(--dim); border-color: var(--border); }
```

- [ ] **Step 2: la celda vacía de Action Buttons**

Sustituir la línea 272 por:

```css
/* Opacity faded the label to 2.33:1. The dashed border carries the "empty"
   reading; the text only needs to stay legible. */
.ab-cell.empty { background: transparent; border-style: dashed;
  color: var(--dim); cursor: default; }
```

Y la línea siguiente (`.ab-panel.editing .ab-cell.empty`) sustituirla por:

```css
.ab-panel.editing .ab-cell.empty { color: var(--text); border-color: var(--accent);
  cursor: pointer; }
```

- [ ] **Step 3: comprobar que no queda opacidad sobre texto activo**

```bash
cd "host/data/ui" && grep -n "opacity" styles.css
```

Esperado: las coincidencias que queden son de `:disabled` (convención, fuera del encargo), de `.ac-row.paused`, de `.wf-title`/`.wf-empty`, del caret de la task 2 y de las acciones de fila de la task 2. **Ninguna en `.view-toggle.off` ni en `.ab-cell.empty`.**

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos**.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/styles.css
git commit -m "fix(ui): replace opacity dimming with measured colours"
```

---

### Task 7: pista visual en las celdas editables

**Files:**
- Modify: `host/data/ui/app.js:459-467` (`EditCell`, rama no editando)
- Modify: `host/data/ui/styles.css` (regla nueva)

**Interfaces:**
- Consumes: nada.
- Produces: clase `editable` en las celdas que abren edición. La task 8 la comprueba.

Spec §12: `EditCell` y `NextActionCell` requieren doble clic sin cursor, subrayado ni pista alguna.

- [ ] **Step 1: marcar la celda**

En `host/data/ui/app.js`, en la rama de `EditCell` que no está editando (líneas 462-467), añadir la clase:

```js
    return html`<td class="editable" style=${tdStyle || ""} onDblClick=${(e) => {
```

- [ ] **Step 2: la regla**

En `host/data/ui/styles.css`, tras la regla `.cell-edit` (línea 73), añadir:

```css
/* Double-click opens an editor here. The text cursor is unconditional -- a
   cursor is only ever seen while pointing at the cell anyway -- and the dotted
   rule appears on hover so the table does not read as underlined at rest.
   td.next is the Continue cell, whose dropdown opens on double-click too. */
td.editable, td.next { cursor: text; }
tr.cue:hover td.editable:hover { text-decoration: underline dotted var(--cue-fg-dim, var(--dim)); }
```

`td.next` no lleva la clase: su editor es el `Dropdown` con `openOn="dblclick"`, no un `EditCell`, así que se nombra por su clase propia.

- [ ] **Step 3: verificar**

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **179 tests en 25 archivos**.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): editable cells show they are editable"
```

---

### Task 8: sonda CDP offline

**Files:**
- Create: `tools/debug/probe_consistency.py`

**Interfaces:**
- Consumes: todo lo anterior; `probe.py` (helpers `CHROME`, `PORT`, `PROFILE`, `URL`, `cdp`, `ev`, `send`, `wait_port`).
- Produces: `PROBE OK`; código de salida distinto de cero si falla cualquier aserción.

Trampas heredadas que esta sonda respeta:

- **Chrome se lanza con la URL**, así que la primera carga precede a `setCacheDisabled` y `cdp_profile` se comparte entre ejecuciones: `Page.reload{ignoreCache:true}` tras conectar.
- **Afirmar "existe X" puede pasar por un defecto del navegador** (lección s81, `state.md`): las comprobaciones de color afirman el **valor exacto** calculado, no "es distinto de cero".

- [ ] **Step 1: escribir la sonda**

Crear `tools/debug/probe_consistency.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe: row controls are visible without hovering, every control draws
# an svg instead of a font glyph, dimmed text uses measured colours, and the
# editable cells say so.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# The glyph families the slice removes, as element content.
GLYPHS = "▶❚■▸▾✕○⏸⏹⤳×"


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

        # 1. Row actions are visible without hovering. getComputedStyle reports
        #    the resting state: no pointer is over the row.
        vis = ev(ws, """(() => {
          const b = document.querySelector('tr.cue td.actions button');
          if (!b) return 'no button';
          const s = getComputedStyle(b);
          return s.visibility + '/' + (parseFloat(s.opacity) > 0.5);
        })()""")
        assert vis == "visible/true", f"row actions still hidden: {vis}"

        # 2. Those buttons draw an svg, not a font glyph.
        svgs = ev(ws, """(() => {
          const bs = [...document.querySelectorAll('tr.cue td.actions button')];
          return bs.length + '/' + bs.filter(b => b.querySelector('svg')).length;
        })()""")
        assert svgs.split("/")[0] == svgs.split("/")[1] and not svgs.startswith("0/"), \
            f"row actions are not svg: {svgs}"

        # 3. The status column and the group toggle too.
        st = ev(ws, """(() => {
          const m = [...document.querySelectorAll('td.cue-status .st')];
          const g = [...document.querySelectorAll('.group-toggle')];
          return (m.length && m.every(x => x.querySelector('svg'))) + '/' +
                 (g.length ? g.every(x => x.querySelector('svg')) : 'nogroup');
        })()""")
        assert st.startswith("true/"), f"status markers are not svg: {st}"

        # 4. Not a single removed glyph is left as element content anywhere.
        left = ev(ws, """(() => {
          const bad = %r;
          const out = [];
          for (const el of document.querySelectorAll('button, span, td')) {
            if (el.children.length) continue;       // only leaf content
            const t = (el.textContent || '').trim();
            if (t.length <= 2 && [...t].some(c => bad.includes(c)))
              out.push((el.className || el.tagName) + ':' + t);
          }
          return out.join(', ');
        })()""" % GLYPHS)
        assert left == "", f"glyphs left in the DOM: {left}"

        # 5. The caret is visible at rest (0.45) and reaches 1 on focus.
        caret = ev(ws, """(() => {
          const c = document.querySelector('.dd-cell .dd-caret');
          if (!c) return 'no caret';
          const rest = getComputedStyle(c).opacity;
          const btn = c.closest('.dd-btn');
          btn.focus();
          return rest + '/' + getComputedStyle(c).opacity;
        })()""")
        assert caret.startswith("0.45/"), f"caret at rest is wrong: {caret}"

        # 6. Dimmed text uses the measured colour, not opacity. Asserting the
        #    exact value on purpose: "not zero" would pass on a browser default.
        off = ev(ws, """(() => {
          const b = document.querySelector('.transport .view-toggle');
          if (!b) return 'no toggle';
          b.classList.add('off');
          const s = getComputedStyle(b);
          const r = s.color + '/' + s.opacity;
          b.classList.remove('off');
          return r;
        })()""")
        assert off == "rgb(138, 143, 153)/1", f"view-toggle.off not remeasured: {off}"

        # 7. Editable cells advertise themselves.
        cur = ev(ws, """(() => {
          const td = document.querySelector('tr.cue td.editable');
          if (!td) return 'no editable cell';
          return getComputedStyle(td).cursor;
        })()""")
        assert cur == "text", f"editable cell has no text cursor: {cur}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
```

- [ ] **Step 2: ejecutar**

```bash
python tools/debug/probe_consistency.py
```

Esperado: `PROBE OK`.

- [ ] **Step 3: comprobar en negativo**

Anotar el SHA del commit anterior a la task 1 de este plan (`git log --oneline -14`, el padre del commit `feat(ui): interface icon catalogue`), y después:

```bash
git checkout <sha-del-padre> -- host/data/ui
python tools/debug/probe_consistency.py
```

Esperado: **FALLA** en la aserción 1 (`row actions still hidden: hidden/...`).

Restaurar y confirmar:

```bash
git checkout HEAD -- host/data/ui
python tools/debug/probe_consistency.py
```

Esperado: `PROBE OK`. **No continuar sin haber visto los dos resultados.** No usar `git stash`: llegado este punto todo está commiteado y no guardaría nada.

- [ ] **Step 4: arreglar las dos sondas que esta fase invalida**

**Verificado: dos sondas afirman el texto de un glifo y se ponen rojas con esta fase.** No es un fallo del producto: la afirmación deja de ser cierta a propósito, y hay que reescribirla en la misma task que la rompe.

`tools/debug/probe_active_cues.py:122` — sustituir:

```python
        out["first_btn_is_play"] = ev(ws, "document.querySelectorAll('.ac-row')[0].querySelectorAll('.ac-btn')[0].textContent.trim()==='▶'")
```

por (el botón ya no lleva texto; lo identifica su título, que sale de `strings.json`):

```python
        out["first_btn_is_play"] = ev(
            ws, "(() => { const b = document.querySelectorAll('.ac-row')[0]"
                ".querySelectorAll('.ac-btn')[0];"
                " return /play|resume/i.test(b.title) && !!b.querySelector('svg'); })()")
```

`tools/debug/probe_corner_pin.py:196-197` — las dos comprobaciones comparan `playpause_before == "▶"` y `playpause_after == "⏸"`. Localizar dónde se leen esos valores (`grep -n playpause tools/debug/probe_corner_pin.py`) y cambiar la lectura de `textContent` por el `title` del botón, con las mismas dos expectativas en texto: `play` antes y `pause` después.

- [ ] **Step 5: las sondas anteriores siguen verdes**

Correrlas **de una en una**: encadenarlas en un solo comando provoca carrera de puerto (lección s81).

```bash
python tools/debug/probe_active_cues.py
python tools/debug/probe_corner_pin.py
python tools/debug/probe_cue_color.py
python tools/debug/probe_focus_dropdown.py
python tools/debug/probe_sidebar_lists.py
```

Esperado: `PROBE OK` las cinco. `probe_cue_color.py:47` afirma que la primera celda es `cue-status` y `:86` que el marcador de playhead existe: las dos siguen siendo ciertas con SVG, porque miran la clase `.st` y no su texto.

- [ ] **Step 6: Commit**

```bash
git add tools/debug/probe_consistency.py tools/debug/probe_active_cues.py tools/debug/probe_corner_pin.py
git commit -m "test(ui): probe for visible row actions, svg icons, contrast and edit hints"
```

---

### Task 9: documentación de usuario

**Files:**
- Modify: `documentation/manual/03-interface.md`
- Modify: `documentation/manual/04-working-with-cues.md`

**Interfaces:**
- Consumes: el comportamiento de las tasks 2, 3 y 7.
- Produces: manual sincronizado.

- [ ] **Step 1: localizar lo que cambia**

```bash
grep -n "hover\|double-click\|double click" documentation/manual/03-interface.md documentation/manual/04-working-with-cues.md
```

Leer las coincidencias antes de escribir: hay que corregir toda afirmación de que un control aparece al pasar por encima.

- [ ] **Step 2: los controles de fila**

En `documentation/manual/03-interface.md`, donde se describa la fila de cue, dejar constancia de que los botones de reproducir/pausar/parar **están siempre visibles**, atenuados, y se realzan al apuntarlos o al enfocarlos con el teclado. Si el texto actual dice que aparecen con el ratón, sustituirlo; si no los menciona, añadir una línea a la descripción de la fila.

- [ ] **Step 3: la pista de edición**

En `documentation/manual/04-working-with-cues.md`, donde se explique la edición en línea, añadir que las celdas editables muestran cursor de texto y un subrayado punteado al pasar por encima, y que el gesto sigue siendo el doble clic.

- [ ] **Step 4: verificar**

```bash
grep -rn "appear when you hover\|only when you hover\|visible on hover" documentation/manual/
```

Esperado: sin coincidencias.

- [ ] **Step 5: Commit**

```bash
git add documentation/manual/
git commit -m "docs: row controls are always visible and editable cells show a hint"
```

---

### Task 10: despliegue y smoke en OBS real

**Files:**
- Modify: `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\` (copia)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: la única prueba que cuenta.

Sin recompilar: este plan no toca C++.

- [ ] **Step 1: cerrar OBS y desplegar**

Archivos tocados: `ui_icons.mjs`, `app.js`, `sidebar.js`, `dropdown.js`, `inspector.js`, `action_buttons.js`, `buses.js`, `feedback.js`, `triggers.js`, `osc_destinations.js`, `midi_destinations.js`, `http_destinations.js`, `warp.js`, `strings.json`, `styles.css` — **15**. Copiar de `host/data/ui/` al destino, archivando lo reemplazado en `.archive/deploy-backups/2026-08-02-consistency/`. **Archivar, nunca borrar.**

- [ ] **Step 2: verificar hash repo/instalado de los 15**

Esperado: idénticos los 15.

- [ ] **Step 3: relanzar OBS**

```
obs64.exe --disable-updater --remote-debugging-port=9222
```

con el CWD en `...\bin\64bit`. Recargar el panel con `Page.reload{ignoreCache:true}`.

- [ ] **Step 4: smoke, 8 comprobaciones**

El show real puede estar vacío: crear las cues de prueba por el bridge (`{cmd:'add_cue', type:'audio'}` y `{cmd:'add_cue', type:'group', mode:'timeline'}`), como en s81, en vez de buscar un botón en la interfaz.

1. Los botones de la fila se ven **sin pasar el ratón**, atenuados, y se realzan al apuntarlos.
2. Todos dibujan SVG: mismo tamaño y peso que los iconos de tipo de cue, no el de la fuente del sistema.
3. La columna de estado muestra sus marcadores como SVG con una cue sonando, y el triángulo del playhead se distingue del punto de "sonando".
4. El plegado de grupo abre y cierra, con su icono.
5. El caret de la columna Continue **se ve sin hover** y se realza al tabular hasta él.
6. Sobre una fila **coloreada**, los botones de acción y el subrayado de edición se recalculan con el color de la fila en vez de quedarse en el gris global.
7. Una celda editable muestra cursor de texto y subrayado punteado al pasar por encima; el doble clic sigue abriendo el editor.
8. Ningún botón de eliminar en el diálogo de configuración muestra ya un glifo de texto: buses, feedback, triggers y los tres tipos de destino.

Cero excepciones en `obs_listen.py`.

- [ ] **Step 5: cerrar OBS limpiamente**

`CloseMainWindow` + `WaitForExit`, **nunca** `-Force`.

- [ ] **Step 6: Commit**

Nada que commitear si el smoke pasa. Si obliga a tocar código, ese arreglo va en su propio commit.

---

## Gap-check del plan

Huecos detectados al escribir el plan, ya incorporados arriba:

1. **El inventario de §10 estaba incompleto por un factor de cuatro.** 17 sitios de "eliminar" con tres grafías (`✕`, ASCII `x`, `×`) frente a los 4 que listó el spec. Mismo patrón que el recuento de `<select>` en la fase anterior: la auditoría de s78 miró la lista de cues y el inspector, no los seis paneles de configuración.
2. **Un elemento con `dangerouslySetInnerHTML` no puede llevar hijos.** Todos los botones migrados quedan vacíos y su etiqueta pasa a `title`; escribirlos con el icono *y* texto dentro sería un error de render silencioso en preact.
3. **`.ab-cell.empty` no solo atenuaba texto**: la opacidad afectaba también al borde discontinuo, que es lo que comunica "vacío". Al sustituirla por color hay que fijar el borde aparte o la celda deja de leerse como hueco.
4. **La columna de estado perdía su `font-size: 10px` como fuente de tamaño.** Con SVG el tamaño lo fija el atributo; dejar el `font-size` sin más no rompe nada pero deja una regla mentirosa, y quitarlo sin poner `line-height` descuadra la fila.
5. **El `●` de `modified-dot` (`app.js:450`) NO entra.** Es un indicador junto al nombre del show, no un control, y el spec §10 habla de controles. La comprobación de la task 3 lo excluye explícitamente para que nadie lo "arregle" de más.
6. **`title="Remove send"` (`inspector.js:355`) es el único texto de interfaz escrito en un `.js`**, contra la regla del proyecto. Se corrige de paso, porque la task lo reescribe igualmente.
7. **Dos sondas existentes se ponen rojas con esta fase, verificado leyéndolas**: `probe_active_cues.py:122` afirma `textContent.trim()==='▶'` en el primer botón de Active Cues, y `probe_corner_pin.py:196-197` compara los glifos de play/pausa del preview del warp. Ambas pasan a identificar el botón por su `title` y por la presencia de un `<svg>`. `probe_cue_color.py` en cambio **no** se rompe: mira la clase `.st`, no su texto.
10. **Casi todas las cadenas ya existían.** El plan proponía añadir cuatro; comprobado en `strings.json`, siete de las ocho ya estaban (`remove`, `cancel`, `dismiss`, `btn_remove`, `play`, `stop`, `devamp`). Solo falta `toggle_group`. Añadir claves duplicadas habría dejado un JSON con la misma clave dos veces, donde gana la última en silencio.
11. **No existe una regla `.view-toggle.on`**, verificado: la comprobación de la sonda que añade la clase `off` a un toggle encendido no puede quedar anulada por una regla de igual especificidad.
8. **La comprobación del contraste tiene que afirmar el valor exacto**, no "no es transparente": es la lección de s81, donde "existe un outline" pasaba por el anillo por defecto de Chrome.
9. **El baseline de tests pasa de 174/24 a 179/25**: anotarlo en `state.md` al cerrar.

## Self-review

**Cobertura del spec.** §6 (acciones de fila): task 2, más el caret que es el mismo defecto en otro control. §10 (iconos): tasks 1, 3, 4 y 5, con el inventario real y con la columna de estado incluida por decisión del usuario. §11 (contraste): task 6, con los valores ya calculados en vez de dejarlos pendientes como hacía el spec. §12 (edición en línea): task 7. Con esto el slice queda cerrado: las 12 secciones del spec tienen fase ejecutada.

**Placeholders.** La task 5 y la task 9 son las únicas que describen sin transcribir cada sitio: la 5 da el patrón exacto y un ejemplo completo para 13 sustituciones idénticas, y la 9 manda leer el texto actual antes de reescribirlo porque no se puede citar un texto que hay que localizar primero. El resto lleva el código literal.

**Consistencia de tipos.** `icon(key, size = 14)` se define en la task 1 y se llama con esa firma en las tasks 3, 4 y 5; los tamaños usados (12 y 14) son los que el test de la task 1 fija. Las claves invocadas (`play`, `pause`, `stop`, `devamp`, `remove`, `collapsed`, `expanded`, `caret`, más las cinco de estado) son exactamente las que el test exige que existan.
