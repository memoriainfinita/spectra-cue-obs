# Foco, teclado del Dropdown y migración de los `<select>` — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que se vea siempre dónde está el foco, que el desplegable propio se opere entero con el teclado, y que no quede ningún `<select>` nativo en el panel.

**Architecture:** Tres piezas en orden forzoso. (1) Una regla `:focus-visible` global en la hoja, no un cambio por componente. (2) `dropdown.js` gana teclado y ARIA, con la decisión de qué hace cada tecla en un módulo puro nuevo (`dropdown_keys.mjs`) y el foco quedándose en el botón mientras la lista está abierta (patrón `aria-activedescendant`, sin roving tabindex). (3) Solo entonces, los 9 `<select>` nativos pasan al `Dropdown` propio: migrarlos antes dejaría la aplicación peor de lo que está, sustituyendo controles operables con teclado por otros que no lo son. Sin C++, sin ruta nueva en el bridge, sin recompilar el dll.

**Tech Stack:** Preact + htm sin build (módulos ES servidos tal cual), módulos puros `.mjs` testados con `node --test`, sonda CDP en Python contra `host/tools/dev_server.py`.

**Fase 6 de 7 del slice de UX.** Spec: `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md`, secciones 7 (B1), 8 (B2) y 9 (B3); punto 7 del orden de implementación. La sección 9 se ejecuta aquí y no en la fase siguiente: son literalmente las etiquetas de los arrays de opciones que esta migración reescribe, y dejarlas para después obligaría a tocar dos veces las mismas líneas.

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo.
- Comentarios y código en inglés. Nunca nombres de productos de terceros en comentarios de código.
- Los módulos `.mjs` puros no importan Preact ni tocan el DOM: son testables con `node --test`.
- Todo texto visible sale de `strings.json`; ningún literal de interfaz en el `.js`.
- Los tests de UI se ejecutan desde `host/data/ui` con `node --test *.test.mjs` (pasarle el directorio falla).
- Baseline a superar, verificado en s80: UI **165 tests en 23 archivos**. Core y host no se tocan en esta fase.
- Un commit atómico por task, mensaje en inglés.
- Se trabaja en `master`, sin ramas.

## Decisiones tomadas al escribir el plan

Puntos que el spec no fija y que aquí se resuelven, para que la ejecución no improvise:

- **El foco se queda en el botón mientras la lista está abierta.** La opción activa se marca con `aria-activedescendant` y una clase, no moviendo el foco a cada `<button>` de la lista. Mover el foco pelearía con el manejador `pointerdown` de documento que cierra al pulsar fuera, y obligaría a devolverlo al cerrar; el patrón combobox no lo necesita.
- **El botón del desplegable YA es alcanzable con Tab.** El spec dice que `dropdown.js` "no tiene `tabIndex`", y es cierto, pero `.dd-btn` es un elemento `<button>`, que es enfocable de serie. Los huecos reales son el anillo de foco, el manejo de teclas y los roles: no hay que añadir ningún `tabIndex`.
- **El manejador del componente detiene la propagación de toda tecla que consume.** Sin esto, `ArrowDown` sobre un desplegable enfocado llega al manejador global de `app.js:863` —`classifyKey` devuelve `"global"` para una flecha sobre un `BUTTON`— y **movería el playhead mientras el usuario recorre la lista**. Es el punto que decide si esta fase funciona.
- **Escape lo sigue cerrando el listener en captura de `dropdown.js:21`**, que se ejecuta antes que el manejador del componente. La rama `Escape` del módulo puro se escribe y se testa igualmente —es el contrato correcto— pero es inalcanzable desde el componente mientras ese listener exista. No escribir una comprobación de sonda que pretenda demostrar la rama del componente: demostraría el listener.
- **`Enter` y `Espacio` sobre el botón cerrado abren la lista**, con `preventDefault`. Un `<button>` dispara `click` de forma nativa con ambas teclas; sin `preventDefault` la lista se abriría por teclado y se cerraría acto seguido por el `click` sintético. La variante `openOn="dblclick"` (columna Next) no tiene `onClick`, así que el teclado es su única vía además del doble clic.
- **`Tab` con la lista abierta la cierra pero NO lleva `preventDefault`**: el foco tiene que seguir avanzando. Es el único caso en que el módulo puro pide cerrar sin consumir la tecla, y por eso el contrato devuelve `preventDefault` explícito en vez de deducirlo de la acción.
- **La opción activa se desplaza a la vista con un `ref` en línea** que llama a `scrollIntoView({ block: "nearest" })`. Aquí sí vale un `ref` en línea, al contrario que en `modal.js:16-20`: allí el `ref` registraba el diálogo y movía el foco, y reinvocarlo en cada repintado rompía ambas cosas; esto es idempotente y sin efectos observables.
- **Los 4 `<select>` de `feedback.js` entran en la migración.** El spec §8 inventarió cinco, todos en `inspector.js`, porque la auditoría de s78 miró el inspector. Los de `feedback.js` (`:27`, `:41`, `:45`, `:49`) corren exactamente el mismo riesgo de corromper el commit de Preact en CEF y desde el plan 2 viven dentro del diálogo de configuración. Son **9**, no 5.
- **Las etiquetas nuevas de `retrigger` y `group_mode` salen del manual**, que se verificó contra el código en s76 y s77: `documentation/manual/04-working-with-cues.md:58` y `documentation/manual/05-cue-types.md:66-74`. No se inventa semántica.
- **Las opciones de `feedback.js` conservan su etiqueta cruda** (`cue`, `action_button`, `transport`, `note_on`, `cc`). El spec §9 nombra `retrigger` y `group_mode`; traducir además el vocabulario MIDI sería inventar nombres que nadie ha pedido.
- **La opción `enum` de `TypeField` conserva su etiqueta cruda.** Sus valores vienen del descriptor del tipo de cue en C++, no de un catálogo cerrado del cliente: no hay dónde poner una traducción sin acoplar la UI a cada tipo.

Un límite conocido, aceptado y escrito para que no se lea luego como defecto:

- **No hay búsqueda por escritura en el desplegable** (teclear "n" para saltar a la primera opción que empieza por n), que un `<select>` nativo sí ofrece. Las listas más largas del panel son las de cues y escenas de OBS; llegado el caso se añade después. La migración no lo pierde de vista: es la única capacidad del control nativo que no se replica.

## File Structure

