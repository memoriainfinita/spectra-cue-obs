# Spectra — Fade handles como curva elegible (editor de audio, diferido nº7)

Fecha: 2026-07-20
Estado: diseño aprobado

## Objetivo

En el panel de onda, (A) dibujar la rampa de fade in/out como una línea de envelope
sobre la onda, para ver la forma del fade; (B) permitir elegir la forma de la curva de
`fade_in`/`fade_out` desde el inspector. Los 4 presets del core: `linear`, `ease_in`,
`ease_out`, `s_curve`.

## Contexto verificado en código

- `core/include/spectra/cue.h:37-40,75-76`: `FadeSpec{ Ms duration; Curve curve; }`;
  `fade_in`/`fade_out` son `optional<FadeSpec>`. La curva ya vive en el modelo.
- `core/include/spectra/curve.h`: `Curve::Shape{ linear, ease_in, ease_out, s_curve, custom }`;
  `curve_value(c, t)` mapea t∈[0,1] → progreso∈[0,1].
- `core/src/curve.cpp:8-35`: fórmulas — linear `t`, ease_in `t²`, ease_out `1−(1−t)²`,
  s_curve `t²(3−2t)`, custom interpolación lineal de puntos.
- `core/src/curve.cpp:50-51`: `curve_from_json` acepta un **string plano** como shorthand
  de `{shape}`. El dropdown puede commitear `curve: "ease_in"`.
- El engine y los cue-types **ya aplican la curva** en los fades por-cue:
  `audio_cue.cpp:56`, `video_cue.cpp:70-71`, `image_cue.cpp:38`, `engine.cpp:608`.
  Semántica: fade-in `arm_volume_fade(0, vol, curve, dur)` → g(t)=`curve_value(t)`;
  fade-out `fade_to(param, 0.0, curve, dur)` → g(t)=`1 − curve_value(t)`.
- Snapshot: `bridge_snapshot.cpp:47` = `show_to_json(engine.show())`;
  `show_io.cpp:215` + `fade_to_json` (`show_io.cpp:63`) serializan
  `fade_in/out = { duration_ms, curve: { shape, points } }`. La UI recibe
  `cue.fade_in.curve.shape`.
- `inspector.js:8,227`: `Dropdown` ya importado y usado para enums (nunca `<select>`
  nativo — el CEF corrompe el commit de Preact, regla sesión 33).
- `inspector.js:78-93`: fade in/out como `TimeField`; el commit de duración hace
  `patch.fade_in = { duration_ms: ms }`, que **descarta la curva** (bug a corregir).
- `waveform.js:22-45`: `paint()` dibuja la onda (eje = archivo, atenúa fuera de [in,out]);
  handles `wf-fadein` en `inMs+fadeInMs`, `wf-fadeout` en `outMs−fadeOutMs`.

## Alcance

Solo `host/data/ui/**` + `dev_server.py` + sonda. Cero C++ (backend ya completo).

### A. Módulo `curves.mjs` (nuevo, puro)

Espejo JS de `curve_value` para los 4 presets + custom (interpolación de puntos), para
dibujar con fidelidad si un show trae `custom`. Sin DOM, sin Web Audio. Testeable node
como `waveform_peaks.mjs`.

```
curveValue(curve, t) -> [0,1]     // curve = {shape, points?} o el string shorthand "ease_in"
```

Espeja `curve_value(const Curve&, t)`: acepta el objeto `{shape, points}` del snapshot y
también un string plano (shorthand). Con `custom` interpola `points`.

Además, la **geometría de la envelope** como función pura (así el test node cubre la forma,
no el canvas — el contenido del canvas no es inspeccionable por DOM):

```
envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                 fileMs, width, height, samples }) -> [[x,y], ...]
```

Muestrea g(x) sobre [inMs, outMs] y devuelve la polilínea a `y = mid − g·mid`. Tests: parte
en `mid` (g=0) al inicio del fade-in, llega al tope (g=1) al final del fade-in, plana en el
centro, cae a `mid` al final del fade-out; solape → `min(gIn, gOut)`.

### B. Envelope en `waveform.js`

