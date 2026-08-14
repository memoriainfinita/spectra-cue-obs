# Waveform Zoom + Scroll Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Añadir zoom (rueda + botones +/−) y scroll (barra + shift-rueda) al panel de onda, con recomputo de peaks nítido por ventana visible, estado de vista efímero que se resetea al cambiar de cue.

**Architecture:** Se introduce una ventana visible `[startMs, endMs] ⊆ [0, fileMs]` guardada en `uiState.waveformView` (efímera, patrón del timeline zoom). El render recomputa peaks del rango visible desde las muestras crudas retenidas en la caché del decode, memoizado por ventana. Toda la lógica de zoom/ventana es pura y node-testeable.

**Tech Stack:** Preact + htm (sin hooks, idiom `draw()`/props del panel), Web Audio para decode, módulos `.mjs` puros con tests `node:test`, sondas CDP con Chrome headless contra `dev_server.py`.

## Global Constraints

- UI-only: solo `host/data/ui/**` + `host/tools/dev_server.py` + `tools/debug/*.py`. **Cero C++**, sin recompilar el dll (los archivos UI se sirven estáticos por path).
- Sin librerías nuevas. Sin dependencias externas.
- Sin nombres de producto (QLab, etc.) en comentarios de código.
- Sin emojis en ningún archivo generado.
- `MIN_WIN_MS = 10` (zoom-in máximo), `ZOOM_FACTOR = 1.5` (por notch/pulsación), `BUCKETS = 2000` (peaks del archivo completo, ya existente).
- Los commits (`edit_cue`/`seek_cue`) siguen en ms absolutos del archivo: el contrato con el backend no cambia.
- Node test runner: `node --test host/data/ui/*.test.mjs` (glob explícito; `node --test <dir>` no descubre en Node 24, lección s55).
- Las sondas CDP arrancan su propio `dev_server` (fixture estéreo 500 ms). Correr en **aislamiento**: encadenar dos sondas con `&&` provoca contención del puerto 8765 (lección s57).

---

### Task 1: Lógica pura de ventana y peaks por rango (`waveform_peaks.mjs`)

**Files:**
- Modify: `host/data/ui/waveform_peaks.mjs`
- Test: `host/data/ui/waveform_peaks.test.mjs`

**Interfaces:**
- Consumes: nada nuevo.
- Produces:
  - `computePeaksRange(mono, startSample, endSample, buckets) -> Float32Array` (length `buckets*2`, pares [min,max] sobre `[startSample, endSample)`, clamps de índices, ceros si rango vacío o `buckets<=0`).
  - `zoomWindow({startMs, endMs}, fileMs, factor, anchorMs) -> {startMs, endMs}` (sin clamp; span nuevo = span/factor, `anchorMs` fijo).
  - `clampWindow({startMs, endMs}, fileMs, minWinMs) -> {startMs, endMs}` (garantiza `0 <= startMs < endMs <= fileMs`, `minWinMs <= span <= fileMs`, anclando al borde al desbordar).

- [ ] **Step 1: Escribir los tests que fallan**

Añadir al final de `host/data/ui/waveform_peaks.test.mjs`:

```javascript
import { computePeaksRange, zoomWindow, clampWindow } from "./waveform_peaks.mjs";

test("computePeaksRange: sub-range min/max per bucket", () => {
  const mono = Float32Array.from([0, 1, -1, 0.5, -0.5, 0.25]);
  // range [2,6) = [-1, 0.5, -0.5, 0.25], 2 buckets -> 2 samples each
  const pk = computePeaksRange(mono, 2, 6, 2);
  assert.deepEqual(Array.from(pk), [-1, 0.5, -0.5, 0.25]);
});

test("computePeaksRange: full range equals computePeaks", () => {
  const mono = Float32Array.from([0, 1, -1, 0.5, -0.5, 0.25]);
  const a = computePeaksRange(mono, 0, mono.length, 3);
  const b = computePeaks(mono, 3);
  assert.deepEqual(Array.from(a), Array.from(b));
});

test("computePeaksRange: clamps out-of-bounds indices", () => {
  const mono = Float32Array.from([0.5, -0.5]);
  const pk = computePeaksRange(mono, -10, 999, 1);
  assert.deepEqual(Array.from(pk), [-0.5, 0.5]);
});

test("computePeaksRange: empty range -> zero pairs", () => {
  const mono = Float32Array.from([0.5, -0.5]);
  assert.deepEqual(Array.from(computePeaksRange(mono, 1, 1, 2)), [0, 0, 0, 0]);
  assert.deepEqual(Array.from(computePeaksRange(mono, 0, 2, 0)), []);
});

test("zoomWindow: zoom in keeps anchor fixed", () => {
  const v = zoomWindow({ startMs: 0, endMs: 1000 }, 1000, 2, 500);
  assert.deepEqual(v, { startMs: 250, endMs: 750 });   // span 1000 -> 500, centered on 500
});

test("zoomWindow: zoom out widens (unclamped)", () => {
  const v = zoomWindow({ startMs: 250, endMs: 750 }, 1000, 0.5, 500);
  assert.deepEqual(v, { startMs: 0, endMs: 1000 });
});

test("zoomWindow: anchor off-center recolocates start", () => {
  const v = zoomWindow({ startMs: 0, endMs: 1000 }, 1000, 2, 0);
  assert.deepEqual(v, { startMs: 0, endMs: 500 });      // anchor at 0 stays at left edge
});

test("clampWindow: span floored to minWinMs", () => {
  const v = clampWindow({ startMs: 500, endMs: 502 }, 1000, 10);
  assert.equal(v.endMs - v.startMs, 10);
});

test("clampWindow: span capped to fileMs", () => {
  const v = clampWindow({ startMs: -200, endMs: 1400 }, 1000, 10);
  assert.deepEqual(v, { startMs: 0, endMs: 1000 });
});

test("clampWindow: anchors to right edge when overflowing", () => {
  const v = clampWindow({ startMs: 800, endMs: 1200 }, 1000, 10);
  assert.deepEqual(v, { startMs: 600, endMs: 1000 });   // span 400 preserved, pinned to end
});

test("clampWindow: anchors to left edge when underflowing", () => {
  const v = clampWindow({ startMs: -100, endMs: 300 }, 1000, 10);
  assert.deepEqual(v, { startMs: 0, endMs: 400 });
});
```

