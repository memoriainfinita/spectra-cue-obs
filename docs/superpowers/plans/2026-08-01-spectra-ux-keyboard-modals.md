# Teclado y modales (slice de UX, plan 1 de 6) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que ningún atajo global se dispare cuando no debe: ni `panic` al cerrar un desplegable, ni `go` con un diálogo abierto o con el foco en un botón, y que los diálogos se puedan operar con teclado.

**Architecture:** Dos módulos puros nuevos (`key_gate.mjs`, `modal_stack.mjs`) que concentran la decisión y el registro, testeables en Node sin DOM; un componente `Modal` compartido que aporta backdrop, contención de foco y Escape; y tres diálogos existentes migrados a él. El manejador global de `app.js` pasa a consultar la decisión en vez de contenerla.

**Tech Stack:** Preact + htm servidos sin bundler, `node --test` para los módulos puros, sonda CDP contra `host/tools/dev_server.py` para el panel.

## Global Constraints

- Sección 1 del spec `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md`.
- **Sin hooks de preact.** El codebase gestiona ciclos de vida de elementos con callbacks `ref` (idioma de `EditCell`, `app.js:485`). Verificado en el gap-check de s74.
- **Nunca un `<select>` nativo fuera del inspector**: interactuar con uno dentro del CEF de OBS corrompe el commit de Preact (regla s33, `dropdown.js:2-4`).
- Todo archivo nuevo lleva `// SPDX-License-Identifier: GPL-3.0` en la primera línea.
- Comentarios de código en inglés, sin nombres de producto de terceros.
- Los imports del panel son absolutos desde la raíz servida (`/modal.js`), no relativos.
- Tests de UI: `cd host/data/ui` y `node --test *.test.mjs`. Pasarle el directorio en vez del glob falla (verificado s77).

---

### Task 1: Módulo puro de decisión de teclas

**Files:**
- Create: `host/data/ui/key_gate.mjs`
- Test: `host/data/ui/key_gate.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `classifyKey({ key, tag, modalOpen }) -> "ignore" | "activate" | "global"`.

- [ ] **Step 1: Write the failing test**

`host/data/ui/key_gate.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { classifyKey } from "./key_gate.mjs";

test("typing targets keep their keys", () => {
  assert.equal(classifyKey({ key: " ", tag: "INPUT", modalOpen: false }), "ignore");
  assert.equal(classifyKey({ key: "Escape", tag: "textarea", modalOpen: false }), "ignore");
  assert.equal(classifyKey({ key: "z", tag: "SELECT", modalOpen: false }), "ignore");
});

test("an open dialog owns the keyboard", () => {
  assert.equal(classifyKey({ key: " ", tag: "BUTTON", modalOpen: true }), "ignore");
  assert.equal(classifyKey({ key: "Escape", tag: "BODY", modalOpen: true }), "ignore");
});

test("space and enter activate the focused control", () => {
  assert.equal(classifyKey({ key: " ", tag: "BUTTON", modalOpen: false }), "activate");
  assert.equal(classifyKey({ key: "Enter", tag: "button", modalOpen: false }), "activate");
  assert.equal(classifyKey({ key: " ", tag: "SUMMARY", modalOpen: false }), "activate");
});

test("global shortcuts run otherwise", () => {
  assert.equal(classifyKey({ key: " ", tag: "BODY", modalOpen: false }), "global");
  assert.equal(classifyKey({ key: "Escape", tag: "BUTTON", modalOpen: false }), "global");
  assert.equal(classifyKey({ key: "ArrowDown", tag: "BODY", modalOpen: false }), "global");
});