Nueva función que dibuja una línea de ganancia sobre la ventana de reproducción, encima
de la onda intacta, con color propio (`wf-envelope`):

- fade-in `[inMs, inMs+fadeIn]`: g(t) = `curveValue(curveIn, t)`, sube 0→1.
- central `[inMs+fadeIn, outMs−fadeOut]`: g = 1.
- fade-out `[outMs−fadeOut, outMs]`: g(t) = `1 − curveValue(curveOut, t)`, baja 1→0.

Trazo a `y = mid − g·mid` (borde superior escalado por ganancia). Fuera de [in,out] no se
dibuja. Sin fade (duración 0) en un lado → ese lado no tiene rampa (transición vertical en
el borde). Si las regiones de fade-in y fade-out se solapan (`fadeIn + fadeOut > winMs`),
`g(x) = min(gIn(x), gOut(x))` para no exceder 1 en el centro. En `paint()`, se dibuja
después de la onda y antes del playhead (el playhead queda encima).

`paint()` llama a `envelopePoints(...)` y traza la polilínea; no reimplementa la geometría.
**Firma:** hoy es `paint(canvas, pk, inMs, outMs, playheadMs)`; `fadeInMs`/`fadeOutMs` se
calculan en `WaveformPanel` pero no se pasan. Se extiende a
`paint(canvas, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs, curveIn, curveOut)`.
`curveIn`/`curveOut` se leen de `cue.fade_in?.curve` / `cue.fade_out?.curve` (ausente →
`curveValue` trata el default como `linear`).

### C. Dropdown de curva en `inspector.js`

Junto a cada TimeField de fade, un `Dropdown` (API `dropdown.js`: `id`, `value`,
`options:[{value,label}]`, `onChange(value)`) con las 4 formas, visible **solo cuando ese
fade tiene duración > 0**. Valor = `cue.fade_in?.curve?.shape` (default `linear`). El
dropdown aparece en el inspector para toda cue con fade con duración (audio/vídeo/imagen),
no solo con el panel de onda abierto. Commit:

```
patch.fade_in = { duration_ms: <actual>, curve: <shape-string> }
```

**Fix del descarte de curva:** el `onCommit` de duración de ambos fades preserva la curva
existente:

```
patch.fade_in = { duration_ms: ms, ...(cue.fade_in?.curve ? { curve: cue.fade_in.curve } : {}) }
```

### D. `strings.json`

Labels: `f_fade_in_curve` "Fade in curve", `f_fade_out_curve` "Fade out curve", y nombres
de forma `curve_linear` / `curve_ease_in` / `curve_ease_out` / `curve_s_curve`.

### E. dev_server + sonda

- **dev_server sin cambios en el fixture por defecto.** `edit_cue` ya muta el snapshot
  (`_replace_cue`, `dev_server.py:349`), así la sonda instala el estado que necesita sin
  tocar el fixture — mismo patrón que `probe_waveform` (resetea c1 vía `edit_cue`/`BASE_C1`
  antes de cada gesto). Tocar el fixture por defecto regresaría probe_waveform / probe_seek_*.
- `tools/debug/probe_fade_curve.py`: instala en c1 (audio) `fade_in`/`fade_out` con
  `{ duration_ms, curve:{shape} }` vía `edit_cue`, selecciona c1, abre el panel de onda
  (espera el decode async como `probe_waveform`) y verifica: (1) el canvas dibuja el trazo
  de envelope; (2) el `Dropdown` de curva aparece en el inspector con el fade activo;
  (3) elegir una forma commitea `edit_cue` con `curve` (comprobable por snapshot round-trip
  y/o `/api/lastpost`). La **forma** de la envelope la cubren los tests node de
  `envelopePoints`; la sonda cubre el cableado (render del canvas + dropdown + commit).

## Fuera de alcance

- Crear curvas `custom` desde la UI (el picker solo ofrece los 4 presets; la envelope las
  dibuja si ya existen).
- Curva en fades de grupos o cues `control` (control ya tiene su picker de curva).
- Handles de la envelope arrastrables para editar la forma (los handles de duración siguen
  siendo los actuales; la forma se elige por dropdown).