- [ ] **Step 2: Correr los tests para verificar que fallan**

Run: `node --test host/data/ui/waveform_peaks.test.mjs`
Expected: FAIL — `computePeaksRange is not a function` (y las otras dos).

- [ ] **Step 3: Implementar las tres funciones**

Añadir al final de `host/data/ui/waveform_peaks.mjs`:

```javascript
// Downsample mono samples over [startSample, endSample) to `buckets` [min,max]
// pairs. Indices are clamped to [0, mono.length]. Empty range or buckets<=0 ->
// zeros. computePeaks(mono, b) === computePeaksRange(mono, 0, mono.length, b).
export function computePeaksRange(mono, startSample, endSample, buckets) {
  const out = new Float32Array(buckets * 2);
  if (buckets <= 0) return out;
  const s0 = Math.max(0, Math.min(mono.length, Math.floor(startSample)));
  const s1 = Math.max(0, Math.min(mono.length, Math.floor(endSample)));
  const span = s1 - s0;
  if (span <= 0) return out;
  const per = span / buckets;
  for (let b = 0; b < buckets; b++) {
    const start = s0 + Math.floor(b * per);
    const end = Math.min(s1, s0 + Math.floor((b + 1) * per));
    let mn = 0, mx = 0, seen = false;
    for (let i = start; i < end; i++) {
      const v = mono[i];
      if (!seen) { mn = mx = v; seen = true; }
      else { if (v < mn) mn = v; if (v > mx) mx = v; }
    }
    out[b * 2] = mn; out[b * 2 + 1] = mx;
  }
  return out;
}

// New visible window after applying `factor` (>1 zoom in, <1 zoom out) while
// keeping `anchorMs` at the same relative x. Not clamped: callers compose
// clampWindow(zoomWindow(...)).
export function zoomWindow({ startMs, endMs }, fileMs, factor, anchorMs) {
  const span = endMs - startMs;
  const newSpan = span / factor;
  const rel = span > 0 ? (anchorMs - startMs) / span : 0;
  const s = anchorMs - rel * newSpan;
  return { startMs: s, endMs: s + newSpan };
}

// Force 0 <= startMs < endMs <= fileMs with minWinMs <= span <= fileMs. On
// overflow the window is anchored to the nearest edge, preserving the span.
export function clampWindow({ startMs, endMs }, fileMs, minWinMs) {
  let span = endMs - startMs;
  if (span > fileMs) span = fileMs;
  if (span < minWinMs) span = Math.min(minWinMs, fileMs);
  let s = startMs;
  if (s < 0) s = 0;
  if (s + span > fileMs) s = fileMs - span;
  if (s < 0) s = 0;
  return { startMs: s, endMs: s + span };
}
```

- [ ] **Step 4: Correr los tests para verificar que pasan**

