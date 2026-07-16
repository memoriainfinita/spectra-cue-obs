# Layout reorg: inspector al panel inferior — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Mover el inspector del lateral derecho a una pestaña del panel inferior (Inspector | Timeline | Buses), con pestaña sticky, liberando el lateral para el sidebar del slice 2.

**Architecture:** Solo UI (Preact + htm, sin build). El inspector deja de ser columna de `main-row` y pasa a ser cuerpo de una pestaña de `BottomPanel`. La resolución de pestaña se extrae a una función pura testeable. La selección ya vive en `st.playheads[st.activeListId]`; no se toca. Sin cambios en core, bridge, persistencia de show ni comandos.

**Tech Stack:** JS ES modules, Preact/htm (vendored), `node:test` para módulos puros, sonda CDP headless contra `dev_server.py` para el comportamiento interactivo, smoke manual en OBS.

## Global Constraints

- SPDX header `// SPDX-License-Identifier: GPL-3.0` en archivos nuevos.
- Sin nombres de producto de terceros (p.ej. "QLab") en comentarios de código.
- Sin dependencias externas nuevas: el CEF sirve archivos locales; UI sin build step.
- Pestaña sticky: **ninguna** lógica conmuta la pestaña activa por cambio de selección o por GO. Únicas conmutaciones automáticas: el fallback de `resolveBottomTab` y el foco único al entrar en modo edición de Action Buttons.
- Rutas de UI servidas desde `host/data/ui/`. Tras cambios de UI, para el smoke hay que copiarlas al `data\` instalado (ver Task 7).

---

### Task 1: `resolveBottomTab` puro + test

**Files:**
- Modify: `host/data/ui/layout.mjs` (añadir export al final)
- Test: `host/data/ui/layout.test.mjs` (añadir tests)

**Interfaces:**
- Produces: `resolveBottomTab(chosen: string, canTimeline: boolean): "inspector"|"timeline"|"buses"`

- [ ] **Step 1: Escribir el test que falla**

Añadir al final de `host/data/ui/layout.test.mjs`:

```javascript
test("resolveBottomTab: honra la pestaña elegida", () => {
  assert.equal(resolveBottomTab("inspector", true), "inspector");
  assert.equal(resolveBottomTab("buses", true), "buses");
  assert.equal(resolveBottomTab("timeline", true), "timeline");
});
test("resolveBottomTab: timeline sin contexto cae a inspector, no a buses", () => {
  assert.equal(resolveBottomTab("timeline", false), "inspector");
});
test("resolveBottomTab: valor desconocido cae a inspector", () => {
  assert.equal(resolveBottomTab("", true), "inspector");
  assert.equal(resolveBottomTab(undefined, false), "inspector");
});
```

Y añadir `resolveBottomTab` al import de la línea 4:

```javascript
import { LAYOUT_DEFAULTS, clampInspectorWidth, clampBottomHeight, clampButtonsWidth, parseLayout, serializeLayout, resolveBottomTab } from "./layout.mjs";
```

- [ ] **Step 2: Ejecutar el test y verlo fallar**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — `resolveBottomTab is not a function` (o `undefined`).

- [ ] **Step 3: Implementación mínima**

Añadir al final de `host/data/ui/layout.mjs`:

```javascript
// Qué pestaña del panel inferior mostrar. Honra la elegida; cae a "inspector"
// cuando se eligió "timeline" pero no hay grupo timeline en contexto.
export function resolveBottomTab(chosen, canTimeline) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "buses") return "buses";
  return "inspector";
}
```

- [ ] **Step 4: Ejecutar el test y verlo pasar**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS (todos, incluidos los previos de clamps).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "feat(ui): resolveBottomTab pure helper (timeline fallback to inspector)"
```

---

### Task 2: BottomPanel gana la pestaña Inspector + foco al entrar en edición de botones

**Files:**
- Modify: `host/data/ui/app.js` (`uiState` init línea 19; import línea 12; `BottomPanel` líneas 495-511)
- Modify: `host/data/ui/action_buttons.js` (línea 79)
- Modify: `host/data/ui/strings.json` (añadir `tab_inspector`)

**Interfaces:**
- Consumes: `resolveBottomTab` (Task 1); `Inspector` (ya importado en `app.js:6`); `timelineAvailable` (ya importado).

- [ ] **Step 1: Añadir `tab_inspector` a strings**

