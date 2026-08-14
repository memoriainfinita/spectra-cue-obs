# Fade Curves Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Dibujar la rampa de fade in/out como una envelope sobre la onda y permitir elegir la forma de la curva de `fade_in`/`fade_out` desde el inspector.

**Architecture:** UI pura. El backend (core + engine + cue-types) ya aplica `curve` en los fades por-cue y ya la serializa en el snapshot. Se añade un módulo puro `curves.mjs` (espejo JS de `curve_value` + geometría de envelope, node-testable), se dibuja la envelope en `waveform.js`, y se añade un `Dropdown` de curva por fade en `inspector.js` (más el fix de que commitear la duración no descarte la curva).

**Tech Stack:** Preact + htm (sin build), módulos ES nativos, tests `node:test`, sonda CDP con Chrome headless contra `dev_server.py`.

## Global Constraints

- Sin emojis en código ni archivos generados.
- Comentarios de código sin nombres de producto (QLab, etc.).
- SPDX header `// SPDX-License-Identifier: GPL-3.0` en cada archivo nuevo.
- Nunca `<select>` nativo en el CEF de OBS: usar el `Dropdown` de `dropdown.js` (regla sesión 33).
- Los 4 presets del core: `linear`, `ease_in`, `ease_out`, `s_curve`. `custom` no se crea desde la UI (solo se dibuja si un show ya lo trae).
- Node 24 no descubre por directorio: correr los tests UI por glob `host/data/ui/*.test.mjs`.
- Cero C++: no recompilar el dll. El deploy copia solo archivos de `host/data/ui/`.

## File Structure

- `host/data/ui/curves.mjs` (nuevo) — `curveValue(curve, t)` + `envelopePoints(opts)`, puros.
- `host/data/ui/curves.test.mjs` (nuevo) — tests node de los dos.
- `host/data/ui/waveform.js` (modificar) — `paint()` traza la envelope vía `envelopePoints`.
- `host/data/ui/inspector.js` (modificar) — `Dropdown` de curva por fade + fix de preservar curva.
- `host/data/ui/strings.json` (modificar) — labels de curva.
- `tools/debug/probe_fade_curve.py` (nuevo) — sonda CDP.

---

### Task 1: Módulo puro `curves.mjs`

**Files:**
- Create: `host/data/ui/curves.mjs`
- Test: `host/data/ui/curves.test.mjs`

**Interfaces:**
- Produces:
  - `curveValue(curve, t) -> number` en [0,1]. `curve` = `{shape, points?}` o un string shorthand (`"ease_in"`). Espeja `core/src/curve.cpp:curve_value`.
  - `envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut, fileMs, width, height, samples? }) -> [[x, y], ...]`. Polilínea de la envelope de ganancia a `y = mid − g·mid`, `mid = height/2`, `x = (ms/fileMs)·width`.

- [ ] **Step 1: Write the failing tests**

