<!-- SPDX-License-Identifier: GPL-3.0 -->
# Debug notes — smoke test 3b (sesión 15)

Estado del smoke-test manual de plan 3b y de la caza de dos bugs, para retomar en sesión
limpia. El código de las 14 tareas está commiteado y en verde (core 486 / host 396);
plugin compilado e instalado en `%ProgramData%\obs-studio\plugins\spectra-obs\`.

## Verificado por API (bridge vivo, curl con token del index)

Primera sesión de OBS (puerto efímero del bridge, token inyectado en `/`):
- Migración v1→v2 de `test-show.spectra`: `format_version 2`, bus `main` reconciliado,
  3 cues, `broken: []`.
- GO cue 1: audio audible confirmado por el usuario a través del bus.
- `set_bus_level`: escribe nivel nativo, `bus_levels` lo refleja, marca `modified`.
- add_cue (número auto, default_params), edit_cue (dup rechazado / válido / retype
  rechazado), undo/redo con labels.
- add_bus/edit_bus(routing+rename)/remove_bus(reasigna)/undo; main protegido.
- save_show escribe estado nativo de buses (main 0.4 en disco), dot se limpia; reabrir
  restaura el fader. PANIC detiene todo. Log sin crashes.
- Autosave y recovery: existe `test-show.spectra.autosave` creado por el QTimer durante
  edición; open_show sobre ese show dispara el QMessageBox de recovery (ambos funcionan).

## Bug 1 — pump-thread desincroniza el audio (Task 13) [ABIERTO]

Evidencia: log de OBS durante reproducción:
```
adding 64 ms of audio buffering ... (source: Spectra Bus: Main)
adding 469 ms of audio buffering, total audio buffering is now 533 ms (source: spectra_audio)
```
El hilo bomba (`real_obs_backend.cpp::pump_loop`) entrega audio con timestamps/frames
basados en wall-clock que OBS interpreta como necesitado de buffering creciente. El plan
pre-autorizó el fallback: esquema clock-member de la PoC (`poc/src/plugin-main.cpp`), donde
un miembro actúa de reloj de la mezcla en vez de un pump independiente. Alternativas a
evaluar: alinear timestamps con el reloj de audio de OBS, o entregar exactamente los frames
que hay en los rings (no padear con silencio a ritmo de wall-clock).

## Bug 2 — UI se rompe al dar GO (reporte del usuario) [ABIERTO, sin root cause]

Síntoma del usuario: al dar GO en el dock, "se empiezan a duplicar los campos de las
opciones poniendo 2, y clerar, decenas de ellos y círculos de estado, y pone reconnecting".

Investigado:
- Reproducción headless (Chrome estándar) con la secuencia exacta de GO (cue_started +
  playhead_moved + 40 cue_progress) vía dev server: DOM LIMPIO, sin duplicación, sin
  errores de consola. No reproduce.
- Log de la sesión del usuario: GO emitió `playhead_moved` (avanzó), sin crash, sin
  reinicios del bridge, unload limpio. Solo 2 warnings de audio buffering (bug 1).
- Investigación en vivo del CEF (CDP en :9222, ver más abajo) quedó CONTAMINADA: mis
  open_show dispararon el QMessageBox de recovery, que al ser modal bloquea el hilo Qt de
  OBS y con él `deliver_event` → 0 frames SSE. No es el bug, es el diálogo.

Pistas / hipótesis sin confirmar:
- Es específico del CEF de OBS (Chromium 127); no aparece en Chrome estándar.
- Posible race en `resync()` (app.js): resyncs solapados clobbering `pendingEvents`
  (`for (const ev of pendingEvents)` con `pendingEvents=null` lanzaría TypeError; se captura
  en el catch → `console.error("snapshot failed")`). No confirmado como causa de la
  duplicación visual.
- "reconnecting" = `setConnected(false)` desde `onError` de EventSource; el SSE cae.
  Verificar si el SSE cae por sí solo (sin diálogo de por medio) bajo GO en el CEF.

## Confound — diálogo modal bloquea SSE

`begin_open_show`/`begin_save_show`/recovery usan `QFileDialog`/`QMessageBox` síncronos en
el hilo Qt. Mientras están abiertos, el event loop de Qt no corre → `deliver_event` (posteado
con `QMetaObject::invokeMethod` a ese hilo) no ejecuta → SSE no entrega. Inherente a Qt modal.
No bloquea el engine thread (los comandos siguen procesándose). Aceptable, pero a tener en
cuenta al testear en vivo: no dejar diálogos abiertos.

## Cómo retomar (setup limpio para el próximo)

1. Borrar el autosave de prueba colgado para que no dispare recovery:
   `C:\ProgramData\obs-studio\plugins\spectra-obs\data\test-show.spectra.autosave`.
2. Lanzar OBS con debugging de CEF (probado, funciona):
   `OBS_BROWSER_ENABLE_REMOTE_DEBUGGING=1` + args `--remote-debugging-port=9222
   --remote-allow-origins=http://127.0.0.1:9222`. Targets en `http://127.0.0.1:9222/json/list`;
   el dock es la page con URL `http://127.0.0.1:<bridge>/`. Cliente CDP de ejemplo en el
   scratchpad (`cdp2.py`, `sse2.py`), token vía `curl http://127.0.0.1:<bridge>/`.
3. Reproducir GO en el dock SIN diálogos abiertos, capturar consola CEF + conteo de nodos
   del DOM en el tiempo. Si duplica → mirar `draw`/`render` y el keying de listas en
   app.js/buses.js/inspector.js bajo el stream real de eventos del CEF.
4. Bug 1 (audio) es independiente: abordar con el fallback clock-member o alineando
   timestamps.

## Limpieza pendiente

- Desinstalar `spectra-poc.dll` (`%ProgramData%\obs-studio\plugins\spectra-poc\`): sigue
  cargando en paralelo (bridge :42839, su propio dock). Requiere OBS cerrado. Archivar antes
  de borrar.