En `host/data/ui/strings.json`, junto a `tab_buses` / `tab_timeline`, añadir:

```json
  "tab_inspector": "Inspector",
```

- [ ] **Step 2: Importar `resolveBottomTab` y poner default de pestaña en `inspector`**

En `host/data/ui/app.js` línea 12, añadir `resolveBottomTab` al import de `layout.mjs`:

```javascript
import { LAYOUT_KEY, LAYOUT_DEFAULTS, parseLayout, serializeLayout, clampInspectorWidth, clampBottomHeight, clampButtonsWidth, resolveBottomTab } from "/layout.mjs";
```

En la línea 19, cambiar `bottomTab: "buses"` por `bottomTab: "inspector"`:

```javascript
const uiState = { renumberOpen: false, bottomTab: "inspector", zoom: 100, editing: null,
                  layout: { ...LAYOUT_DEFAULTS }, drag: null, abEdit: false, abPage: 0 };
```

- [ ] **Step 3: Reescribir `BottomPanel` (app.js:495-511)**

Reemplazar la función `BottomPanel` completa por:

```javascript
function BottomPanel({ st }) {
  const canTimeline = timelineAvailable(st);
  const tab = resolveBottomTab(uiState.bottomTab, canTimeline);
  const abSel = (uiState.abEdit && !uiState.layout.buttonsHidden) ? uiState.abSelected : null;
  return html`
    <div class="row-divider" onPointerDown=${onBottomResizeDown}></div>
    <div class="bottom-panel">
      <div class="bottom-tabs">
        <button class=${tab === "inspector" ? "active" : ""}
          onClick=${() => setBottomTab("inspector")}>${S.tab_inspector}</button>
        ${canTimeline ? html`<button class=${tab === "timeline" ? "active" : ""}
          onClick=${() => setBottomTab("timeline")}>${S.tab_timeline}</button>` : null}
        <button class=${tab === "buses" ? "active" : ""}
          onClick=${() => setBottomTab("buses")}>${S.tab_buses}</button>
      </div>
      ${tab === "timeline"
        ? html`<${TimelinePanel} st=${st} zoom=${uiState.zoom} setZoom=${setZoom} />`
        : tab === "buses"
        ? html`<${BusPanel} st=${st} />`
        : html`<${Inspector} st=${st} store=${store} abSelected=${abSel} />`}
    </div>`;
}
```

- [ ] **Step 4: Foco a Inspector al entrar en modo edición de Action Buttons**

En `host/data/ui/action_buttons.js` línea 79, añadir `bottomTab: "inspector"` al `setUi` del botón Edit:

```javascript
      <button class=${editing ? "active" : ""} onClick=${() => setUi({ abEdit: true, bottomTab: "inspector" })}>${S.btn_edit}</button>
```

- [ ] **Step 5: Verificación por lint de módulos (sin romper carga)**

Run: `node --check host/data/ui/app.js && node --check host/data/ui/action_buttons.js`
Expected: sin salida (sintaxis OK). El comportamiento visual se verifica en Task 6.

Nota: en este punto el inspector aparece **tanto** en el panel de abajo (pestaña por defecto) como en el lateral derecho. Es un estado transitorio; el lateral se retira en Task 3.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/app.js host/data/ui/action_buttons.js host/data/ui/strings.json
git commit -m "feat(ui): inspector as a bottom-panel tab; edit-mode focuses it"
```

---

### Task 3: Retirar el inspector del lateral derecho

**Files:**
- Modify: `host/data/ui/app.js` (`Transport` 260-262; `onInspectorResizeDown` 513-524; `App` 541-563)
- Modify: `host/data/ui/strings.json` (quitar `toggle_inspector`)

**Interfaces:**
- Consumes: nada nuevo. Elimina el uso de `clampInspectorWidth`, `inspectorWidth`, `inspectorHidden` en `app.js`.

- [ ] **Step 1: Quitar el botón toggle del inspector en `Transport`**

En `host/data/ui/app.js`, borrar las líneas 260-262 (el `<button>` de `toggle_inspector`). Conservar los toggles de `buttons` y `bottom`. El bloque `view-group` queda:

```javascript
    <span class="view-group">
      <button class=${"view-toggle " + (uiState.layout.buttonsHidden ? "off" : "on")}
        title=${S.toggle_buttons}
        onClick=${() => setLayout({ buttonsHidden: !uiState.layout.buttonsHidden }, true)}>${S.toggle_buttons}</button>
      <button class=${"view-toggle " + (uiState.layout.bottomHidden ? "off" : "on")}
        title=${S.toggle_bottom}
        onClick=${() => setLayout({ bottomHidden: !uiState.layout.bottomHidden }, true)}>${S.toggle_bottom}</button>
    </span>