| Archivo | Responsabilidad |
|---|---|
| `host/data/ui/dropdown_keys.mjs` | **Nuevo.** Puro: qué hace cada tecla sobre el desplegable, abierto o cerrado. |
| `host/data/ui/dropdown_keys.test.mjs` | **Nuevo.** Tests Node del anterior. |
| `host/data/ui/dropdown.js` | Teclado, roles ARIA, opción activa y desplazamiento a la vista. |
| `host/data/ui/modal.js` | La trampa de foco deja de contar las opciones del desplegable. |
| `host/data/ui/styles.css` | Regla `:focus-visible` global; estilo de la opción activa por teclado. |
| `host/data/ui/inspector.js` | Los 5 `<select>` nativos pasan a `Dropdown`. |
| `host/data/ui/feedback.js` | Los 4 `<select>` nativos pasan a `Dropdown`. |
| `host/data/ui/strings.json` | Familias `rt_` y `gm_` (spec §9). |
| `tools/debug/probe_focus_dropdown.py` | **Nuevo.** Sonda CDP offline de las tres piezas. |
| `documentation/manual/02-getting-started.md` | Cuarta condición de inhibición del teclado global. |
| `documentation/manual/04-working-with-cues.md` | Etiquetas de Retrigger y Group mode. |
| `documentation/manual/05-cue-types.md` | Nombres de los modos de grupo. |

---

### Task 1: anillo de foco global

**Files:**
- Modify: `host/data/ui/styles.css:1-11` (bloque `:root` y reset)

**Interfaces:**
- Consumes: nada.
- Produces: variable `--focus` disponible para el resto de la hoja; regla `:focus-visible` que cubre todo control nativo.

No hay test unitario: es CSS. La comprobación en positivo vive en la sonda de la task 7, que lee el `outline-width` computado de un botón enfocado. Esta task se da por terminada cuando la regla existe y el panel sigue pintando.

- [ ] **Step 1: añadir la variable de foco**

En `host/data/ui/styles.css`, dentro del bloque `:root` (línea 2-6), añadir al final de la declaración:

```css
  --focus: #7aa7ff;
```

El acento (`--accent`, ámbar) ya significa "playhead / borde activo / GO" en toda la interfaz. Un color propio para el foco evita que un control enfocado se lea como un control activo.

- [ ] **Step 2: añadir la regla global**

En `host/data/ui/styles.css`, justo después de la regla `body { ... }` (línea 9-10), añadir:

```css
/* One rule for the whole panel instead of a per-component treatment. Only
   :focus-visible, so a pointer click never leaves a ring behind; keyboard
   focus always shows one. The offset keeps the ring off the control's own
   border, which is frequently the accent colour. */
:focus-visible { outline: 2px solid var(--focus); outline-offset: 1px; }
```

- [ ] **Step 3: comprobar que el panel sigue pintando**

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **165 tests en 23 archivos**, todos en verde (la hoja no entra en los tests; se corre para descartar que la task haya tocado otra cosa).

Además, lanzar el servidor de desarrollo y abrirlo una vez para ver que la hoja carga sin error de sintaxis:

```bash
python host/tools/dev_server.py
```

Esperado: arranca sin traza. Detenerlo con Ctrl+C.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/styles.css
git commit -m "feat(ui): global focus-visible ring"
```

---

### Task 2: módulo puro del teclado del desplegable

**Files:**
- Create: `host/data/ui/dropdown_keys.mjs`
- Test: `host/data/ui/dropdown_keys.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `dropdownKey({ key, open, index, count }) -> { action, index, preventDefault }`, donde `action` es `"none" | "open" | "close" | "commit" | "move"`, `index` es el índice de opción resultante (`-1` = ninguna) y `preventDefault` dice si el llamante debe consumir la tecla. La task 3 lo consume.

- [ ] **Step 1: Write the failing test**

Crear `host/data/ui/dropdown_keys.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { dropdownKey } from "./dropdown_keys.mjs";

test("a closed list opens on the keys that mean open", () => {
  for (const key of ["Enter", " ", "ArrowDown", "ArrowUp"]) {
    const r = dropdownKey({ key, open: false, index: 2, count: 4 });
    assert.equal(r.action, "open", key);
    assert.equal(r.index, 2, key);        // opens on the current value
    assert.equal(r.preventDefault, true, key);
  }
});

test("a closed list ignores everything else", () => {
  const r = dropdownKey({ key: "a", open: false, index: 0, count: 4 });
  assert.equal(r.action, "none");
  assert.equal(r.preventDefault, false);
});

test("arrows walk the open list and stop at the ends", () => {
  assert.deepEqual(dropdownKey({ key: "ArrowDown", open: true, index: 0, count: 3 }),
    { action: "move", index: 1, preventDefault: true });
  assert.deepEqual(dropdownKey({ key: "ArrowDown", open: true, index: 2, count: 3 }),
    { action: "move", index: 2, preventDefault: true });
  assert.deepEqual(dropdownKey({ key: "ArrowUp", open: true, index: 2, count: 3 }),
    { action: "move", index: 1, preventDefault: true });
  assert.deepEqual(dropdownKey({ key: "ArrowUp", open: true, index: 0, count: 3 }),
    { action: "move", index: 0, preventDefault: true });
});

test("no current option: the first arrow lands on the first option", () => {
  assert.equal(dropdownKey({ key: "ArrowDown", open: true, index: -1, count: 3 }).index, 0);
  assert.equal(dropdownKey({ key: "ArrowUp", open: true, index: -1, count: 3 }).index, 0);
});

test("Home and End jump to the ends", () => {
  assert.equal(dropdownKey({ key: "Home", open: true, index: 2, count: 4 }).index, 0);
  assert.equal(dropdownKey({ key: "End", open: true, index: 0, count: 4 }).index, 3);
});

test("Enter and Space commit the active option", () => {
  for (const key of ["Enter", " "]) {
    const r = dropdownKey({ key, open: true, index: 1, count: 3 });
    assert.equal(r.action, "commit", key);
    assert.equal(r.index, 1, key);
    assert.equal(r.preventDefault, true, key);
  }
});

test("Escape closes and consumes the key", () => {
  assert.deepEqual(dropdownKey({ key: "Escape", open: true, index: 1, count: 3 }),
    { action: "close", index: 1, preventDefault: true });
});

test("Tab closes but lets focus move on", () => {
  const r = dropdownKey({ key: "Tab", open: true, index: 1, count: 3 });
  assert.equal(r.action, "close");
  assert.equal(r.preventDefault, false);
});

test("an empty list only answers to the keys that close it", () => {
  assert.equal(dropdownKey({ key: "ArrowDown", open: true, index: -1, count: 0 }).action, "none");
  assert.equal(dropdownKey({ key: "Enter", open: true, index: -1, count: 0 }).action, "none");
  assert.equal(dropdownKey({ key: "Escape", open: true, index: -1, count: 0 }).action, "close");
  assert.equal(dropdownKey({ key: "Tab", open: true, index: -1, count: 0 }).action, "close");
});
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cd "host/data/ui" && node --test dropdown_keys.test.mjs
```

Esperado: FAIL, `Cannot find module ... dropdown_keys.mjs`.

- [ ] **Step 3: Write minimal implementation**