Run: `node --test host/data/ui/waveform_peaks.test.mjs`
Expected: PASS (todos).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform_peaks.mjs host/data/ui/waveform_peaks.test.mjs
git commit -m "feat(ui): pure window math for waveform zoom (computePeaksRange/zoomWindow/clampWindow)"
```

---

### Task 2: `envelopePoints` parametrizado por ventana (`curves.mjs`)

**Files:**
- Modify: `host/data/ui/curves.mjs:34-63`
- Test: `host/data/ui/curves.test.mjs`

**Interfaces:**
- Consumes: nada nuevo.
- Produces: `envelopePoints({ ..., fileMs, width, height, viewStartMs = 0, viewSpanMs = fileMs, samples = 24 })` — dos params opcionales nuevos; `xOf(ms) = ((ms - viewStartMs)/viewSpanMs)*width`. Con defaults, comportamiento idéntico al actual.

- [ ] **Step 1: Escribir el test que falla**

Añadir a `host/data/ui/curves.test.mjs`:

```javascript
test("envelopePoints: window params rescale x", () => {
  const args = { inMs: 0, outMs: 1000, fadeInMs: 200, fadeOutMs: 0,
                 curveIn: "linear", curveOut: "linear",
                 fileMs: 1000, width: 100, height: 50 };
  const full = envelopePoints(args);
  // Same window as the file -> identical to defaults.
  const same = envelopePoints({ ...args, viewStartMs: 0, viewSpanMs: 1000 });
  assert.deepEqual(same, full);
  // Zoomed to [0,500]: x of a given ms doubles (span halved).
  const zoomed = envelopePoints({ ...args, viewStartMs: 0, viewSpanMs: 500 });
  const mid = full.find(([x]) => x > 0);
  const midZ = zoomed.find(([, y], i) => zoomed[i][1] === mid[1]);
  assert.ok(midZ[0] > mid[0]);
});
```

(Verificar en `curves.test.mjs` que `envelopePoints` ya está importado; lo está desde el trabajo de s56.)

- [ ] **Step 2: Correr el test para verificar que falla**

Run: `node --test host/data/ui/curves.test.mjs`
Expected: FAIL — el punto zoomeado tiene la misma x que el full (params ignorados).

- [ ] **Step 3: Implementar los params**

En `host/data/ui/curves.mjs`, cambiar la firma (línea 34-35) y `xOf` (línea 40):

```javascript
export function envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                                 fileMs, width, height, viewStartMs = 0,
                                 viewSpanMs = fileMs, samples = 24 }) {
```

```javascript
  const xOf = (ms) => ((ms - viewStartMs) / viewSpanMs) * width;
```

(El resto de la función no cambia.)

- [ ] **Step 4: Correr los tests para verificar que pasan**

Run: `node --test host/data/ui/curves.test.mjs`
Expected: PASS (nuevo test + todos los de s56 sin regresión).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/curves.mjs host/data/ui/curves.test.mjs
git commit -m "feat(ui): envelopePoints viewStartMs/viewSpanMs (backward-compatible)"
```

---

### Task 3: Render parametrizado por ventana, fijado a full (`waveform_data.js` + `waveform.js`)

Pure refactor: se retienen las muestras y el pintado/interacción pasan a mapear contra una ventana, pero la ventana se fija a `[0, fileMs]` (aún sin controles). Comportamiento idéntico al actual → validado por las sondas existentes.

**Files:**
- Modify: `host/data/ui/waveform_data.js:20-42`
- Modify: `host/data/ui/waveform.js` (import, `paint`, `WaveformPanel`)
- Test (regresión): `tools/debug/probe_waveform.py`, `tools/debug/probe_fade_curve.py`, `tools/debug/probe_stereo_waveform.py`

**Interfaces:**
- Consumes: `computePeaksRange` (Task 1), `envelopePoints` con view params (Task 2), `mixdown` (ya existe).
- Produces:
  - Entrada de caché de `requestPeaks`: `{ status, peaks, channelPeaks, channels, rawChannels, mono, sampleRate, duration }`.
  - `canvas.dataset.viewStart` / `canvas.dataset.viewEnd` (ms redondeados) escritos por `paint`.

- [ ] **Step 1: Retener muestras crudas + mono en el decode**

En `host/data/ui/waveform_data.js`, la entrada `loading` (línea 20) y el `cache.set` de éxito (línea 38-39) y el `catch` (línea 41):

```javascript
    const entry = { status: "loading", peaks: null, channelPeaks: null, channels: 0,
                    rawChannels: null, mono: null, sampleRate: 0, duration: 0 };
```

```javascript
    const mono = mixdown(channels);
    const peaks = computePeaks(mono, BUCKETS);
    const channelPeaks = channels.map((ch) => computePeaks(ch, BUCKETS));
    cache.set(key, { status: "ready", peaks, channelPeaks, channels: channels.length,
                     rawChannels: channels, mono, sampleRate: audioCtx.sampleRate,
                     duration: audio.duration * 1000 });
```

```javascript
    cache.set(key, { status: "error", peaks: null, channelPeaks: null, channels: 0,
                     rawChannels: null, mono: null, sampleRate: 0, duration: 0 });
```

(Usar `audioCtx.sampleRate`; `audio.sampleRate` también vale, ambos coinciden con el buffer decodificado.)

- [ ] **Step 2: Reescribir `paint` para mapear contra una ventana + memo + dataset**

En `host/data/ui/waveform.js`, añadir el import y el memo a nivel de módulo (tras los imports existentes):

```javascript
import { channelBands, computePeaksRange } from "/waveform_peaks.mjs";

// Memoize the per-window downsample so playback (which re-renders the playhead
// many times a second) does not recompute the peaks every frame.
let peaksMemo = { key: "", lanes: null };
function windowLanes(pk, target, startMs, endMs, w, split) {
  const s0 = Math.round((startMs / 1000) * pk.sampleRate);
  const s1 = Math.round((endMs / 1000) * pk.sampleRate);
  const useSplit = split && pk.channels >= 2 && pk.rawChannels;
  const key = (target || "") + "|" + s0 + "|" + s1 + "|" + w + "|" + (useSplit ? "s" : "m") + "|" + pk.channels;
  if (peaksMemo.key === key && peaksMemo.lanes) return { lanes: peaksMemo.lanes, useSplit };
  const lanes = useSplit
    ? pk.rawChannels.map((ch) => computePeaksRange(ch, s0, s1, w))
    : [computePeaksRange(pk.mono, s0, s1, w)];
  peaksMemo = { key, lanes };
  return { lanes, useSplit };
}
```

Reemplazar la firma y el cuerpo de `paint` (líneas 28-77) para recibir `target`, `startMs`, `endMs` y mapear ms→px contra la ventana:

```javascript
function paint(canvas, pk, target, startMs, endMs, inMs, outMs, playheadMs,
               fadeInMs, fadeOutMs, curveIn, curveOut, split) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const spanMs = endMs - startMs;
  const msToPx = (ms) => ((ms - startMs) / spanMs) * w;
  const inPx = msToPx(inMs), outPx = msToPx(outMs);
  const { lanes, useSplit } = windowLanes(pk, target, startMs, endMs, w, split);
  const bands = channelBands(hgt, lanes.length);
  for (let li = 0; li < lanes.length; li++) {
    const peaks = lanes[li], n = peaks.length / 2;
    const mid = bands[li].mid, half = bands[li].half;
    for (let i = 0; i < n; i++) {
      const x = (i / n) * w;
      const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
      ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";
      ctx.beginPath();
      ctx.moveTo(x, mid - mx * half);
      ctx.lineTo(x, mid - mn * half);
      ctx.stroke();
    }
    if (useSplit && li < lanes.length - 1) {
      ctx.strokeStyle = "#2a323e";
      ctx.beginPath(); ctx.moveTo(0, mid + half); ctx.lineTo(w, mid + half); ctx.stroke();
    }
  }
  const env = envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                               fileMs: pk.duration, width: w, height: hgt,
                               viewStartMs: startMs, viewSpanMs: spanMs });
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
    const px = msToPx(playheadMs);
    ctx.strokeStyle = "#ffd479";
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, hgt); ctx.stroke();
  }
  canvas.dataset.view = useSplit ? "split" : "mono";
  canvas.dataset.channels = String(pk.channels);
  canvas.dataset.viewStart = String(Math.round(startMs));
  canvas.dataset.viewEnd = String(Math.round(endMs));
}
```

- [ ] **Step 3: Fijar la vista a full en `WaveformPanel` y remapear handles/seek/drag**

En `host/data/ui/waveform.js`, dentro de `WaveformPanel`, tras calcular `fileMs`/`inMs`/`outMs` (líneas 88-96), definir la ventana (fija a full en esta task) y usarla en el mapeo:

```javascript
  const view = { cueId: cue.id, startMs: 0, endMs: fileMs };   // Task 4 makes this dynamic
  const spanMs = view.endMs - view.startMs;
  const pct = (ms) => ((ms - view.startMs) / spanMs) * 100 + "%";
```

(Sustituye el `const pct = (ms) => (ms / fileMs) * 100 + "%";` de la línea 98.)

En el drag helper (línea 106): `const msPerPx = fileMs / wPx;` pasa a `const msPerPx = spanMs / wPx;`.

En `onSeek` (línea 156): `ms = (x / rect.width) * fileMs;` pasa a `ms = view.startMs + (x / rect.width) * spanMs;`.

En `onCanvas` (línea 169-172): pasar `cue.target`, `view.startMs`, `view.endMs`:

```javascript
  const onCanvas = (node) => {
    if (node) paint(node, pk, cue.target, view.startMs, view.endMs, inMs, outMs, playheadMs,
                    fadeInMs, fadeOutMs, cue.fade_in?.curve, cue.fade_out?.curve, stereo);
  };
```

- [ ] **Step 4: Añadir `overflow:hidden` a `.wf-lane`**

En `host/data/ui/styles.css:306`:

```css
.wf-lane { position: relative; flex: 1; overflow: hidden; }
```

- [ ] **Step 5: Correr las sondas de regresión (en aislamiento) para verificar que nada cambia**

Run (una a una, no encadenadas):
```
python tools/debug/probe_waveform.py
python tools/debug/probe_fade_curve.py
python tools/debug/probe_stereo_waveform.py
```
Expected: cada una imprime `"PASS": true`. La vista full = comportamiento idéntico. (Requiere que no haya otro `dev_server` en 8765; cada sonda arranca el suyo.)

- [ ] **Step 6: Correr los tests node (sin regresión)**

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS (todos).

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/waveform_data.js host/data/ui/waveform.js host/data/ui/styles.css
git commit -m "refactor(ui): window-parametrized waveform render (pinned to full view)"
```

---

### Task 4: Estado de vista efímero + controles de zoom/scroll (`app.js` + `waveform.js` + `styles.css` + `strings.json`)

**Files:**
- Modify: `host/data/ui/app.js:23-25` (uiState init), `app.js:651-661` (reset en `draw`), añadir `setWaveformView`, `app.js:585-586` (props)
- Modify: `host/data/ui/waveform.js` (`WaveformPanel`: props `view`/`setView`, derivación, `onWheel`, botones, barra)
- Modify: `host/data/ui/styles.css` (barra + botones zoom)
- Modify: `host/data/ui/strings.json` (`wf_zoom_in`, `wf_zoom_out`)
- Test: `tools/debug/probe_waveform_zoom.py` (nueva)

**Interfaces:**
- Consumes: `zoomWindow`, `clampWindow` (Task 1); `uiState.waveformView` / `setWaveformView` (esta task).
- Produces: `WaveformPanel({ st, stereo, onToggleStereo, view, setView })`. La barra expone `.wf-scroll` (track) + `.wf-scroll-thumb`; los botones `.wf-zoom-in` / `.wf-zoom-out`.

- [ ] **Step 1: Escribir la sonda que falla**

Crear `tools/debug/probe_waveform_zoom.py` (calcado de `probe_stereo_waveform.py`; puerto CDP y perfil propios). Cuerpo de aserciones dentro de `main()` tras `open_wf(ws)` (reusar `boot`/`open_wf`/`ev`/`post` idénticos a la sonda estéreo, con `boot(ws, False)`):

```python
        def view():
            # Defensive: the canvas re-mounts briefly on selection change; return
            # (None, None) rather than crashing on int(None).
            if not ev(ws, "!!document.querySelector('.wf-canvas')"):
                return (None, None)
            return (int(ev(ws, "document.querySelector('.wf-canvas').dataset.viewStart")),
                    int(ev(ws, "document.querySelector('.wf-canvas').dataset.viewEnd")))

        # NOTE: the dev_server fixture WAV is 500 ms, so fileMs == ~500 here even
        # though SNAPSHOT.durations["c1"] == 83500 (outMs clamps to the file axis).
        out = {}
        s0, e0 = view()                       # full view [0, ~500]
        out["full"] = [s0, e0]

        # Wheel zoom-in over the lane center -> span shrinks.
        ev(ws, "(() => { const l = document.querySelector('.wf-lane');"
               " const r = l.getBoundingClientRect();"
               " l.dispatchEvent(new WheelEvent('wheel', {deltaY:-100,"
               " clientX:r.left+r.width/2, clientY:r.top+r.height/2, bubbles:true, cancelable:true})); })()")
        for _ in range(40):
            if (view()[1] - view()[0]) < (e0 - s0):
                break
            time.sleep(0.05)
        s1, e1 = view()
        out["after_wheel"] = [s1, e1]

        # Zoom-in button shrinks further, centered.
        ev(ws, "document.querySelector('.wf-zoom-in').click()")
        time.sleep(0.2)
        s2, e2 = view()
        out["after_plus"] = [s2, e2]

        # Drag the scroll thumb right -> startMs increases, span unchanged.
        span2 = e2 - s2
        ev(ws, "(() => { const t = document.querySelector('.wf-scroll-thumb');"
               " const r = t.getBoundingClientRect();"
               " const cx = r.left + r.width/2, cy = r.top + r.height/2;"
               " t.dispatchEvent(new PointerEvent('pointerdown', {clientX:cx, clientY:cy, bubbles:true, button:0}));"
               " window.dispatchEvent(new PointerEvent('pointermove', {clientX:cx+120, clientY:cy, bubbles:true}));"
               " window.dispatchEvent(new PointerEvent('pointerup', {clientX:cx+120, clientY:cy, bubbles:true})); })()")
        time.sleep(0.2)
        s3, e3 = view()
        out["after_scroll"] = [s3, e3]

        # Seek while zoomed -> seek_cue position lands inside the CURRENT window
        # (s3,e3, after the scroll), not the pre-scroll window.
        ev(ws, "(() => { const l = document.querySelector('.wf-lane');"
               " const r = l.getBoundingClientRect();"
               " const cx = r.left + r.width*0.5, cy = r.top + r.height/2;"
               " l.dispatchEvent(new PointerEvent('pointerdown', {clientX:cx, clientY:cy, bubbles:true, button:0}));"
               " window.dispatchEvent(new PointerEvent('pointerup', {clientX:cx, clientY:cy, bubbles:true})); })()")
        time.sleep(0.2)
        last = json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))
        out["seek"] = last
        seek_ms = last.get("position_ms", -1) if last.get("cmd") == "seek_cue" else -1

        # Reset: select a different cue then back -> full view again.
        post({"cmd": "select", "cue_id": "c2"})
        time.sleep(0.2)
        post({"cmd": "select", "cue_id": "c1"})
        for _ in range(40):
            if view() == (s0, e0):
                break
            time.sleep(0.05)
        s4, e4 = view()
        out["after_reset"] = [s4, e4]

        errs = ev(ws, "window.__errs") or []
        out["errors"] = errs
        out["PASS"] = (
            (e1 - s1) < (e0 - s0)                      # wheel zoomed in
            and (e2 - s2) < (e1 - s1)                  # + button zoomed further
            and s3 > s2 and abs((e3 - s3) - span2) <= 2  # scroll moved, span kept
            and s3 <= seek_ms <= e3 and last.get("cmd") == "seek_cue"  # seek inside current window
            and (s4, e4) == (s0, e0)                   # reset to full
            and not errs
        )
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
```

(Ajustar el header/boot/helpers copiándolos de `probe_stereo_waveform.py`; cambiar `PORT` a `9342` y `PROFILE` a `cdp_profile_zoom`. `boot` con `stereo=False`. `open_wf` sirve tal cual. Confirmar que el fixture del dev_server tiene una cue `c2` seleccionable para el reset; si no, ver Step 2.)

- [ ] **Step 2: (Verificado) cue `c2` para el reset**

Confirmado en `host/tools/dev_server.py:61`: existe `c2` (tipo `video`, id `"c2"`). Sirve para
el cambio de selección del reset: al ser video sigue siendo waveform-able, así el canvas no
desaparece durante la transición (evita `int(None)` en `view()`). **No** usar un grupo (p.ej.
`g1`) para el reset: un grupo no es waveform-able y el canvas se desmonta. El media servido por
`/api/media` es el mismo fixture para cualquier id, así que `c2` decodifica sin error.

- [ ] **Step 3: Correr la sonda para verificar que falla**

Run: `python tools/debug/probe_waveform_zoom.py`
Expected: FAIL — `.wf-zoom-in`/`.wf-scroll-thumb` no existen y `dataset.viewStart` no cambia (aún no hay controles ni vista dinámica).

- [ ] **Step 4: Cablear la vista efímera en `app.js`**

En `uiState` (línea 23-25) añadir `waveformView: null, wfSelId: null`:

```javascript
const uiState = { renumberOpen: false, bottomTab: "inspector", zoom: 100, editing: null,
                  layout: { ...LAYOUT_DEFAULTS }, drag: null, abEdit: false, abPage: 0,
                  sidebarTab: "lists", editingListId: null, editingSetId: null,
                  waveformView: null, wfSelId: null };
