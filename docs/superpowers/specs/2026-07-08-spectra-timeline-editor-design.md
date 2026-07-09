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
- El timeline se ancla al **grupo timeline en contexto**, resuelto en dos pasos (prioridad a la edición sobre la reproducción):
  1. **Selección**: el grupo timeline ancestro más cercano de la selección, incluyéndose (la selección es `playheads[activeListId]`). Evita el auto-derribo del H1: seleccionar una hija mantiene el grupo (su ancestro); seleccionar un subgrupo timeline entra en él (drill-in de un nivel).
  2. **Reproducción** (fallback): si la selección no tiene ancestro timeline, el primer grupo timeline **vivo** en orden de lista (id presente en `live`). Así el editor sigue mostrando el grupo que suena aunque el playhead del transporte haya avanzado a la cue siguiente tras un GO.
- Pestaña `Timeline`: se muestra **solo** cuando existe grupo en contexto (por selección o por reproducción). No hay aviso ni estado vacío alternativo.
- Si no hay grupo en contexto (ni selección ni reproducción), la pestaña desaparece y el panel cae a `Buses`.
- El GO del transporte adelanta la selección a la cue siguiente (`engine.cpp:36`), pero el paso 2 mantiene visible con su playhead el grupo en curso. Los botones de transporte de fila (play/pause/stop, `play_cue` = `trigger direct`, sesión 18) **no** mueven la selección (`trigger` no toca `playhead_cue_id`, `engine.cpp:64-79`): con el grupo seleccionado, reproducir desde su fila lo mantiene anclado por el paso 1 y se puede editar mientras suena. Resuelve la fricción de QLab (lanzar la cue y re-seleccionarla para ver el timeline animándose).
- El editor opera sobre las **hijas directas** del grupo anclado.
- Un subgrupo hijo se dibuja como un solo bloque (ancho = su duración derivada). Movible (offset editable) pero no redimensionable: la duración de un grupo se deriva de sus hijas y el override de grupo se ignora (`engine.cpp:314-315`). Para editarlo por dentro se selecciona y el timeline pasa a mostrar sus hijas. Un nivel a la vez.

## 2. Pistas y bloques

- Una pista horizontal por hija directa, en orden de lista. Scroll vertical si hay más pistas que alto.
- Eje X = tiempo desde el arranque del grupo.
- Bloque: X inicial = `pre_wait_ms`; ancho = duración efectiva (`durations[id]` del snapshot, `bridge_snapshot.cpp:65-66`).
- Clic en un bloque = `select` de esa cue (el inspector la sigue). El grupo anclado no cambia: su ancestro más cercano sigue siendo el mismo grupo (H1).
- Hija sin duración finita (loop) → bloque con cola abierta, sin borde derecho redimensionable. Se puede mover, no acortar.

## 3. Edición por arrastre

- **Cuerpo → mueve el offset** (`pre_wait`). Tope inferior en 0 (sin offset negativo).
- **Borde derecho → acorta** (`duration_override`, `cue.h:70`):
  - Media con archivo: acorta y restaura hasta la duración natural (tope = final real del archivo). Restaurar hasta el natural borra el override.
  - Imagen (sin duración intrínseca): libre en ambos sentidos.
- Commit como el fader (`inspector.js:102-114`): movimiento imperativo (CSS) durante el drag, un solo `edit_cue` al soltar — `pre_wait_ms` al mover, `duration_ms` al acortar. Un gesto = una entrada de undo.
- Snapping ligero: al 0 y a los bordes (inicio/fin) de otros bloques; Alt desactiva el snap.
- Editar con el grupo sonando cambia el modelo (próximo arranque), no la instancia en curso: las instancias congelan su copia al disparar (`engine.cpp:92`). El bloque se mueve pero el hijo que suena mantiene su tiempo; el playhead sigue el snapshot vivo (H4). Consistente con la semántica de edición de toda la app.

## 4. Regla, zoom y playhead

- Regla temporal arriba con marcas adaptativas al nivel de zoom.
- Control de zoom (píxeles/segundo) + scroll horizontal para timelines largos.
- Zoom y scroll son estado efímero de UI, no se persisten en el show file (como el plegado de grupos en `store.js`).
- Playhead animado: línea vertical en X = `progress` del grupo × ancho total, leyendo `live[groupId].progress` del store (`groupId` = el grupo en contexto, §1). Solo cuando ese grupo está sonando **y tiene duración total finita** (si una hija es loop/broken, `duration_of_cue` da `nullopt` y no hay fracción → sin playhead, H3).

## 5. Cambios de backend

Los únicos toques C++; el resto es UI sobre el `edit_cue` existente.

1. `Engine::cue_natural_duration(id)` — duración intrínseca ignorando `duration_override` (rama de override omitida en `engine.cpp:313-343`). Mapa `natural_durations` en el snapshot, para el tope del acortado. Imagen/loop sin natural finito → sin tope (resize libre / no redimensionable según §2-3). Solo es necesaria cuando hay override activo (sin override, natural = `durations[id]`); reusa la cache de probe por archivo (sesión 12), así la segunda pasada de `duration_of` por snapshot es hit de cache (H5).
2. Progreso de la instancia de grupo timeline (H2). El reloj del transporte **no** congela en pausa: `pause_all` marca cada cue por separado y `timeline_.now()` sigue corriendo (`engine.cpp:487-495`); la instancia de grupo además no se tiquea hoy (`tick` solo actualiza `media`, null en grupos, `engine.h:120`).
   - Mecanismo: la `Live` del grupo lleva un **acumulador de tiempo** que en `tick` avanza solo cuando `!live->paused` (ya lo pone `pause_live` para el grupo y sus hijas). Emite `cue_progress` con `progress = acumulado / total`, `total = duration_of` del **snapshot de la instancia** (no del modelo, para no saltar el playhead ante un edit en caliente, H4). Solo display: no condiciona el fin del grupo (sigue por `child_done`).
   - El store guarda `progress` (fracción), no `position` (`store.js:79`): el playhead usa la fracción. Sin cambios en el store. La emisión de grupo pasa por el mismo throttle SSE por-cue del bridge.
   - Efecto lateral intencionado: la fila del grupo en la lista mostrará barra de progreso (`app.js:198`). Correcto, no regresión.

## 6. Coherencia y undo

- `edit_cue` → `show_edited` → `resync()` (`app.js:327`) refresca lista y timeline a la vez.
- Undo/redo por comando existente; cada arrastre es un `EditCueCommand`.

## 7. Testing

- Core (TDD):
  - `cue_natural_duration`: con override, sin override, media vs imagen vs loop.
  - Emisión de progreso del grupo timeline: el acumulador avanza en `tick` mientras corre, y **congela cuando la instancia está pausada** (pausa por-cue y `pause_all`) aunque `timeline_.now()` siga avanzando; grupo con hija de duración desconocida no emite fracción (H3).
- UI: verificación offline en Chrome headless por CDP contra `host/tools/dev_server.py` con fixture de grupo timeline — payloads de `edit_cue` al mover y al acortar, clamp al natural, playhead desde `cue_progress`. La resolución del grupo en contexto (selección vs reproducción) se cubre con tests node del módulo puro; el fallback por reproducción vivo se valida en el smoke (el dev server no cambia la selección).
- Smoke-test manual en OBS: mover offsets, acortar, restaurar; ver el playhead durante GO de transporte (el timeline sigue mostrando el grupo en curso por el fallback de reproducción) y durante play de fila (la selección no se mueve, se edita mientras suena). El grupo del check de playhead debe tener todas sus hijas de duración finita (una hija en loop deja el total indefinido → sin playhead, H3).
