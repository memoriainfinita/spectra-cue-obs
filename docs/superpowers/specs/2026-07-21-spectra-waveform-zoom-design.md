# Spectra — Zoom + scroll en la onda (editor de audio, diferido nº1)

Fecha: 2026-07-21
Estado: diseño aprobado

## Objetivo

En el panel de onda, permitir ampliar (zoom) una porción del archivo y desplazarse (scroll)
por él. Hoy el eje es siempre el archivo entero fit-to-width. Se introduce una **ventana
visible** `[startMs, endMs] ⊆ [0, fileMs]` y todo el pintado e interacción pasa a mapear
contra esa ventana. El estado de vista es **efímero** (no se guarda en show ni layout) y se
resetea a fit-to-width al cambiar de cue.

## Contexto verificado en código

- `waveform_data.js:16-44`: `requestPeaks(cueId, target)` cachea por target
  `{ status, peaks, channelPeaks, channels, duration }`. `decode()` hace `fetch /api/media`
  → `decodeAudioData` → reúne `audio.getChannelData(c)` en `channels[]`, calcula `peaks`
  (mono, `mixdown`) y `channelPeaks` (por canal) a `BUCKETS = 2000`, y **descarta** `channels`
  (los Float32Array crudos) tras calcular los peaks. `redraw()` (idiom `setRedraw`) empuja el
  re-render async.
- `waveform_peaks.mjs`: `computePeaks(mono, buckets)` baja el array completo a `buckets*2`
  pares [min,max]; `channelBands(height, n)` reparte el alto en N bandas. Puras, testeadas.
- `waveform.js:28-77` `paint(canvas, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs,
  curveIn, curveOut, split)`: `pxPerMs = w / pk.duration`. Dibuja cada bucket como trazo
  vertical (`x = (i/n)*w`), atenúa fuera de `[inPx, outPx]`, luego envelope de fade
  (`envelopePoints`, recibe `fileMs`/`width`/`height`) y playhead (`playheadMs * pxPerMs`).
  Escribe `dataset.view`/`dataset.channels`/`dataset.hasEnvelope`.
- `waveform.js:79-188` `WaveformPanel({ st, stereo, onToggleStereo })`: una `.wf-lane`
  (`onPointerDown = onSeek`) con `<canvas class="wf-canvas">` (ref → `paint`) y 4 `.wf-handle`
  absolutos posicionados con `pct(ms) = ms/fileMs*100 + "%"`. El drag helper mapea
  `msPerPx = fileMs / wPx`; seek mapea `x/rect.width * fileMs`. Todo contra el eje archivo.
- `layout.mjs`: flags/dimensiones persistidos en localStorage; el toggle `waveformStereo`
  y `zoom` del timeline viven aquí, pero el zoom de onda **no** irá aquí (es efímero).
- `app.js`: `BottomPanel` pasa props a `WaveformPanel` (`stereo`, `onToggleStereo`) y a
  `TimelinePanel` (`zoom`, `setZoom`). `setRedraw` (en `waveform_data.js`) está cableado a
  `draw()` para forzar re-render tras el decode async.

## Alcance

Solo `host/data/ui/**` + `dev_server.py` + sonda. Cero C++ (los bytes del media ya llegan por
`/api/media`; decode, peaks y vista viven en JS).

### A. Retener muestras crudas (`waveform_data.js`)

Hoy `decode()` descarta `channels` tras calcular los peaks. Cambio: la entrada de caché
retiene las muestras crudas para poder recalcular peaks del rango visible:

```
const mono = mixdown(channels);
cache.set(key, { status:"ready", peaks, channelPeaks, channels: channels.length,
                 rawChannels: channels, mono, sampleRate: audio.sampleRate, duration })
```

- `rawChannels`: array de N `Float32Array` (las mismas ya obtenidas de `getChannelData`),
  para recomputar peaks por canal (vista split) sobre un rango.
- `mono`: el `mixdown(channels)` **completo** retenido, para recomputar la vista mono sobre un
  rango sin re-mezclar en cada render (mezclar el archivo entero por frame sería igual de caro
  que recomputar). Ya se calcula hoy para `peaks`; se guarda en vez de tirarse.
- `sampleRate`: para convertir ms↔muestra (`sample = round(ms/1000 * sampleRate)`).
- Los `peaks`/`channelPeaks` a 2000 buckets **se conservan** (son un downsample del archivo
  completo; útiles como fallback, aunque el render pase a recomputar por ventana, ver §D).
- **Gap-check:** las entradas `loading`/`error` inicializan `rawChannels: null, mono: null,
  sampleRate: 0` para no dejar `undefined`. Coste memoria aceptado (decisión del usuario):
  unos MB por target en memoria de sesión (rawChannels + mono ≈ N+1 copias de las muestras).

### B. Lógica de vista pura (`waveform_peaks.mjs`)