Crear `host/data/ui/dropdown_keys.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Single decision point for the custom dropdown's keyboard. Kept pure so the
// rules are testable without a DOM: the component asks, it does not decide.
//   "open"   - the list was closed and should open on `index`
//   "move"   - the active option becomes `index`
//   "commit" - choose the option at `index` and close
//   "close"  - close without choosing
//   "none"   - not ours; leave the key alone
// `preventDefault` is returned rather than derived from the action because Tab
// closes the list and must still move focus on.

const OPEN_KEYS = ["Enter", " ", "ArrowDown", "ArrowUp"];

export function dropdownKey({ key, open, index, count }) {
  const none = { action: "none", index, preventDefault: false };
  if (!open)
    return OPEN_KEYS.includes(key)
      ? { action: "open", index, preventDefault: true }
      : none;
  if (key === "Escape") return { action: "close", index, preventDefault: true };
  if (key === "Tab") return { action: "close", index, preventDefault: false };
  if (count === 0) return none;
  const move = (i) => ({ action: "move", index: i, preventDefault: true });
  switch (key) {
    case "ArrowDown": return move(Math.min(index + 1, count - 1));
    case "ArrowUp": return move(Math.max(index - 1, 0));
    case "Home": return move(0);
    case "End": return move(count - 1);
    case "Enter":
    case " ": return { action: "commit", index, preventDefault: true };
    default: return none;
  }
}
```

`Math.max(index - 1, 0)` con `index === -1` da `0`, que es lo que pide el caso "sin opción actual": la primera flecha, en cualquier dirección, aterriza en la primera opción.

- [ ] **Step 4: Run test to verify it passes**

```bash
cd "host/data/ui" && node --test dropdown_keys.test.mjs
```

Esperado: PASS, 9 casos.

Y la suite completa:

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **174 tests en 24 archivos** (165/23 + 9/1).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/dropdown_keys.mjs host/data/ui/dropdown_keys.test.mjs
git commit -m "feat(ui): pure dropdown keyboard rules"
```

---

### Task 3: teclado y ARIA en el desplegable

**Files:**
- Modify: `host/data/ui/dropdown.js` (archivo completo, 55 líneas)
- Modify: `host/data/ui/styles.css:310-313` (bloque `.dd-item`)
- Modify: `host/data/ui/modal.js:22-24` (`focusables`)

**Interfaces:**
- Consumes: `dropdownKey` de la task 2.
- Produces: el `Dropdown` operable con teclado que las tasks 4 y 5 usan como sustituto de `<select>`. Su firma de props no cambia: `{ id, value, options, onChange, className, buttonLabel, placeholder, openOn }`.

- [ ] **Step 1: reescribir `dropdown.js`**

Sustituir el contenido completo de `host/data/ui/dropdown.js` por:

```js
// SPDX-License-Identifier: GPL-3.0
// Custom dropdown: a button plus an absolutely-positioned list of options.
// Never a native <select> — interacting with one inside the host's CEF can
// corrupt the Preact DOM commit (same pathology as the Action Buttons type
// picker). One dropdown open at a time; outside pointerdown or Escape closes it.
//
// Keyboard follows the combobox pattern: focus stays on the button while the
// list is open and the active option is named by aria-activedescendant. Moving
// focus into the list instead would fight the document-level pointerdown that
// closes on click-outside, and would owe a focus restore on close.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { dropdownKey } from "/dropdown_keys.mjs";

const html = htm.bind(h);

let openId = null;
let activeIdx = -1;      // keyboard-active option while open; -1 = none
let redraw = () => {};
export function setDropdownRedraw(fn) { redraw = fn; }

function close() { if (openId !== null) { openId = null; activeIdx = -1; redraw(); } }
document.addEventListener("pointerdown", (e) => {
  if (openId !== null && !e.target.closest(".dd")) close();
});
// Escape closes the open list and stops there: letting it through would reach
// the document-level shortcut handler, whose Escape is panic. This listener is
// in the capture phase, so it runs before the component's own handler and owns
// Escape outright.
document.addEventListener("keydown", (e) => {
  if (e.key !== "Escape" || openId === null) return;
  e.preventDefault();
  e.stopPropagation();
  close();
}, true);

// Scrolls the keyboard-active option into view. An inline ref is fine here,
// unlike modal.js: this is idempotent and has no registration or focus side
// effect, so preact re-invoking it on every draw costs nothing.
const scrollActive = (el) => { if (el) el.scrollIntoView({ block: "nearest" }); };

// Props: id (stable per call site), value, options [{value,label}], onChange,
// className, placeholder (label when no option matches), buttonLabel (overrides
// the button text), openOn: "click" (default) | "dblclick".
export function Dropdown({ id, value, options, onChange, className,
                           buttonLabel, placeholder, openOn }) {
  const open = openId === id;
  const currentIdx = options.findIndex((o) => o.value === value);
  const current = currentIdx >= 0 ? options[currentIdx] : null;
  const label = buttonLabel !== undefined ? buttonLabel
    : current ? current.label : (placeholder || "");
  const optId = (i) => "ddo-" + id + "-" + i;
  const choose = (i) => {
    const o = options[i];
    openId = null;
    activeIdx = -1;
    redraw();
    if (o && o.value !== value) onChange(o.value);
  };
  const toggle = (e) => {
    e.stopPropagation();
    openId = open ? null : id;
    activeIdx = open ? -1 : currentIdx;
    redraw();
  };
  // Every key this control consumes must stop propagating: the document-level
  // handler in app.js treats an arrow on a focused <button> as a global
  // shortcut and would move the playhead while the user walks the list.
  const onKeyDown = (e) => {
    const r = dropdownKey({ key: e.key, open, index: activeIdx, count: options.length });
    if (r.action === "none") return;
    if (r.preventDefault) { e.preventDefault(); e.stopPropagation(); }
    switch (r.action) {
      case "open": openId = id; activeIdx = currentIdx; redraw(); break;
      case "move": activeIdx = r.index; redraw(); break;
      case "commit": choose(r.index); break;
      case "close": close(); break;
    }
  };
  return html`<span class=${"dd" + (className ? " " + className : "")}>
    <button type="button" class="dd-btn"
      aria-haspopup="listbox" aria-expanded=${open ? "true" : "false"}
      aria-activedescendant=${open && activeIdx >= 0 ? optId(activeIdx) : null}
      onKeyDown=${onKeyDown}
      onClick=${openOn === "dblclick" ? null : toggle}
      onDblClick=${openOn === "dblclick" ? toggle : null}>
      <span class="dd-label">${label}</span><span class="dd-caret">▾</span>
    </button>
    ${open ? html`<div class="dd-list" role="listbox">
      ${options.map((o, i) => html`<button type="button" key=${o.value}
        id=${optId(i)} role="option" tabIndex="-1"
        aria-selected=${o.value === value ? "true" : "false"}
        ref=${i === activeIdx ? scrollActive : null}
        class=${"dd-item" + (o.value === value ? " active" : "")
          + (i === activeIdx ? " kbd" : "")}
        onClick=${(e) => { e.stopPropagation(); choose(i); }}>${o.label}</button>`)}
    </div>` : null}
  </span>`;
}
```

Tres cambios que no son obvios leyendo el diff:

- `choose(i)` sustituye al `onClick` en línea anterior y es ahora el único sitio que cierra y notifica, para que ratón y teclado no puedan divergir.
- Los `<button>` de la lista llevan `tabIndex="-1"`: sin él, Tab con la lista abierta recorrería las opciones una a una en vez de salir del control.
- `aria-activedescendant` se pasa como `null` cuando no aplica: htm/preact omite el atributo, mientras que `""` lo dejaría puesto y vacío.

- [ ] **Step 2: estilo de la opción activa por teclado**

En `host/data/ui/styles.css`, tras la regla `.dd-item.active` (línea 313), añadir:

```css
/* The keyboard-active option: the ring lives on the item, not on the button,
   because focus never leaves the button while the list is open. */
