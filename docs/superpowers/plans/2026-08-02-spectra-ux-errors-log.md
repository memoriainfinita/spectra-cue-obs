# Errores con severidad + pestaña Log — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que un error no se desvanezca en 3 segundos como si fuera un aviso de "archivo copiado", y que exista un sitio donde mirar qué ha pasado durante la función.

**Architecture:** Dos piezas independientes que comparten el mismo canal de entrada (el SSE ya existente). (1) El toast gana severidad: `notice` pasa de string a `{ message, severity }`; `info` se autodestruye a los 3 s, `error` espera un descarte manual. (2) Un búfer circular de 200 sucesos en el cliente, alimentado desde `onEvent` en `app.js` — no desde `store.applyEvent` —, expuesto como tercera pestaña del sidebar. Sin ruta nueva en el bridge, sin C++: los eventos ya llegan.

**Tech Stack:** Preact + htm sin build (módulos ES servidos tal cual), módulos puros `.mjs` testados con `node --test`, sonda CDP en Python contra `host/tools/dev_server.py`.

**Fase 5 de 6 del slice de UX.** Spec: `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md`, sección 5 (hallazgo A3), punto 6 del orden de implementación.

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo.
- Comentarios y código en inglés. Nunca nombres de productos de terceros en comentarios de código.
- Los módulos `.mjs` puros no importan Preact ni tocan el DOM: son testables con `node --test`.
- Todo texto visible sale de `strings.json`; ningún literal de interfaz en el `.js`.
- Los tests de UI se ejecutan desde `host/data/ui` con `node --test *.test.mjs` (pasarle el directorio falla).
- Baseline a superar, verificado en s79: UI **156 tests en 22 archivos**. Core y host no se tocan en esta fase.
- Un commit atómico por task, mensaje en inglés.
- Se trabaja en `master`, sin ramas.

## Decisiones tomadas al escribir el plan

Puntos que el spec no fija y que aquí se resuelven, para que la ejecución no improvise:

- **Orden del log: el más reciente arriba**, sin autoscroll. Un autoscroll pelea con el usuario justo cuando está leyendo el error que acaba de aparecer.
- **La traducción del tipo de evento vive en `strings.json`** (`log_<type>`), con fallback al tipo crudo si falta la clave: un evento nuevo en el motor debe aparecer como `foo_bar`, nunca como `undefined`.
- **La hora la sella el cliente al recibir** (spec), formateada `HH:MM:SS` locales.
- **`appendLog` notifica** aunque `applyEvent` vaya a notificar después. El doble repintado solo ocurre en eventos poco frecuentes: los dos que llegan a decenas por segundo (`cue_progress`, `bus_level`) se descartan antes de tocar el estado y no repintan nada.
- **La `key` de cada fila la asigna el store** con un contador propio, no el módulo puro: así `log_buffer.mjs` sigue siendo una función sin estado y sus tests son deterministas.
- **Botón Clear** en la cabecera del panel. **Sin filtro por severidad** en la UI: no lo pide el spec y el búfer cabe en pantalla.
- **`show_edited`, `playhead_moved` y `show_modified_changed` SÍ entran en el log.** El spec solo excluye `cue_progress` y `bus_level`. Son ruidosos al editar, pero el log existe para leerse durante la función, cuando no se edita.

Dos límites conocidos, aceptados y escritos para que no se lean luego como defectos:

- **Un segundo error sustituye al primero en el toast.** Solo hay un toast; el error anterior deja de verse, pero queda en el log. Apilar toasts es una superficie nueva que el spec no pide.
- **Un error se queda incluso si se abre otro show.** `applySnapshot` no toca
  `notice`, y no puede tocarlo: se ejecuta en cada `show_edited`, así que
  limpiar ahí mataría el toast en cuanto alguien editara cualquier cosa. Es
  coherente con la regla — un error se va cuando se descarta, no cuando el
  programa decide.
- **Los eventos perdidos en una caída del SSE no se recuperan.** `EventSource` reconecta y `onOpen` dispara `resync`, que recompone el estado desde el snapshot pero no reemite el histórico: el log tiene un agujero en ese intervalo. Es inherente a un búfer de cliente; el registro completo es el JSONL del event logger de s39, que el spec descarta exponer.

## File Structure

| Archivo | Responsabilidad |
|---|---|
| `host/data/ui/log_buffer.mjs` | **Nuevo.** Puro: qué evento se registra, con qué severidad, recorte a 200, formato de hora. |
| `host/data/ui/log_buffer.test.mjs` | **Nuevo.** Tests Node del anterior. |
| `host/data/ui/store.js` | `notice` con severidad + `dismissNotice`; estado `log` + `appendLog`/`clearLog`. |
| `host/data/ui/app.js` | `Notice` con severidad y descarte; `onEvent` alimenta el log; cableado de la pestaña. |
| `host/data/ui/sidebar.js` | Tercera pestaña y `LogPanel`. |
| `host/data/ui/inspector.js` | El fallo de importación pasa a `error`. |
| `host/data/ui/strings.json` | Cadenas nuevas. |
| `host/data/ui/styles.css` | `.notice.error`, `.notice-dismiss`, `.log-*`. |
| `host/tools/dev_server.py` | Comando dev-only `_emit_event` para inyectar eventos por SSE. |
| `tools/debug/probe_log.py` | **Nuevo.** Sonda CDP offline de las dos piezas. |
| `tools/debug/probe_sidebar_lists.py` | Afirma la lista exacta de pestañas: la tercera la rompe. |
| `documentation/manual/03-interface.md` | Describe el sidebar como "two tabs". |
| `documentation/manual/05-cue-types.md` | Dice que un fallo HTTP "surfaces as a notice". |

---

### Task 1: módulo puro del búfer