```

Añadir el setter (junto a `setZoom`, línea 33):

```javascript
function setWaveformView(v) { uiState.waveformView = v; draw(store.getState()); }
```

Reset por cambio de selección al principio de `draw` (línea 651, justo tras `function draw(st) {`):

```javascript
function draw(st) {
  const wfSel = st.playheads ? st.playheads[st.activeListId] : null;
  if (wfSel !== uiState.wfSelId) { uiState.wfSelId = wfSel; uiState.waveformView = null; }
  const root = document.getElementById("root");
```

Pasar las props a `WaveformPanel` (línea 585-586):

```javascript
        ? html`<${WaveformPanel} st=${st} stereo=${uiState.layout.waveformStereo}
            onToggleStereo=${toggleWaveformStereo}
            view=${uiState.waveformView} setView=${setWaveformView} />`
```

- [ ] **Step 5: Vista dinámica + controles en `WaveformPanel`**

En `host/data/ui/waveform.js`, añadir las constantes a nivel de módulo (junto a `ENV_COLOR`):

```javascript
import { zoomWindow, clampWindow } from "/waveform_peaks.mjs";
const MIN_WIN_MS = 10;
const ZOOM_FACTOR = 1.5;
```

(Combinar con el import de Task 3 en una sola línea: `import { channelBands, computePeaksRange, zoomWindow, clampWindow } from "/waveform_peaks.mjs";`.)

Cambiar la firma y la ventana derivada (sustituye el `const view = { ... full }` fijo de Task 3):

```javascript
export function WaveformPanel({ st, stereo, onToggleStereo, view, setView }) {
```

```javascript
  const full = { cueId: cue.id, startMs: 0, endMs: fileMs };
  const v = (view && view.cueId === cue.id) ? view : full;
  const spanMs = v.endMs - v.startMs;
  const pct = (ms) => ((ms - v.startMs) / spanMs) * 100 + "%";
```

(Y usar `v` en vez de `view` en el drag `msPerPx = spanMs / wPx`, en `onSeek` `v.startMs + ...`, y en `onCanvas` `v.startMs`/`v.endMs`.)

Añadir los manejadores (antes del `return`):

```javascript
  const applyView = (win) =>
    setView({ cueId: cue.id, ...clampWindow(win, fileMs, MIN_WIN_MS) });
  const zoomBy = (factor, anchorMs) => applyView(zoomWindow(v, fileMs, factor, anchorMs));

  const onWheel = (e) => {
    e.preventDefault();
    const rect = e.currentTarget.getBoundingClientRect();
    if (e.shiftKey) {
      const dMs = (e.deltaY / rect.width) * spanMs;
      applyView({ startMs: v.startMs + dMs, endMs: v.endMs + dMs });
    } else {
      const anchorMs = v.startMs + ((e.clientX - rect.left) / rect.width) * spanMs;
      zoomBy(e.deltaY < 0 ? ZOOM_FACTOR : 1 / ZOOM_FACTOR, anchorMs);
    }
  };

  // Scroll thumb: drag maps px on the track to ms on the file axis, span kept.
  const onThumb = (e) => {
    e.preventDefault(); e.stopPropagation();
    const track = e.currentTarget.parentElement;         // .wf-scroll
    const wPx = track.getBoundingClientRect().width;
    const msPerPx = fileMs / wPx;
    const startX = e.clientX, s0 = v.startMs;
    const move = (ev) => {
      const dMs = (ev.clientX - startX) * msPerPx;
      applyView({ startMs: s0 + dMs, endMs: s0 + dMs + spanMs });
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const atFull = spanMs >= fileMs;
  const atMin = spanMs <= MIN_WIN_MS;
```

Cambiar la cabecera y la `.wf-lane`, y añadir la barra bajo la lane. Sustituir el `return` (líneas 173-187):

```javascript
  return html`<div class="wf">
    <div class="wf-head">
      <span class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</span>
      <span class="wf-zoom">
        <button class="wf-zoom-out" disabled=${atFull} onClick=${() => zoomBy(1 / ZOOM_FACTOR, (v.startMs + v.endMs) / 2)}>${S.wf_zoom_out}</button>
        <button class="wf-zoom-in" disabled=${atMin} onClick=${() => zoomBy(ZOOM_FACTOR, (v.startMs + v.endMs) / 2)}>${S.wf_zoom_in}</button>
        <button class=${"wf-toggle " + (stereo ? "on" : "off")}
          disabled=${pk.channels < 2}
          onClick=${onToggleStereo}>${stereo ? S.wf_channels : S.wf_mono}</button>
      </span>
    </div>
    <div class="wf-lane" onPointerDown=${onSeek} onWheel=${onWheel}>
      <canvas class="wf-canvas" ref=${onCanvas}></canvas>
      <span class="wf-handle wf-in" style=${`left:${pct(inMs)}`} onPointerDown=${onIn}></span>
      <span class="wf-handle wf-out" style=${`left:${pct(outMs)}`} onPointerDown=${onOut}></span>
      <span class="wf-handle wf-fadein" style=${`left:${pct(inMs + fadeInMs)}`} onPointerDown=${onFadeIn}></span>
      <span class="wf-handle wf-fadeout" style=${`left:${pct(outMs - fadeOutMs)}`} onPointerDown=${onFadeOut}></span>
    </div>
    <div class="wf-scroll">
      <span class="wf-scroll-thumb" style=${`left:${pct(v.startMs)};width:${(spanMs / fileMs) * 100}%`}
        onPointerDown=${onThumb}></span>
    </div>
  </div>`;
```

- [ ] **Step 6: Estilos de la barra y los botones**

Añadir a `host/data/ui/styles.css` (junto a las reglas `.wf-*`):

```css
.wf-zoom { display: flex; gap: 4px; align-items: center; }
.wf-zoom button { font-size: 11px; padding: 1px 7px; border-radius: 3px; cursor: pointer;
  border: 1px solid #3a4353; background: #262c36; color: #cdd3dd; }
.wf-zoom button:disabled { opacity: 0.4; cursor: default; }
.wf-scroll { position: relative; height: 10px; margin: 2px 0; background: #1a1f28;
  border-radius: 3px; }
.wf-scroll-thumb { position: absolute; top: 0; bottom: 0; background: #3a4353;
  border-radius: 3px; cursor: grab; min-width: 12px; }
.wf-scroll-thumb:active { cursor: grabbing; }
```

- [ ] **Step 7: Strings**

Añadir a `host/data/ui/strings.json` (junto a `wf_mono`/`wf_channels`):

```json
  "wf_zoom_in": "+",
  "wf_zoom_out": "−",
```

(`−` = signo menos tipográfico; alinea visualmente con `+`.)

- [ ] **Step 8: Correr la sonda de zoom para verificar que pasa**

Run: `python tools/debug/probe_waveform_zoom.py`
Expected: `"PASS": true`.

- [ ] **Step 9: Regresiones (en aislamiento) + node**

Run (una a una):
```
python tools/debug/probe_waveform.py
python tools/debug/probe_fade_curve.py
python tools/debug/probe_stereo_waveform.py
node --test host/data/ui/*.test.mjs
```
Expected: todas `PASS` / verdes. (Si `probe_waveform` falla justo tras otra sonda, es contención del puerto 8765: correrla sola.)

- [ ] **Step 10: Commit**

```bash
git add host/data/ui/app.js host/data/ui/waveform.js host/data/ui/styles.css host/data/ui/strings.json tools/debug/probe_waveform_zoom.py
git commit -m "feat(ui): waveform zoom (wheel/buttons) + scroll bar, ephemeral per-selection view"
```

---

### Task 5: Verificación completa + deploy + smoke

**Files:**
- Deploy: copiar los archivos UI al plugin instalado.

- [ ] **Step 1: Suite offline completa**

Run:
```
node --test host/data/ui/*.test.mjs
python tools/debug/probe_waveform_zoom.py
python tools/debug/probe_waveform.py
python tools/debug/probe_fade_curve.py
python tools/debug/probe_stereo_waveform.py
```
Expected: node verde; cada sonda `"PASS": true`.

- [ ] **Step 2: Deploy de los archivos UI**

Copiar al plugin instalado (`%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`) los archivos tocados. Sin recompilar dll (servidos estáticos por path):
- `waveform_peaks.mjs`, `curves.mjs`, `waveform_data.js`, `waveform.js`, `app.js`, `styles.css`, `strings.json`.

Comando PowerShell (ajustar `$dst` si la ruta difiere; el usuario cierra/relanza OBS):
```powershell
$src = "host\data\ui"; $dst = "$env:ProgramData\obs-studio\plugins\spectra-obs\data\ui"
foreach ($f in "waveform_peaks.mjs","curves.mjs","waveform_data.js","waveform.js","app.js","styles.css","strings.json") { Copy-Item "$src\$f" "$dst\$f" -Force }
```

- [ ] **Step 3: Relanzar OBS y smoke del usuario**

Relanzar OBS (Steam). Seleccionar una cue de audio → pestaña Waveform. Verificar con el usuario:
- Rueda sobre la onda hace zoom centrado en el cursor; la onda se ve nítida al ampliar.
- Botones +/− hacen zoom centrado; `−` se deshabilita en vista completa, `+` al máximo.
- La barra bajo la onda refleja la ventana y permite desplazarse; Shift+rueda también desplaza.
- Handles in/out/fade y seek funcionan con zoom (caen dentro de la ventana visible).
- Al cambiar de cue y volver, la onda vuelve a vista completa.

- [ ] **Step 4: Registrar en state.md y commitear el handoff**

Añadir entrada de History (sesión 58) a `state.md`, marcar el diferido nº1 como resuelto en el TODO del editor de audio, y commitear.

---

## Notas de implementación

- **No re-derivar herramientas:** copiar `boot`/`open_wf`/`ev`/`post`/`cdp`/`send`/`wait_port` de `probe_stereo_waveform.py` tal cual para la sonda nueva; sólo cambian `PORT`/`PROFILE` y el bloque de aserciones.
- **Anchor del wheel por `clientX`, no `offsetX`:** los `WheelEvent` sintéticos de la sonda no fijan `offsetX` de forma fiable; el manejador calcula el anchor con `e.clientX - rect.left`.
- **Drags por `window`:** los manejadores de drag existentes (handles, seek) escuchan en `window`; la barra sigue el mismo patrón y la sonda despacha `pointermove`/`pointerup` en `window` (lección s55: un evento sintético en `window` no baja a `document`, y viceversa).
- **Caché CEF:** al desplegar, si el panel corre JS viejo, forzar recarga (`Page.reload{ignoreCache:true}`) — sólo relevante en depuración en vivo, no en el smoke normal tras relanzar OBS.
