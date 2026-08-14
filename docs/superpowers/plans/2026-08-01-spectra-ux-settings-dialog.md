# Diálogo de configuración (slice de UX, plan 2 de 6) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Sacar del panel inferior las seis pestañas que no dependen de la cue seleccionada y llevarlas a un diálogo de configuración con navegación lateral, partido en un bloque Show y un bloque Application.

**Architecture:** Un módulo puro `settings_nav.mjs` con el modelo de secciones y su resolución, testeable en Node; un componente `settings.js` que monta ese modelo sobre el `Modal` del plan 1 y reutiliza los seis paneles existentes sin tocarlos; `app.js` pierde las seis pestañas y el `NetworkModal`, y gana un botón de configuración.

**Tech Stack:** Preact + htm servidos sin bundler, `node --test` para los módulos puros, sonda CDP contra `host/tools/dev_server.py`.

## Global Constraints

- Sección 2 del spec `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md`.
- **Sin hooks de preact**: ciclos de vida con callbacks `ref` (idioma de `EditCell`).
- **Los seis paneles no se modifican.** Cambia dónde se montan, no su contenido. Firmas actuales,
  verificadas: `BusPanel({ st })` (`buses.js:62`), `OscDestinationsPanel({ st })`
  (`osc_destinations.js:11`), `HttpDestinationsPanel({ st })` (`http_destinations.js:12`),
  `MidiDestinationsPanel({ st, ports = [] })` (`midi_destinations.js:12`), `FeedbackPanel({ st })`
  (`feedback.js:13`), `TriggersPanel({ st, learningId, onLearn })` (`triggers.js:48`).
- Todo archivo nuevo lleva `// SPDX-License-Identifier: GPL-3.0` en la primera línea.
- Comentarios de código en inglés, sin nombres de producto de terceros.
- Imports absolutos desde la raíz servida (`/settings.js`).
- Tests de UI: `cd host/data/ui` y `node --test *.test.mjs` (el glob, no el directorio).
- Baseline de partida: **130 tests en 18 archivos**.

---

### Task 1: Modelo puro de la navegación

**Files:**
- Create: `host/data/ui/settings_nav.mjs`
- Test: `host/data/ui/settings_nav.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `SETTINGS_SECTIONS` (array de `{ id, block, stringKey }`), `settingsBlocks() -> [{ block, sections }]`, `resolveSettingsSection(chosen) -> id`.

- [ ] **Step 1: Write the failing test**

`host/data/ui/settings_nav.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { SETTINGS_SECTIONS, settingsBlocks, resolveSettingsSection } from "./settings_nav.mjs";

test("every section declares a block and a string key", () => {
  for (const s of SETTINGS_SECTIONS) {
    assert.ok(s.id, "section without id");
    assert.ok(["show", "application"].includes(s.block), `bad block: ${s.block}`);
    assert.ok(s.stringKey, `section ${s.id} without stringKey`);
  }
});

test("the six show sections are the ones leaving the bottom panel", () => {
  const show = SETTINGS_SECTIONS.filter((s) => s.block === "show").map((s) => s.id);
  assert.deepEqual(show, ["buses", "osc", "http", "midi", "feedback", "control"]);
});

test("network is the application section", () => {
  const app = SETTINGS_SECTIONS.filter((s) => s.block === "application").map((s) => s.id);
  assert.deepEqual(app, ["network"]);
});

test("blocks keep show first and preserve section order", () => {
  const blocks = settingsBlocks();
  assert.deepEqual(blocks.map((b) => b.block), ["show", "application"]);
  assert.deepEqual(blocks[0].sections.map((s) => s.id),
    ["buses", "osc", "http", "midi", "feedback", "control"]);
});