**Files:**
- Create: `host/data/ui/log_buffer.mjs`
- Test: `host/data/ui/log_buffer.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces:
  - `LOG_MAX` = `200`
  - `logEntry(ev, at)` → `null` si el evento no se registra, o
    `{ at: number, type: string, severity: "info"|"error", cueId: string, message: string }`
  - `pushLog(buf, entry)` → array nuevo, recortado por la izquierda a `LOG_MAX`
  - `clockLabel(at)` → `"HH:MM:SS"` en hora local

- [ ] **Step 1: Write the failing test**

Crear `host/data/ui/log_buffer.test.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { LOG_MAX, logEntry, pushLog, clockLabel } from "./log_buffer.mjs";

test("logEntry: drops the two high-rate events", () => {
  assert.equal(logEntry({ type: "cue_progress", cue_id: "c1" }, 0), null);
  assert.equal(logEntry({ type: "bus_level", bus_id: "B" }, 0), null);
});

test("logEntry: keeps the rest, stamping the time it was given", () => {
  const e = logEntry({ type: "cue_started", cue_id: "c1" }, 1234);
  assert.deepEqual(e, { at: 1234, type: "cue_started", severity: "info",
                        cueId: "c1", message: "" });
});

test("logEntry: cue_error and cue_broken are errors", () => {
  assert.equal(logEntry({ type: "cue_error", message: "refused" }, 0).severity, "error");
  assert.equal(logEntry({ type: "cue_broken", cue_id: "c1" }, 0).severity, "error");
  assert.equal(logEntry({ type: "cue_stopped", cue_id: "c1" }, 0).severity, "info");
});

test("logEntry: carries the message and tolerates missing fields", () => {
  const e = logEntry({ type: "cue_error", message: "connection refused" }, 5);
  assert.equal(e.message, "connection refused");
  assert.equal(e.cueId, "");
});

test("logEntry: garbage in, null out", () => {
  assert.equal(logEntry(null, 0), null);
  assert.equal(logEntry({}, 0), null);
});

test("pushLog: appends without mutating the input", () => {
  const a = [];
  const b = pushLog(a, { at: 1, type: "panic", severity: "info", cueId: "", message: "" });
  assert.equal(a.length, 0);
  assert.equal(b.length, 1);
});

test("pushLog: a null entry leaves the buffer untouched, same reference", () => {
  const a = [{ at: 1 }];
  assert.equal(pushLog(a, null), a);
});

test("pushLog: drops the oldest past LOG_MAX", () => {
  let buf = [];
  for (let i = 0; i < LOG_MAX + 5; i++)
    buf = pushLog(buf, { at: i, type: "panic", severity: "info", cueId: "", message: "" });
  assert.equal(buf.length, LOG_MAX);
  assert.equal(buf[0].at, 5);
  assert.equal(buf[buf.length - 1].at, LOG_MAX + 4);
});