.dd-item.kbd { background: var(--row); outline: 2px solid var(--focus);
  outline-offset: -2px; }
```

- [ ] **Step 3: sacar las opciones del desplegable de la trampa de foco del diálogo**

`modal.js:12` declara `FOCUSABLE` empezando por `button`, y `focusables()` (`:22-24`) solo descarta los deshabilitados. Un `<button tabindex="-1">` **casa igualmente con el selector `button`**: a partir de la task 3, las opciones de una lista abierta dentro del diálogo de configuración entrarían en el ciclo de Tab, y el "último elemento" con el que la trampa envuelve el foco sería una opción, no el último control del diálogo. `buses.js` y `triggers.js` ya pintan desplegables ahí dentro, así que el fallo es alcanzable hoy mismo.

En `host/data/ui/modal.js`, sustituir `focusables` (líneas 22-24) por:

```js
// tabIndex >= 0 is the real test, not the selector: a <button tabindex="-1">
// still matches `button`, and the dropdown's options are exactly that. Without
// this filter an open list inside a dialog would join the Tab cycle and the
// trap would wrap around an option instead of the dialog's last control.
function focusables(root) {
  return Array.from(root.querySelectorAll(FOCUSABLE))
    .filter((el) => !el.disabled && el.tabIndex >= 0);
}
```

- [ ] **Step 4: comprobar que la suite sigue en verde**

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **174 tests en 24 archivos**. `dropdown.js` y `modal.js` no tienen tests Node (importan Preact); su verificación es la sonda de la task 7, `probe_modal_keys.py` y el smoke de la 9.

```bash
python tools/debug/probe_modal_keys.py
```

Esperado: `PROBE OK` — la sonda del plan 1 cubre la trampa de foco y tiene que seguir verde tras tocar `focusables`.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/dropdown.js host/data/ui/styles.css host/data/ui/modal.js
git commit -m "feat(ui): keyboard and ARIA for the custom dropdown"
```

---

### Task 4: cadenas de `retrigger` y `group_mode`

**Files:**
- Modify: `host/data/ui/strings.json:81-87`

**Interfaces:**
- Consumes: nada.
- Produces: claves `rt_restart`, `rt_new_instance`, `rt_ignore`, `gm_timeline`, `gm_start_first_enter`, `gm_start_first_exit`, `gm_playlist`. La task 5 las lee.

Spec §9: `next_action` ya pasa por `S["na_" + v]`, pero `retrigger` pinta el valor crudo (`inspector.js:188`) y `group_mode` solo sustituye guiones bajos (`inspector.js:197`). Se les da el mismo tratamiento por familia.

- [ ] **Step 1: añadir las claves**

En `host/data/ui/strings.json`, tras la línea 83 (`"na_trigger_after_end"`), añadir:

```json
  "rt_restart": "Restart",
  "rt_new_instance": "New instance",
  "rt_ignore": "Ignore",
  "gm_timeline": "Timeline",
  "gm_start_first_enter": "Start first, enter group",
  "gm_start_first_exit": "Start first, exit group",
  "gm_playlist": "Playlist",
```

Los dos nombres de modo de grupo salen de `documentation/manual/05-cue-types.md:71-73`, que describe `start first enter` como "fires the first child and leaves the next child on standby (the playhead moves into the group)" y `start first exit` como "the playhead stays after the group". No inventar otra semántica.

- [ ] **Step 2: comprobar que el JSON sigue siendo válido**

```bash
cd "host/data/ui" && node -e "JSON.parse(require('fs').readFileSync('strings.json','utf8')); console.log('ok')"
```

Esperado: `ok`.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/strings.json
git commit -m "feat(ui): named labels for retrigger and group mode"
```

---

### Task 5: migrar los 5 `<select>` del inspector

**Files:**
- Modify: `host/data/ui/inspector.js:179-207` (`BehaviorFields`), `:272-276` (`case "enum"`), `:318-322` (`case "bus"`)

**Interfaces:**
- Consumes: `Dropdown` de la task 3 (ya importado en `inspector.js`), las cadenas de la task 4.
- Produces: cero `<select>` en `inspector.js`.

Los `id` de cada `Dropdown` tienen que ser únicos por sitio de llamada y por cue: el estado de apertura es una variable de módulo indexada por `id`, así que dos desplegables con el mismo `id` se abrirían a la vez.

**Los valores sin correspondencia se defaultan explícitamente.** Un `<select>` nativo cuyo `value` no casa con ninguna `<option>` muestra la primera; el `Dropdown` propio muestra el `placeholder`, es decir, en blanco. Migrar sin defaultar convertiría un campo que se ve relleno en un campo que se ve vacío — una regresión funcional escondida dentro de un refactor. Afecta a `retrigger` (defecto del motor `restart`, `core/include/spectra/cue.h:73`) y a `enum` (primer valor del descriptor). `next_action`, `group_mode` y `bus` no lo necesitan: los dos primeros los emite siempre `cue_to_json` (`core/src/show_io.cpp:307` y `:312`) y el tercero ya defaultaba a `main`.

- [ ] **Step 1: `next_action`, `retrigger` y `group_mode`**

En `host/data/ui/inspector.js`, sustituir el `<select>` de `next_action` (líneas 181-185) por:

```js
    <label>${S.f_next}<${Dropdown} id=${cue.id + ":next"}
      value=${cue.next_action}
      options=${["do_nothing", "trigger_after_postwait", "trigger_after_end"].map((v) =>
        ({ value: v, label: S["na_" + v] || v.replaceAll("_", " ") }))}
      onChange=${(v) => commit(cue, { next_action: v })} /></label>
```

Sustituir el `<select>` de `retrigger` (líneas 186-189) por:

```js
    <label>${S.f_retrigger}<${Dropdown} id=${cue.id + ":retrigger"}
      value=${cue.retrigger || "restart"}
      options=${["restart", "new_instance", "ignore"].map((v) =>
        ({ value: v, label: S["rt_" + v] || v }))}
      onChange=${(v) => commit(cue, { retrigger: v })} /></label>