Create `host/data/ui/curves.test.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { curveValue, envelopePoints } from "./curves.mjs";

test("curveValue: linear is identity", () => {
  assert.equal(curveValue("linear", 0), 0);
  assert.equal(curveValue("linear", 0.5), 0.5);
  assert.equal(curveValue("linear", 1), 1);
});

test("curveValue: presets match core formulas", () => {
  assert.equal(curveValue("ease_in", 0.5), 0.25);              // t*t
  assert.equal(curveValue("ease_out", 0.5), 0.75);             // 1-(1-t)^2
  assert.equal(curveValue("s_curve", 0.5), 0.5);               // t*t*(3-2t)
});

test("curveValue: accepts a {shape} object", () => {
  assert.equal(curveValue({ shape: "ease_in" }, 0.5), 0.25);
});

test("curveValue: clamps t to [0,1]", () => {
  assert.equal(curveValue("linear", -1), 0);
  assert.equal(curveValue("linear", 2), 1);
});

test("curveValue: custom interpolates its points", () => {
  const c = { shape: "custom", points: [[0, 0], [0.5, 0.8], [1, 1]] };
  assert.equal(curveValue(c, 0.25), 0.4);   // halfway from 0 to 0.8
  assert.equal(curveValue(c, 0.5), 0.8);
});

test("curveValue: unknown / missing shape falls back to linear", () => {
  assert.equal(curveValue(undefined, 0.5), 0.5);
  assert.equal(curveValue({ shape: "nope" }, 0.5), 0.5);
});

// Geometry. fileMs=1000, width=1000 -> 1px per ms. height=100 -> mid=50.
const BASE = { inMs: 0, outMs: 1000, fileMs: 1000, width: 1000, height: 100 };

test("envelopePoints: empty when window is non-positive", () => {
  assert.deepEqual(envelopePoints({ ...BASE, outMs: 0, fadeInMs: 0, fadeOutMs: 0 }), []);
});

test("envelopePoints: fade-in rises from mid to top over the fade", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 200, fadeOutMs: 0, curveIn: "linear" });
  const first = pts[0];
  assert.equal(first[0], 0);                       // x at inMs
  assert.equal(first[1], 50);                       // g=0 -> y=mid
  const atEnd = pts.find(p => p[0] === 200);         // inMs+fadeIn
  assert.equal(atEnd[1], 0);                         // g=1 -> y=top
  const last = pts[pts.length - 1];
  assert.equal(last[0], 1000);                       // x at outMs
  assert.equal(last[1], 0);                          // stays at top (no fade-out)
});

test("envelopePoints: fade-out falls from top to mid over the fade", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 0, fadeOutMs: 200, curveOut: "linear" });
  assert.equal(pts[0][1], 0);                        // g=1 at inMs -> top
  const knee = pts.find(p => p[0] === 800);          // outMs-fadeOut
  assert.equal(knee[1], 0);
  const last = pts[pts.length - 1];
  assert.equal(last[0], 1000);
  assert.equal(last[1], 50);                          // g=0 -> mid
});

test("envelopePoints: overlapping fades never reach full gain (peak clipped)", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 700, fadeOutMs: 700,
                               curveIn: "linear", curveOut: "linear" });
  // No fade-in/fade-out overlap window has g=1, so no point reaches the top.
  assert.ok(Math.min(...pts.map(p => p[1])) > 0, "gain < 1 everywhere (y never at top)");
  assert.ok(pts.every((p, i) => i === 0 || p[0] >= pts[i - 1][0]), "x monotonic");
});

test("envelopePoints: clamps fades to the window", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 5000, fadeOutMs: 0, curveIn: "linear" });
  // fadeIn clamped to 1000; top reached at outMs.
  assert.equal(pts[pts.length - 1][0], 1000);
  assert.equal(pts[pts.length - 1][1], 0);
});
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `node --test host/data/ui/curves.test.mjs`
Expected: FAIL — `Cannot find module './curves.mjs'`.

- [ ] **Step 3: Write the implementation**

Create `host/data/ui/curves.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
// Pure fade-curve math: no DOM, no Web Audio, node-testable. Mirror of
// core/src/curve.cpp (curve_value) plus the envelope polyline geometry.

// Maps normalized time t in [0,1] to normalized progress in [0,1]. `curve` is
// the snapshot object {shape, points} or a plain shape string (shorthand).
export function curveValue(curve, t) {
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  const shape = typeof curve === "string" ? curve : (curve && curve.shape) || "linear";
  switch (shape) {
    case "ease_in": return t * t;
    case "ease_out": return 1 - (1 - t) * (1 - t);
    case "s_curve": return t * t * (3 - 2 * t);          // smoothstep
    case "custom": {
      const pts = (curve && curve.points) || [];
      if (pts.length === 0) return t;
      if (t <= pts[0][0]) return pts[0][1];
      for (let i = 1; i < pts.length; i++) {
        if (t <= pts[i][0]) {
          const [t0, v0] = pts[i - 1], [t1, v1] = pts[i];
          if (t1 === t0) return v1;
          return v0 + ((t - t0) / (t1 - t0)) * (v1 - v0);
        }
      }
      return pts[pts.length - 1][1];
    }
    default: return t;                                    // linear + unknown
  }
}