test("an unknown or missing section falls back to the first one", () => {
  assert.equal(resolveSettingsSection("buses"), "buses");
  assert.equal(resolveSettingsSection("network"), "network");
  assert.equal(resolveSettingsSection("nope"), "buses");
  assert.equal(resolveSettingsSection(undefined), "buses");
  assert.equal(resolveSettingsSection(null), "buses");
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd host/data/ui && node --test settings_nav.test.mjs`
Expected: FAIL, `ERR_MODULE_NOT_FOUND`.

- [ ] **Step 3: Write minimal implementation**

`host/data/ui/settings_nav.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Model of the settings dialog navigation. Pure so the split between what the
// show carries and what the installation carries is testable and explicit.
//
// The split is not cosmetic: "show" sections are saved inside the .spectra file,
// "application" sections live in AppSettings and belong to this installation.
// Mixing them unlabelled produces the classic "I saved the show, why was the
// port not saved?".

export const SETTINGS_SECTIONS = [
  { id: "buses", block: "show", stringKey: "tab_buses" },
  { id: "osc", block: "show", stringKey: "tab_osc" },
  { id: "http", block: "show", stringKey: "tab_http" },
  { id: "midi", block: "show", stringKey: "tab_midi" },
  { id: "feedback", block: "show", stringKey: "tab_feedback" },
  { id: "control", block: "show", stringKey: "tab_control" },
  { id: "network", block: "application", stringKey: "network" },
];

const BLOCK_ORDER = ["show", "application"];

export function settingsBlocks() {
  return BLOCK_ORDER.map((block) => ({
    block,
    sections: SETTINGS_SECTIONS.filter((s) => s.block === block),
  }));
}

export function resolveSettingsSection(chosen) {
  return SETTINGS_SECTIONS.some((s) => s.id === chosen) ? chosen : SETTINGS_SECTIONS[0].id;
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd host/data/ui && node --test settings_nav.test.mjs`
Expected: PASS, 5 casos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/settings_nav.mjs host/data/ui/settings_nav.test.mjs
git commit -m "feat(ui): settings navigation model split into show and application"
```

---

### Task 2: El panel inferior pierde las pestañas globales

**Files:**
- Modify: `host/data/ui/layout.mjs:59-70`
- Modify: `host/data/ui/layout.test.mjs:57-82`

**Interfaces:**
- Consumes: nada.
- Produces: `resolveBottomTab(chosen, canTimeline, canWaveform, canWarp)` limitado a `inspector | timeline | waveform | warp`.

- [ ] **Step 1: Rewrite the affected test cases**

En `host/data/ui/layout.test.mjs`, sustituir los casos que afirman las pestañas globales. El caso
`resolveBottomTab: honra la pestaña elegida` pasa a:

```js
test("resolveBottomTab: honra la pestaña elegida", () => {
  assert.equal(resolveBottomTab("inspector", true), "inspector");
  assert.equal(resolveBottomTab("timeline", true), "timeline");
});
```

El caso `resolveBottomTab: timeline sin contexto cae a inspector, no a buses` pasa a:

```js
test("resolveBottomTab: timeline sin contexto cae a inspector", () => {
  assert.equal(resolveBottomTab("timeline", false), "inspector");
});
```

En `resolveBottomTab: waveform honored when available, else inspector`, sustituir la línea
`assert.equal(resolveBottomTab("buses", false, false), "buses");` por:

```js
  assert.equal(resolveBottomTab("buses", false, false), "inspector");
```

Sustituir entero el caso `resolveBottomTab: http honored` por:

```js
test("resolveBottomTab: las pestañas de configuración ya no viven aquí", () => {
  for (const tab of ["buses", "osc", "http", "midi", "feedback", "control"])
    assert.equal(resolveBottomTab(tab, false, false, false), "inspector");
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui && node --test layout.test.mjs`
Expected: FAIL. Los casos nuevos esperan `inspector` y la implementación todavía devuelve `buses` / `http`.

- [ ] **Step 3: Trim resolveBottomTab**

En `host/data/ui/layout.mjs`, sustituir:

```js
export function resolveBottomTab(chosen, canTimeline, canWaveform, canWarp) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "waveform") return canWaveform ? "waveform" : "inspector";
  if (chosen === "warp") return canWarp ? "warp" : "inspector";
  if (chosen === "buses") return "buses";
  if (chosen === "osc") return "osc";
  if (chosen === "http") return "http";
  if (chosen === "midi") return "midi";
  if (chosen === "feedback") return "feedback";
  if (chosen === "control") return "control";
  return "inspector";
}
```

por:

```js
export function resolveBottomTab(chosen, canTimeline, canWaveform, canWarp) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "waveform") return canWaveform ? "waveform" : "inspector";
  if (chosen === "warp") return canWarp ? "warp" : "inspector";
  return "inspector";
}
```

Actualizar también el comentario de encima, que menciona las pestañas globales:

```js
// Qué pestaña del panel inferior mostrar. Todo aquí es contextual a la cue
// seleccionada; la configuración global vive en el diálogo de ajustes. Honra la
// pestaña elegida y cae a "inspector" cuando no tiene contexto (timeline sin
// grupo, waveform sin media).
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `cd host/data/ui && node --test layout.test.mjs`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "refactor(ui): the bottom panel only resolves cue-contextual tabs"
```

---

### Task 3: Modal admite una clase extra

**Files:**
- Modify: `host/data/ui/modal.js`

**Interfaces:**
- Consumes: nada nuevo.
- Produces: `Modal({ id, onClose, closeOnBackdrop, className, children })`.

El diálogo de configuración necesita ser ancho; `.modal` está limitado a `max-width: 380px`
(`styles.css:83-84`), que es lo correcto para los diálogos de confirmación.

- [ ] **Step 1: Add the prop**

En `host/data/ui/modal.js`, cambiar la firma:

```js
export function Modal({ id, onClose, closeOnBackdrop, className, children }) {
```

y la clase del contenedor interior:

```js
    <div class=${"modal" + (className ? " " + className : "")}
      role="dialog" aria-modal="true" tabIndex="-1"
      onKeyDown=${onKeyDown} ref=${refFor(id)}>${children}</div>
```

- [ ] **Step 2: Verify the file still parses**

Run: `cd host/data/ui && node --input-type=module -e "import('./modal.js').catch(e => console.log(e.constructor.name, e.code || ''))"`
Expected: `Error ERR_MODULE_NOT_FOUND` (los `/vendor/...` no resuelven fuera del bridge). Un `SyntaxError` significa error de sintaxis.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/modal.js
git commit -m "feat(ui): Modal accepts an extra class for wide dialogs"
```

---

### Task 4: El componente del diálogo

**Files:**
- Create: `host/data/ui/settings.js`

**Interfaces:**
- Consumes: `Modal` de `/modal.js`; `settingsBlocks`, `resolveSettingsSection` de `/settings_nav.mjs`; los seis paneles con las firmas del bloque de constraints.
- Produces: `SettingsDialog({ st, section, setSection, onClose, ports, learningId, onLearn, lanUrls, isLocal, netCopied, netPortMsg, onCopyUrl, onSavePort })`, y `setStrings(s)`.

- [ ] **Step 1: Write the component**

`host/data/ui/settings.js`:

```js
// SPDX-License-Identifier: GPL-3.0
// Settings dialog: left-hand navigation plus one of the existing panels on the
// right. The panels are reused untouched -- only where they mount changes.
//
// The navigation is split in two labelled blocks because persistence differs:
// "Show" sections are saved inside the .spectra file, "Application" sections
// belong to this installation.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { Modal } from "/modal.js";
import { settingsBlocks, resolveSettingsSection } from "/settings_nav.mjs";
import { BusPanel } from "/buses.js";
import { OscDestinationsPanel } from "/osc_destinations.js";
import { HttpDestinationsPanel } from "/http_destinations.js";
import { MidiDestinationsPanel } from "/midi_destinations.js";
import { FeedbackPanel } from "/feedback.js";
import { TriggersPanel } from "/triggers.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// The network section is the only one authored here: the others are panels that
// already existed. Shown even with nothing to offer, saying why -- a block that
// silently vanishes reads as a failure.
function NetworkSection({ lanUrls, isLocal, netCopied, netPortMsg, onCopyUrl, onSavePort }) {
  let portVal = parseInt(location.port, 10) || 4470;
  return html`<div class="set-section">
    <div class="net-hint">${S.network_hint}</div>
    ${lanUrls.length
      ? html`<div class="net-urls">
          ${lanUrls.map((u) => html`<div class="net-url-row">
            <span class="net-url">${u}</span>
            <button onClick=${() => onCopyUrl(u)}>${netCopied === u ? S.copied : S.copy}</button>
          </div>`)}
        </div>`
      : html`<div class="net-hint">${S.network_no_lan}</div>`}
    ${isLocal
      ? html`<div class="net-port">
          <label>${S.network_port}
            <input type="number" min="1" max="65535" defaultValue=${portVal}
              onChange=${(e) => (portVal = parseInt(e.target.value, 10) || 0)} /></label>
          <button onClick=${() => onSavePort(portVal)}>${S.save_show}</button>
          ${netPortMsg ? html`<span class="net-hint">${netPortMsg}</span>` : null}
        </div>`
      : html`<div class="net-hint">${S.network_port_local_only}</div>`}
  </div>`;
}

function Body(props) {
  const { st, section, ports, learningId, onLearn } = props;
  switch (section) {
    case "buses": return html`<${BusPanel} st=${st} />`;
    case "osc": return html`<${OscDestinationsPanel} st=${st} />`;
    case "http": return html`<${HttpDestinationsPanel} st=${st} />`;
    case "midi": return html`<${MidiDestinationsPanel} st=${st} ports=${ports} />`;
    case "feedback": return html`<${FeedbackPanel} st=${st} />`;
    case "control":
      return html`<${TriggersPanel} st=${st} learningId=${learningId} onLearn=${onLearn} />`;
    default:
      return html`<${NetworkSection} lanUrls=${props.lanUrls} isLocal=${props.isLocal}
        netCopied=${props.netCopied} netPortMsg=${props.netPortMsg}
        onCopyUrl=${props.onCopyUrl} onSavePort=${props.onSavePort} />`;
  }
}

export function SettingsDialog(props) {
  const section = resolveSettingsSection(props.section);
  return html`<${Modal} id="settings" onClose=${props.onClose} closeOnBackdrop=${true}
      className="modal-wide">
    <p class="modal-title">${S.settings}</p>
    <div class="set-layout">
      <nav class="set-nav">
        ${settingsBlocks().map((b) => html`
          <div class="set-block" key=${b.block}>
            <div class="set-block-label">${S["settings_" + b.block] || b.block}</div>
            ${b.sections.map((s) => html`<button key=${s.id}
              class=${"set-nav-item" + (s.id === section ? " active" : "")}
              onClick=${() => props.setSection(s.id)}>${S[s.stringKey] || s.id}</button>`)}
          </div>`)}
      </nav>
      <div class="set-body">
        <${Body} ...${props} section=${section} />
      </div>
    </div>
    <div class="modal-buttons"><button onClick=${props.onClose}>${S.close}</button></div>
  <//>`;
}
```

- [ ] **Step 2: Verify the file parses**

Run: `cd host/data/ui && node --input-type=module -e "import('./settings.js').catch(e => console.log(e.constructor.name, e.code || ''))"`
Expected: `Error ERR_MODULE_NOT_FOUND`. Un `SyntaxError` es un error real que hay que corregir.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/settings.js
git commit -m "feat(ui): settings dialog with show and application navigation"
```

---

### Task 5: Cadenas y estilos

**Files:**
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css`

**Interfaces:**
- Consumes: nada.
- Produces: claves `settings`, `settings_show`, `settings_application`, `network_no_lan`, `network_port_local_only`; clases `.modal-wide`, `.modal-title`, `.set-layout`, `.set-nav`, `.set-block`, `.set-block-label`, `.set-nav-item`, `.set-body`, `.set-section`.

- [ ] **Step 1: Add the strings**

Añadir a `host/data/ui/strings.json`, junto a las claves de red existentes (`network`, línea 45):

```json
  "settings": "Settings",
  "settings_show": "Show",
  "settings_application": "Application",
  "network_no_lan": "No network addresses available on this machine.",
  "network_port_local_only": "The port can only be changed from the panel inside OBS.",
```

- [ ] **Step 2: Add the styles**

Añadir al final de `host/data/ui/styles.css`:

```css
/* Settings dialog: wide, two columns. The panels inside were built for the
   bottom panel, so the body scrolls on its own instead of stretching them. */
.modal-wide { max-width: none; width: min(900px, 92vw); height: min(600px, 86vh);
  display: flex; flex-direction: column; padding: 16px 18px; }
.set-layout { display: flex; gap: 16px; flex: 1; min-height: 0; }
.set-nav { flex: 0 0 170px; display: flex; flex-direction: column; gap: 2px;
  border-right: 1px solid var(--border); padding-right: 10px; overflow-y: auto; }
.set-block { display: flex; flex-direction: column; gap: 2px; margin-bottom: 12px; }
.set-block-label { color: var(--dim); font-size: 11px; text-transform: uppercase;
  letter-spacing: 0.06em; margin-bottom: 4px; }
.set-nav-item { background: none; border: none; color: var(--text); text-align: left;
  padding: 5px 8px; border-radius: 4px; cursor: pointer; font: inherit; }
.set-nav-item:hover { background: var(--row); }
.set-nav-item.active { background: var(--row); color: var(--accent); }
/* Flex column on purpose: the reused panels were written as flex children of
   .bottom-panel -- .bus-panel is `flex: 1; min-height: 0; overflow-y: auto`
   (styles.css) and only keeps its own scroll inside a column flex parent. */
.set-body { flex: 1; min-width: 0; min-height: 0; display: flex;
  flex-direction: column; overflow-y: auto; }
.modal-title { font-weight: 600; margin-bottom: 12px; }
.set-section { display: flex; flex-direction: column; gap: 10px; }
```

- [ ] **Step 3: Verify the JSON still parses**

Run: `cd host/data/ui && node -e "console.log(Object.keys(require('./strings.json')).length + ' keys')"`
Expected: imprime el número de claves sin lanzar. Si lanza, hay una coma de más o de menos.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): strings and styles for the settings dialog"
```

---

### Task 6: Cableado en app.js

**Files:**
- Modify: `host/data/ui/app.js` (imports, `uiState`, `Transport`, `NetworkModal`, `BottomPanel`, `App`, `boot`)

**Interfaces:**
- Consumes: `SettingsDialog`, `setStrings as setSettingsStrings` de `/settings.js`.
- Produces: nada que consuma código posterior.

- [ ] **Step 1: Add the import**

Junto a los imports añadidos en el plan 1:

```js
import { SettingsDialog, setStrings as setSettingsStrings } from "/settings.js";
```

- [ ] **Step 2: Replace the network ui state with settings state**

En el objeto `uiState`, sustituir `networkOpen: false, netCopied: null,` por:

```js
                  settingsOpen: false, settingsSection: "buses", netCopied: null,
```

Sustituir la función `setNetworkOpen` por:

```js
function setSettingsOpen(v) {
  if (v) uiState.netPortMsg = null;
  // Closing the dialog must disarm Learn. startLearn runs a 120 ms poll that
  // only stops on capture, so an abandoned Learn would keep polling and would
  // eventually rewrite a binding with the dialog long closed.
  if (!v) { stopLearnPoll(); uiState.learningId = null; postCmd("learn_stop"); }
  uiState.settingsOpen = v;
  draw(store.getState());
}
function setSettingsSection(v) { uiState.settingsSection = v; draw(store.getState()); }
```

`setSettingsOpen` debe declararse **después** de `stopLearnPoll` (`app.js:101`) o quedará fuera de
alcance: el archivo no usa hoisting de `const`, pero `stopLearnPoll` es una `function` y sí se eleva —
aun así, colocarla junto a las demás funciones de `uiState` mantiene el orden de lectura del archivo.

- [ ] **Step 3: Swap the transport button**

En `Transport`, sustituir:

```js
    ${LAN_URLS.length ? html`<button class="net-btn" title=${S.network}
      onClick=${() => setNetworkOpen(true)}>${S.network}</button>` : null}
```

por:

```js
    <button class="net-btn" title=${S.settings}
      onClick=${() => setSettingsOpen(true)}>${S.settings}</button>
```

El botón deja de estar condicionado a `LAN_URLS`: ahora abre toda la configuración, no solo la red.

- [ ] **Step 4: Delete NetworkModal**

Borrar entera la función `NetworkModal` de `host/data/ui/app.js` (su contenido vive ahora en
`NetworkSection` dentro de `settings.js`) y su uso `<${NetworkModal} />` en `App`.

En el mismo `App`, añadir el diálogo nuevo donde estaba:

```js
    ${uiState.settingsOpen ? html`<${SettingsDialog} st=${st}
      section=${uiState.settingsSection} setSection=${setSettingsSection}
      onClose=${() => setSettingsOpen(false)}
      ports=${uiState.midiPorts || []}
      learningId=${uiState.learningId} onLearn=${startLearn}
      lanUrls=${LAN_URLS} isLocal=${IS_LOCAL}
      netCopied=${uiState.netCopied} netPortMsg=${uiState.netPortMsg}
      onCopyUrl=${copyUrl} onSavePort=${saveNetworkPort} />` : null}
```

- [ ] **Step 5: Trim the bottom panel**

En `BottomPanel`, borrar los seis botones de pestaña (`buses`, `osc`, `http`, `midi`, `feedback`,
`control`) del bloque `.bottom-tabs`, dejando solo `inspector`, `timeline`, `waveform` y `warp`.

En el mismo componente, borrar las seis ramas correspondientes de la cadena ternaria que elige el
cuerpo, dejando `timeline`, `waveform`, `warp` y el `Inspector` final:

```js
      ${tab === "timeline"
        ? html`<${TimelinePanel} st=${st} zoom=${uiState.zoom} setZoom=${setZoom} />`
        : tab === "waveform"
        ? html`<${WaveformPanel} st=${st} stereo=${uiState.layout.waveformStereo}
            onToggleStereo=${toggleWaveformStereo}
            view=${uiState.waveformView} setView=${setWaveformView}
            envMode=${uiState.waveformEnvMode} envLane=${uiState.waveformEnvLane}
            setEnvLane=${setWaveformEnvLane}
            envLive=${uiState.envLive} setEnvLive=${setEnvLive} />`
        : tab === "warp"
        ? html`<${WarpPanel} st=${st} preview=${uiState.warpPreview} setPreview=${setWarpPreview}
            previewState=${uiState.previewState} />`
        : html`<${Inspector} st=${st} store=${store} abSelected=${abSel} />`}
```

- [ ] **Step 6: Register the strings**

En `boot()`, junto a las demás llamadas de cadenas:

```js
  setSettingsStrings(S);
```

- [ ] **Step 7: Trim the now-unused panel imports**

Los seis paneles ya solo los usa `settings.js`, pero **no se puede borrar la línea entera**: cada import
trae además el `setStrings` que `boot()` sigue llamando. Dejar solo el alias en las seis líneas 7-12 de
`host/data/ui/app.js`:

```js
import { setStrings as setBusStrings } from "/buses.js";
import { setStrings as setOscStrings } from "/osc_destinations.js";
import { setStrings as setHttpStrings } from "/http_destinations.js";
import { setStrings as setMidiStrings } from "/midi_destinations.js";
import { setStrings as setFeedbackStrings } from "/feedback.js";
import { setStrings as setTriggerStrings } from "/triggers.js";
```

- [ ] **Step 8: Check nothing references the removed pieces**

Run: `cd host/data/ui && grep -n "NetworkModal\|setNetworkOpen\|networkOpen" app.js`
Expected: sin resultados. Cualquier coincidencia es una referencia colgada.

Run: `cd host/data/ui && grep -n "BusPanel\|OscDestinationsPanel\|HttpDestinationsPanel\|MidiDestinationsPanel\|FeedbackPanel\|TriggersPanel" app.js`
Expected: sin resultados. Si queda alguna, es un uso vivo en el panel inferior que el paso 5 no borró.

- [ ] **Step 9: Commit**

```bash
git add host/data/ui/app.js
git commit -m "feat(ui): global configuration moves from the bottom panel to a dialog"
```

---

### Task 7: Sonda CDP

**Files:**
- Create: `tools/debug/probe_settings.py`

**Interfaces:**
- Consumes: los ayudantes de `tools/debug/probe.py` (`CHROME`, `PORT`, `PROFILE`, `URL`, `cdp`, `ev`, `send`, `wait_port`), verificados en `probe.py:9-51`. No reescribirlos.
- Produces: nada.

- [ ] **Step 1: Write the probe**

`tools/debug/probe_settings.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe: global configuration lives in the dialog, not in the bottom panel.
#   1. The bottom panel offers only cue-contextual tabs.
#   2. The Settings button opens a dialog with both labelled blocks.
#   3. Picking a section swaps the body (Buses -> the bus panel).
#   4. The Application block shows the network section.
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
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.bottom-tabs')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered the bottom tabs"

        # 1. Only cue-contextual tabs remain.
        tabs = ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
                      ".map(b => b.textContent.trim().toLowerCase()).join(',')")
        for gone in ["buses", "osc", "http", "midi", "feedback", "control"]:
            assert gone not in tabs, f"{gone} still in the bottom panel: {tabs}"
        assert "inspector" in tabs, f"inspector missing from the bottom panel: {tabs}"

        # 2. The Settings button opens the dialog with both blocks.
        opened = ev(ws, """
          (() => {
            const b = [...document.querySelectorAll('.transport button')]
              .find(b => b.textContent.trim().toLowerCase() === 'settings');
            if (!b) return false;
            b.click();
            return true;
          })()
        """)
        assert opened is True, "no Settings button in the transport"
        assert ev(ws, "!!document.querySelector('.modal[role=dialog] .set-nav')") is True, \
            "settings dialog did not open"
        blocks = ev(ws, "[...document.querySelectorAll('.set-block-label')]"
                        ".map(e => e.textContent.trim().toLowerCase()).join(',')")
        assert "show" in blocks and "application" in blocks, f"blocks missing: {blocks}"

        # 3. Picking Buses swaps the body.
        ev(ws, """
          [...document.querySelectorAll('.set-nav-item')]
            .find(b => b.textContent.trim().toLowerCase() === 'buses').click(); true
        """)
        assert ev(ws, "!!document.querySelector('.set-body')") is True, "no settings body"
        assert ev(ws, "document.querySelector('.set-body').children.length > 0") is True, \
            "the buses section rendered empty"

        # 4. The network section is reachable under Application.
        ev(ws, """
          [...document.querySelectorAll('.set-nav-item')]
            .find(b => b.textContent.trim().toLowerCase() === 'network').click(); true
        """)
        assert ev(ws, "!!document.querySelector('.set-body .net-hint')") is True, \
            "network section did not render"

        print("PROBE OK")
    finally:
        chrome.terminate()
        server.terminate()


if __name__ == "__main__":
    main()
```

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_settings.py`
Expected: `PROBE OK`.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_settings.py
git commit -m "test(ui): CDP probe for the settings dialog"
```

---

### Task 8: Suite, despliegue y smoke

- [ ] **Step 1: Run the whole UI suite**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: PASS. **135 tests en 19 archivos** (130 de baseline + 5 de `settings_nav`; `layout.test.mjs`
cambia de contenido pero no de número de casos).

- [ ] **Step 2: Archive the files about to be overwritten**

```bash
mkdir -p .archive/deploy-backups/2026-08-01-ui-settings
for f in app.js layout.mjs layout.test.mjs modal.js strings.json styles.css; do
  cp "/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui/$f" \
     ".archive/deploy-backups/2026-08-01-ui-settings/$f"
done
```

- [ ] **Step 3: Deploy**

```bash
for f in app.js layout.mjs layout.test.mjs modal.js settings.js settings_nav.mjs \
         settings_nav.test.mjs strings.json styles.css; do
  cp "host/data/ui/$f" "/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui/$f"
done
```

- [ ] **Step 4: Reload the panel**

El bridge no manda cabeceras de caché: cerrar el dock Spectra en OBS y reabrirlo, o reiniciar OBS.

- [ ] **Step 5: Live smoke**

Con el panel recargado:

1. El panel inferior solo ofrece Inspector, y Timeline / Waveform / Warp cuando la cue lo permite.
2. El botón Settings abre el diálogo, con los bloques Show y Application rotulados.
3. Cada una de las seis secciones de Show pinta su panel y sigue funcionando: crear un bus, crear un
   destino OSC y borrarlo.
4. La sección Network muestra las URLs y el campo de puerto.
5. Escape cierra el diálogo y el foco vuelve al botón Settings (heredado del plan 1).
6. Con el diálogo abierto, Espacio no dispara GO.
7. En Control, pulsar Learn en un binding y **cerrar el diálogo sin capturar nada**: el Learn queda
   desarmado. Comprobable porque al reabrir el diálogo el binding no está en estado de aprendizaje y no
   se reescribe solo al llegar un mensaje.

- [ ] **Step 6: Update state.md and commit**

Entrada en **History** con el resultado, y en **TODO** marcar el plan 2 como hecho dentro del slice de
UX. Commit del `state.md` aparte del código.

---

## Self-Review

**Cobertura de la sección 2 del spec.** Modal con nav lateral: Tasks 3 y 4. Bloques Show y Application
rotulados con el criterio de persistencia: Tasks 1 y 4. Las seis pestañas salen del panel inferior:
Tasks 2 y 6. El puerto de red entra en Application: Task 4 (`NetworkSection`). El bloque Application
nunca desaparece y explica por qué está vacío: Task 4, ramas `network_no_lan` y
`network_port_local_only`. Los paneles se reutilizan sin tocarlos: Task 4, `Body`.

**Consistencia de tipos.** `resolveSettingsSection` y `settingsBlocks` se usan en la Task 4 con la firma
de la Task 1. `SettingsDialog` recibe en la Task 6 exactamente las props que la Task 4 declara. `Modal`
gana `className` en la Task 3 y la Task 4 lo usa.

**Riesgo conocido.** El diálogo desarma los atajos globales mientras está abierto, por la regla del plan
1. Es deliberado y está escrito en el spec: la configuración se edita entre funciones.