```

Sustituir el `<select>` de `group_mode` (líneas 193-198) por:

```js
    ${cue.group_mode && cue.group_mode !== "none" ? html`<label>${S.f_group_mode}
      <${Dropdown} id=${cue.id + ":groupmode"} value=${cue.group_mode}
        options=${["timeline", "start_first_enter", "start_first_exit", "playlist"].map((v) =>
          ({ value: v, label: S["gm_" + v] || v.replaceAll("_", " ") }))}
        onChange=${(v) => commit(cue, { group_mode: v })} /></label>` : null}
```

El fallback `|| v` / `|| v.replaceAll(...)` se conserva a propósito: un modo nuevo en el motor debe aparecer con su valor crudo, nunca como `undefined`.

- [ ] **Step 2: `enum` y `bus` en `TypeField`**

Sustituir `case "enum":` (líneas 272-276) por:

```js
    case "enum": {
      // Labels stay raw: these values come from the cue type's C++ descriptor,
      // not from a closed catalogue the client could translate. An unset param
      // falls back to the first value, which is what the native <select> showed.
      const values = prop.extra?.values || [];
      return html`<label>${prop.label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${value || values[0] || ""}
        options=${values.map((v) => ({ value: v, label: v }))}
        onChange=${set} /></label>`;
    }
```

Sustituir `case "bus":` (líneas 318-322) por:

```js
    case "bus":
      return html`<label>${prop.label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${value || "main"}
        options=${buses.map((b) => ({ value: b.id, label: b.name }))}
        onChange=${set} /></label>`;
```

- [ ] **Step 3: comprobar que no queda ningún `<select>` en el inspector**

```bash
cd "host/data/ui" && grep -n "<select" inspector.js
```

Esperado: sin coincidencias (código de salida 1).

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **174 tests en 24 archivos**.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/inspector.js
git commit -m "refactor(ui): inspector selects become the custom dropdown"
```

---

### Task 6: migrar los 4 `<select>` de feedback

**Files:**
- Modify: `host/data/ui/feedback.js:1-8` (importar `Dropdown`), `:27-30`, `:41-44`, `:45-48`, `:49-51`

**Interfaces:**
- Consumes: `Dropdown` de la task 3.
- Produces: cero `<select>` en todo `host/data/ui`.

- [ ] **Step 1: importar el componente**

En `host/data/ui/feedback.js`, tras la línea 4 (`import { postCmd } from "/api.js";`), añadir:

```js
import { Dropdown } from "/dropdown.js";
```

- [ ] **Step 2: sustituir los cuatro desplegables**

Sustituir el `<select>` de `state.kind` (líneas 27-30) por:

```js
        <${Dropdown} id=${f.id + ":kind"} value=${f.state.kind}
          options=${STATE_KINDS.map((k) => ({ value: k, label: k }))}
          onChange=${(v) => editState(f, { kind: v, params: {} })} />
```

Sustituir el `<select>` del `op` de transporte (líneas 41-44) por:

```js
          : html`<${Dropdown} id=${f.id + ":op"} value=${f.state.params.op || "pause"}
              options=${[{ value: "pause", label: "paused" },
                         { value: "resume", label: "running" }]}
              onChange=${(v) => editState(f, { params: { op: v } })} />`}
```

Sustituir el `<select>` del destino (líneas 45-48) por:

```js
        <${Dropdown} id=${f.id + ":dest"} value=${f.output.destination}
          options=${dests.map((d) => ({ value: d.id, label: d.name }))}
          onChange=${(v) => editOut(f, { destination: v })} />
```

Sustituir el `<select>` del tipo de salida (líneas 49-51) por:

```js
        <${Dropdown} id=${f.id + ":outtype"} value=${f.output.type}
          options=${OUT_TYPES.map((t) => ({ value: t, label: t }))}
          onChange=${(v) => editOut(f, { type: v })} />
```

Las etiquetas siguen siendo los valores crudos: es vocabulario MIDI, y el spec §9 solo pide nombrar `retrigger` y `group_mode`.

- [ ] **Step 3: comprobar que no queda ningún `<select>` en toda la UI**

```bash
cd "host/data/ui" && grep -rn "<select" *.js
```

Esperado: solo los tres **comentarios** que dicen "never a native `<select>`" (`action_buttons.js:119`, `app.js:493`, `dropdown.js:3`, `inspector.js:314`, `inspector.js:324`). Ninguna etiqueta real: comprobar que ninguna coincidencia empieza por `<select ` en posición de marcado.

Comprobación tajante, sin ambigüedad:

```bash
cd "host/data/ui" && grep -rn "html\`.*<select\|^\s*<select" *.js
```

Esperado: sin coincidencias.

```bash
cd "host/data/ui" && node --test *.test.mjs
```

Esperado: **174 tests en 24 archivos**.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/feedback.js
git commit -m "refactor(ui): feedback selects become the custom dropdown"
```

---

### Task 7: sonda CDP offline

**Files:**
- Create: `tools/debug/probe_focus_dropdown.py`

**Interfaces:**
- Consumes: el panel completo de las tasks 1-6, `probe.py` (helpers `CHROME`, `PORT`, `PROFILE`, `URL`, `cdp`, `ev`, `send`, `wait_port`).
- Produces: `PROBE OK` en salida estándar; código de salida distinto de cero si falla cualquier aserción.

Cuatro trampas que esta sonda tiene que respetar. Las dos primeras son del headless y están verificadas en sesiones anteriores; las dos últimas salieron del gap-check de este plan y son las que la habrían hecho pasar por vacío:

- **Los `KeyboardEvent` sintéticos necesitan `code` además de `key`** (lección s78): `dropdown_keys.mjs` decide con `key`, pero el manejador global de `app.js` decide con `e.code`, y la comprobación central de esta sonda es precisamente que el manejador global **no** se entera. Sin `code`, la comprobación pasaría por vacío.
- **Chrome se lanza con la URL, así que la primera carga ocurre antes de que `setCacheDisabled` tenga efecto** y `cdp_profile` se comparte entre ejecuciones: hay que hacer `Page.reload{ignoreCache:true}` tras conectar.
- **La sección Behavior arranca plegada** (`layout.mjs:13`, `behavior: false`), y `Section` (`inspector.js:75-81`) usa `<details open=...>`, que **deja los hijos en el DOM aunque estén ocultos**. `querySelector` los encuentra, `focus()` no hace nada sobre ellos, y `dispatchEvent` funciona igual: la sonda pasaría entera sin que ningún control haya llegado a estar enfocado nunca. Hay que **desplegar la sección** y **afirmar que `document.activeElement` es el botón** después de cada `focus()`.
- **Las cues del fixture de `dev_server` no traen `retrigger`** (`host/tools/dev_server.py:65-112`), a diferencia de lo que emite el bridge real (`show_io.cpp:308`). Si la sonda apunta al desplegable de Retrigger, `currentIdx` es `-1`, la primera flecha aterriza en el índice 0 y la comprobación "la opción activa se ha movido" falla. Se apunta a **Continue** (`next_action`), que el fixture sí trae con valor `do_nothing`, índice 0.

- [ ] **Step 1: escribir la sonda**

Crear `tools/debug/probe_focus_dropdown.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe: the focus ring exists, the custom dropdown is operable from the
# keyboard without leaking keys to the global handler, and no native <select>
# is left anywhere in the panel.
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# key + code, because the component reads e.key and the global handler reads
# e.code. Omitting code would make the "no playhead move" check pass for the
# wrong reason.
KEY_CODE = {
    "ArrowDown": "ArrowDown", "ArrowUp": "ArrowUp",
    "Enter": "Enter", "Home": "Home", "End": "End",
}

