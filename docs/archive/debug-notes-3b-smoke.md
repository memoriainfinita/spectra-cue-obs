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

## Bug 1 — audio del bus (Task 13) [RESUELTO 2026-07-07]

Resultó ser DOS defectos distintos del bus, descubiertos al probar con mp3 reales:

### 1a — miembros se cuelan en el mixer (unassigned + exclamación)

Síntoma del usuario: los sources miembro aparecían en el mixer de OBS como canales
"unassigned" con exclamación en el altavoz, a la vez que sonaba por el bus main.

Root cause: `create_media_source`/`create_image_source` creaban los miembros con
`obs_source_create` (público) + `set_hidden`. Hidden los quita de la lista de Sources pero
NO del mixer; con `audio_mixers=0` (attach_to_bus) salen como canal unassigned con aviso, y
colisionan en el registro global de nombres (log: "duplicate name spectra_audio").

Fix: crearlos con `obs_source_create_private` (patrón validado en la PoC, `busx_make_member`).
Un source privado no aparece en el mixer ni en el registro global.

### 1b — pump wall-clock genera buffering creciente

Evidencia (sesión 15): `adding 469 ms of audio buffering, total 533 ms`. El hilo bomba
(`pump_loop`) entregaba audio con frames/timestamp de wall-clock (`os_gettime_ns`,
sleep 10 ms), que no puede seguir el reloj de audio de OBS → buffering creciente.

Fix: clock-master (fallback pre-autorizado, patrón PoC `busx_capture_a`). Se elimina el hilo
bomba; un miembro por bus es el reloj (`Member::is_clock`, elegido en `attach_to_bus`,
promovido en `detach_from_bus`). Su callback de audio toma sus propios frames como base,
mezcla hasta `ad->frames` de los rings de los demás miembros, y emite con
`out.timestamp = ad->timestamp` (reloj de audio real de OBS). Regla de lock intacta: la
mezcla/drenado bajo `bus_mx_`, `obs_source_output_audio` fuera. Limitación documentada en el
código: pausar por-cue justamente la cue-reloj silencia el bus hasta promover otra (la pausa
de transporte no se ve afectada).

Verificado en vivo (OBS 32.1.1, plugin recompilado e instalado, 4 mp3 reales simultáneos en
el bus main): log SIN "duplicate name" y SIN buffering creciente (solo un transitorio de
arranque de 85 ms que no crece); usuario confirma a vista "ya no salen los unassigned" y a
oído "suena todo por main" limpio.

## Bug 2 — UI se rompe al dar GO (reporte del usuario) [RESUELTO 2026-07-07]

Síntoma del usuario: al dar GO en el dock, "se empiezan a duplicar los campos de las
opciones poniendo 2, y clerar, decenas de ellos y círculos de estado, y pone reconnecting".

Root cause (confirmado por instrumentación CDP del CEF vivo):
- `go()` avanza el playhead a la cue de vídeo; el inspector renderiza sus campos `number`
  `x`/`y`/`rotation`, cuyo descriptor del plugin serializa `extra: null` (props sin
  constraints min/max — verificado en `/api/descriptors`).
- `Field` (inspector.js) tenía `extra = {}` como default de parámetro, que en JS solo cubre
  `undefined`, NO `null`. Con `extra: null`, la línea `min=${extra.min}` lanza
  `TypeError: Cannot read properties of null (reading 'min')` en pleno diff de preact.
- Una excepción lanzada a mitad del diff corrompe el árbol vdom de preact; cada
  `cue_progress` siguiente falla con `DOMException: insertBefore ... not a child of this
  node` y, en vez de reconciliar, ACUMULA nodos → los inputs crecían 21→854 en ~12s
  (la "duplicación de campos"); el SSE colapsa → "reconnecting".

Por qué no reproducía offline: el `dev_server.py` daba `extra: {}` (no `null`) a esas props,
enmascarando el bug. Solo el plugin real emite `null`.

Fix (`host/data/ui/inspector.js`, misma clase de bug en 3 sitios, alineado con spec 3b §C
"descriptor desconocido → mostrar, nunca romper"):
- `Field`: `const ex = extra || {}` en vez del default de parámetro; usa `ex.min`/`ex.max`.
- caso `enum`: `prop.extra?.values`.
- caso `file`: `prop.extra?.filters`.

Verificado en el mismo CEF que reproducía: tras el fix, DOM estable (total 182, inputs 26,
inspFields 23) durante todo el GO + progreso, 0 errores de consola. Reproducción y
verificación con un cliente CDP puro en node (`scratchpad/live_probe.mjs`) atacando el dock
en `:9222`, disparando GO por click sintético en el botón real.

Hardening pendiente (secundario, no bloqueante): una sola excepción en un componente
corrompe todo el árbol de preact y cascada en duplicación ilimitada. Un error boundary o
try/catch en `draw()` contendría cualquier throw futuro (principio "el show nunca se
detiene por un error"). Y opcional por consistencia: que el descriptor C++ emita `{}` en
vez de `null` para `extra` sin constraints.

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

- `spectra-poc.dll` (`%ProgramData%\obs-studio\plugins\spectra-poc\`): sigue cargando en
  paralelo (bridge :42839, su propio dock). Decisión del usuario (sesión 16): NO desinstalar
  de momento, se mantiene por si hacen falta más pruebas. Archivar antes de borrar cuando
  toque.