// Envelope polyline over the playing window [inMs, outMs], on the file axis.
// g(ms) = min(fade-in gain, fade-out gain); y = mid - g*mid (upper edge).
export function envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                                 fileMs, width, height, samples = 24 }) {
  const mid = height / 2;
  const win = outMs - inMs;
  if (win <= 0) return [];
  const fi = Math.max(0, Math.min(fadeInMs || 0, win));
  const fo = Math.max(0, Math.min(fadeOutMs || 0, win));
  const xOf = (ms) => (ms / fileMs) * width;
  const gIn = (ms) => {
    if (fi <= 0 || ms >= inMs + fi) return 1;
    return curveValue(curveIn, (ms - inMs) / fi);
  };
  const gOut = (ms) => {
    if (fo <= 0 || ms <= outMs - fo) return 1;
    return 1 - curveValue(curveOut, (ms - (outMs - fo)) / fo);
  };
  const g = (ms) => Math.min(gIn(ms), gOut(ms));
  const times = new Set([inMs, outMs]);
  if (fi > 0) {
    times.add(inMs + fi);
    for (let i = 1; i < samples; i++) times.add(inMs + (fi * i) / samples);
  }
  if (fo > 0) {
    times.add(outMs - fo);
    for (let i = 1; i < samples; i++) times.add((outMs - fo) + (fo * i) / samples);
  }
  return [...times]
    .filter((ms) => ms >= inMs && ms <= outMs)
    .sort((a, b) => a - b)
    .map((ms) => [xOf(ms), mid - g(ms) * mid]);
}
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `node --test host/data/ui/curves.test.mjs`
Expected: PASS — all tests green.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/curves.mjs host/data/ui/curves.test.mjs
git commit -m "feat(ui): curves.mjs (curveValue + envelopePoints, pure)"
```

---

### Task 2: Dropdown de curva en el inspector + fix de preservar curva

**Files:**
- Modify: `host/data/ui/inspector.js:11-12` (helper), `:78-93` (fades en Basics)
- Modify: `host/data/ui/strings.json:20` (labels)

**Interfaces:**
- Consumes: `Dropdown` de `/dropdown.js` (ya importado, `inspector.js:8`). API: `{ id, value, options:[{value,label}], onChange(value) }`.
- Produces: nada para tasks posteriores (UI). La sonda de Task 4 verifica el commit.

Verificación: esta task no tiene test unitario (el inspector no es node-testable; el proyecto lo verifica por sonda CDP). Su gate es la sonda de Task 4. Aquí se hace un smoke rápido por curl al final.

- [ ] **Step 1: Añadir labels a `strings.json`**

En `host/data/ui/strings.json`, tras la línea `"f_fade_out": "Fade out",` (línea 20), añadir:

```json
  "f_fade_in_curve": "Fade in curve",
  "f_fade_out_curve": "Fade out curve",
  "curve_linear": "Linear",
  "curve_ease_in": "Ease in",
  "curve_ease_out": "Ease out",
  "curve_s_curve": "S-curve",
```

- [ ] **Step 2: Añadir el helper de opciones de curva**

En `host/data/ui/inspector.js`, tras `export function setStrings(s) { S = s; }` (línea 12), añadir:

```javascript
// Curve shapes offered for per-cue fades (core presets; custom is not authored
// from the UI). Options read S at call time so labels follow the loaded locale.
const CURVE_SHAPES = ["linear", "ease_in", "ease_out", "s_curve"];
const curveOptions = () =>
  CURVE_SHAPES.map((v) => ({ value: v, label: S["curve_" + v] || v }));
