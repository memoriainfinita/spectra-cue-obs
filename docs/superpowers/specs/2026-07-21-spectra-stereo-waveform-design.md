# Spectra — Onda estéreo / multicanal toggleable (editor de audio, diferido nº5)

Fecha: 2026-07-21
Estado: diseño aprobado

## Objetivo

En el panel de onda, ofrecer una vista **por canal** (pistas apiladas, una por canal del
archivo) además de la vista mono actual (mezcla de todos los canales en una sola onda).
El modo se elige con un **toggle global de UI**, persistido entre sesiones. Generalizado a
**N canales**: mono → 1 pista, estéreo → 2, 5.1 → 6, etc.

## Contexto verificado en código

- `waveform_peaks.mjs`: `mixdown(channels)` promedia N canales a mono; `computePeaks(mono,
  buckets)` baja a `buckets*2` pares [min,max]. Ambas puras, testeadas node.
- `waveform_data.js:26-42`: `decode()` hace `fetch /api/media` → `decodeAudioData` →
  reúne `audio.getChannelData(c)` para todos los canales en `channels[]`, y hoy guarda solo
  `computePeaks(mixdown(channels), BUCKETS)`. La caché (`cache` Map, key = target) guarda
  `{ status, peaks, duration }`. `redraw()` empuja el re-render async (idiom `setRedraw`).
- `waveform.js:25-62` `paint(canvas, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs,
  curveIn, curveOut)`: dibuja la onda (eje = archivo, atenúa fuera de [in,out]), luego la
  envelope de fade (`envelopePoints`), luego el playhead. `mid = hgt/2`, cada bucket es un
  trazo vertical `mid − mx·mid` … `mid − mn·mid`.
- `waveform.js:64-168` `WaveformPanel`: una `.wf-lane` con un `<canvas class="wf-canvas">`
  (ref → `paint`) y 4 `.wf-handle` absolutos (in/out/fadein/fadeout) en % del eje archivo.
  El seek y los handles operan sobre el ancho de `.wf-lane`; nada depende del alto.
- `layout.mjs`: `LAYOUT_DEFAULTS` + `parseLayout`/`serializeLayout` con coerción `=== true`
  para flags booleanos; clamps por dimensión. Persistido en localStorage bajo `LAYOUT_KEY`.
  Cubierto por `layout.test.mjs`.
- El panel inferior es redimensionable (`clampBottomHeight` 120..500).

## Alcance

Solo `host/data/ui/**` + `dev_server.py` + sonda. Cero C++ (el backend ya entrega los bytes
del media por `/api/media`; el decode y los peaks viven en JS).

### A. Peaks por canal (`waveform_data.js`)

`decode()` computa, además del `peaks` mono actual, un peaks por canal real:

```
channelPeaks = channels.map(ch => computePeaks(ch, BUCKETS))
```

La entrada de caché pasa a `{ status, peaks, channelPeaks, channels, duration }`:
- `peaks`: mono (`mixdown`), para la vista de una sola onda. Sin cambios de semántica.
- `channelPeaks`: array de N `Float32Array`, uno por canal. `channels` = N (nº real).
- Archivo mono → `channels === 1`, `channelPeaks.length === 1`.

`computePeaks` y `mixdown` **no cambian** (se reusa `computePeaks` por canal). Sin lógica
L/R hardcodeada: son canales genéricos en orden del archivo.

### B. Toggle global (`layout.mjs`)

Nuevo flag booleano `waveformStereo` (default `false` = mono, comportamiento actual):
- Añadir a `LAYOUT_DEFAULTS`, `parseLayout` (`o.waveformStereo === true`) y
  `serializeLayout`. Extender `layout.test.mjs` (default false, round-trip true).
- No toca el modelo del show ni marca dirty (es preferencia de visualización).

### C. Render por canal (`waveform.js`)

