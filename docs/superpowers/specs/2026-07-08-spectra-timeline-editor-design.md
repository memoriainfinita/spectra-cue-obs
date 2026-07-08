---
created: 2026-07-08
status: approved
slice: 3c-3 (timeline editor)
---

# Spectra — Editor timeline (spec)

## Alcance

- Editor visual de grupos en modo `timeline`, en el panel inferior de la UI.
- Un grupo `timeline`: cada hija arranca a la vez y su `pre_wait` es el offset; duración del grupo = máx(`pre_wait` + duración) de las hijas (`engine.cpp:195-198,318-327`).
- Cubre §4 del diseño (`diseno.md:137`): pistas horizontales, bloque por offset con longitud = duración, arrastrar mueve el offset, regla, zoom, playhead animado.
- No incluye: cart (slice aparte), edición de duración por inspector (ya existe).

## 1. Shell y ubicación

- El panel inferior actual (`buses.js`, componente `BusPanel`) gana una tira de pestañas.
- Pestaña `Buses`: siempre presente.
- Pestaña `Timeline`: se muestra **solo** cuando el cue seleccionado es un grupo `timeline`. No hay aviso ni estado vacío alternativo.
- Si el usuario está en la pestaña Timeline y selecciona un cue que no es grupo timeline, la pestaña desaparece y el panel cae a `Buses`.
- El editor opera sobre las **hijas directas** del grupo seleccionado.
- Un subgrupo hijo se dibuja como un solo bloque (ancho = su duración derivada). Movible (offset editable) pero no redimensionable: la duración de un grupo se deriva de sus hijas y el override de grupo se ignora (`engine.cpp:314-315`). Para editarlo por dentro se selecciona y el timeline pasa a mostrar sus hijas. Un nivel a la vez.

## 2. Pistas y bloques

- Una pista horizontal por hija directa, en orden de lista. Scroll vertical si hay más pistas que alto.
- Eje X = tiempo desde el arranque del grupo.
- Bloque: X inicial = `pre_wait_ms`; ancho = duración efectiva (`durations[id]` del snapshot, `bridge_snapshot.cpp:65-66`).
- Clic en un bloque = `select` de esa cue (el inspector la sigue).
- Hija sin duración finita (loop) → bloque con cola abierta, sin borde derecho redimensionable. Se puede mover, no acortar.

## 3. Edición por arrastre

- **Cuerpo → mueve el offset** (`pre_wait`). Tope inferior en 0 (sin offset negativo).
- **Borde derecho → acorta** (`duration_override`, `cue.h:70`):
  - Media con archivo: acorta y restaura hasta la duración natural (tope = final real del archivo). Restaurar hasta el natural borra el override.
  - Imagen (sin duración intrínseca): libre en ambos sentidos.
- Commit como el fader (`inspector.js:102-114`): movimiento imperativo (CSS) durante el drag, un solo `edit_cue` al soltar — `pre_wait_ms` al mover, `duration_ms` al acortar. Un gesto = una entrada de undo.
- Snapping ligero: al 0 y a los bordes (inicio/fin) de otros bloques; Alt desactiva el snap.

## 4. Regla, zoom y playhead

- Regla temporal arriba con marcas adaptativas al nivel de zoom.
- Control de zoom (píxeles/segundo) + scroll horizontal para timelines largos.
- Zoom y scroll son estado efímero de UI, no se persisten en el show file (como el plegado de grupos en `store.js`).
- Playhead animado: línea vertical en X = posición del grupo, solo cuando el grupo mostrado está sonando.

## 5. Cambios de backend

Los únicos toques C++; el resto es UI sobre el `edit_cue` existente.

1. `Engine::cue_natural_duration(id)` — duración intrínseca ignorando `duration_override` (rama de override omitida en `engine.cpp:313-343`). Mapa `natural_durations` en el snapshot, para el tope del acortado. Imagen/loop sin natural finito → sin tope (resize libre / no redimensionable según §2-3).
2. La instancia del grupo timeline emite progreso/posición: transcurrido desde el arranque, consciente de pausa vía el reloj del timeline (`timeline_.now()`, congela en pausa). Reusa el evento `cue_progress` (ya lleva `position`, `engine.cpp:141-142`); el store ya lo aplica a `live[id]` (`store.js`).

## 6. Coherencia y undo

- `edit_cue` → `show_edited` → `resync()` (`app.js:327`) refresca lista y timeline a la vez.
- Undo/redo por comando existente; cada arrastre es un `EditCueCommand`.

## 7. Testing

- Core (TDD):
  - `cue_natural_duration`: con override, sin override, media vs imagen vs loop.
  - Emisión de progreso del grupo timeline: avanza con el reloj y congela en pausa.
- UI: verificación offline en Chrome headless por CDP contra `host/tools/dev_server.py` con fixture de grupo timeline — payloads de `edit_cue` al mover y al acortar, clamp al natural, playhead desde `cue_progress`.
- Smoke-test manual en OBS: mover offsets, acortar, restaurar, ver el playhead durante GO.