# The Continue dropdown, found by its label rather than by ordinal position:
# which dropdown comes first inside .insp-fields depends on the cue type and on
# whether the fades have a duration.
DD = ("[...document.querySelectorAll('.inspector label')]"
      ".find(l => l.textContent.startsWith('Continue'))?.querySelector('.dd-btn')")


def press(ws, key):
    """Focus the Continue dropdown and dispatch a real bubbling keydown.

    Returns 'ok' only if the element actually took focus: a collapsed <details>
    keeps its children in the DOM, where focus() is a no-op but dispatchEvent
    still works, so without this check the whole probe passes on a hidden
    control.
    """
    code = KEY_CODE[key]
    return ev(ws, f"""(() => {{
      const el = {DD};
      if (!el) return 'no element';
      el.focus();
      if (document.activeElement !== el) return 'not focusable';
      el.dispatchEvent(new KeyboardEvent('keydown', {{
        key: {key!r}, code: {code!r}, bubbles: true, cancelable: true }}));
      return 'ok';
    }})()""")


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

        # 1. The global focus rule is live: a focused control gets an outline.
        outline = ev(ws, """(() => {
          const b = document.querySelector('.transport button');
          b.focus();
          return getComputedStyle(b).outlineWidth;
        })()""")
        assert outline not in ("", "0px"), f"no focus ring: {outline!r}"

        # 2. Not a single native <select> is left in the panel. The settings
        #    dialog holds the feedback rows, so open it before counting.
        n = ev(ws, "document.querySelectorAll('select').length")
        assert n == 0, f"{n} native selects in the main view"

        # 3. Select a cue and unfold Behavior: the section starts collapsed and
        #    <details> keeps its children in the DOM, where they are findable
        #    but not focusable.
        ev(ws, "document.querySelector('tr.cue').click(); true")
        time.sleep(0.6)
        opened = ev(ws, """(() => {
          const s = [...document.querySelectorAll('.inspector summary')]
            .find(x => x.textContent.trim() === 'Behavior');
          if (!s) return 'no section';
          if (!s.parentElement.open) s.click();
          return s.parentElement.open ? 'open' : 'still closed';
        })()""")
        assert opened == "open", f"Behavior section: {opened}"
        time.sleep(0.4)

        # 4. The inspector's dropdowns announce themselves.
        aria = ev(ws, f"""(() => {{
          const b = {DD};
          return b ? b.getAttribute('aria-haspopup') + '/' + b.getAttribute('aria-expanded') : 'none';
        }})()""")
        assert aria == "listbox/false", f"dropdown not announced: {aria}"

        # 5. ArrowDown opens the list from the keyboard, on a genuinely focused
        #    control.
        assert press(ws, "ArrowDown") == "ok", "the Continue dropdown never took focus"
        time.sleep(0.4)
        state = ev(ws, f"""(() => {{
          const b = {DD};
          return b.getAttribute('aria-expanded') + '/' + document.querySelectorAll('.dd-item').length;
        }})()""")
        assert state.startswith("true/") and not state.endswith("/0"), \
            f"ArrowDown did not open the list: {state}"

        # 6. The key never reaches the global handler. This is the whole point
        #    of stopPropagation: without it the playhead walks the list with
        #    the user.
        before = ev(ws, "(document.querySelector('tr.cue.playhead')||{}).dataset?.cueId || ''")
        assert press(ws, "ArrowDown") == "ok", "lost focus between key presses"
        time.sleep(0.4)
        after = ev(ws, "(document.querySelector('tr.cue.playhead')||{}).dataset?.cueId || ''")
        assert before == after, f"the playhead moved on an arrow key: {before} -> {after}"

        # 7. The active option walked with the arrows. The fixture cue carries
        #    next_action "do_nothing", which is index 0, so opening lands on 0
        #    and one more ArrowDown must reach 1.
        idx = ev(ws, """(() => {
          const items = [...document.querySelectorAll('.dd-item')];
          return items.findIndex(i => i.classList.contains('kbd'));
        })()""")
        assert idx > 0, f"the keyboard-active option did not move: {idx}"

        # 8. aria-activedescendant names that option.
        named = ev(ws, f"""(() => {{
          const id = {DD}.getAttribute('aria-activedescendant');
          const el = id ? document.getElementById(id) : null;
          return !!el && el.classList.contains('kbd');
        }})()""")
        assert named, "aria-activedescendant does not name the active option"

        # 9. Enter commits: the list closes and an edit_cue goes out. The value
        #    is index 1, different from the cue's current do_nothing, so the
        #    component's "same value, no command" guard does not swallow it.
        ev(ws, "window.__posts = []; true")
        ev(ws, """(() => {
          const f = window.fetch;
          window.fetch = (u, o) => { if (o && o.body) window.__posts.push(o.body); return f(u, o); };
          return true;
        })()""")
        assert press(ws, "Enter") == "ok", "lost focus before committing"
        time.sleep(0.8)
        closed = ev(ws, "document.querySelectorAll('.dd-item').length === 0")
        assert closed, "Enter did not close the list"
        posts = ev(ws, "window.__posts.join('|')")
        assert "trigger_after_postwait" in posts, f"Enter committed nothing: {posts}"

        # 10. The settings dialog (feedback rows) is free of native selects too.
        assert ev(ws, "!!document.querySelector('.net-btn') && "
                      "(document.querySelector('.net-btn').click(), true)"), "no Settings button"
        time.sleep(0.8)
        n = ev(ws, "document.querySelectorAll('select').length")
        assert n == 0, f"{n} native selects in the settings dialog"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