```

- [ ] **Step 2: Borrar `onInspectorResizeDown` (app.js:513-524)**

Eliminar la función completa `onInspectorResizeDown`.

- [ ] **Step 3: Quitar la columna Inspector y `effInspW`/`--inspector-w` de `App`**

Reemplazar la función `App` por (sin `effInspW`, sin `--inspector-w`, sin la columna Inspector ni su divisor):

```javascript
function App({ st }) {
  const L = uiState.layout;
  return html`<div class="app" style=${`--bottom-h:${L.bottomHeight}px;--buttons-w:${L.buttonsWidth}px`}>
    <${Transport} st=${st} />
    <div class="main-row">
      <${CueList} st=${st} />
      ${L.buttonsHidden ? null : html`
        <div class="col-divider" onPointerDown=${onButtonsResizeDown}></div>
        <div class="buttons-col">
          <${ActionButtonsPanel} st=${st} ui=${uiState} setUi=${setUi} />
        </div>`}
    </div>
    ${uiState.layout.bottomHidden ? null : html`<${BottomPanel} st=${st} />`}
    <${ConfirmModal} st=${st} />
    <${RenumberModal} />
    <${Notice} st=${st} />
  </div>`;
}
```

- [ ] **Step 4: Quitar `clampInspectorWidth` del import de `app.js`**

En la línea 12, dejar el import sin `clampInspectorWidth` (ya no se usa en `app.js`):

```javascript
import { LAYOUT_KEY, LAYOUT_DEFAULTS, parseLayout, serializeLayout, clampBottomHeight, clampButtonsWidth, resolveBottomTab } from "/layout.mjs";
```

- [ ] **Step 5: Quitar el string `toggle_inspector`**

En `host/data/ui/strings.json`, borrar la clave `toggle_inspector`.

- [ ] **Step 6: Verificar sintaxis y ausencia de referencias colgantes**

Run: `node --check host/data/ui/app.js`
Expected: sin salida.

Run: `grep -n "inspectorHidden\|inspectorWidth\|clampInspectorWidth\|onInspectorResizeDown\|toggle_inspector" host/data/ui/app.js host/data/ui/strings.json`
Expected: **sin coincidencias**.

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/app.js host/data/ui/strings.json
git commit -m "refactor(ui): remove the side inspector column and its toggle"
```

---

### Task 4: CSS — inspector como franja ancha-baja + reflow de campos

**Files:**
- Modify: `host/data/ui/styles.css` (`.inspector` 92-93; `.insp-fields` 101)

El inspector ya solo vive dentro de `.bottom-panel`, así que se edita la regla base directamente (sin overrides scoped) y se elimina la última referencia a `--inspector-w`.

- [ ] **Step 1: Reescribir la regla base `.inspector` (styles.css:92-93)**

Reemplazar:

```css
.inspector { width: var(--inspector-w, 320px); flex: none; overflow-y: auto; background: var(--panel);
  border-left: 1px solid var(--border); padding: 10px 12px; }
```

por (sin `--inspector-w`, sin `flex:none`, sin `border-left` del lateral; ahora llena el panel inferior):

```css
.inspector { flex: 1; min-height: 0; overflow-y: auto; background: var(--panel);
  padding: 10px 12px; }
```

- [ ] **Step 2: `.insp-fields` reflowa a varias columnas (styles.css:101)**

Reemplazar:

```css
.insp-fields { display: flex; flex-direction: column; gap: 6px; }
```

por (rejilla que aprovecha el ancho; una sola columna si el panel es estrecho):

```css
.insp-fields { display: grid; grid-template-columns: repeat(auto-fill, minmax(260px, 1fr));
  gap: 6px 16px; }
```

- [ ] **Step 3: Confirmar que no queda ninguna referencia a `--inspector-w`**

Run: `grep -rn "inspector-w" host/data/ui/`
Expected: **sin coincidencias**.

- [ ] **Step 4: Verificación visual (diferida a Task 6/7)**