Modo **split** activo cuando `layout.waveformStereo === true` **y** `pk.channels >= 2`. Si
no (toggle off, o archivo mono), se pinta la vista mono de hoy con `pk.peaks`.

- `paint()` acepta el modo. En split, divide el alto en N bandas
  (`bandH = hgt / channelPeaks.length`) y dibuja cada `channelPeaks[i]` en su banda con su
  propio eje central (`bandMid = bandH*i + bandH/2`, amplitud `±bandH/2`). Reusa el mismo
  bucle de trazos verticales que la vista mono, parametrizado por (peaks, midY, halfH).
- **Un canvas único subdividido** (no N canvases): mantiene los handles absolutos, el área
  de seek y el playhead exactamente como hoy. Solo cambia qué ondas dibuja `paint`.
- **Overlays a altura completa del stack** (no por banda):
  - Playhead: línea vertical de `0` a `hgt` (ya es así).
  - Handles in/out/fade: spans absolutos en % del eje X sobre toda `.wf-lane` (ya es así;
    su alto lo da el CSS, abarcan el stack).
  - Envelope de fade: se dibuja **una vez** a altura completa (`height = hgt`), como hoy,
    para leerse clara sobre el stack. `envelopePoints` y su firma no cambian.
- Separadores: línea fina de 1px entre bandas para distinguir canales (color tenue tipo
  `#3a4353`). Opcional pero barato; incluido.

### D. Control del toggle (`waveform.js` cabecera)

En la cabecera del panel (junto a `wf-title`), un botón/switch que conmuta
`waveformStereo` en el store y persiste el layout (mismo camino que los toggles de paneles).
Deshabilitado o atenuado cuando el archivo es mono (`pk.channels < 2`): no hay nada que
separar. Label desde `strings.json`.

### E. `strings.json`

- `wf_view_mono` / `wf_view_split` (o un único `wf_stereo_toggle`) para el control.
- Reusar `wf_loading` / `wf_none` existentes.

### F. dev_server + sonda

- **Fixture WAV del dev_server:** hoy `/api/media` sirve un WAV mono generado en memoria
  (sesión 54). Para ejercitar el split hace falta un fixture **estéreo** (2 canales con
  señal distinta por canal, para distinguir bandas). Verificar la forma real del generador
  actual antes de tocarlo; si es mono, hacerlo estéreo (o añadir variante) sin regresar
  `probe_waveform` (que asume el fixture actual — comprobar qué verifica).
- `tools/debug/probe_stereo_waveform.py`: con el fixture estéreo y `waveformStereo` activo,
  verificar que el canvas refleja N bandas. Como el contenido del canvas no es inspeccionable
  por DOM, exponer `canvas.dataset.channels` (nº de bandas dibujadas) y/o
  `canvas.dataset.view = "mono"|"split"` desde `paint`, y asertar sobre el dataset (mismo
  patrón que `data-hasEnvelope` de sesión 56). Regresión: toggle off → `view === "mono"`,
  `channels === 1`; archivo mono con toggle on → sigue `view === "mono"`.
- Node: `layout.test.mjs` ampliado. Sin helper puro nuevo (se reusa `computePeaks`); si el
  reparto de bandas se extrae como función pura, sus tests van en `waveform_peaks.test.mjs`.

### G. Deploy

UI-only, sin recompilar dll: `waveform.js`, `waveform_data.js`, `layout.mjs`,
`strings.json`, `styles.css`. Servidos estáticos por path (`bridge_routes.cpp:resolve_static`).

## Fuera de alcance

- Downmix a estéreo de archivos multicanal (se muestran los N canales reales, no un 5.1→2).
- Scroll vertical / alto mínimo por pista: reparto a partes iguales, el panel es
  redimensionable (decisión del usuario).
- Onda estéreo en filas de la cuelist o en la librería (esto es solo el panel de onda).
- Solo/mute por canal, medición, o cualquier interacción por-canal: la vista es de solo
  lectura salvo los overlays globales ya existentes (in/out/fade/seek).