test("clockLabel: wall clock, zero-padded", () => {
  // Built from local components, so the expectation holds in any time zone.
  const at = new Date(2026, 7, 2, 14, 5, 9).getTime();
  assert.equal(clockLabel(at), "14:05:09");
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd host/data/ui && node --test log_buffer.test.mjs`
Expected: FAIL — `Cannot find module ... log_buffer.mjs`

- [ ] **Step 3: Write minimal implementation**

Crear `host/data/ui/log_buffer.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
// What the Log tab remembers. Pure: no Preact, no DOM, no clock of its own —
// the caller stamps the time, so the tests are deterministic.

export const LOG_MAX = 200;

// The two events that arrive dozens of times a second. Without this filter one
// playing cue eats the whole buffer in seconds.
const SKIP = new Set(["cue_progress", "bus_level"]);
const ERRORS = new Set(["cue_error", "cue_broken"]);

// null = not logged.
export function logEntry(ev, at) {
  if (!ev || !ev.type || SKIP.has(ev.type)) return null;
  return {
    at,
    type: ev.type,
    severity: ERRORS.has(ev.type) ? "error" : "info",
    cueId: ev.cue_id || "",
    message: ev.message || "",
  };
}

export function pushLog(buf, entry) {
  if (!entry) return buf;
  const out = buf.length >= LOG_MAX ? buf.slice(buf.length - LOG_MAX + 1) : buf.slice();
  out.push(entry);
  return out;
}

const pad = (n) => String(n).padStart(2, "0");

export function clockLabel(at) {
  const d = new Date(at);
  return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `cd host/data/ui && node --test log_buffer.test.mjs`
Expected: PASS, 9 casos.

Después la suite entera, para confirmar que nada se rompe:
Run: `cd host/data/ui && node --test *.test.mjs`
Expected: 165 tests en 23 archivos (baseline 156/22 + 9 nuevos).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/log_buffer.mjs host/data/ui/log_buffer.test.mjs
git commit -m "feat(ui): pure log buffer with severity and high-rate event filter"
```

---

### Task 2: severidad en el toast

Un error deja de irse solo. Entregable comprobable por sí mismo: un `cue_error` real (destino HTTP caído) se queda en pantalla hasta que se descarta.

**Files:**
- Modify: `host/data/ui/store.js:29` (comentario del campo `notice`), `:45-49` (`setNotice`), `:117-121` (`case "cue_error"`)
- Modify: `host/data/ui/app.js:672-675` (`Notice`)
- Modify: `host/data/ui/inspector.js:299`
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css:223-225`

**Interfaces:**
- Consumes: nada de la task 1.
- Produces:
  - `state.notice` pasa de `string|null` a `{ message: string, severity: "info"|"error" } | null`
  - `store.setNotice(message, severity = "info")`
  - `store.dismissNotice()`

No hay test Node en esta task: `store.js` importa `/api.js`, que lee `window.SPECTRA_TOKEN`, así que no se resuelve fuera del navegador — es la razón por la que el proyecto nunca ha tenido `store.test.mjs`. La verificación es la sonda de la task 5.

- [ ] **Step 1: `store.js` — severidad y descarte**

En `store.js`, sustituir la línea del campo (`:29`):

```javascript
    notice: null,             // { message, severity }: info self-clears, error waits
```

Sustituir `setNotice` (`:45-49`) por:

```javascript
    setNotice(message, severity = "info") {
      state = { ...state, notice: { message, severity } }; notify();
      clearTimeout(noticeTimer);
      // An error waits to be dismissed. A failure that vanishes after 3 s while
      // the operator is looking at the cue list is the defect this replaces.
      if (severity !== "error")
        noticeTimer = setTimeout(() => { state = { ...state, notice: null }; notify(); }, 3000);
    },
    dismissNotice() {
      clearTimeout(noticeTimer);
      state = { ...state, notice: null }; notify();
    },
```

Sustituir el cuerpo de `case "cue_error"` (`:117-121`) por:

```javascript
        case "cue_error":
          // Transient error (e.g. an async HTTP failure whose cue already
          // finished). Surfaced as a sticky toast; does not mark the cue broken.
          this.setNotice(ev.message, "error");
          return;
```

- [ ] **Step 2: `app.js` — el toast pinta la severidad y ofrece el descarte**

Sustituir `Notice` (`app.js:672-675`) por:

```javascript
function Notice({ st }) {
  if (!st.notice) return null;
  const { message, severity } = st.notice;
  return html`<div class=${"notice" + (severity === "error" ? " error" : "")}>
    <span class="notice-text">${message}</span>
    ${severity === "error"
      ? html`<button class="notice-dismiss" title=${S.dismiss}
          onClick=${() => store.dismissNotice()}>✕</button>`
      : null}
  </div>`;
}
```

- [ ] **Step 3: `inspector.js` — el fallo de importación es un error**

En `inspector.js:299`, sustituir:

```javascript
              store.setNotice(S.notice_import_failed);
```

por:

```javascript
              store.setNotice(S.notice_import_failed, "error");
```

El aviso de copiado o enlazado (`inspector.js:296`) se queda como está: es `info` y `setNotice` lo aplica por defecto.

- [ ] **Step 4: `strings.json` — cadena del descarte**

Añadir tras `"close": "Close",`:

```json
  "dismiss": "Dismiss",
```

- [ ] **Step 5: `styles.css` — el error se distingue**

Sustituir la regla `.notice` (`:223-225`) por:

```css
.notice { position: fixed; bottom: 12px; left: 50%; transform: translateX(-50%);
  background: var(--panel); color: var(--text); border: 1px solid var(--border);
  padding: 6px 12px; border-radius: 4px; z-index: 50;
  display: flex; align-items: center; gap: 10px; max-width: 70vw; }
.notice.error { background: #4a1f24; border-color: #b0454f; color: #ffdde0; }
.notice-dismiss { background: none; border: none; color: inherit; cursor: pointer;
  font-size: 13px; line-height: 1; padding: 0 2px; }
```

- [ ] **Step 6: comprobar que nada se ha roto**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: 165/23, igual que en la task 1 (ninguna suite cubre el store; sirve de red contra un error de sintaxis en los módulos que sí importan).

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/store.js host/data/ui/app.js host/data/ui/inspector.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): errors stay on screen until dismissed, notices still self-clear"
```

---

### Task 3: el búfer se llena

Estado y alimentación, todavía sin superficie. Entregable comprobable: `store.getState().log` crece con los eventos reales y no con los ticks de progreso.

**Files:**
- Modify: `host/data/ui/store.js` (import, campo `log`, `appendLog`, `clearLog`)
- Modify: `host/data/ui/app.js:885-889` (`onEvent`)

**Interfaces:**
- Consumes: `logEntry`, `pushLog` de `log_buffer.mjs` (task 1).
- Produces:
  - `state.log`: array de entradas, cada una con un campo `id` numérico creciente añadido por el store
  - `store.appendLog(ev)`, `store.clearLog()`

- [ ] **Step 1: `store.js` — import y contador**

Tras el import existente de `/api.js` (`store.js:4`), añadir:

```javascript
import { logEntry, pushLog } from "/log_buffer.mjs";
```

Dentro de `createStore`, junto a `let noticeTimer = null;` (`:7`), añadir:

```javascript
  let logSeq = 0;   // render key: the buffer drops entries from the front
```

- [ ] **Step 2: `store.js` — el campo de estado**

Tras la línea de `notice` en el objeto `state`, añadir:

```javascript
    log: [],                  // client-only ring buffer of engine events (Log tab)
```

- [ ] **Step 3: `store.js` — los métodos**

Tras `dismissNotice` (añadido en la task 2), añadir:

```javascript
    // Fed from app.js onEvent, NOT from applyEvent: applyEvent never sees
    // show_loaded/show_edited, and the events buffered during a resync reach it
    // out of order.
    appendLog(ev) {
      const entry = logEntry(ev, Date.now());
      if (!entry) return;   // high-rate event: no state change, no repaint
      entry.id = ++logSeq;
      state = { ...state, log: pushLog(state.log, entry) }; notify();
    },
    clearLog() { state = { ...state, log: [] }; notify(); },
```

- [ ] **Step 4: `app.js` — enganchar en `onEvent`**

Sustituir `onEvent` (`app.js:885-889`) por:

```javascript
function onEvent(ev) {
  store.appendLog(ev);   // before the early returns below: those two types are
                         // exactly what applyEvent never gets to see.
  if (ev.type === "show_loaded" || ev.type === "show_edited") { resync(); return; }
  if (pendingEvents) { pendingEvents.push(ev); return; }
  store.applyEvent(ev);
}
```

- [ ] **Step 5: comprobar que nada se ha roto**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: 165/23.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/store.js host/data/ui/app.js
git commit -m "feat(ui): keep a client-side ring buffer of engine events"
```

---

### Task 4: la pestaña Log

**Files:**
- Modify: `host/data/ui/sidebar.js` (imports, `LogRow`, `LogPanel`, tercera pestaña)
- Modify: `host/data/ui/app.js:771-773` (paso de `onClearLog`)
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css`

**Interfaces:**
- Consumes: `clockLabel` de `log_buffer.mjs` (task 1); `state.log` y `store.clearLog` (task 3); `findCue` de `dnd_drop.mjs`.
- Produces: `LogPanel({ st, onClear })` exportado desde `sidebar.js`.

- [ ] **Step 1: `sidebar.js` — imports**

Tras `import { formatMs } from "/timefmt.mjs";` (`sidebar.js:6`), añadir:

```javascript
import { clockLabel } from "/log_buffer.mjs";
import { findCue } from "/dnd_drop.mjs";
```

- [ ] **Step 2: `sidebar.js` — las filas y el panel**

Insertar justo antes de `export function Sidebar` (`sidebar.js:189`):

```javascript
// findCue only walks the cue lists, so a cue that lives inside a button set
// falls back to its raw id. Better a raw id than a blank line.
function cueLabel(show, cueId) {
  if (!cueId) return "";
  // findCue walks show.lists unguarded, and a render that throws tears the whole
  // root down through the error boundary.
  const c = show && show.lists ? findCue(show, cueId) : null;
  return c ? `${c.number} ${c.name}` : cueId;
}

function LogRow({ e, show }) {
  const what = [cueLabel(show, e.cueId), e.message].filter(Boolean).join(" — ");
  return html`<div class=${"log-row " + e.severity}>
    <span class="log-time">${clockLabel(e.at)}</span>
    <span class="log-type">${S["log_" + e.type] || e.type}</span>
    <span class="log-what" title=${what}>${what}</span>
  </div>`;
}

export function LogPanel({ st, onClear }) {
  const log = st.log || [];
  // Newest first, and no autoscroll: the operator is reading the thing that
  // just went wrong, not chasing the bottom of a list.
  const rows = log.slice().reverse();
  return html`<div class="sidebar-body log-body">
    <div class="log-header">
      <button disabled=${!log.length} onClick=${onClear}>${S.log_clear}</button>
    </div>
    ${rows.length
      ? rows.map((e) => html`<${LogRow} key=${e.id} e=${e} show=${st.show} />`)
      : html`<div class="sidebar-empty">${S.log_none}</div>`}
  </div>`;
}
```

- [ ] **Step 3: `sidebar.js` — la tercera pestaña**

En `Sidebar`, añadir el parámetro `onClearLog` a la firma (`sidebar.js:189-190`):

```javascript
export function Sidebar({ st, tab, setTab, editingListId, setEditingListId,
                          editingSetId, setEditingSetId, onClearLog }) {
```

Añadir el botón tras el de Active Cues (`sidebar.js:198-199`):

```javascript
      <button class=${tab === "log" ? "active" : ""}
        onClick=${() => setTab("log")}>${S.tab_log}</button>
```

Y sustituir la selección de panel (`sidebar.js:201-202`) por:

```javascript
    ${tab === "active"
      ? html`<${ActiveCuesPanel} st=${st} />`
      : tab === "log"
      ? html`<${LogPanel} st=${st} onClear=${onClearLog} />`
      : html`<div class="sidebar-body">
```

(el resto del bloque `lists` se queda intacto).

- [ ] **Step 4: `app.js` — pasar el Clear**

En la invocación de `Sidebar` (`app.js:771-773`), añadir la prop:

```javascript
          <${Sidebar} st=${st} tab=${uiState.sidebarTab} setTab=${setSidebarTab}
            editingListId=${uiState.editingListId} setEditingListId=${setEditingListId}
            editingSetId=${uiState.editingSetId} setEditingSetId=${setEditingSetId}
            onClearLog=${() => store.clearLog()} />
```

- [ ] **Step 5: `strings.json` — pestaña, vacío, Clear y los tipos**

Añadir tras `"tab_active": "Active Cues",`:

```json
  "tab_log": "Log",
  "log_none": "No events yet",
  "log_clear": "Clear",
  "log_cue_started": "Started",
  "log_cue_stopped": "Stopped",
  "log_cue_finished": "Finished",
  "log_cue_broken": "Broken",
  "log_cue_error": "Error",
  "log_cue_paused": "Paused",
  "log_cue_resumed": "Resumed",
  "log_cue_devamped": "Left loop",
  "log_playhead_moved": "Standby",
  "log_cue_armed": "Armed",
  "log_active_list_changed": "List",
  "log_active_set_changed": "Button set",
  "log_transport_paused": "Transport paused",
  "log_transport_resumed": "Transport resumed",
  "log_panic": "Panic",
  "log_show_edited": "Show edited",
  "log_show_loaded": "Show loaded",
  "log_show_modified_changed": "Unsaved changes",
```

Son los 18 tipos de `core/include/spectra/events.h` menos los dos filtrados.

- [ ] **Step 6: `styles.css` — el panel**

El botón Clear reutiliza el aspecto de la cabecera de Active Cues, pero por
agrupación de selectores, no colgándose de una clase que es de otro panel.
Sustituir las tres reglas de `.ac-header` (`styles.css:340-343`) por:

```css
.ac-header, .log-header { display: flex; gap: 4px; padding: 4px; }
.ac-header button, .log-header button { flex: 1; background: #2a2a2a; color: #ccc;
  border: 1px solid #444; padding: 5px; cursor: pointer; border-radius: 3px; font-size: 11px; }
.ac-header button:disabled, .log-header button:disabled { opacity: 0.4; cursor: default; }
```

Y añadir tras `.sidebar-empty` (`styles.css:330`):

```css
.log-body { font-size: 11px; }
.log-row { display: flex; gap: 6px; padding: 2px 4px; color: #ccc;
  border-bottom: 1px solid #262626; }
.log-row.error { color: #ff9a9a; }
.log-time { color: #777; flex: none; font-variant-numeric: tabular-nums; }
.log-type { color: #9ab; flex: none; }
.log-row.error .log-type { color: inherit; }
/* min-width: 0 is what makes the ellipsis work: without it a flex item refuses
   to shrink below its content and the line overflows the sidebar. */
.log-what { color: inherit; flex: 1; min-width: 0;
  overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
```

Y la tira de pestañas pasa de dos a tres en un sidebar que puede bajar a 180 px
(`SIDEBAR_MIN`, `layout.mjs:18`), así que "Lists & Sets" deja de caber. La regla
baja el texto a 11 px —el tamaño que ya usan `.sidebar-section-label`
(`styles.css:329`) y los botones de `.ac-header` (`:341`)— y recorta con puntos
suspensivos lo que aun así no quepa. Sustituir `.sidebar-tabs button` (`styles.css:326`) por:

```css
.sidebar-tabs button { flex: 1; background: #222; color: #ccc; border: none;
  padding: 6px 2px; cursor: pointer; font-size: 11px;
  white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
```

- [ ] **Step 7: arreglar la sonda existente que esta task rompe**

`tools/debug/probe_sidebar_lists.py:131` afirma la lista exacta de pestañas:

```python
            and out["tab_labels"] == ["Lists & Sets", "Active Cues"]
```

Con la tercera pestaña esa sonda falla. Sustituir por:

```python
            and out["tab_labels"] == ["Lists & Sets", "Active Cues", "Log"]
```

Es la única sonda acoplada a la lista. `probe_active_loops.py:59` y
`probe_loop_devamp.py:182` buscan un botón por texto dentro de
`.sidebar-tabs button` y no les afecta una pestaña más; `probe_active_cues.py`
consulta `.ac-header button`, que sigue siendo exclusivo de Active Cues porque
el panel del Log usa `.log-header` (verificado por grep sobre `tools/debug/*.py`).

- [ ] **Step 8: comprobar que nada se ha roto**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: 165/23.

Run: `python tools/debug/probe_sidebar_lists.py`
Expected: el `PASS` que esa sonda ya imprimía.

- [ ] **Step 9: Commit**

```bash
git add host/data/ui/sidebar.js host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css tools/debug/probe_sidebar_lists.py
git commit -m "feat(ui): Log tab in the sidebar, newest first"
```

---

### Task 5: sonda offline

`dev_server` solo emite `show_edited` y los ticks de `cue_progress`; sin una vía para inyectar un evento arbitrario no se puede ejercitar ni el toast de error ni el log.

**Files:**
- Modify: `host/tools/dev_server.py:36` (global nueva), bucle SSE (`:363-395`), `do_POST` (`:411`, `:598`)
- Create: `tools/debug/probe_log.py`

**Interfaces:**
- Consumes: la UI completa de las tasks 2-4.
- Produces: comando dev-only `{"cmd": "_emit_event", "event": {...}}` que emite `event` tal cual por el stream SSE.

- [ ] **Step 1: `dev_server.py` — la cola**

Junto a las globales, tras `LEARN` (`dev_server.py:37`), añadir:

```python
PENDING_EVENTS = []   # dev-only: _emit_event pushes here, the SSE loop drains it
```

- [ ] **Step 2: `dev_server.py` — el bucle SSE la vacía**

En `do_GET`, dentro del `while True` del stream, justo después del bloque
`if GENERATION != seen_gen: ...` y antes de `if tick % 5 == 0:`, añadir:

```python
                    if PENDING_EVENTS:
                        with LOCK:
                            drain = PENDING_EVENTS[:]
                            del PENDING_EVENTS[:]
                        for pe in drain:
                            self.wfile.write(f"id: {i}\ndata: {json.dumps(pe)}\n\n".encode())
                            self.wfile.flush(); i += 1
```

- [ ] **Step 3: `dev_server.py` — el comando**

En `do_POST`, junto a los demás comandos dev-only (tras la rama `_sse_live`, `:598`), añadir:

```python
            elif cmd.get("cmd") == "_emit_event":
                # Dev-only: put an arbitrary event on the SSE stream, so probes
                # can exercise paths the fixture never produces (errors above
                # all). GENERATION is untouched: no resync, no snapshot refetch.
                PENDING_EVENTS.append(cmd.get("event", {}))
```

`PENDING_EVENTS` solo se muta con `append`/`del` sobre la misma lista, así que no hace falta declararla en el `global` de `do_POST`.

- [ ] **Step 4: `probe_log.py`**

Crear `tools/debug/probe_log.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe: an error toast stays until dismissed, the Log tab records real
# events with their cue name, and the progress ticks never reach the buffer.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def emit(ws, event):
    """Inject one SSE event through the dev-only command."""
    ev(ws, "fetch('/api/cmd',{method:'POST',"
           "headers:{'Content-Type':'application/json','X-Spectra-Token':window.SPECTRA_TOKEN},"
           "body:JSON.stringify({cmd:'_emit_event',event:" + event + "})}).then(()=>true)")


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
        # Chrome is launched with the URL, so the first load beats
        # setCacheDisabled and a stale strings.json fails in confusing ways.
        send(ws, "Page.reload", {"ignoreCache": True})
        time.sleep(1.5)
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('tr.cue')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered a cue row"

        # 1. The sidebar offers a third tab.
        tabs = ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
                      ".map(b => b.textContent).join('|')")
        assert tabs.endswith("|Log"), f"no Log tab: {tabs}"

        # 2. The progress ticks are running (the fixture drives c1) but the
        # buffer stays empty: the filter is what is being checked here.
        ev(ws, "[...document.querySelectorAll('.sidebar-tabs button')]"
               ".find(b => b.textContent === 'Log').click(); true")
        time.sleep(1.5)
        rows = ev(ws, "document.querySelectorAll('.log-row').length")
        assert rows == 0, f"progress ticks reached the log: {rows} rows"
        empty = ev(ws, "!!document.querySelector('.log-body .sidebar-empty')")
        assert empty, "empty log shows no placeholder"

        # 3. A real event lands, resolved to the cue's number and name.
        emit(ws, "{type:'cue_started',cue_id:'c1'}")
        time.sleep(0.8)
        first = ev(ws, "document.querySelector('.log-row .log-what').textContent")
        assert "Intro" in first, f"cue not resolved in the log: {first}"
        kind = ev(ws, "document.querySelector('.log-row .log-type').textContent")
        assert kind == "Started", f"event type not translated: {kind}"

        # 4. Newest first: the second event must sit above the first.
        emit(ws, "{type:'transport_paused'}")
        time.sleep(0.8)
        order = ev(ws, "[...document.querySelectorAll('.log-row .log-type')]"
                       ".map(e => e.textContent).join(',')")
        assert order == "Transport paused,Started", f"log is not newest-first: {order}"

        # 5. An error event: sticky toast, error styling, and a red log row.
        emit(ws, "{type:'cue_error',cue_id:'c1',message:'connection refused'}")
        time.sleep(0.8)
        cls = ev(ws, "(document.querySelector('.notice')||{}).className || ''")
        assert "error" in cls, f"error toast is not styled as an error: '{cls}'"
        logged = ev(ws, "!!document.querySelector('.log-row.error')")
        assert logged, "error event did not reach the log"
        # The info toast clears after 3 s; this one must outlive that.
        time.sleep(4.0)
        still = ev(ws, "!!document.querySelector('.notice')")
        assert still, "error toast self-cleared like an info notice"

        # 6. Dismiss closes it.
        ev(ws, "document.querySelector('.notice-dismiss').click(); true")
        time.sleep(0.5)
        gone = ev(ws, "!document.querySelector('.notice')")
        assert gone, "dismiss did not close the error toast"

        # 7. Clear empties the buffer.
        ev(ws, "document.querySelector('.log-header button').click(); true")
        time.sleep(0.5)
        left = ev(ws, "document.querySelectorAll('.log-row').length")
        assert left == 0, f"Clear left {left} rows"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


main()
```

- [ ] **Step 5: correr la sonda**

Run: `python tools/debug/probe_log.py`
Expected: `PROBE OK`

Si falla en el punto 1 con la lista de pestañas correcta, es caché: comprobar que el `Page.reload{ignoreCache:True}` está antes de la espera.

- [ ] **Step 6: comprobar que la sonda detecta la ausencia de la función**

Una sonda que pasa contra el código viejo no prueba nada (precedente s78 y s79).
`git stash` **no sirve aquí**: las tasks 1-4 ya están commiteadas, así que no hay
nada que guardar y la sonda pasaría igual, dando un falso positivo de la propia
comprobación. Hay que retroceder la UI al commit anterior a la task 1, dejando
intactos `dev_server.py` y la sonda, que aún no están commiteados.

**Anotar el SHA antes de empezar la task 1** (`git rev-parse HEAD`) y usarlo
aquí. No usar `HEAD~4`: cualquier commit de arreglo intercalado durante la
ejecución desplaza la cuenta y el checkout se lleva por delante trabajo bueno.

```bash
git checkout <sha-anterior-a-la-task-1> -- host/data/ui
python tools/debug/probe_log.py
git checkout HEAD -- host/data/ui
```

Expected: falla en la comprobación 1 con `no Log tab: Lists & Sets|Active Cues`.

`git checkout <rev> -- <path>` no borra los archivos que esa revisión no
conocía, así que `log_buffer.mjs` sigue en disco; da igual, el `store.js` viejo
no lo importa. Confirmar `git status` limpio en `host/data/ui` tras restaurar.

- [ ] **Step 7: Commit**

```bash
git add host/tools/dev_server.py tools/debug/probe_log.py
git commit -m "test(ui): CDP probe for the sticky error toast and the Log tab"
```

---

### Task 6: documentación de usuario

El manual describe la interfaz que esta fase cambia. Precedente s79: el gap-check
cazó que faltaba documentar lo añadido, y se dio por trabajo de la propia fase.

**Files:**
- Modify: `documentation/manual/03-interface.md:35-41`
- Modify: `documentation/manual/05-cue-types.md:112`

`documentation/control-api.md` **no cambia**: esta fase no añade comandos de
bridge, ni rutas, ni eventos SSE. Verificado contra el plan entero — todo lo
nuevo es cliente.

- [ ] **Step 1: la sección Sidebar pasa a tres pestañas**

En `documentation/manual/03-interface.md`, sustituir el bloque de la sección
Sidebar (`:35-41`) por:

```markdown
A collapsible panel (toggle: **Sidebar**) with three tabs:

- **Lists & Sets** — manage **Cue Lists** and **Button Sets**: create, rename,
  reorder, remove, and choose which is active.
- **Active Cues** — everything currently playing, with **Pause All**, **Resume
  All**, and **Stop All**.
- **Log** — the most recent show events, newest first: cues starting and
  stopping, standby moves, transport changes, and errors, each with the time it
  arrived. Errors are highlighted. The buffer holds the last 200 events, lives
  in the panel only (nothing is written to disk here) and is emptied by
  **Clear** or by reloading the panel. Playback progress is excluded, so one
  playing cue does not flood it.
```

- [ ] **Step 2: los errores dejan de desvanecerse**

En `documentation/manual/05-cue-types.md:112`, sustituir:

```markdown
The request is fire-and-forget; a failure surfaces as a notice.
```

por:

```markdown
The request is fire-and-forget; a failure surfaces as an error notice that stays
on screen until you dismiss it, and is recorded in the **Log** tab.
```

- [ ] **Step 3: Commit**

```bash
git add documentation/manual/03-interface.md documentation/manual/05-cue-types.md
git commit -m "docs: manual covers the Log tab and sticky error notices"
```

---

### Task 7: despliegue y smoke en OBS real

Esta fase no toca C++: **no se recompila el dll**, solo se copian archivos de UI.

**Files:**
- Deploy: `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\` ← `host/data/ui/`
- Modify: `state.md` (History y TODO)

- [ ] **Step 1: archivar los backups que genere el deploy**

Los `.bak` van a `.archive/deploy-backups/2026-08-02-log/`. Regla del proyecto: se archiva, nunca se borra.

- [ ] **Step 2: copiar los 7 archivos tocados**

`log_buffer.mjs`, `store.js`, `app.js`, `sidebar.js`, `inspector.js`, `strings.json`, `styles.css`.

Verificar hash repo/instalado idéntico en los 7 antes de seguir.

- [ ] **Step 3: lanzar OBS con DevTools**

```
obs64.exe --disable-updater --remote-debugging-port=9222
```
(CWD en `...\bin\64bit`). Conectar por CDP con `suppress_origin=True`, target por título "Spectra"; puerto del bridge = el de la URL del target; token = `window.SPECTRA_TOKEN`.

Recargar con `Page.reload{ignoreCache: True}`: el `http_response` del bridge no manda cabeceras de caché y el panel puede correr JS viejo.

- [ ] **Step 4: smoke, 7 comprobaciones**

1. La pestaña Log existe, arranca vacía, y **las tres pestañas caben** con el sidebar en su ancho habitual: ninguna etiqueta se corta hasta estrecharlo. Es lo único de esta fase que no puede decidirse fuera del panel real.
2. Un GO real sobre una cue de audio: el log recoge `Standby` y `Started` con el número y nombre de la cue, y **no** se llena de líneas mientras suena.
3. Detener la cue: aparece `Stopped`.
4. Una cue HTTP contra un puerto cerrado: toast rojo con el mensaje, que **sigue ahí pasados 5 s**, y línea roja en el log. Montaje: en el diálogo de configuración, sección HTTP, un destino con `base_url` `http://127.0.0.1:9/` (puerto descarte, siempre rechaza); una cue `http` que lo use, método GET. Es el mismo montaje del smoke de s75.
5. El botón de descarte cierra el toast.
6. Clear vacía el log y deja el texto de vacío.
7. Editar cualquier cosa (renombrar una cue) mientras el Log está abierto: aparece `Show edited` y el panel **no** parpadea ni pierde el scroll.

Capturar excepciones a nivel protocolo con `tools/debug/obs_listen.py` durante todo el smoke; cero excepciones in-page es parte del criterio.

- [ ] **Step 5: cerrar OBS limpiamente**

`CloseMainWindow` + `WaitForExit`. Nunca `-Force`: un kill forzado hace que OBS arranque en modo seguro y deshabilite el plugin.

- [ ] **Step 6: actualizar `state.md` y commitear**

Tres sitios, no uno:

1. **History**: entrada de la sesión 80.
2. **TODO**: marcar el plan 5 como hecho en el TODO del slice de UX (queda solo el 6).
3. **Build → Tests**: la línea `Suite completa: 156 tests en 22 archivos (s79)`
   (`state.md:39`) pasa a `165 tests en 23 archivos (s80)`. Es el baseline que
   consulta la sesión siguiente; dejarlo viejo hace que la próxima crea que ha
   roto algo.

```bash
git add state.md
git commit -m "docs: errors with severity and Log tab executed (plan 5 of the UX slice, s80)"
```

- [ ] **Step 7: verificar el árbol limpio**

Run: `git status`
Expected: sin cambios pendientes. Los `.bak` del deploy viven fuera del repo,
en `%ProgramData%`, y sus copias archivadas en `.archive/`, que está fuera de git.

---

## Gap-check del plan

Comprobaciones hechas contra el código antes de dar el plan por bueno.

**Tres huecos corregidos, ya incorporados arriba:**

1. **La comprobación en negativo de la sonda no comprobaba nada.** El paso usaba
   `git stash`, pero en ese punto las tasks 1-4 están commiteadas y no hay nada
   que guardar: la sonda habría pasado y se habría leído como "la sonda detecta
   la regresión". Sustituido por `git checkout HEAD~4 -- host/data/ui`.
2. **`findCue` recorre `show.lists` sin guarda** y un throw en render dispara el
   error boundary, que desmonta la raíz entera. `cueLabel` comprueba `show.lists`,
   no solo `show`.
3. **El Log colgaba del `.ac-header` de Active Cues.** Clase propia `.log-header`
   y selectores agrupados en la hoja: el panel no hereda de otro panel.

**Segunda pasada, cinco huecos más, también incorporados arriba:**

4. **La tercera pestaña rompe una sonda existente.**
   `probe_sidebar_lists.py:131` afirma `["Lists & Sets", "Active Cues"]`. Sin
   este arreglo, la fase se cierra dejando roja una sonda que nadie iba a correr
   hasta la fase siguiente. Añadido como paso de la task 4, con su ejecución.
5. **Faltaba la documentación entera.** El manual describe el sidebar como "two
   tabs" (`03-interface.md:35`) y el fallo HTTP como "a notice"
   (`05-cue-types.md:112`); ambas frases quedan falsas con esta fase. Task 6
   nueva. `control-api.md` se verificó y no cambia: no hay comando, ruta ni
   evento nuevo.
6. **`.log-what` no habría recortado nada.** Con `overflow: hidden` +
   `text-overflow: ellipsis` pero sin `flex: 1; min-width: 0`, un ítem flex no
   baja de su contenido: la línea desbordaría el sidebar en vez de recortarse.
7. **Tres pestañas no caben donde cabían dos.** El sidebar puede bajar a 180 px
   (`SIDEBAR_MIN`, `layout.mjs:18`) y "Lists & Sets" se corta. Recorte con
   ellipsis en `.sidebar-tabs button` y comprobación explícita en el smoke, que
   es donde se ve de verdad.
8. **Dos límites del diseño sin escribir**: el segundo error sustituye al
   primero en el toast, y un corte del SSE deja un agujero en el log. Ninguno es
   arreglable dentro del alcance; escritos en Decisiones para que no se lean
   después como defectos.

**Tercera pasada, tres huecos más:**

9. **El baseline de tests de `state.md` se quedaba viejo.** `state.md:39` declara
   "156 tests en 22 archivos (s79)" y es lo que consulta la sesión siguiente para
   saber si ha roto algo. Añadido como tercer punto del paso de `state.md`.
10. **`HEAD~4` es frágil.** Bastaba un commit de arreglo intercalado durante la
    ejecución para que el checkout de la comprobación en negativo se llevara por
    delante trabajo bueno. Se anota el SHA antes de la task 1 y se usa ese.
11. **Faltaba escribir el tercer límite del toast**: un error sobrevive a la
    carga de otro show, porque `applySnapshot` no puede limpiarlo (se ejecuta en
    cada `show_edited`, así que limpiar ahí mataría el toast en cuanto alguien
    editase algo).

**Comprobado y correcto, sin cambio:**

- `do_POST` de `dev_server.py` **no tiene una rama `else` final que incremente
  `GENERATION`** (verificado leyendo el cierre del método). `_emit_event` por
  tanto no dispara un `show_edited` espurio, que habría metido una línea extra
  en el log y roto la comprobación de orden.
- `probe.py` exporta `CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port`, y
  su `ev()` ya usa `awaitPromise` + `returnByValue`, así que el `fetch(...)
  .then(()=>true)` de `emit()` devuelve el valor resuelto.
- Ninguna sonda existente lee `st.notice` (grep en `tools/debug/*.py` vacío), así
  que cambiar `notice` de string a objeto no rompe ninguna.
- `LogRow` y `LogPanel` van a **ámbito de módulo**, no dentro de `Sidebar`: un
  componente definido dentro de otro cambia de identidad en cada dibujo y preact
  remonta el subárbol (lección de la fase 3, s78).
- **Espacio sobre el botón de descarte no dispara GO.** `classifyKey`
  (`key_gate.mjs:15`) devuelve `"activate"` para Espacio sobre un `<button>`
  desde la fase 1, así que el toast no necesita nada propio.
- **El bridge sirve los estáticos por extensión**, no por lista blanca
  (`bridge_routes.cpp:70` mapea `.mjs` a `text/javascript`), así que
  `log_buffer.mjs` se sirve sin tocar C++ ni el empaquetado.
- **`Sidebar` tiene un único punto de invocación** (`app.js:771`): la prop nueva
  no deja ningún otro sitio desactualizado.
- **`strings.json` no tiene ya ninguna clave `log_*`, `tab_log` ni `dismiss`**:
  las 21 cadenas nuevas no pisan nada.
- **El `role="alert"` del toast queda fuera a propósito**: ARIA y foco son la
  fase 7 del slice, y meterlos aquí a medias duplicaría el trabajo.
- **`index.html` no enumera módulos**: carga `/app.js` como `type="module"` y el
  resto entra por imports ES, así que `log_buffer.mjs` no exige tocarlo. Tampoco
  hay script de despliegue con lista de archivos: el deploy es copia manual
  (verificado; no existe ninguno en el árbol).
- **`.archive/` está en `.gitignore`** (línea 2), así que archivar los backups
  del deploy no ensucia `git status`.

## Self-review

**Cobertura del spec (sección 5):**

| Requisito del spec | Task |
|---|---|
| `info` se va sola, `error` se queda hasta descartarse | 2 |
| `cue_error` pasa a `error` | 2 |
| Fallo de importación pasa a `error` | 2 |
| Copiado/enlazado sigue siendo `info` | 2 (sin cambio, por defecto) |
| Pestaña Log hermana de Active Cues | 4 |
| Búfer circular en memoria de ~200 | 1 |
| Cliente puro, sin ruta nueva | 3, 4 |
| Filtrar `cue_progress` y `bus_level` | 1, verificado en 5 |
| Engancharse en `onEvent`, no en `applyEvent` | 3 |
| Sellar la hora en el cliente | 1, 3 |
| (arrastre) manual de usuario al día | 6 |
| (arrastre) sonda existente acoplada a las pestañas | 4, paso 7 |

Sin huecos. Lo que el spec descarta explícitamente (exponer el JSONL del event logger, meter el Log en el modal) no aparece en ninguna task.

**Trabajo de verificación que el spec adjudica a esta fase:** ninguno de los arrastres listados en su sección "Verificación" (`layout.test.mjs`, `dev_server` para el color de grupo, `action_buttons.test.mjs`, `cue_icons.test.mjs`) corresponde a la fase 5; ya se consumieron en las fases 2, 4 y 5.

**Consistencia de tipos:** `logEntry`/`pushLog`/`clockLabel`/`LOG_MAX` se definen en la task 1 y se consumen con esos mismos nombres en las tasks 3 y 4. `state.notice` cambia de forma en la task 2 y su único consumidor (`Notice`) se adapta en la misma task. `state.log` nace en la task 3 y se lee en la 4. El campo `id` lo añade el store, no el módulo puro, y solo lo usa la `key` de la task 4.