Funciones puras nuevas (node-testables, sin DOM):

- `computePeaksRange(mono, startSample, endSample, buckets)`: como `computePeaks` pero sólo
  sobre `[startSample, endSample)` del array. Clampa índices a `[0, mono.length]`; rango vacío
  o `buckets<=0` → `Float32Array(buckets*2)` de ceros. `computePeaks` se puede reexpresar como
  `computePeaksRange(mono, 0, mono.length, buckets)` (o dejarse independiente; sin cambio de
  semántica).
- `zoomWindow({ startMs, endMs }, fileMs, factor, anchorMs)`: devuelve la ventana nueva tras
  aplicar `factor` (>1 = zoom in, <1 = zoom out) manteniendo fijo `anchorMs` (el ms bajo el
  cursor). El span nuevo = `span/factor`; `startMs` se recoloca para que `anchorMs` conserve su
  posición relativa. **No clampa**: el llamador compone `clampWindow(zoomWindow(...))` (así
  ambas funciones son puras y testeables por separado).
- `clampWindow({ startMs, endMs }, fileMs, minWinMs)`: garantiza `0 <= startMs < endMs <= fileMs`
  y `endMs - startMs >= minWinMs` (zoom in máximo) y `<= fileMs` (zoom out máximo = archivo
  entero). Al desbordar un borde, ancla la ventana a ese borde conservando el span.

`minWinMs`: floor de ~10 ms (constante del módulo). Zoom out máximo = `[0, fileMs]`.

### C. Estado de vista efímero (en `uiState`, no en `waveform.js`)

Verificado en código: el timeline **no** guarda su zoom en una variable de módulo sino en
`uiState.zoom` (`app.js:23,33`), con `setZoom` que llama `draw(store.getState())`, y lo pasa
como prop a `TimelinePanel` (`app.js:583`). Se sigue ese precedente (más limpio y con re-render
garantizado) en vez de una variable de módulo:

- `uiState.waveformView = null` (init). Forma cuando existe: `{ cueId, startMs, endMs }`.
- `setWaveformView(next)` en `app.js`: `uiState.waveformView = next; draw(store.getState())`.
- `BottomPanel` pasa `view=${uiState.waveformView}` y `setView=${setWaveformView}` a
  `WaveformPanel` (`app.js:585`), junto a los `stereo`/`onToggleStereo` ya existentes.

**Reset por derivación, no por escritura en render** (gap-check): escribir `setView` durante
el render dispararía `draw()` re-entrante. En su lugar, `WaveformPanel` **deriva** la vista
efectiva sin escribir:

```
const full = { cueId: cue.id, startMs: 0, endMs: fileMs };
const v = (view && view.cueId === cue.id) ? view : full;
```

Cambiar de cue (o primer render con `view === null`) usa `full` automáticamente. `setView` se
llama **sólo** desde los manejadores de interacción (rueda, botones, barra), nunca en render.
No toca show ni layout (efímero).

### D. Remapeo ms↔px a la ventana (`waveform.js`)

Reemplazar el eje archivo por el eje ventana en todo el panel (usando la vista derivada `v`
de §C: `spanMs = v.endMs - v.startMs`; `pxPerMs = w / spanMs`;
`msToPx(ms) = (ms - v.startMs) * pxPerMs`):

- `paint()` gana la vista (`startMs`, `endMs`) y recalcula los peaks del rango visible desde
  las muestras retenidas (§A): mono usa `computePeaksRange(pk.mono, s0, s1, w)`; split usa un
  `computePeaksRange(pk.rawChannels[c], s0, s1, w)` por canal, con
  `s0 = round(startMs/1000*sampleRate)`, `s1 = round(endMs/1000*sampleRate)`, buckets = `w`
  (ancho en px, 1 columna/px). `inPx/outPx`, envelope y playhead usan `msToPx`.
- **Memoización (gap-check perf):** durante la reproducción el playhead re-renderiza muchas
  veces/s; recomputar el downsample cada frame es caro. Memo a nivel de módulo cacheado por
  `(target, view, channels, width)`: recomputar los peaks de ventana **sólo** cuando cambia la
  ventana o el ancho, no en cada tick del playhead. Guardar `{ key, lanes }` último y reusar en
  cache hit. (El playhead y los handles se redibujan siempre; sólo el downsample se memoiza.)
- Handles: `pct(ms)` pasa a `msToPx(ms)/w*100 + "%"`. Un handle fuera de `[startMs, endMs]`
  cae fuera de `[0,100]%`; hay que **añadir `overflow:hidden` a `.wf-lane`** (hoy no lo tiene,
  styles.css:306) para recortarlo. Nota: un handle en el borde exacto (in=0) queda medio
  recortado por el `margin-left:-5px`; aceptable (la mitad visible sigue agarrable).