```

- [ ] **Step 3: Reemplazar el bloque de fades en Basics**

En `host/data/ui/inspector.js`, sustituir el bloque de fades (líneas 77-93, desde
`${(!cue.group_mode ...` hasta el `: null}` que cierra el condicional de los dos fades) por:

```javascript
    ${(!cue.group_mode || cue.group_mode === "none") && cue.type !== "control" ? html`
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
```

- [ ] **Step 4: Smoke rápido por curl (dev_server)**

```bash
python host/tools/dev_server.py &
sleep 1
# Instalar un fade con curva en c1 y leer el snapshot de vuelta.
curl -s -X POST http://127.0.0.1:8765/api/cmd -H "Content-Type: application/json" \
  -d '{"cmd":"edit_cue","cue":{"id":"c1","number":"1","name":"Intro music","type":"audio","target":"audio/loop.wav","children":[],"params":{"volume":1.0},"fade_in":{"duration_ms":800,"curve":"ease_in"}}}'
curl -s http://127.0.0.1:8765/api/snapshot | python -c "import sys,json; s=json.load(sys.stdin); c=[x for x in s['show']['lists'][0]['cues'] if x['id']=='c1'][0]; print(c.get('fade_in'))"
kill %1
```

Expected: la última línea imprime `{'duration_ms': 800, 'curve': 'ease_in'}` (el `edit_cue` del dev_server refleja el patch).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/strings.json
git commit -m "feat(ui): curve picker per fade in the inspector (preserve curve on duration edit)"
```

---

### Task 3: Envelope en `waveform.js`

**Files:**
- Modify: `host/data/ui/waveform.js:1-8` (import), `:22-45` (paint), `:132` (onCanvas)

**Interfaces:**
- Consumes: `envelopePoints(...)` de `/curves.mjs` (Task 1).
- Produces: nada para tasks posteriores. La sonda de Task 4 verifica el render.

Verificación: la geometría ya la cubren los tests node de Task 1. La sonda de Task 4 verifica que el canvas dibuja la envelope (por el flag `dataset.hasEnvelope`) sin errores. Sin test unitario propio (canvas no inspeccionable).

- [ ] **Step 1: Importar `envelopePoints` y definir el color**

En `host/data/ui/waveform.js`, tras la línea `import { requestPeaks } from "/waveform_data.js";` (línea 5), añadir:

```javascript
import { envelopePoints } from "/curves.mjs";
```

Y tras `const html = htm.bind(h);` (línea 8), añadir:

```javascript
const ENV_COLOR = "#ff9f7f";   // fade envelope: distinct from wave blue / playhead yellow
```

- [ ] **Step 2: Extender `paint()` para trazar la envelope**

Sustituir la función `paint` completa (líneas 22-45) por:

```javascript
// Draw peaks to the canvas. Axis = the file (0..durationMs). The region outside
// [inMs, outMs] is dimmed. The fade envelope (gain over the playing window) is
// stroked on top, then the playhead. Called from a callback ref on every render.
function paint(canvas, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs, curveIn, curveOut) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const peaks = pk.peaks, n = peaks.length / 2, mid = hgt / 2;
  const pxPerMs = w / pk.duration;
  const inPx = inMs * pxPerMs, outPx = outMs * pxPerMs;
  for (let i = 0; i < n; i++) {
    const x = (i / n) * w;
    const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
    ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";
    ctx.beginPath();
    ctx.moveTo(x, mid - mx * mid);
    ctx.lineTo(x, mid - mn * mid);
    ctx.stroke();
  }
  const env = envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                               fileMs: pk.duration, width: w, height: hgt });
  if (env.length > 1 && (fadeInMs > 0 || fadeOutMs > 0)) {
    ctx.strokeStyle = ENV_COLOR;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(env[0][0], env[0][1]);
    for (let i = 1; i < env.length; i++) ctx.lineTo(env[i][0], env[i][1]);
    ctx.stroke();
    ctx.lineWidth = 1;
    canvas.dataset.hasEnvelope = "1";
  } else {
    canvas.dataset.hasEnvelope = "0";
  }
  if (playheadMs != null) {
    const px = playheadMs * pxPerMs;
    ctx.strokeStyle = "#ffd479";
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, hgt); ctx.stroke();
  }
}
```

- [ ] **Step 3: Pasar los fades y las curvas desde `onCanvas`**

En `host/data/ui/waveform.js`, sustituir la línea del ref (línea 132):

```javascript
  const onCanvas = (node) => { if (node) paint(node, pk, inMs, outMs, playheadMs); };