test("a missing tag is treated as non-typing", () => {
  assert.equal(classifyKey({ key: " ", tag: undefined, modalOpen: false }), "global");
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd host/data/ui && node --test key_gate.test.mjs`
Expected: FAIL, `Cannot find module` de `./key_gate.mjs`.

- [ ] **Step 3: Write minimal implementation**

`host/data/ui/key_gate.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Single decision point for the document-level key handler. Kept pure so the
// rules are testable without a DOM: the handler asks, it does not decide.
//   "ignore"   - the key belongs to a text field, or a dialog owns the keyboard
//   "activate" - the focused control claims Space/Enter itself
//   "global"   - run the global shortcut

const TYPING_TAGS = ["input", "textarea", "select"];
const ACTIVATABLE_TAGS = ["button", "a", "summary"];

export function classifyKey({ key, tag, modalOpen }) {
  const t = String(tag || "").toLowerCase();
  if (modalOpen) return "ignore";
  if (TYPING_TAGS.includes(t)) return "ignore";
  if ((key === " " || key === "Enter") && ACTIVATABLE_TAGS.includes(t)) return "activate";
  return "global";
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd host/data/ui && node --test key_gate.test.mjs`
Expected: PASS, 5 casos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/key_gate.mjs host/data/ui/key_gate.test.mjs
git commit -m "feat(ui): pure key gate for the global keyboard handler"
```

---

### Task 2: Registro de modales abiertos

**Files:**
- Create: `host/data/ui/modal_stack.mjs`
- Test: `host/data/ui/modal_stack.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `pushModal(id)`, `popModal(id)`, `anyModalOpen() -> boolean`, `topModal() -> string|null`, `resetModals()`.

- [ ] **Step 1: Write the failing test**

`host/data/ui/modal_stack.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { pushModal, popModal, anyModalOpen, topModal, resetModals } from "./modal_stack.mjs";

test("empty by default", () => {
  resetModals();
  assert.equal(anyModalOpen(), false);
  assert.equal(topModal(), null);
});

test("push and pop track the top dialog", () => {
  resetModals();
  pushModal("confirm");
  assert.equal(anyModalOpen(), true);
  assert.equal(topModal(), "confirm");
  pushModal("renumber");
  assert.equal(topModal(), "renumber");
  popModal("renumber");
  assert.equal(topModal(), "confirm");
  popModal("confirm");
  assert.equal(anyModalOpen(), false);
});

test("pushing the same id twice does not stack it twice", () => {
  resetModals();
  pushModal("confirm");
  pushModal("confirm");
  popModal("confirm");
  assert.equal(anyModalOpen(), false);
});

test("popping an unknown id is a no-op", () => {
  resetModals();
  pushModal("confirm");
  popModal("nope");
  assert.equal(topModal(), "confirm");
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd host/data/ui && node --test modal_stack.test.mjs`
Expected: FAIL, `Cannot find module` de `./modal_stack.mjs`.

- [ ] **Step 3: Write minimal implementation**

`host/data/ui/modal_stack.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Which dialogs are on screen. The global key handler consults this so that
// shortcuts stay inert while a dialog owns the keyboard; Modal keeps it fed
// from its ref callback (mount pushes, unmount pops).

let stack = [];

export function pushModal(id) {
  if (!stack.includes(id)) stack.push(id);
  return stack.length;
}
export function popModal(id) {
  stack = stack.filter((x) => x !== id);
  return stack.length;
}
export function anyModalOpen() { return stack.length > 0; }
export function topModal() { return stack.length ? stack[stack.length - 1] : null; }
export function resetModals() { stack = []; }
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd host/data/ui && node --test modal_stack.test.mjs`
Expected: PASS, 4 casos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/modal_stack.mjs host/data/ui/modal_stack.test.mjs
git commit -m "feat(ui): registry of open modals"
```

---

### Task 3: Componente Modal compartido

**Files:**
- Create: `host/data/ui/modal.js`

**Interfaces:**
- Consumes: `pushModal`, `popModal` de `/modal_stack.mjs`.
- Produces: `Modal({ id, onClose, closeOnBackdrop, children })`, componente preact que pinta `.modal-backdrop` > `.modal`.

No lleva test de Node: toca DOM. Se verifica en la Task 8 (sonda CDP).

- [ ] **Step 1: Write the component**

`host/data/ui/modal.js`:

```js
// SPDX-License-Identifier: GPL-3.0
// Shared dialog shell: backdrop, focus containment, Escape to close, and
// registration in modal_stack so global shortcuts stay inert while it is open.
// No preact hooks: element lifecycle is handled with a ref callback, the same
// idiom as EditCell in app.js. Preact calls the ref with null on unmount, which
// is where the registration and the previous focus are undone.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { pushModal, popModal } from "/modal_stack.mjs";

const html = htm.bind(h);
const FOCUSABLE = 'button, [href], input, select, textarea, [tabindex]:not([tabindex="-1"])';

// Where focus goes back to when each dialog closes.
const restoreTo = new Map();
// Ref callbacks MUST keep a stable identity across renders. An inline arrow is a
// new function every draw, and a changed ref makes preact call the old one with
// null and the new one with the element: the dialog would deregister, restore
// focus and re-focus its first control on every repaint. Cached per id instead.
const refs = new Map();

function focusables(root) {
  return Array.from(root.querySelectorAll(FOCUSABLE)).filter((el) => !el.disabled);
}

function refFor(id) {
  if (!refs.has(id)) {
    refs.set(id, (el) => {
      if (el) {
        if (el.dataset.opened) return;
        el.dataset.opened = "1";
        restoreTo.set(id, document.activeElement);
        pushModal(id);
        const items = focusables(el);
        (items[0] || el).focus();
        return;
      }
      popModal(id);
      const prev = restoreTo.get(id);
      restoreTo.delete(id);
      if (prev && typeof prev.focus === "function") prev.focus();
    });
  }
  return refs.get(id);
}

export function Modal({ id, onClose, closeOnBackdrop, children }) {
  const onKeyDown = (e) => {
    if (e.key === "Escape") {
      e.preventDefault();
      e.stopPropagation();
      onClose();
      return;
    }
    if (e.key !== "Tab") return;
    const items = focusables(e.currentTarget);
    if (!items.length) return;
    const first = items[0], last = items[items.length - 1];
    if (e.shiftKey && document.activeElement === first) {
      e.preventDefault(); last.focus();
    } else if (!e.shiftKey && document.activeElement === last) {
      e.preventDefault(); first.focus();
    }
  };
  return html`<div class="modal-backdrop"
      onClick=${closeOnBackdrop ? (e) => { if (e.target === e.currentTarget) onClose(); } : null}>
    <div class="modal" role="dialog" aria-modal="true" tabIndex="-1"
      onKeyDown=${onKeyDown} ref=${refFor(id)}>${children}</div>
  </div>`;
}
```

- [ ] **Step 2: Verify the file parses**

Run: `cd host/data/ui && node --input-type=module -e "import('./modal.js').catch(e => { console.log('EXPECTED-IMPORT-FAIL', e.constructor.name); })"`
Expected: imprime `EXPECTED-IMPORT-FAIL` (los imports `/vendor/...` solo resuelven servidos por el bridge). Si en su lugar aparece un `SyntaxError`, el archivo tiene un error de sintaxis y hay que corregirlo.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/modal.js
git commit -m "feat(ui): shared Modal shell with focus trap and Escape"
```

---

### Task 4: El desplegable deja de disparar el pánico

**Files:**
- Modify: `host/data/ui/dropdown.js:19-21`

**Interfaces:**
- Consumes: nada nuevo.
- Produces: nada nuevo. Cambia el comportamiento del listener de Escape.

Bug actual: el listener de Escape cierra la lista pero no detiene la propagación, así que el manejador global de `app.js:858` lo recibe después y ejecuta `panic`.

- [ ] **Step 1: Apply the fix**

Sustituir en `host/data/ui/dropdown.js`:

```js
document.addEventListener("keydown", (e) => {
  if (e.key === "Escape") close();
}, true);
```

por:

```js
// Escape closes the open list and stops there: letting it through would reach
// the document-level shortcut handler, whose Escape is panic.
document.addEventListener("keydown", (e) => {
  if (e.key !== "Escape" || openId === null) return;
  e.preventDefault();
  e.stopPropagation();
  close();
}, true);
```

- [ ] **Step 2: Commit**

```bash
git add host/data/ui/dropdown.js
git commit -m "fix(ui): closing a dropdown with Escape no longer fires panic"
```

---

### Task 5: El manejador global consulta la decisión

**Files:**
- Modify: `host/data/ui/app.js:21-26` (imports), `host/data/ui/app.js:825-828` (cabecera del manejador)

**Interfaces:**
- Consumes: `classifyKey` de `/key_gate.mjs`, `anyModalOpen` de `/modal_stack.mjs`.
- Produces: nada nuevo.

- [ ] **Step 1: Add the imports**

Añadir tras la línea 25 de `host/data/ui/app.js` (`import { obsTargetLabel } from "/obs_fields.mjs";`):

```js
import { classifyKey } from "/key_gate.mjs";
import { anyModalOpen } from "/modal_stack.mjs";
```

El import de `Modal` no entra aquí: hasta la Task 6 no lo usa nadie, y este commit es solo la puerta
del teclado.

- [ ] **Step 2: Replace the handler preamble**

Sustituir en `host/data/ui/app.js`:

```js
document.addEventListener("keydown", (e) => {
  const tag = (e.target.tagName || "").toLowerCase();
  if (tag === "input" || tag === "textarea" || tag === "select") return;
  if (e.repeat) return;
```

por:

```js
document.addEventListener("keydown", (e) => {
  // "ignore" covers text fields and any open dialog; "activate" leaves Space
  // and Enter to the focused control instead of firing the global action.
  if (classifyKey({ key: e.key, tag: e.target.tagName, modalOpen: anyModalOpen() }) !== "global") return;
  if (e.repeat) return;
```

El resto del manejador queda intacto.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/app.js
git commit -m "fix(ui): global shortcuts stay inert in dialogs and on focused controls"
```

---

### Task 6: ConfirmModal y RenumberModal sobre Modal

**Files:**
- Modify: `host/data/ui/app.js:341-355` (`RenumberModal`), `host/data/ui/app.js:380-397` (`ConfirmModal`)

**Interfaces:**
- Consumes: `Modal` de `/modal.js`.
- Produces: nada nuevo.

- [ ] **Step 1: Import Modal**

Añadir en `host/data/ui/app.js`, junto a los imports añadidos en la Task 5:

```js
import { Modal } from "/modal.js";
```

- [ ] **Step 2: Rewrite RenumberModal**

Sustituir el cuerpo del `return` de `RenumberModal` por:

```js
  return html`<${Modal} id="renumber" onClose=${() => setRenumberOpen(false)} closeOnBackdrop=${true}>
    <p>${S.renumber}</p>
    <label>${S.renumber_start}<input type="number" defaultValue="1"
      onChange=${(e) => (start = parseInt(e.target.value, 10) || 1)} /></label>
    <label>${S.renumber_step}<input type="number" defaultValue="1"
      onChange=${(e) => (step = parseInt(e.target.value, 10) || 1)} /></label>
    <div class="modal-buttons">
      <button onClick=${() => { setRenumberOpen(false); postCmd("renumber", { start, step }); }}>OK</button>
      <button onClick=${() => setRenumberOpen(false)}>${S.cancel}</button>
    </div>
  <//>`;
```

**Defecto preexistente que este paso NO arregla, anotado para no perderlo:** `start` y `step` son
variables de la función `RenumberModal`, así que se reinicializan a 1 en cada render, mientras los
`<input>` conservan lo tecleado por ser no controlados (`defaultValue`). Si el panel repinta entre que
escribes y pulsas OK — y repinta con cada evento del motor — el renumerado se ejecuta desde 1 en
silencio. Es anterior a este plan y no cambia con la migración a `Modal`; queda como TODO en `state.md`
en la Task 9.

- [ ] **Step 3: Rewrite ConfirmModal**

Sustituir el cuerpo del `return` de `ConfirmModal` por:

```js
  return html`<${Modal} id="confirm" onClose=${close} closeOnBackdrop=${false}>
    <p>${message}</p>
    <div class="modal-buttons">
      ${saveButton !== false ? html`<button onClick=${async () => {
        const r = await saveShow(saveAs ? { save_as: true } : {});
        if (r.ok) { close(); action(false); }
      }}>${S.save_and_continue}</button>` : null}
      ${discardButton !== false ? html`<button onClick=${() => { close(); action(true); }}>${S.discard}</button>` : null}
      <button onClick=${close}>${S.cancel}</button>
    </div>
  <//>`;
```

`ConfirmModal` no cierra por backdrop a propósito: descartar cambios sin guardar por un clic fuera sería destructivo.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/app.js
git commit -m "refactor(ui): confirm and renumber dialogs use the shared Modal"
```

---

### Task 7: NetworkModal sobre Modal

**Files:**
- Modify: `host/data/ui/app.js:433-458`

**Interfaces:**
- Consumes: `Modal` de `/modal.js`.
- Produces: nada nuevo.

- [ ] **Step 1: Rewrite NetworkModal**

Sustituir el cuerpo del `return` de `NetworkModal` por:

```js
  return html`<${Modal} id="network" onClose=${close} closeOnBackdrop=${true}>
    <p>${S.network_title}</p>
    <div class="net-hint">${S.network_hint}</div>
    <div class="net-urls">
      ${LAN_URLS.map((u) => html`<div class="net-url-row">
        <span class="net-url">${u}</span>
        <button onClick=${() => copyUrl(u)}>${uiState.netCopied === u ? S.copied : S.copy}</button>
      </div>`)}
    </div>
    ${IS_LOCAL ? html`<div class="net-port">
      <label>${S.network_port}
        <input type="number" min="1" max="65535" defaultValue=${portVal}
          onChange=${(e) => (portVal = parseInt(e.target.value, 10) || 0)} /></label>
      <button onClick=${() => saveNetworkPort(portVal)}>${S.save_show}</button>
      ${uiState.netPortMsg ? html`<span class="net-hint">${uiState.netPortMsg}</span>` : null}
    </div>` : null}
    <div class="modal-buttons"><button onClick=${close}>${S.close}</button></div>
  <//>`;
```

- [ ] **Step 2: Commit**

```bash
git add host/data/ui/app.js
git commit -m "refactor(ui): network dialog uses the shared Modal"
```

---

### Task 8: Sonda CDP offline

**Files:**
- Create: `tools/debug/probe_modal_keys.py`

**Interfaces:**
- Consumes: el panel servido por `host/tools/dev_server.py`.
- Produces: nada que consuma código posterior.

Trampas del headless ya conocidas y aplicadas abajo: el valor de `Runtime.evaluate` llega en
`msg.result.result.value`; usar `awaitPromise:true` + `returnByValue:true`; ventana `1400,1400`.

- [ ] **Step 1: Write the probe**

`tools/debug/probe_modal_keys.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe: dialogs trap focus and global shortcuts stay inert.
#   1. Escape on an open dropdown closes it and does NOT reach the panic handler.
#   2. Opening Renumber registers a modal; Space does not reach the go handler.
#   3. Escape closes the dialog and focus returns to the button that opened it.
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
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.cuelist')"):
                break
            time.sleep(0.2)

        # Watch what the UI actually posts, so "no panic" is a fact and not a guess.
        ev(ws, """
          window.__cmds = [];
          const origFetch = window.fetch;
          window.fetch = (u, o) => {
            try { if (String(u).includes('/api/cmd')) window.__cmds.push(JSON.parse(o.body).cmd); }
            catch (e) {}
            return origFetch(u, o);
          };
          true
        """)

        # 1. Escape with a dropdown open must not panic. The only dropdown on
        # screen without selecting a cue is the Next action cell, and that one
        # opens on double click (app.js, openOn="dblclick") -- a plain click
        # would leave it closed and make the whole check vacuous.
        assert ev(ws, "!!document.querySelector('.next .dd-btn')") is True, "no next-action dropdown"
        ev(ws, """
          document.querySelector('.next .dd-btn').dispatchEvent(
            new MouseEvent('dblclick', { bubbles: true })); true
        """)
        assert ev(ws, "!!document.querySelector('.dd-list')") is True, "dropdown did not open"
        ev(ws, """
          document.querySelector('.next .dd-btn').dispatchEvent(
            new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })); true
        """)
        cmds = ev(ws, "JSON.stringify(window.__cmds)")
        assert "panic" not in cmds, f"Escape on a dropdown fired panic: {cmds}"
        assert ev(ws, "!document.querySelector('.dd-list')") is True, "dropdown stayed open"

        # 2. Space with the Renumber dialog open must not fire go.
        opened = ev(ws, """
          (() => {
            const b = [...document.querySelectorAll('button')]
              .find(b => b.textContent.trim().toLowerCase().includes('renumber'));
            if (!b) return false;
            b.click();
            return true;
          })()
        """)
        assert opened is True, "no Renumber button found in the toolbar"
        assert ev(ws, "!!document.querySelector('.modal[role=dialog]')") is True, "dialog did not open"
        assert ev(ws, "document.querySelector('.modal').contains(document.activeElement)") is True, \
            "focus did not enter the dialog"
        ev(ws, """
          document.activeElement.dispatchEvent(
            new KeyboardEvent('keydown', { key: ' ', bubbles: true })); true
        """)
        cmds = ev(ws, "JSON.stringify(window.__cmds)")
        assert '"go"' not in cmds, f"Space in a dialog fired go: {cmds}"

        # 3. Escape closes the dialog and restores focus.
        ev(ws, """
          document.querySelector('.modal').dispatchEvent(
            new KeyboardEvent('keydown', { key: 'Escape', bubbles: true })); true
        """)
        assert ev(ws, "!document.querySelector('.modal')") is True, "dialog stayed open"
        cmds = ev(ws, "JSON.stringify(window.__cmds)")
        assert "panic" not in cmds, f"Escape in a dialog fired panic: {cmds}"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
```

`probe.py` sirve el panel en `URL = http://127.0.0.1:8765/` y usa el puerto CDP `9333`; `dev_server.py`
se lanza sin argumentos porque ya escucha en ese 8765.

Los ayudantes importados (`cdp`, `ev`, `send`, `wait_port`) y las constantes (`CHROME`, `PORT`,
`PROFILE`, `URL`) son los de `tools/debug/probe.py`, verificados en `probe.py:9-51`. **No reescribirlos
desde cero**: es código verificado (regla de `state.md`, sección de sondas CDP).

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_modal_keys.py`
Expected: `PROBE OK`. Si falla en el paso 1, revisar la Task 4; si falla en el 2 o el 3, la Task 3 o la 5.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_modal_keys.py
git commit -m "test(ui): CDP probe for dialog focus and inert global shortcuts"
```

---

### Task 9: Suite completa y despliegue

**Files:**
- Modify: ninguno (verificación y copia).

- [ ] **Step 1: Run the whole UI suite**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: PASS. Baseline previa al plan: 121 tests en 16 archivos (s77). Ahora deben ser 130 en 18 archivos (9 casos nuevos: 5 de `key_gate`, 4 de `modal_stack`).

- [ ] **Step 2: Archive the files about to be overwritten**

Los backups de despliegue se **archivan, nunca se borran** (regla del proyecto, `state.md` sección Build).

```bash
mkdir -p .archive/deploy-backups/2026-08-01-ui
for f in app.js dropdown.js; do
  cp "/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui/$f" \
     ".archive/deploy-backups/2026-08-01-ui/$f"
done
```

- [ ] **Step 3: Deploy the UI files**

Solo UI: este plan no toca C++, así que no hace falta recompilar ni cerrar OBS.

```bash
for f in app.js dropdown.js key_gate.mjs key_gate.test.mjs modal.js modal_stack.mjs modal_stack.test.mjs; do
  cp "host/data/ui/$f" "/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui/$f"
done
```

Los `.test.mjs` se copian también: s77 verificó que los 51 archivos de UI del repo son **idénticos por
hash** a los instalados, y esa invariante es lo que permite comprobar de un vistazo si el despliegue
está sincronizado.

- [ ] **Step 4: Reload the panel**

El `http_response` del bridge no manda cabeceras de caché, así que el CEF puede seguir sirviendo el JS
viejo pese a la copia (`state.md`, sondas CDP). Para forzar la recarga sin depender de CDP: cerrar el
dock Spectra en OBS (View → Docks) y volver a abrirlo. Si aun así el comportamiento es el de antes,
reiniciar OBS.

- [ ] **Step 5: Live smoke in OBS**

Con OBS abierto y el dock Spectra visible, comprobar a mano y por este orden:

1. Abrir un desplegable del inspector y pulsar Escape: la lista se cierra y **no** se dispara el pánico (ninguna cue se detiene, el log de OBS no registra un panic).
2. Pulsar Renumber: el foco entra en el diálogo. Pulsar Espacio: **no** avanza el GO. Tab recorre solo los controles del diálogo y vuelve al primero.
3. Escape cierra el diálogo y el foco vuelve al botón Renumber.
4. Con el diálogo cerrado, Espacio sigue disparando GO como siempre.

- [ ] **Step 6: Commit the state update**

En `state.md`:

- Entrada en **History** con lo ejecutado, las cifras de las suites y el resultado del smoke.
- En **TODO**, marcar el plan 1 del slice de UX como hecho y dejar constancia de que quedan los planes
  2 a 6.
- TODO nuevo con el defecto preexistente de `RenumberModal` anotado en la Task 6 (renumerado desde 1 en
  silencio si el panel repinta entre teclear y aceptar).

Commit del `state.md` aparte del código.

---

## Self-Review

**Cobertura del spec, sección 1.** Escape cierra: Task 3. Foco entra al abrir y se restituye: Task 3, `onRef`. Tab cicla: Task 3, `onKeyDown`. Atajos globales inertes con modal abierto: Tasks 1, 2, 5. Escape en desplegable ya no dispara `panic`: Task 4. Espacio activa el control enfocado: Tasks 1 y 5. Los tres diálogos migrados: Tasks 6 y 7.

**Consistencia de tipos.** `classifyKey` devuelve las tres cadenas que consume la Task 5. `pushModal`/`popModal`/`anyModalOpen` se usan con la misma firma en las Tasks 3 y 5. `Modal` recibe `id`, `onClose`, `closeOnBackdrop`, `children` en las Tasks 3, 6 y 7.

**Interacción entre el Escape del desplegable y el del diálogo.** Con una lista abierta dentro de un
diálogo, el listener de captura de `dropdown.js` corre antes que el `onKeyDown` del diálogo y detiene la
propagación: Escape cierra la lista y **deja el diálogo abierto**. Es el comportamiento correcto —
Escape cancela la capa más interna— y queda escrito para que no se descubra como sorpresa.

**Fuera de alcance de este plan**, por si el ejecutor lo echa en falta: el teclado del propio `Dropdown` (flechas, Enter, Home/End) es del plan 6, donde bloquea la migración de los `<select>`. Aquí solo se corrige que Escape no se propague.
