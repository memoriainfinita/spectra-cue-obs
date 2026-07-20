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
curveValue(shape, t, points?) -> [0,1]
```

### B. Envelope en `waveform.js`

Nueva función que dibuja una línea de ganancia sobre la ventana de reproducción, encima
de la onda intacta, con color propio (`wf-envelope`):

- fade-in `[inMs, inMs+fadeIn]`: g(t) = `curveValue(shape_in, t)`, sube 0→1.
- central `[inMs+fadeIn, outMs−fadeOut]`: g = 1.
- fade-out `[outMs−fadeOut, outMs]`: g(t) = `1 − curveValue(shape_out, t)`, baja 1→0.

Trazo a `y = mid − g·mid` (borde superior escalado por ganancia). Fuera de [in,out] no se
dibuja. Sin fade (duración 0) en un lado → ese lado no tiene rampa (transición vertical en
el borde). En `paint()`, se dibuja después de la onda y antes del playhead (el playhead
queda encima).

Los shapes se leen de `cue.fade_in?.curve?.shape` / `cue.fade_out?.curve?.shape`
(default `linear`) y se pasan a `paint()`.

### C. Dropdown de curva en `inspector.js`

Junto a cada TimeField de fade, un `Dropdown` con las 4 formas, visible **solo cuando ese
fade tiene duración > 0**. Valor = `cue.fade_in.curve.shape` (default `linear`). Commit:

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

- `dev_server.py`: la cue de audio del fixture lleva `fade_in`/`fade_out` con
  `{ duration_ms, curve: { shape } }` (o `edit_cue` reflejado, según cómo el server maneje
  el snapshot — verificar en el plan).
- `tools/debug/probe_fade_curve.py`: verifica que el canvas dibuja la envelope (trazo del
  color `wf-envelope`), que el dropdown de curva aparece con el fade activo, y que
  seleccionar una forma commitea `edit_cue` con `curve` (por `/api/lastpost` si el `edit_cue`
  del dev_server es enlatado — verificar en el plan).

## Fuera de alcance

- Crear curvas `custom` desde la UI (el picker solo ofrece los 4 presets; la envelope las
  dibuja si ya existen).
- Curva en fades de grupos o cues `control` (control ya tiene su picker de curva).
- Handles de la envelope arrastrables para editar la forma (los handles de duración siguen
  siendo los actuales; la forma se elige por dropdown).