```

por:

```javascript
  const onCanvas = (node) => {
    if (node) paint(node, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs,
                    cue.fade_in?.curve, cue.fade_out?.curve);
  };
```

(`fadeInMs`/`fadeOutMs` ya se calculan en `WaveformPanel`, líneas 61-62.)

- [ ] **Step 4: Verificar que la suite node sigue verde**

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS (no se añadieron tests aquí; confirma que nada se rompió).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform.js
git commit -m "feat(ui): draw fade envelope over the waveform"
```

---

### Task 4: Sonda CDP + regresión + deploy + smoke

**Files:**
- Create: `tools/debug/probe_fade_curve.py`

**Interfaces:**
- Consumes: `dev_server.py` (arranca el suyo), Chrome headless, endpoints `/api/cmd`, `/api/snapshot`, `/api/lastpost`.

- [ ] **Step 1: Escribir la sonda**

Create `tools/debug/probe_fade_curve.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del picker de curva de fade + envelope:
#   - instalar fade_in/fade_out con curva en c1 via edit_cue (fixture por defecto intacto)
#   - select c1 (audio): el panel inferior arranca en la pestana Inspector
#   - (Inspector) el Dropdown de curva de fade-in muestra la forma actual (Linear)
#   - (Inspector) elegir "Ease out" commitea edit_cue con fade_in.curve == "ease_out"
#   - (Waveform) abrir la pestana -> el canvas dibuja la envelope (hasEnvelope === "1")
#   - sin errores de pagina
# OJO: el panel inferior monta SOLO la pestana activa (Inspector | ... | Waveform son
# mutuamente excluyentes, app.js:579-585). El dropdown vive en Inspector; el canvas en
# Waveform. Por eso se comprueban en fases separadas.
# Arranca su propio dev_server (SNAPSHOT fresco) y Chrome headless.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9341
PROFILE = os.path.join(HERE, "cdp_profile_fade_curve")

# c1 with a fade-in + fade-out carrying an explicit curve, installed via edit_cue
# (the dev_server reflects edits into its SNAPSHOT; the default fixture is untouched).
C1_FADED = {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
            "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
            "next_action": "do_nothing", "armed": True, "group_mode": "none",
            "color": 16746496, "children": [],
            "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0},
            "fade_in": {"duration_ms": 200, "curve": "linear"},
            "fade_out": {"duration_ms": 150, "curve": "linear"}}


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


def post(cmd):
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


def lastpost():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))


def nav_fresh(ws, cue_id):
    # Install the faded c1 + select it server-side, then boot a fresh page so the
    # snapshot already carries the edit and the selection.
    post({"cmd": "edit_cue", "cue": json.loads(json.dumps(C1_FADED))})
    post({"cmd": "select", "cue_id": cue_id})
    send(ws, "Page.reload", {"ignoreCache": True})
    for _ in range(80):
        if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
            break
        time.sleep(0.1)
    ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")


def open_wf(ws):
    ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
           ".find(b => b.textContent.trim() === 'Waveform').click()")
    for _ in range(80):
        if ev(ws, "document.querySelectorAll('.wf-handle').length") == 4:
            break
        time.sleep(0.1)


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

        out = {}
        errs = []

        # Fresh load selects c1; the bottom panel defaults to the Inspector tab,
        # so the fade-curve dropdowns are mounted. Waveform is a SEPARATE tab
        # (only one bottom tab mounted at a time), opened after the inspector checks.
        nav_fresh(ws, "c1")

        # 1 (Inspector): the fade-in curve dropdown button shows the current shape
        # (Linear). The Dropdown's `id` prop is internal (not a DOM id), so target
        # it by its wrapping label text.
        out["fincurve_label"] = ev(
            ws, "(() => { const l = [...document.querySelectorAll('label')]"
                ".find(x => x.textContent.includes('Fade in curve'));"
                " return l ? l.querySelector('.dd-label').textContent.trim() : null; })()")

        # 2 (Inspector): choosing "Ease out" commits edit_cue with fade_in.curve.
        ev(ws, "(() => { const l = [...document.querySelectorAll('label')]"
               ".find(x => x.textContent.includes('Fade in curve'));"
               " l.querySelector('.dd-btn').click(); })()")
        time.sleep(0.1)
        ev(ws, "[...document.querySelectorAll('.dd-item')]"
               ".find(b => b.textContent.trim() === 'Ease out').click()")
        time.sleep(0.2)
        lp = lastpost()
        out["curve_lastpost"] = lp.get("cmd")
        out["curve_value"] = (lp.get("cue") or {}).get("fade_in", {}).get("curve")

        # 3 (Waveform): open the tab; the canvas draws the fade envelope.
        open_wf(ws)
        out["has_envelope"] = ev(ws, "document.querySelector('.wf-canvas').dataset.hasEnvelope")

        errs += ev(ws, "window.__errs") or []
        out["errors"] = errs
        out["PASS"] = (
            out["has_envelope"] == "1"
            and out["fincurve_label"] == "Linear"
            and out["curve_lastpost"] == "edit_cue"
            and out["curve_value"] == "ease_out"
            and not errs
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

- [ ] **Step 2: Correr la sonda nueva**

Run: `python tools/debug/probe_fade_curve.py`
Expected: JSON con `"PASS": true`.

- [ ] **Step 3: Regresión — la sonda del editor de onda sigue verde**

Run: `python tools/debug/probe_waveform.py`
Expected: JSON con `"PASS": true` (el fixture por defecto no se tocó; esta sonda resetea c1 ella misma).

- [ ] **Step 4: Suite node completa**

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS (incluye los tests de `curves.test.mjs`).

- [ ] **Step 5: Deploy al plugin instalado + relanzar OBS**

Cerrar OBS. Copiar los 4 archivos UI cambiados a `data/ui` del plugin instalado
(`%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`; sin recompilar dll):

```bash
DEST="/c/ProgramData/obs-studio/plugins/spectra-obs/data/ui"
cp host/data/ui/curves.mjs   "$DEST/"
cp host/data/ui/waveform.js  "$DEST/"
cp host/data/ui/inspector.js "$DEST/"
cp host/data/ui/strings.json "$DEST/"
```

Relanzar OBS (Steam). `curves.mjs` se sirve solo (estático por path, sin allowlist —
`bridge_routes.cpp:resolve_static`).

- [ ] **Step 6: Smoke del usuario**

Pedir al usuario: seleccionar una cue de audio/vídeo con fade in/out, abrir la pestaña
Waveform, comprobar que la envelope se dibuja con la forma de la curva; cambiar la curva en
el inspector (Fade in curve / Fade out curve) y ver que la envelope cambia de forma.

- [ ] **Step 7: Commit**

```bash
git add tools/debug/probe_fade_curve.py
git commit -m "test(ui): CDP probe for fade curve picker + envelope"
```

---

## Notas de deploy

- Archivos UI a copiar: `curves.mjs` (nuevo), `waveform.js`, `inspector.js`, `strings.json`.
- No recompilar el dll (cero C++).
- `curves.test.mjs` no se despliega (archivo de test).