El reflow se valida en la sonda (Task 6) y en el smoke (Task 7). No hay test unitario de CSS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/styles.css
git commit -m "style(ui): inspector fills the bottom panel and reflows into columns"
```

---

### Task 5: Limpiar `layout.mjs` de ancho/oculto del inspector

**Files:**
- Modify: `host/data/ui/layout.mjs`
- Test: `host/data/ui/layout.test.mjs`

**Interfaces:**
- Produces: `LAYOUT_DEFAULTS` sin `inspectorWidth`/`inspectorHidden`; sin export `clampInspectorWidth`.

- [ ] **Step 1: Actualizar los tests a la nueva forma (fallarán primero)**

Reemplazar `host/data/ui/layout.test.mjs` por (quita la import de `clampInspectorWidth`, sus dos tests, y los campos de inspector; conserva los tests de `resolveBottomTab` de Task 1):

```javascript
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { LAYOUT_DEFAULTS, clampBottomHeight, clampButtonsWidth, parseLayout, serializeLayout, resolveBottomTab } from "./layout.mjs";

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
  const l = parseLayout(JSON.stringify({ bottomHeight: 9999, bottomHidden: true }));
  assert.equal(l.bottomHeight, 500);
  assert.equal(l.bottomHidden, true);
  assert.equal(l.buttonsWidth, LAYOUT_DEFAULTS.buttonsWidth);
});
test("parseLayout: ignora claves viejas del inspector sin romper", () => {
  const l = parseLayout(JSON.stringify({ inspectorWidth: 999, inspectorHidden: true, bottomHeight: 300 }));
  assert.equal(l.bottomHeight, 300);
  assert.equal("inspectorWidth" in l, false);
  assert.equal("inspectorHidden" in l, false);
});
test("serializeLayout round-trips through parseLayout", () => {
  const l = { bottomHeight: 300, bottomHidden: false, buttonsWidth: 360, buttonsHidden: false };
  assert.deepEqual(parseLayout(serializeLayout(l)), l);
});
test("layout carries Action Buttons width and hidden with defaults", () => {
  const d = parseLayout(null);
  assert.equal(d.buttonsWidth, 360);
  assert.equal(d.buttonsHidden, false);
  assert.equal(clampButtonsWidth(50), 240);
  assert.equal(clampButtonsWidth(2000), 900);
});
test("resolveBottomTab: honra la pestaña elegida", () => {
  assert.equal(resolveBottomTab("inspector", true), "inspector");
  assert.equal(resolveBottomTab("buses", true), "buses");
  assert.equal(resolveBottomTab("timeline", true), "timeline");
});
test("resolveBottomTab: timeline sin contexto cae a inspector, no a buses", () => {
  assert.equal(resolveBottomTab("timeline", false), "inspector");
});
test("resolveBottomTab: valor desconocido cae a inspector", () => {
  assert.equal(resolveBottomTab("", true), "inspector");
  assert.equal(resolveBottomTab(undefined, false), "inspector");
});
```

- [ ] **Step 2: Ejecutar y ver fallar**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — `parseLayout` aún devuelve `inspectorWidth`/`inspectorHidden`, y `clampInspectorWidth` sigue exportado pero ya no importado (los deepEqual fallan por claves de más).

- [ ] **Step 3: Limpiar `layout.mjs`**

Reemplazar `host/data/ui/layout.mjs` por (quita `inspectorWidth`, `inspectorHidden`, `clampInspectorWidth`, `INSP_MIN/MAX`, `CUELIST_MIN`; conserva bottom/buttons y `resolveBottomTab`):

```javascript
// SPDX-License-Identifier: GPL-3.0
// Pure layout persistence + size clamps: no Preact, no DOM, node-testable.

export const LAYOUT_KEY = "spectra.layout";
export const LAYOUT_DEFAULTS = {
  bottomHeight: 220, bottomHidden: false,
  buttonsWidth: 360, buttonsHidden: false,
};

const BOTTOM_MIN = 120, BOTTOM_MAX = 500;
const BTN_MIN = 240, BTN_MAX = 900;

// Absolute min/max only (M1): unlike the inspector, this does not reserve
// CUELIST_MIN against the window, so at extreme widths the cue list can be
// squeezed. Accepted for v1; the smoke test exercises real resizing.
export function clampButtonsWidth(w) {
  const v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.buttonsWidth;
  return Math.max(BTN_MIN, Math.min(BTN_MAX, v));
}