```

- [ ] **Step 2: ejecutar la sonda**

```bash
python tools/debug/probe_focus_dropdown.py
```

Esperado: `PROBE OK`.

- [ ] **Step 3: comprobar la sonda en negativo**

Una sonda que no se ha visto fallar no demuestra nada. Retroceder **solo la UI** al estado anterior a la task 1 y comprobar que la sonda se pone roja.

Antes de nada, anotar el SHA actual:

```bash
git rev-parse HEAD
```

Y el SHA anterior a la primera task de este plan — el `HEAD` de antes del commit `feat(ui): global focus-visible ring`:

```bash
git log --oneline -12
```

Localizar ese commit por su mensaje y usar su padre. Después:

```bash
git checkout <sha-del-padre> -- host/data/ui
python tools/debug/probe_focus_dropdown.py
```

Esperado: **FALLA**, con `AssertionError: no focus ring: '0px'` (la primera aserción que el código anterior no cumple).

Restaurar de inmediato:

```bash
git checkout HEAD -- host/data/ui
python tools/debug/probe_focus_dropdown.py
```

Esperado: `PROBE OK` otra vez. **No continuar sin haber visto los dos resultados.**

No usar `git stash` para esto: llegado este punto todo está commiteado, el stash no guardaría nada y la sonda pasaría, leyéndose como si detectara la regresión. Es exactamente el fallo que el gap-check del plan 5 encontró.

- [ ] **Step 4: comprobar que las sondas anteriores siguen verdes**

Las sondas del inspector y del diálogo tocan los mismos controles migrados:

```bash
python tools/debug/probe_inspector_groups.py
python tools/debug/probe_settings.py
```

Esperado: `PROBE OK` en las dos. Si alguna afirma la existencia de un `<select>`, corregirla aquí: la afirmación ha dejado de ser cierta a propósito.

- [ ] **Step 5: Commit**

```bash
git add tools/debug/probe_focus_dropdown.py
git commit -m "test(ui): probe for focus ring, dropdown keyboard and select migration"
```

---

### Task 8: documentación de usuario

**Files:**
- Modify: `documentation/manual/02-getting-started.md:52-57`
- Modify: `documentation/manual/04-working-with-cues.md:58`, `:84-85`
- Modify: `documentation/manual/05-cue-types.md:66-74`

**Interfaces:**
- Consumes: las etiquetas de la task 4, el comportamiento de teclado de la task 3.
- Produces: manual sincronizado con la UI.

La lección de s80: el gap-check encontró que faltaba **toda** la documentación y el manual describía como vigente una interfaz de dos fases atrás. Aquí cambian nombres de opciones que el manual cita literalmente.

- [ ] **Step 1: cuarta condición de inhibición del teclado global**

En `documentation/manual/02-getting-started.md`, en la lista que empieza en la línea 52 ("These are deliberately inhibited where they would do harm"), añadir tras el punto del control enfocado:

```markdown
- While a dropdown list is open — there the arrow keys walk the list, Enter
  chooses, and Escape closes it without choosing.