- Drag helper y seek: `msPerPx = spanMs / wPx` (no `fileMs / wPx`); seek mapea
  `v.startMs + x/rect.width * spanMs`. Los commits (`edit_cue`/`seek_cue`) siguen en ms
  absolutos del archivo, sin cambio de contrato con el backend.
- **`envelopePoints` (firma fijada):** hoy `xOf = (ms) => (ms/fileMs)*width` (curves.mjs:40),
  único uso de `fileMs`. Se añaden dos params opcionales `viewStartMs = 0`, `viewSpanMs = fileMs`
  y `xOf = (ms) => ((ms - viewStartMs)/viewSpanMs)*width`. Con los defaults el comportamiento
  actual (eje archivo) es idéntico → retrocompatible. `curves.test.mjs` añade un caso con
  ventana desplazada (mismos gains, x reescalado).

### E. Controles de zoom/scroll (`waveform.js` cabecera + barra)

- **Rueda** sobre `.wf-lane`: `onWheel` → `factor = deltaY<0 ? 1.5 : 1/1.5`,
  `anchorMs = v.startMs + (offsetX/w)*spanMs`, `setView({ cueId: cue.id,
  ...clampWindow(zoomWindow(v, fileMs, factor, anchorMs), fileMs, MIN_WIN_MS) })`.
  `e.preventDefault()` para no scrollear la página. **Shift+rueda** = pan: desplaza
  `startMs/endMs` por `deltaY` proporcional al span (sin cambiar el zoom). Nota (smoke):
  Preact añade el listener a nivel de elemento, donde `passive` es `false` por defecto, así
  `preventDefault` surte efecto; confirmar en el CEF.
- **Botones +/−** en la cabecera (junto al toggle mono/canales): mismo `factor` 1.5x, anclado
  al **centro** de la ventana (`anchorMs = (startMs+endMs)/2`). Deshabilitar `−`/inertes cuando
  la vista ya es fit-to-width; `+` cuando `spanMs <= minWinMs`.
- **Barra de scroll** fina bajo `.wf-lane`: un track con un thumb absoluto cuyo `left`/`width`
  reflejan `startMs/fileMs` y `spanMs/fileMs`. Arrastrar el thumb desplaza la ventana (reusa
  el patrón drag+pointermove; commit en vivo, sin backend). Con fit-to-width el thumb ocupa el
  100% e inerte. Labels desde `strings.json`.

### F. `strings.json`

- `wf_zoom_in` / `wf_zoom_out` (tooltips/labels de los botones +/−). Reusar `wf_loading`/
  `wf_none`/toggle existentes.

### G. dev_server + sonda

- Fixture WAV: el actual (estéreo, 500 ms, `dev_server.py`) sirve. No hace falta cambiarlo.
- `tools/debug/probe_waveform_zoom.py`: con el fixture cargado y una cue de audio seleccionada:
  1. rueda sobre la onda → `spanMs` de la ventana disminuye (zoom in); exponer la vista en
     `canvas.dataset` (p.ej. `dataset.viewStart`/`dataset.viewEnd`) para asertar sin inspeccionar
     el canvas (patrón `data-view`/`data-channels` de sesión 57).
  2. botón `+` reduce el span centrado; `−` lo aumenta hasta tope fit-to-width.
  3. arrastrar el thumb de la barra desplaza `viewStart` sin cambiar el span.
  4. seek con zoom → `seek_cue` con ms dentro de la ventana visible (no del archivo entero).
  5. reset: seleccionar otra cue y volver → vista fit-to-width (`viewStart==0`, `viewEnd==fileMs`).
- Regresiones: `probe_waveform`, `probe_fade_curve`, `probe_stereo_waveform` (correr en
  aislamiento; contención del puerto 8765 si se encadenan, ver History s57).
- Node: `waveform_peaks.test.mjs` ampliado (`computePeaksRange`, `zoomWindow`, `clampWindow`);
  `curves.test.mjs` si `envelopePoints` cambia de firma.

### H. Deploy

UI-only, sin recompilar dll: `waveform.js`, `waveform_data.js`, `waveform_peaks.mjs`,
`curves.mjs`, `strings.json`, `styles.css`, `app.js` (`uiState.waveformView` +
`setWaveformView` + props a `WaveformPanel`). Servidos estáticos por path
(`bridge_routes.cpp:resolve_static`).

## Fuera de alcance

- Auto-scroll del playhead durante la reproducción (decisión del usuario, YAGNI): el playhead
  se mueve dentro de la ventana y puede salir de la vista hasta parar o hacer scroll a mano.
- Persistir el zoom por cue o en el show/layout (decisión del usuario: efímero).
- Zoom vertical / de amplitud: sólo zoom horizontal (temporal).
- Loop start/release points sobre la onda: diferido nº2, slice siguiente del grupo A+B.
- Regla/marcas de tiempo (ticks) en la onda al hacer zoom: no pedido; se puede añadir después
  sin tocar este diseño.