export function clampBottomHeight(h) {
  const v = Number.isFinite(h) ? h : LAYOUT_DEFAULTS.bottomHeight;
  return Math.max(BOTTOM_MIN, Math.min(BOTTOM_MAX, v));
}

export function parseLayout(raw) {
  let o = {};
  if (raw) { try { o = JSON.parse(raw) || {}; } catch { o = {}; } }
  return {
    bottomHeight: clampBottomHeight(o.bottomHeight),
    bottomHidden: o.bottomHidden === true,
    buttonsWidth: clampButtonsWidth(o.buttonsWidth),
    buttonsHidden: o.buttonsHidden === true,
  };
}

export function serializeLayout(l) {
  return JSON.stringify({
    bottomHeight: l.bottomHeight, bottomHidden: l.bottomHidden,
    buttonsWidth: l.buttonsWidth, buttonsHidden: l.buttonsHidden,
  });
}

// Qué pestaña del panel inferior mostrar. Honra la elegida; cae a "inspector"
// cuando se eligió "timeline" pero no hay grupo timeline en contexto.
export function resolveBottomTab(chosen, canTimeline) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "buses") return "buses";
  return "inspector";
}
```

- [ ] **Step 4: Ejecutar y ver pasar**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS (todos).

- [ ] **Step 5: Confirmar que no queda ninguna referencia a los símbolos retirados**

Run: `grep -rn "clampInspectorWidth\|inspectorWidth\|inspectorHidden\|inspector-w" host/data/ui/`
Expected: **sin coincidencias**.

- [ ] **Step 6: Correr toda la suite de tests node de UI (insurance)**

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS en todos (`layout`, `action_buttons`, `dnd_drop`, `timeline_geom`, `timefmt`). Ninguno importa `layout.mjs` salvo `layout.test.mjs`, pero se corren todos para descartar regresiones.

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "refactor(ui): drop inspector width/hidden from layout persistence"
```

---

### Task 6: Sonda CDP offline del comportamiento del panel inferior

**Files:**
- Create: `tools/debug/probe_inspector_bottom.py`

Verifica (independiente del fixture): estructura (inspector en el panel de abajo, no en el lateral), pestaña sticky en Buses e Inspector, GO no conmuta, y entrar en Edit de botones enfoca Inspector.

- [ ] **Step 1: Escribir la sonda**

Crear `tools/debug/probe_inspector_bottom.py` (harness idéntico al de `tools/debug/probe.py`; solo cambian las aserciones):

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del panel inferior tras mover el inspector:
#   - el inspector vive en .bottom-panel, no en .main-row
#   - pestaña sticky: seleccionar una cue NO cambia de pestaña
#   - GO no cambia de pestaña
#   - entrar en Edit de Action Buttons enfoca Inspector
import json, subprocess, time, urllib.request, socket, os
import websocket

CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9334
PROFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cdp_profile")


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


def active_tab(ws):
    return ev(ws, "(document.querySelector('.bottom-tabs button.active')||{}).textContent")


def click_tab(ws, label):
    return ev(ws, f"""(() => {{
      const b = [...document.querySelectorAll('.bottom-tabs button')]
        .find(x => x.textContent.trim() === {json.dumps(label)});
      if (b) {{ b.click(); return true; }} return false;
    }})()""")


def select_row(ws, i):
    return ev(ws, f"""(() => {{
      const rows = document.querySelectorAll('.cuelist tbody tr');
      if (rows.length <= {i}) return false;
      rows[{i}].click(); return true;
    }})()""")