```

- [ ] **Step 2: etiquetas de Retrigger**

En `documentation/manual/04-working-with-cues.md`, sustituir la línea 58 por:

```markdown
| **Retrigger** | What happens when a running cue is fired again: **Restart**, **New instance**, or **Ignore**. |
```

- [ ] **Step 3: etiquetas de Group mode**

En `documentation/manual/04-working-with-cues.md`, sustituir las líneas 84-85 por:

```markdown
For a group cue, **Group mode** selects **Timeline**, **Start first, enter
group**, **Start first, exit group**, or **Playlist**. A **Playlist** group adds
**Repeat** and **Shuffle** toggles. The modes are described in
```

En `documentation/manual/05-cue-types.md`, sustituir los nombres de la primera columna de la tabla de modos (líneas 70-73), dejando el resto de cada fila intacto:

```markdown
| **Timeline** | All children start together; each child's pre-wait is its offset on the timeline. The group ends when every child has finished. Editable in the **Timeline** tab. |
| **Playlist** | Children play one after another. **Repeat** loops the list until stopped; **Shuffle** randomises the order. |
| **Start first, enter group** | Fires the first child and leaves the next child on standby (the playhead moves into the group). |
| **Start first, exit group** | Fires the first child; the playhead stays after the group. |
```

- [ ] **Step 4: comprobar que no queda ninguna mención a los valores viejos**

```bash
grep -rn "start first enter\|start first exit\|new_instance\|\`restart\`" documentation/
```

Esperado: sin coincidencias en `documentation/manual/`. Las que aparezcan en `documentation/control-api.md` **se dejan como están**: ahí se documentan los valores del protocolo, que no cambian — solo cambia cómo los nombra la interfaz.

- [ ] **Step 5: Commit**

```bash
git add documentation/manual/
git commit -m "docs: dropdown keyboard and the renamed retrigger and group mode labels"
```

---

### Task 9: despliegue y smoke en OBS real

**Files:**
- Modify: `%ProgramData%\obs-studio\plugins\spectra-obs\data\` (copia de los archivos de UI)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: la única prueba que cuenta — el panel dentro del CEF de OBS.

Sin recompilar: este plan no toca C++. Solo se copian archivos de UI.

- [ ] **Step 1: cerrar OBS y desplegar la UI**

Archivos tocados por el plan, **7**: `dropdown.js`, `dropdown_keys.mjs`, `modal.js`, `inspector.js`, `feedback.js`, `strings.json`, `styles.css`. Copiarlos de `host/data/ui/` a `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`, archivando lo reemplazado en `.archive/deploy-backups/2026-08-02-focus/` — **archivar, nunca borrar** (regla del proyecto; en s77 se borraron 68 backups por error).

- [ ] **Step 2: verificar hash repo/instalado**

Comparar el hash de los 7 archivos en el repo y en el destino. Esperado: idénticos los 7. Un despliegue parcial se lee luego como un bug del producto.

- [ ] **Step 3: relanzar OBS con el puerto de depuración**

```
obs64.exe --disable-updater --remote-debugging-port=9222
```

con el CWD en `...\bin\64bit`. Dejar corriendo `tools/debug/obs_listen.py` para capturar excepciones a nivel de protocolo.

Recargar el panel con `Page.reload{ignoreCache:true}`: el `http_response` del bridge no manda cabeceras de caché y el CEF puede correr JS viejo pese al redespliegue.

- [ ] **Step 4: smoke, 9 comprobaciones**

1. Tabular por el transporte deja un anillo de foco visible en cada botón.
2. En el inspector, Tab llega al desplegable de Retrigger y lo rodea el anillo.
3. Con él enfocado, ↓ abre la lista y **el playhead no se mueve**.
4. ↓ y ↑ recorren las opciones; la activa se distingue.
5. Home y End saltan a los extremos; en una lista larga (destino de OBS o de cue) la opción activa **se desplaza a la vista**.
6. Enter elige y la lista se cierra; el valor queda escrito en la cue.
7. Escape con la lista abierta la cierra y **no dispara PANIC**.
8. Las etiquetas nuevas se leen: Retrigger dice "Restart", Group mode dice "Start first, enter group". En el diálogo de configuración, los cuatro desplegables de Feedback abren y eligen.
9. **Dentro del diálogo de configuración, con una lista abierta, Tab sale del desplegable** y sigue al control siguiente del diálogo en vez de recorrer las opciones una a una — la comprobación del arreglo de `focusables` (hueco 13). Y al llegar al último control, Tab vuelve al primero del diálogo, no a una opción.

Cero excepciones en `obs_listen.py` durante todo el smoke.

- [ ] **Step 5: cerrar OBS limpiamente**

`CloseMainWindow` + `WaitForExit`, **nunca** `-Force`: un kill forzado hace que OBS arranque en modo seguro y deshabilite el plugin.

- [ ] **Step 6: Commit**

Nada que commitear si el smoke pasa sin correcciones. Si el smoke obliga a tocar código, ese arreglo va en su propio commit con el motivo en el mensaje.

---

## Gap-check del plan

Segunda pasada, comprobando cada supuesto contra el código en vez de releyendo el plan. Cuatro huecos nuevos, tres de ellos habrían roto la ejecución:

13. **La trampa de foco del diálogo habría envuelto sobre una opción del desplegable.** `modal.js:12` empieza el selector `FOCUSABLE` por `button`, y un `<button tabindex="-1">` casa con `button`: las opciones que la task 3 añade entrarían en el ciclo de Tab de cualquier diálogo. `buses.js` y `triggers.js` ya pintan desplegables dentro del diálogo de configuración, así que el fallo es alcanzable el mismo día. Resuelto filtrando por `el.tabIndex >= 0` en `focusables()` (task 3, step 3).
14. **La sonda apuntaba a un control que no está operable.** La sección Behavior arranca plegada (`layout.mjs:13`) y `Section` usa `<details open=...>`, que deja los hijos en el DOM: `querySelector` los encuentra, `focus()` no hace nada y `dispatchEvent` funciona igual. La sonda entera habría pasado sin que ningún control llegara a estar enfocado — el mismo patrón de falso verde que en s78, s79 y s80. Resuelto desplegando la sección y **afirmando `document.activeElement`** tras cada `focus()`.
15. **La sonda apuntaba además al desplegable equivocado.** Las cues del fixture de `dev_server` no traen `retrigger` (`dev_server.py:65-112`), al contrario que el bridge real (`show_io.cpp:308`): `currentIdx` sería `-1`, la primera flecha aterrizaría en 0 y la comprobación "la opción activa se ha movido" fallaría. Se apunta a Continue (`next_action`), presente en el fixture con índice 0. Y el selector deja de ser posicional (`.insp-fields .dd-btn`, que depende del tipo de cue y de si los fades tienen duración) y pasa a buscarse por su etiqueta.
16. **La migración perdía el valor visible de los campos sin correspondencia.** Un `<select>` nativo con un `value` que no casa muestra la primera opción; el `Dropdown` muestra el `placeholder`, o sea, en blanco. `retrigger` y `enum` se defaultan explícitamente (task 5); `next_action`, `group_mode` y `bus` no lo necesitan, verificado en `show_io.cpp:307`/`:312` y en el código actual.

Primera pasada, huecos detectados al escribir el plan:

1. **`ArrowDown` sobre el botón habría movido el playhead.** `classifyKey` (`key_gate.mjs:11-17`) devuelve `"global"` para una flecha sobre un `BUTTON`, y el manejador de `app.js:863` mueve la selección. Sin `stopPropagation` en el componente, abrir un desplegable con el teclado arrastraría el playhead por la lista de cues. Es la comprobación 5 de la sonda y la 3 del smoke.
2. **`Enter` habría abierto y cerrado la lista de golpe.** Un `<button>` dispara `click` de forma nativa con Enter y Espacio; sin `preventDefault` en el keydown, el `toggle` del click revertiría la apertura. Resuelto por el contrato `preventDefault` del módulo puro.
3. **`Tab` es el único caso que cierra sin consumir la tecla.** Por eso el módulo devuelve `preventDefault` explícito en vez de deducirlo de la acción; deducirlo habría atrapado el foco dentro del control.
4. **Los `<button>` de la lista necesitan `tabIndex="-1"`.** Sin él, Tab con la lista abierta recorrería las opciones una a una en vez de salir.
5. **La rama `Escape` del componente es inalcanzable** mientras exista el listener en captura de `dropdown.js:21`. Escrita y testada en el módulo puro por corrección del contrato, pero el plan advierte de no escribir una comprobación de sonda que pretenda demostrarla desde el componente.
6. **El spec inventarió 5 `<select>` y hay 9.** Los 4 de `feedback.js` no estaban en la auditoría de s78.
7. **Faltaba la documentación.** Cambian etiquetas que el manual cita literalmente en tres archivos, y aparece una cuarta condición de inhibición del teclado global.
8. **`aria-activedescendant` con `""`** dejaría el atributo puesto y vacío, que un lector de pantalla anuncia como una referencia rota. Se pasa `null` para que preact lo omita.
9. **Los `KeyboardEvent` sintéticos de la sonda necesitan `code`** además de `key`: la comprobación central es que el manejador global —que lee `e.code`— no reacciona. Sin `code` pasaría por vacío, que es el fallo exacto que la sonda del plan 1 tuvo en s78.
10. **La comprobación en negativo no puede usar `git stash`**: en ese punto todo está commiteado, el stash no guardaría nada y la sonda pasaría, leyéndose como si detectara la regresión. Se usa `git checkout <sha> -- host/data/ui`.
11. **`probe_inspector_groups.py` y `probe_settings.py` tocan los controles migrados** y hay que volver a correrlas: si alguna afirma que existe un `<select>`, la afirmación ha dejado de ser cierta a propósito.
12. **El baseline de tests de `state.md` se queda viejo**: pasa de 165/23 a 174/24. Anotarlo al cerrar la sesión.

## Self-review

**Cobertura del spec.** §7 (foco): tasks 1 y 3. §7 (teclado del `Dropdown`): tasks 2 y 3, con foco alcanzable —ya lo era, ver Decisiones—, flechas, Enter, Escape, Home/End y roles ARIA. §8 (migración de los `<select>`): tasks 5 y 6, ampliada de 5 a 9 controles. §9 (cadenas): task 4. Las secciones §6 (acciones de fila), §10 (iconos), §11 (contraste) y §12 (edición en línea) son la fase 7 del slice y **no** entran aquí: dependen de esta y se planifican después, siguiendo la regla just-in-time del proyecto.

**Placeholders.** Ninguno: los 9 controles migrados llevan su código exacto, la sonda va entera, y no hay pasos que digan qué hacer sin mostrar cómo.

**Consistencia de tipos.** `dropdownKey({ key, open, index, count })` devuelve `{ action, index, preventDefault }` en la task 2 y se consume con esos tres campos en la task 3. Las props del `Dropdown` no cambian, así que los 9 sitios de llamada de las tasks 5 y 6 usan la firma que ya estaba en uso en `inspector.js:315` y `app.js:497`. Las claves `rt_`/`gm_` de la task 4 son exactamente las que leen las plantillas de la task 5.