def main():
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
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        # recargar sin caché (el cdp_profile puede servir JS viejo)
        send(ws, "Page.reload", {"ignoreCache": True})
        for _ in range(60):
            if ev(ws, "!!document.querySelector('.bottom-tabs')"):
                break
            time.sleep(0.1)

        ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")

        out = {}
        # estructura
        out["inspector_in_bottom"] = ev(ws, "!!document.querySelector('.bottom-panel .inspector')")
        out["inspector_in_mainrow"] = ev(ws, "!!document.querySelector('.main-row .inspector')")
        out["tab_labels"] = ev(ws, "[...document.querySelectorAll('.bottom-tabs button')].map(b=>b.textContent.trim())")

        # sticky en Buses: seleccionar cue no cambia de pestaña
        click_tab(ws, "Buses"); time.sleep(0.1)
        out["tab_after_buses_click"] = active_tab(ws)
        select_row(ws, 0); time.sleep(0.2)
        out["tab_after_select_from_buses"] = active_tab(ws)

        # GO no cambia de pestaña
        ev(ws, "(document.querySelector('.transport .go')||{}).click && document.querySelector('.transport .go').click()")
        time.sleep(0.2)
        out["tab_after_go_from_buses"] = active_tab(ws)

        # sticky en Inspector + contenido sigue selección
        click_tab(ws, "Inspector"); time.sleep(0.1)
        out["tab_after_inspector_click"] = active_tab(ws)
        select_row(ws, 0); time.sleep(0.2)
        insp0 = ev(ws, "(document.querySelector('.bottom-panel .inspector')||{}).textContent")
        select_row(ws, 1); time.sleep(0.2)
        insp1 = ev(ws, "(document.querySelector('.bottom-panel .inspector')||{}).textContent")
        out["tab_still_inspector_after_selects"] = active_tab(ws)
        out["inspector_content_changed"] = (insp0 is not None and insp1 is not None and insp0 != insp1)

        # entrar en Edit de Action Buttons enfoca Inspector
        click_tab(ws, "Buses"); time.sleep(0.1)
        ev(ws, """(() => {
          const b = [...document.querySelectorAll('.ab-header button')].find(x => x.textContent.trim() === 'Edit');
          if (b) b.click();
        })()""")
        time.sleep(0.2)
        out["tab_after_enter_edit"] = active_tab(ws)

        out["errors"] = ev(ws, "window.__errs")
        out["PASS"] = (
            out["inspector_in_bottom"] and not out["inspector_in_mainrow"]
            and out["tab_after_select_from_buses"] == "Buses"
            and out["tab_after_go_from_buses"] == "Buses"
            and out["tab_still_inspector_after_selects"] == "Inspector"
            and out["tab_after_enter_edit"] == "Inspector"
            and not out["errors"]
        )
        print(json.dumps(out, indent=2))
    finally:
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
```

- [ ] **Step 2: Arrancar el dev_server (ventana oculta) y correr la sonda**

En una shell aparte: `python host/tools/dev_server.py` (sirve en `:8765`). Reiniciarlo entre corridas (el snapshot muta).
Run: `python tools/debug/probe_inspector_bottom.py`
Expected: JSON con `"PASS": true`. Si `inspector_content_changed` sale `false` porque el fixture tiene <2 cues seleccionables, no bloquea el PASS (no está en la condición); revisar el resto de campos.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_inspector_bottom.py
git commit -m "test(ui): CDP probe for inspector-in-bottom + sticky tabs"
```

---

### Task 7: Desplegar al OBS instalado y smoke del usuario

**Files:** ninguno de código; copia de `host/data/ui/` al `data\` instalado.

- [ ] **Step 1: Copiar la UI al plugin instalado**

Copiar `host/data/ui/*` (al menos `app.js`, `layout.mjs`, `action_buttons.js`, `strings.json`, `styles.css`) a
`%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`.

- [ ] **Step 2: Relanzar OBS y abrir el panel Spectra**

(El asistente cierra/relanza OBS; autorizado.)

- [ ] **Step 3: Smoke del usuario**

Comprobaciones: el inspector aparece abajo como pestaña Inspector (default); Timeline sale solo con grupo timeline; Buses accesible; editar timelines de varias cues seguidas no saca de la pestaña Timeline; GO en directo no cambia de pestaña; entrar en Edit de botones lleva a Inspector; los campos del inspector se leen bien en franja ancha (reflow). El lateral derecho quedó libre (cuelist más ancha).

- [ ] **Step 4: Registrar en state.md**

Añadir entrada de History (sesión correspondiente) y marcar el gap-check nº3 como en curso hacia el slice 2. Commit `docs:`.

---

## Notas de ejecución

- Orden estricto: Task 3 (quita el uso de `clampInspectorWidth` en `app.js`) **antes** de Task 5 (lo borra de `layout.mjs`).
- Entre Task 2 y Task 3 el inspector se ve duplicado (abajo y al lado): transitorio esperado, la app funciona.
- Trampas CDP (state.md): valor de `Runtime.evaluate` en `result.result.value`; recargar con `Page.reload{ignoreCache:true}`; `--window-size 1400,1400`; reiniciar el dev_server entre sondas.
