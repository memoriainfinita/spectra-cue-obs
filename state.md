---
created: 2026-07-01
last_updated: 2026-07-10
---

# plugin spectra v0 — State

## Goal

- Clon de QLab para OBS, open source
- Motor de cues genérico: audio, vídeo, imagen, control
- Extensible: posibilidad de añadirle plugins que hagan cosas extras
- Enfoque: **plugin nativo de OBS** (idea inicial), no HTMLs con obs-websocket

## Origin

- Proyecto anterior: `DOCS/CODING GIT/plugin OBS/` — Jamming Sessions + panel de audio sobre obs-websocket/BroadcastCustomEvent. Funciona, queda como referencia (no tocar)
- Decisión previa (plugin OBS, sesión 58): reescritura limpia copiando el diseño; jamming se dejó sin bugs
- Lecciones destiladas del proyecto anterior: `plugin OBS/docs/auditoria-jamming.md`
- Patrones validados (waveform, CEF, message bus): `plugin OBS/state.md` → Architecture

## System

- OBS Studio 32.1.1
- Windows 10 Pro

## Build

CMake no está en el PATH de la sesión: anteponer `C:\Program Files\CMake\bin`.
El CWD de la shell puede variar entre llamadas: usar rutas absolutas o `-S`/`-B` explícitos.

### Tests (core y host, sin OBS ni Qt)

- Core: `cmake -S core -B core/build` + `cmake --build core/build --config Debug`.
  Ejecutar `core\build\Debug\spectra-core-tests.exe`.
- Host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`.
  Ejecutar `host\build\Debug\spectra-host-tests.exe`.

### Plugin OBS (spectra-obs.dll)

Reusa los deps ya descargados de la PoC en `poc/.deps/`: obs-studio 31.1.1 + obs-deps/qt6
prebuilt 2025-07-11; configs de libobs/obs-frontend-api en `poc/.deps/cmake`. Se compila
contra 31.1.1 y carga en el OBS 32.1.1 de Steam (validado, igual que la PoC).

Configurar (rutas absolutas; `<repo>` = raíz del proyecto):

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" \
  -D BUILD_SPECTRA_PLUGIN=ON \
  -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
```

Compilar: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Salida: `host/build-plugin/RelWithDebInfo/spectra-obs.dll`

El target `spectra-obs` está gated por `BUILD_SPECTRA_PLUGIN` (OFF por defecto), así el build
de tests no toca OBS/Qt. `plugin_main.cpp` incluye los headers de core/host ANTES que Qt: la
macro `emit` de Qt choca con el método privado `Engine::emit`.

### Instalación en OBS

`%ProgramData%\obs-studio\plugins\spectra-obs\` con `bin\64bit\spectra-obs.dll` + `data\`
(test-show.spectra, panel.html, audio\beep.wav, locale\en-US.ini). Cerrar OBS antes de
recopiar (el dll queda bloqueado mientras OBS corre).

## TODO

- [x] Plan de investigación: métodos para crear el plugin — `docs/plan-investigacion.md`
- [x] Ejecutar la investigación → hallazgos en `docs/investigacion-hallazgos.md`
- [x] Investigación 2 (QLab, vídeo, mercado) — hallazgos en `docs/investigacion-hallazgos-2.md`; C–F del plan quedan para la PoC y código de referencia
- [x] PoC: dock con HTML + botón que dispara un sonido — superada, resultados en `docs/poc-resultados.md`, código en `poc/`
- [x] Diseñar el plugin y sus capacidades (brainstorming) — `docs/diseno.md`
- [x] Plan de implementación a partir del diseño — plan 1 (spectra-core) en `docs/superpowers/plans/2026-07-04-spectra-core.md`
- [x] Ejecutar plan 1 inline con superpowers:executing-plans — completado, 18 commits, 386 asserts en verde
- [x] Plan 2 escrito: host OBS + audio cue (slice vertical) — `docs/superpowers/plans/2026-07-05-spectra-host-audio.md`; revisado y con huecos corregidos. Pendiente de ejecutar inline en sesión siguiente
- [x] Ejecutar plan 2 inline (executing-plans), directo en master — 10 tareas, 11 commits. Pendiente solo el smoke-test manual del plugin (`docs/smoke-test-audio.md`)
- [x] Smoke-test del audio cue: plugin construido, instalado y validado en OBS 32.1.1 vía botones del dock. Resultados en `docs/smoke-test-audio.md`. Slice de audio cerrado
- [x] Plan 2b: cue-types de vídeo e imagen — ejecutado inline (10 tareas, 11 commits), suites en verde (host 154, core 393) y smoke-test en OBS validado por log + vista/oído. Resultados en `docs/smoke-test-video-image.md`
- [x] Plan 3a ejecutado inline (10 tareas, 16 commits): bridge HTTP+SSE con token + UI
  de ejecución Preact servida por el plugin. Smoke-test superado (API por curl + manual
  del usuario), resultados en `docs/smoke-test-bridge-ui.md`
  - [x] 3b: edición + buses de audio — plan de 15 tareas ejecutado inline (14 de código,
    16 commits, suites en verde core 486 / host 396, plugin compilado e instalado).
    Dos bugs del smoke cerrados en sesión 16 (UI en GO, audio del bus). Sesión 17: bugs de
    UX de volumen y rate corregidos (ver History sesión 17); el usuario recorrió el checklist
    manual completo, incluido el ciclo de archivo (new/save/open show), todo OK. **3b cerrado.**
  - [ ] 3c troceado (decisión sesión 19): relink → cart → timeline. Reordenado en sesión 22:
    timeline antes que cart (el cart es capa de UI, no core; "cart como plugin" chocaría con que
    hoy la extensibilidad solo cubre cue-types, no superficies de UI — verificado en `diseno.md`)
    - [x] 3c-1 media import (copiar-al-importar): 7 tareas TDD ejecutadas inline (sesión 21),
      10 commits. Smoke-test en OBS superado (`docs/smoke-test-media-import.md`), usuario
      confirmó todo OK. Dos arreglos surgidos del smoke: resync tras guardar (showPath) y
      Save As crea carpeta por proyecto. **3c-1 cerrado**
    - [x] 3c-3 editor timeline: 7 tareas TDD ejecutadas inline (sesión 23), commit por tarea.
      Opción B (contexto por selección o reproducción viva), panel con pestañas, arrastre
      mover/redimensionar. Smoke en OBS superado (`docs/smoke-test-timeline.md`). Dos mejoras
      del smoke: etiqueta del bloque con nombre/archivo y handle izquierdo (recorta inicio).
      **3c-3 cerrado**
    - [ ] 3c-3b media in-point (audio/vídeo): Tasks 1-2 ejecutadas y commiteadas (param plumbing +
      seam `seek_media`; host 435→441). **Task 3 (PoC del seek en OBS) = GATE NO SUPERADO** (sesión 24):
      el seek no aterriza en el backend real. Cuatro intentos documentados en `docs/poc-media-in-point.md`
      (set_time inmediato = no-op; media_started no dispara con `restart_on_activate=false`; el reap del
      bus se arregla con `restart_on_activate=false`). El 4º intento (reintento de set_time por tick) NO se
      validó: **BSOD** (BugCheck 0xA, fallo de driver) durante el martilleo de OBS; revertido por cautela.
      Master compila y las suites verdes; `RealObsBackend::seek_media` es un `set_time` que aún no aterriza.
      **Próxima sesión: diseñar el disparo del seek sin martilleo (poll de `OBS_MEDIA_STATE_PLAYING` o señal
      `media_play`, one-shot), luego Tasks 4-6.** El revisor de plan formal sigue sin correr (hecho inline)
    - [ ] 3c-2 cart (rejilla de botones + layout en el .spectra) — como vista web incorporada,
      no como plugin (decisión sesión 22)
- [ ] Timeline seek (scrubbing): clic en la regla para mover el playhead. Diferido en sesión 23
  (petición del usuario). Necesita `Engine::seek_group` (recolocar acumulador + seek/start/stop
  por hija), `CueInstance::seek` → `obs_source_media_set_time`, comando `seek_cue` en el bridge y
  clic en la regla en la UI. Slice propio con spec
- [ ] Loop desde el in-point: hoy el loop reinicia desde 0 del archivo cada vuelta (limitación de
  `looping` nativo de ffmpeg_source, sin hook por vuelta). Aceptado en v1 del in-point (slice 3c-3b);
  implementar bien más adelante (petición del usuario, sesión 23)
- [ ] Editor de clip de audio (inspiración Reaper): con un audio seleccionado (no un grupo),
  una pestaña junto a Buses (como Timeline) con la **onda en grande**. Controles: acortar por
  ambos lados (in-point/out-point), fades in/out, loop start y release, y a futuro **keypoints
  de automatización** de volumen y estéreo. Anotado sesión 23. El in-point de audio/vídeo
  (slice actual) es el primer ladrillo. Slice propio con spec; la onda reusa el patrón validado
  del proyecto anterior (`plugin OBS/state.md` → Architecture)
- [x] Play/pause/stop por fila (mini-transporte por cue): `play_cue`/`pause_cue`/`resume_cue`
  en el bridge, play = trigger direct (no apila). Sesión 18, validado en OBS
- [ ] Documentar el backend y sus capacidades (ObsBackend / RealObsBackend / bridge / cue-types) para referencia rápida en futuras sesiones — revisar contra el código real, no contra los planes
- [ ] Plan 4: control externo (triggers, cues de integración)
- [x] Refinamiento posible (audio + video): cue sin matriz → track_mask 0. Resuelto por diseño en el spec de 3b: el routing deja la cue y pasa a los buses; la matriz de niveles desaparece de los params
- [x] Limitación de ffmpeg_source (revisión 2026-07-05): `speed_percent` es entero 1-200, así que el rate 0.03-33 del diseño degrada a 0.01-2.0 (clampeado en `RealObsBackend`); y no existe setting de preserve_pitch (la velocidad altera el tono). Sesión 17: la UI restringe el rango — descriptor `rate` renombrado "Speed (1 = normal)" con min 0.1 / max 2.0. `preserve_pitch` sigue sin efecto real, anotado como pendiente
- [x] `preserve_pitch` no tiene setting real en ffmpeg_source: la casilla no hacía nada. **Quitada del inspector** (sesión 20). Buscar otra vía (filtro/plugin de audio) queda pendiente si se quiere pitch real
- [ ] `play_count` finito (N>1): diferido desde plan 2. Hoy la UI solo ofrece Loop (bool); el motor sigue sin "reproducir N veces" (ffmpeg_source no lo soporta). Retomar solo si se necesita repetición finita real

## History

### 2026-07-01 — Sesión 1: Arranque

Carpeta creada. Decisión del usuario: empezar fresco con plugin nativo en lugar de continuar con HTMLs. El proyecto `plugin OBS` queda como consulta de lo que funcionó.

Plan de investigación escrito (`docs/plan-investigacion.md`) tras búsqueda web previa. Hallazgos que moldearon el plan: browser-panel API de obs-browser usable por plugins de terceros (vía híbrida nativo+UI web), obs-soundboard como proyecto de referencia prioritario, Vendor API de obs-websocket como mecanismo de extensibilidad, scripting Lua/Python pre-descartado (sin docks reales).

### 2026-07-01 — Sesión 2: Investigación ejecutada

Hallazgos en `docs/investigacion-hallazgos.md`. Decisión recomendada: vía híbrida
(motor nativo C++ + UI en browser panel vía obs_browser_init_panel, patrón en
producción por Aitum/StreamElements). Hallazgo central: audio sin escena vía
obs_set_output_source (obs-soundboard, canal 63; MAX_CHANNELS=64). Gap: canal
JS→C++ no existe en la panel API, hay que construirlo. SQA descartado (muerto 2017).

Investigación 2 ejecutada (`docs/plan-investigacion-2.md` → `docs/investigacion-hallazgos-2.md`):
modelo de cue de QLab v5 documentado (pre/post-wait, continue modes, fades, matriz de
niveles, stages); vídeo sobre programa confirmado vía canales de salida 7+ (patrón
Downstream Keyer); mercado libre — no existe QLab para OBS, demanda registrada en
ideas.obsproject.com (oct 2025). Decidido: PoC antes del brainstorming (dock HTML +
botón + sonido) para validar toolchain, browser panel, audio sin escena y canal JS→C++.

### 2026-07-02 — Sesión 2 (cont.): PoC superada

Toolchain instalado (Build Tools 2022 + SDK 22621 + CMake 4.3.3, winget). Plugin
`spectra-poc` (código en `poc/`, sobre obs-plugintemplate) compila y carga en el OBS
32.1.1 de Steam. Validado: dock CEF de terceros (panel API v3, window.obsstudio
presente), audio sin escena (canal 62, en mixer, retrigger fiable), imagen sobre
programa (canal 61, toggle), JS→C++ vía HTTP local (round-trip 6.4 ms). Vía híbrida
confirmada como arquitectura. Resultados: `docs/poc-resultados.md`. Instalación de
plugin en `%ProgramData%\obs-studio\plugins\`.

Segunda ronda de PoC: multi-voz (3 voces simultáneas, canales 58-60), fade por rampa
(QTimer + obs_source_set_volume, sin saltos), diálogo de archivo nativo desde el bridge
(QFileDialog devuelve ruta real), vídeo mp4 en loop sobre programa (canal 56, fluido,
con audio). Todos los supuestos técnicos del motor validados.

### 2026-07-04 — Sesión 3: Diseño

Brainstorming completado, diseño aprobado por secciones → `docs/diseno.md`. Principios
declarados por el usuario: app universal y robusta, sin lógica MVP ni criterios
comerciales; recomendar siempre lo mejor para la app. Decisiones: todo es plugin
(cue-types propios y ajenos con la misma API), motor agnóstico (spectra-core C++ puro
sin OBS, reloj inyectado, testeable sin OBS), modelo de cue QLab v5 + next actions y
categorías de LiSP, groups con 4 modos incluido timeline (requisito de primera clase),
show file JSON versionado con guardado atómico, UI web sin estado propio (list,
timeline, inspector, cart, transporte), regla de robustez "el show nunca se detiene
por un error", control externo vía triggers y cues de integración.

Revisión de huecos del spec a petición del usuario: 13 encontrados y resueltos en
`docs/diseno.md` — parámetros de cue-types de media (sección 1b), retrigger por cue,
lista activa, número único, fade in/out propio, pool de canales, z-order, undo/redo
en el core, relink de media, semántica de pausa, settings de app vs show. Decisiones
del usuario: licencia GPL-3.0 para todo (core incluido), UI en inglés con strings
externalizados.

Segunda pasada de huecos: 12 más, resueltos en el spec. Serios: callbacks plugin→core
(on_finished/on_progress/on_error, sin los que "trigger after end" no funciona) y
seguridad del bridge (token de sesión, sin CORS wildcard — el `*` de la PoC dejaba
disparar cues a cualquier web local). Quedan dos supuestos técnicos a verificar en
código antes del plan: geometría de vídeo vía escena privada por cue, y mapeo de la
matriz de niveles a tracks de OBS + monitoring.

PoC ronda 3: los dos supuestos validados (endpoints /geom y /audiomix). Geometría vía
escena privada + transform + filtro de opacidad, en canal 55; ruteo con
obs_source_set_audio_mixers y set_monitoring_type, canal 54. Bug resuelto por log:
`color_filter` v1 trunca opacity double a int 0 (invisible); usar `color_filter_v2`
(float 0-1). Spec sin supuestos pendientes; listo para el plan de implementación.

### 2026-07-04/05 — Sesión 4: Plan de implementación de spectra-core

Decisión: 4 planes secuenciales por subsistema (core / host OBS / bridge+UI / control
externo). Plan 1 escrito con superpowers:writing-plans →
`docs/superpowers/plans/2026-07-04-spectra-core.md`: 18 tareas TDD con commit por
tarea. Toolchain decidido: C++17, CMake >=3.28 (convenciones del obs-plugintemplate),
Catch2 v3 y nlohmann/json vendorizados en `core/third_party/`.

Revisión de huecos a petición del usuario: 13 encontrados y resueltos en el plan.
Serios: ids con semilla de sesión (colisión entre sesiones), EventBus thread-safe,
Engine::load_show, TriggerMode::direct para el cart (sin next actions), pausa por cue
que congela sus waits (Timeline::suspend por owner), CueType::duration_of +
Engine::cue_duration, EngineSnapshot para resync de UI. Medios: restart corta en seco,
doble panic corta en seco, Show::duplicate_numbers, semántica post-removal de MoveCue.
Documentados: duration_override ignorado en groups, timer de autosave en el host.

Decisión de ejecución: plan 1 se implementa inline (executing-plans) en sesión nueva.

### 2026-07-05 — Sesión 5: spectra-core implementado (plan 1)

Plan 1 ejecutado inline con superpowers:executing-plans, directo en master (decisión
del usuario), un commit por tarea. Las 18 tareas completadas y en verde: 386 aserciones
en 106 casos de test. Toolchain: CMake en `C:\Program Files\CMake\bin` (no está en el
PATH de la sesión; hay que anteponerlo). Build: `cmake -S core -B core/build` +
`cmake --build core/build --config Debug`; tests en `core\build\Debug\spectra-core-tests.exe`.

Estructura entregada en `core/`: CueNumber, Clock+Timeline (con pausa global y suspend
por owner), EventBus thread-safe, contrato CueType+registry+Curve, modelo Cue, Engine
(instancias vivas, retrigger, secuenciador con pre/post-wait y next actions, 4 modos de
grupo, fades y fade-out, panic con fade, pausa global/por-cue, preview, robustez con
cue_broken/validate_all/log/snapshot, edición y borrado en vivo), undo/redo por comandos,
show file JSON versionado con migraciones, persistencia atómica (save/load/autosave/bak/
recovery, media relativa) y EngineThread con cola de comandos.

Tres bugs latentes en los tests del plan corregidos durante la ejecución (use-after-free
por leer FakeInstance tras el reaping, y una referencia colgante tras erase): se
robusteció el doble de test `FakeCueType` con un proxy que reenvía a un registrador
persistente, y se ajustaron dos asserts para observar antes del reaping / capturar id
antes de borrar. Un bug real de implementación arreglado: el guard de fin inmediato en
`Engine::begin` finalizaba los cue de fade (sin media propia) antes de su timer; se
excluyó el tipo `"fade"`.

Siguiente: plan 2 (host OBS + cue-types de media) se escribirá en sesión posterior con
el core real delante, según lo decidido.

### 2026-07-05 — Sesión 6: Plan 2 (host OBS + audio cue) escrito

Repaso enfocado del contrato del core antes de planificar (CueType/CueInstance, API
del Engine, callbacks plugin→core, EngineThread). Hallazgo bloqueante: los callbacks
(`on_finished`/`on_progress`/`on_error`) se ejecutaban en el hilo de quien los dispara
(en OBS, el hilo del source al terminar la media), mutando el estado del Engine fuera de
su hilo. Además `tick()` no tiqueaba las instancias, necesario para conducir fades y
progreso con el reloj (que congela en pausa).

Dos decisiones del usuario (AskUserQuestion): (1) costura `ObsBackend` — los cue-types
dependen de una interfaz abstracta, así la lógica se testea contra un backend falso sin
OBS, como el core; solo una impl fina real toca libobs y va a smoke-test manual. (2)
Slice vertical: plan 2 = host + audio cue; vídeo e imagen a un plan 2b.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-05-spectra-host-audio.md`:
10 tareas TDD (8 con tests automáticos sin OBS, 2 de smoke-test manual). Dos toques al
core: `Engine::set_marshaler` (marshaling de callbacks a la cola del EngineThread) y
`CueInstance::update(now)` (heartbeat por tick). Host nuevo en `host/`: interfaz
`ObsBackend` + `FakeObsBackend`, `ChannelPool`, `AppSettings`, mapeo de matriz de niveles
a máscara de tracks, `AudioCueType`/`AudioCueInstance` (start/stop con canal, fade ramp,
progreso), `RealObsBackend` (libobs) y entry del plugin con arnés temporal de smoke-test
(show empaquetado + hotkey GO, sin bridge hasta plan 3).

Revisor de plan (pre-autorizado): 5 blockers técnicos corregidos, el más grave que el
marshaler no se cableaba en producción. A petición del usuario, segunda caza de huecos:
corregidos T1 (`play_count` inflaba la duración sin reproducirse — semántica 0=loop / otro=una vez),
T2 (`validate` no comprobaba existencia del archivo — ahora sí, con `std::filesystem::exists`),
T3 (cue en loop disparaba `next_action` en cada vuelta vía `media_ended` — no se cablea
`on_ended` en loops), D1 (fade_in va en la instancia, no en el core: su destino es el
volumen maestro del cue-type), D2 (retrigger recrea el source — aceptado y documentado),
y CMake enlaza el target `spectra-core` en vez de re-listar sus fuentes.

Decisión: plan 2 se ejecuta inline (executing-plans) en la sesión siguiente.

### 2026-07-05 — Sesión 7: Plan 2 ejecutado (host OBS + audio cue)

Plan 2 ejecutado inline con superpowers:executing-plans, directo en master, un commit
por tarea (11 commits). Las 8 tareas con tests automáticos en verde; las 2 de libobs
(Tasks 9-10) sin tests, cubiertas por el checklist de smoke-test manual pendiente.

Core (2 añadidos, tests sin OBS): `Engine::set_marshaler` — los callbacks de cue-type
(on_finished/progress/error) se enrutan por un marshaler inyectable; `EngineThread` lo
cablea a su cola antes de arrancar el hilo, así una media que termina en un hilo de OBS
no muta `live_` fuera del hilo del engine. `CueInstance::update(now)` — heartbeat por
tick, llamado en `Engine::tick` para instancias vivas, con media y no pausadas, con el
tiempo del timeline (congela en pausa global). Suite core: 386 -> 393 aserciones.

Host nuevo en `host/` (módulo `spectra-host`, tests sin OBS/Qt, 60 aserciones): costura
`ObsBackend` + `FakeObsBackend`; `ChannelPool` (dinámico, exhaustión = cue roto);
`AppSettings` (JSON, fuera del show); `audio_params` (parseo + mapeo matriz de niveles a
máscara de tracks OBS + volumen maestro, con límite documentado: OBS rutea por source con
máscara de 6 tracks + monitoring, no ganancia por crosspoint); `AudioCueType`/
`AudioCueInstance` (start/stop con canal, ramp de fade por `update`, progreso vía
media_time, fade_in desde silencio en start, supresión de on_finished en loops);
`RealObsBackend` (impl libobs, firmas confirmadas contra la PoC); `plugin_main` (entry con
EngineThread + dock CEF + hotkey "Spectra: GO" como arnés de smoke-test, sin bridge hasta
plan 3). CMake host reusa el target `spectra-core` por add_subdirectory; target de plugin
`spectra-obs` gated por `BUILD_SPECTRA_PLUGIN` (OFF por defecto).

Decisión de diseño durante la ejecución: la media del show de prueba se colocó en
subdirectorio (`audio/beep.wav`) porque un target co-ubicado junto al show se serializa
como nombre pelado, y `is_path_like` (show_io.cpp) lo rechaza, así que no resolvería; un
target relativo con separador sí resuelve contra el directorio del show. Añadido
`test_bundled_show.cpp` (permanente) que carga la fixture hecha a mano y verifica que
parsea a un audio cue armado con media resuelta y existente; cableado con
`SPECTRA_HOST_DATA_DIR` por compile definition.

Toolchain host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`;
tests en `host\build\Debug\spectra-host-tests.exe`. Añadido `host/.gitignore` (build/).

Pendiente: smoke-test manual del plugin (`docs/smoke-test-audio.md`) — construir
`spectra-obs` por el flujo obs-plugintemplate, instalar en `%ProgramData%\obs-studio\plugins\`
y recorrer el checklist. Gatea el cierre real del plan 2.

### 2026-07-05 — Sesión 8: Plugin construido, instalado y smoke-test superado

Build del plugin montado reusando el andamiaje obs-plugintemplate y los deps de la PoC
(`poc/.deps/`, sin duplicar): target `spectra-obs` en `host/CMakeLists.txt` (gated por
`BUILD_SPECTRA_PLUGIN`), `configure_file` de `plugin-support.c`, `browser-panel.hpp` con
AUTOMOC. Receta completa en la nueva sección **Build** de este archivo. dll instalado en
`%ProgramData%\obs-studio\plugins\spectra-obs\` (layout bin\64bit + data, igual que la PoC).
Compilado contra OBS 31.1.1, carga en el 32.1.1 de Steam.

Un bug de build resuelto: la macro `emit` de Qt choca con `Engine::emit`; se incluyen los
headers de core/host antes que Qt en `plugin_main.cpp`.

Debugging del smoke-test (systematic-debugging):
- GO no disparaba nada. Root cause: `load_show` no fija el playhead (no se serializa) y
  `go()` no-opea con playhead vacío. Fix en el arnés: seleccionar la primera cue al cargar.
- Segundo síntoma: sonaba una sola vez. Root cause: GO avanza el playhead y con una cue lo
  deja vacío. Fix: el arnés re-arma el playhead al final de la lista (wrap).
- Monitoring: la cue salía con `monitoring: none`, inaudible directo en OBS sin grabar. Se
  cambió la fixture a `monitor_and_output` (OBS tiene dispositivo de monitor "Por defecto").

A petición del usuario, en vez de asignar hotkeys se añadieron **botones en el dock**
(GO/PAUSE/PANIC) vía un servidor HTTP local (patrón validado de la PoC, puerto 42840) +
`fetch()` desde `panel.html`. Los hotkeys frontend siguen registrados como alternativa.
Andamiaje throwaway; el plan 3 lo sustituye por el bridge real con token.

Validado end-to-end contra OBS real (eventos por log + audio confirmado por el usuario):
arranque, retrigger/restart, pausa global (congela/reanuda) y panic con fade. La fixture de
prueba se cambió a `loop.wav` (sostenido) para poder oír fade y pausa. Suite de tests sin
OBS sigue verde (core 393, host 60). Pendientes del checklist que requieren la UI del plan 3:
duración mostrada (probe_duration) y pool-exhausted en vivo (ya cubierto por unit test).

### 2026-07-05 — Sesión 9: Plan 2b (vídeo + imagen) diseñado y planificado

Brainstorming acotado a las semánticas de geometría (el resto de params ya estaba en
`docs/diseno.md` §1b). Cuatro decisiones del usuario (AskUserQuestion): fade del vídeo acopla
opacidad + audio en la misma rampa; imagen con auto-fin + next action al agotar su duración;
set completo de geometría en 2b; y —recomendación pedida— extraer la maquinaria compartida
del audio cue en vez de duplicar. Se resolvió no separar imagen y vídeo: comparten la
geometría (escena privada + `color_filter_v2`), que es el grueso nuevo; el corte limpio cae
entre "media+geometría" y lo ya hecho, no entre imagen y vídeo.

Spec escrito → `docs/superpowers/specs/2026-07-05-spectra-video-image-design.md`, cerrado tras
tres pasadas de huecos: inline, revisor en contexto separado (10 hallazgos, todos verificados
contra el código antes de plegarlos), y consistencia con el proyecto. Decisión de diseño
clave, corrigiendo al revisor tras verificar el engine: la duración de la imagen se guarda como
`duration_override` del cue y el engine conduce el fin (`engine.cpp:168-176`, consciente de
pausa global y por-cue vía `timeline_.suspend`), así la instancia no lleva timer y no puede
fugar tiempo en pausa. Otras decisiones: fill mode `fit` por defecto, anchor de 9 puntos,
transform/fill delegados a los `bounds_type` nativos de OBS (no reimplementados), `GeometryParams`
(struct puro) junto a `obs_backend.h` para no arrastrar `cue.h` a la costura. `duration_override`
se serializa (`show_io.cpp`), la duración de imagen persiste.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-05-spectra-video-image.md`:
10 tareas TDD (8 con tests automáticos contra `FakeObsBackend`, 2 de libobs a smoke-test).
Estructura: extraer `FadeRamp` (valor puro) + `MediaPlayback` (canal+source+volumen, arranque
partido en create/attach para inyectar geometría antes del canal) del audio cue sin regresión;
`GeometryParams` + parser; 3 virtuales nuevas en `ObsBackend` (`create_image_source`,
`set_geometry`, `set_opacity`) con handle uniforme = source interno y wrapper privado en el
backend; `VideoCueType` (fade acoplado opacidad+volumen, `volume` solo-audio como alternativa);
`ImageCueType` (sin media, fin por el engine); `RealObsBackend` libobs; registro; fixture del
show con un vídeo y una imagen (media en subdirs `video/`/`image/` por `is_path_like`); checklist
de smoke-test cuyo primer ítem verifica la asunción no probada (audio del vídeo ruteado a través
de la escena privada — la PoC probó geometría y ruteo por separado, nunca juntos).

Revisor de plan (pre-autorizado) verificó cada aserción contra el código real y confirmó
no-regresión del audio; 3 arreglos aplicados: forward-declare `struct obs_scene_item` (el tag
`obs_sceneitem` no casaba con el retorno de `obs_scene_add`), guard de progreso en pausa en
audio/vídeo (paridad con el original), y limpieza del comando de test de la Task 1. Trazado
directo posterior del `Engine::tick` (`engine.cpp:21-29`) confirmó que `update()` se llama en
instancias con `media && !paused && state != done`, lo que conduce fades y opacidad.

Decisión: plan 2b se ejecuta inline (executing-plans) en la sesión siguiente.

### 2026-07-05 — Sesión 10: Plan 2b ejecutado (vídeo + imagen)

Plan 2b ejecutado inline con superpowers:executing-plans, directo en master, un commit
por tarea (11 commits). Las 8 tareas con tests automáticos en verde; las 2 de libobs
(Tasks 7-8) sin tests, cubiertas por el smoke-test. Suites: host 60→154 aserciones,
core 393 sin cambios.

Extraído del audio cue sin regresión: `FadeRamp` (interpolación pura sobre el reloj del
engine, congela en pausa vía reseat) y `MediaPlayback` (canal + source + volumen con fade;
arranque partido create/attach para inyectar geometría antes del canal). `GeometryParams`
(struct puro en `obs_backend.h`, sin arrastrar `cue.h` a la costura) + parser con anchor de
9 puntos y fill fit/fill/stretch. Tres virtuales nuevas en `ObsBackend`
(`create_image_source`/`set_geometry`/`set_opacity`), con el `FakeObsBackend` grabando
geometría/opacidad y un flag de orden (geometría antes que canal). `VideoCueType` (fade
acoplado opacidad+volumen a la misma rampa; volume-only como alternativa) e `ImageCueType`
(sin media; el fin lo conduce el engine vía `duration_override`, sin timer en la instancia).
`RealObsBackend` libobs: image_source, escena privada + `color_filter_v2`, `set_output_channel`
apunta el canal a la escena wrapper. Registro de ambos en el plugin.

Dos correcciones durante la ejecución, ambas huecos del plan: (1) `image_cue.h` no arrastraba
`spectra/cue.h`, así que declaraba sus métodos con el forward-decl `class Cue` de `cue_type.h`
mientras el test veía `struct Cue` — mangling distinto, externos sin resolver; se añadió el
include al header (los hermanos lo traían por transitividad vía `audio_params.h`). (2) media del
show generada con ffmpeg: `clip.mp4` (testsrc + tono 440 Hz, para probar ruteo de audio del
vídeo) y `still.png` (copia de `poc/data/overlay.png`), en subdirs `video/`/`image/` por
`is_path_like`.

Smoke-test en OBS 32.1.1 (spectra-obs.dll construido contra libobs 31.1.1, instalado en
`%ProgramData%`, conducido por el servidor HTTP del arnés en 42840). Confirmado por log: carga,
show de 3 cues, GO dispara los 3 cue-types sin cue_broken/error, la escena privada del vídeo se
crea y se rutea, la imagen auto-finaliza vía `duration_override` a los 5.01 s exactos, PANIC
detiene audio+vídeo con teardown limpio de la escena privada. Confirmado por el usuario a
vista/oído: geometría (escala/rotación/opacidad) sobre programa, **audio del vídeo audible a
través de la escena privada** (el único supuesto que la PoC no había probado junto con la
geometría), fades acoplados, congelación por pause, z-order por canal. Slice de vídeo+imagen
cerrado.

Siguiente: plan 3 (bridge + UI web).

### 2026-07-05 — Sesión 11: Revisión de los planes 2 y 2b

Revisión a petición del usuario (las sesiones se ejecutaron con Opus) buscando contenido
inventado o relleno. Ambos planes verificados contra la realidad: suites recompiladas y
ejecutadas (core 393 / host 154, cifras exactas de state.md), checklists de smoke-test
contrastados línea a línea con los logs reales de OBS (sesión 8: retrigger/pausa/panic;
sesión 10: 3 cue-types, imagen auto-finaliza a 5.010 s por `duration_override`),
`still.png` confirmado copia byte a byte de `poc/data/overlay.png`, marshaler cableado en
producción (`engine_thread.cpp:9`), tests conductuales. Sin invenciones ni relleno.

Arreglos aplicados (suites en verde, plugin recompilado e instalado):
- Race use-after-free en `RealObsBackend::release_source`: se borraba el `EndedCtx` sin
  desconectar el signal `media_ended`; ahora `signal_handler_disconnect` antes de liberar.
- `speed_percent` clampeado a 1-200 (entero en ffmpeg_source; se enviaba rate*100 double).
- `preserve_pitch` documentado como inaplicable (sin setting en ffmpeg_source) → TODO.
- Miembro muerto `cb_` eliminado de `ImageCueInstance`.
- Comentario erróneo en `test_video_cue.cpp` y ruta errónea en `smoke-test-audio.md`.

Notado sin cambio: `media_restart` sin llamadores (retrigger recrea la source, D2); el
`panic()` posteado en `obs_module_unload` puede descartarse al parar el hilo (limpieza
real por destructores).

### 2026-07-06 — Sesión 11 (cont.): Plan 3a diseñado y planificado

Plan 3 troceado en 3 slices verticales (decisión del usuario): 3a bridge + UI de
ejecución, 3b edición, 3c timeline + cart + relink. Decisiones del brainstorming
(AskUserQuestion): transporte HTTP + SSE sobre el QTcpServer del patrón PoC (sin
Qt6WebSockets en los deps prebuilt, verificado); UI Preact + htm vendorizados sin build
step (MIT, compatible GPL-3.0), servida por el propio bridge (mismo origen, sin CORS,
módulos ES no cargan por file://); protocolo expone solo lo que 3a consume; playhead a
la primera cue tras open_show (conducta QLab).

Spec escrito → `docs/superpowers/specs/2026-07-06-spectra-bridge-ui-design.md`, cerrado
tras revisor en contexto separado (10 hallazgos plegados; los serios: mecanismo de
respuesta a través del EngineThread —post es fire-and-forget—, SSE nunca escribe desde
el hilo del engine, vendor bajo data/ui/ porque el despliegue solo copia data\) y
segunda caza de huecos a petición del usuario (8 más; serios: cache de probe_duration
—cada snapshot creaba N sources ffmpeg síncronas en el hilo del engine—, orden
SSE→snapshot→replay con eventos idempotentes, path traversal en estáticos). Decisión de
la caza: arranque en frío real, sin auto-load del show empaquetado.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-06-spectra-bridge-ui.md`:
10 tareas TDD — 5 de capa de protocolo en C++ puro con tests (parser HTTP incremental,
router/token/estáticos confinados, comandos sobre Engine real, frames SSE + throttle,
snapshot compuesto), 2 de UI (shell + app Preact) validadas en navegador contra
`host/tools/dev_server.py`, transporte Qt `BridgeServer` (a smoke-test), recableado de
plugin_main (arnés fuera, hotkeys a comandos puros del engine) y checklist de smoke.
Revisor de plan: sin blockers; corregido el buffer de eventos del resync (el paso 3 del
contrato no estaba implementado; cue_progress ahora auto-repara filas), MIME del dev
server en Windows, frontera de separador en el confinamiento de estáticos, consumidores
UI de stop_cue/preview_cue (botones por fila), y contrato de vida del BridgeServer en
el unload (shutdown → join del engine → delete).

Decisión: plan 3a se ejecuta inline (executing-plans) en la sesión siguiente.

### 2026-07-06 — Sesión 12: Plan 3a ejecutado (bridge + UI de ejecución)

Plan 3a ejecutado inline con superpowers:executing-plans, directo en master, un commit
por tarea (16 commits en total). Las 5 tareas de protocolo puro en verde por TDD
(parser HTTP incremental, router/token/estáticos confinados, comandos sobre Engine,
frames SSE + throttle 10 Hz por cue, snapshot compuesto); suite host 154→228. UI shell
+ app Preact verificadas renderizando en Chrome headless contra `host/tools/dev_server.py`
(SSE infinito bloquea `--dump-dom`; se usó una variante desechable con SSE finito en
scratchpad). `BridgeServer` Qt compilado solo en el plugin; `plugin_main` recableado
(arnés del 42840 y `panel.html` fuera; hotkeys ahora comandos puros del engine; dock CEF
apunta a la URL del bridge con token inyectado).

Smoke-test (checklist en `docs/smoke-test-bridge-ui.md`): la parte API conducida por
curl contra el OBS vivo (403 sin token, 404 traversal, arranque en frío, open_show con
playhead a la primera cue, GO/pause/resume/panic/select/preview/stop, SSE completo);
la parte visual validada por el usuario ("funciona todo ok").

Tres fixes reales salieron del smoke:
- Probe de duración: `obs_source_media_get_duration` sobre una source privada recién
  creada siempre lee 0 (ffmpeg_source no abre el archivo hasta activarse). Sustituido
  por `avformat_open_input` directo (mismo FFmpeg que OBS carga; `avformat.lib` de los
  deps prebuilt), con cache por archivo. El síntoma también destapó que ambos cues de
  media de la fixture eran loops (sin duración finita por diseño); el vídeo del show de
  prueba ahora reproduce una vez.
- Panic en pausa no hacía nada (el fade-stop vivía en timers suspendidos por la pausa
  global) y GO en pausa arrancaba la cue sonando con el transporte en pausa. Adoptada
  la semántica de QLab (verificada en su documentación, decisión del usuario):
  `pause_all` pausa por-cue sin congelar el reloj del transporte; GO durante pausa
  arranca normal; panic corta en seco las pausadas, funde las corrientes y limpia el
  estado de pausa. Core 393→408 aserciones.
- A petición del usuario: sin menciones a QLab en comentarios de código (los docs las
  mantienen).

Siguiente: plan 3b (edición).

### 2026-07-06 — Sesión 13: Diseño de 3b (edición + buses de audio) y gate PoC

Brainstorming de 3b. Requisito nuevo del usuario que redefine el audio: buses
persistentes — hoy cada sonido ocupa un canal OBS efímero (20 sonidos = 20 entradas
fugaces, inoperable); un bus agrupa varias cues en una entrada estable que el operador
mutea/rutea, con los volúmenes por cue (y fades) controlados por la app aparte.
Decisiones (AskUserQuestion): buses dentro de 3b (no slice aparte); audio de vídeo
también por bus; visibilidad en mixer a decidir con PoC.

Spec escrito → `docs/superpowers/specs/2026-07-06-spectra-editing-buses-design.md`.
Revisor en contexto separado: 15 hallazgos verificados contra código, plegados (serios:
costura de bus inexistente en `ObsBackend`, reconciliación show↔OBS por `BusManager`,
migración v1→v2 sin hook en el core —los parsers de cue-type aceptan el formato legacy—,
dirty posicional + flag pegajoso, reutilizar `show_edited`, `CommandResult` con payload,
ruta del show en estado de sesión del host, guard force/dirty en open/new). Segunda caza
a petición del usuario: 10 más (pick_file para el inspector, monitoring/tracks dejan de
ser params de cue, bus Main no borrable, recovery nace dirty, número duplicado rechazado,
tipo inmutable por edit_cue).

Gate PoC de la escena-bus (endpoints `/bus`, `/buspulse`, `/busscenevol` en la PoC,
conducidos por curl contra OBS vivo, checks a oído del usuario con música + tono):
**FALLO del check 2** — el volumen de una escena no escala la mezcla de sus hijos, y la
escena no sale en el mixer (audio fantasma, rechazado). Rediseño verificado en la misma
sesión (`/busx`): **source de audio custom registrada por el plugin** como bus — entrada
real y única del mixer (miembros privados invisibles), mezcla interna por
audio-capture-callbacks + `obs_source_output_audio`, volumen por miembro en la mezcla,
fader/mute/tracks/monitoring nativos de OBS. Todos los checks superados. Decisión del
usuario: máster del bus = fader nativo de OBS (espejado en spectra; las automatizaciones
del show no lo tocan). Spec reescrito al mecanismo verificado: audio cues sin canal de
pool, un solo mecanismo de bus para audio y vídeo.

Siguiente: escribir el plan de 3b con writing-plans en sesión nueva y ejecutarlo.

### 2026-07-06 — Sesión 14: Plan 3b escrito y revisado

Plan escrito con superpowers:writing-plans, anclado leyendo el código real →
`docs/superpowers/plans/2026-07-06-spectra-editing-buses.md`: 15 tareas TDD con commit
por tarea. Core (T1-T4): dirty tracking en UndoStack (marcador posicional + flag
pegajoso), modelo Bus + comandos undoables (RemoveBus reasigna `params.bus` a main y lo
restaura en revert), show file v2 con migración v1→v2, transiciones
`show_modified_changed` + evento `bus_level` + `CueType::default_params` + iteración del
registry. Host (T5-T9): costura de bus en ObsBackend/Fake (11 virtuales nuevas), modo
bus en MediaPlayback, BusManager (reconciliación por diff en show_loaded/show_edited,
espejo del fader con supresión durante restore, live_levels para el snapshot), audio y
vídeo por bus (params v2 con migración legacy de `levels`, audio sin canal de pool),
protocolo de edición completo + ciclo de archivo con guards + descriptors + snapshot con
modified/labels/show_path/bus_levels. UI (T10-T12): ciclo de archivo con modal, inspector
por descriptores (commit por campo, inputs no controlados que sobreviven repaints),
toolbar + atajos + panel de buses con fader cúbico. Plugin (T13-T14): source
`spectra_bus` real (mezcla por capture-callbacks + hilo bomba propio; fallback documentado
al clock-member de la PoC), settings del config dir, autosave QTimer, diálogos nativos.
T15: checklist de smoke-test.

Revisor de plan (pre-autorizado, verificó contra código): 3 blockers corregidos — el más
serio, inversión de locks en RealObsBackend (llamadas libobs bajo `bus_mx_` vs el
audio_cb_mutex de los capture callbacks: deadlock al parar una cue sonando; ahora
ninguna llamada libobs corre bajo el lock); fixture de test_bridge_snapshot con el ctor
viejo de AudioCueType (rompía la suite a mitad de plan); includes de libobs en el header
del backend. Más 4 recomendaciones plegadas (show_path en snapshot, deleteCue compartido
por botón y tecla, etc.).

Segunda caza de huecos a petición del usuario (spec vs plan vs código), 8 hallazgos
plegados en ambos documentos: autoría de cues de fade diferida a 3c (sin cue-type
registrado ni descriptor — add_cue la rechazaba de todos modos); `bus_levels` nativos en
el snapshot (los persistidos caducan al mover el fader; una UI que reconecta veía el
valor viejo); renombrar un bus renombra la entrada del mixer (costura `set_source_name`);
group_mode editable en basics del inspector; fader del panel con mapping cúbico de OBS
(posiciones coinciden entre superficies); `show.name` documentado como derivado sin
editor; número auto sobre el show entero (por lista colisionaba entre listas);
limitación de cambio de sample rate con buses vivos documentada.

Decisión: plan 3b se ejecuta inline (executing-plans) en la sesión siguiente.

### 2026-07-06 — Sesión 15: Plan 3b ejecutado (edición + buses)

Plan 3b ejecutado inline con superpowers:executing-plans, directo en master, un commit
por tarea (16 commits: 14 de código + checklist + esta doc). Las 14 tareas de código en
verde; T15 (smoke) es manual y queda pendiente. Suites finales: core 486 aserciones (140
casos), host 396 (94 casos).

Core (T1-T4): dirty tracking en UndoStack (marcador posicional `saved_depth_` + flag
`external_dirty_` pegajoso, con `kUnreachable` cuando un edit mata la rama del redo que
tenía el punto guardado); modelo `Bus` en `Show` + `Add/Edit/RemoveBusCommand` (remove
reasigna `params.bus` a main y restaura en revert, guarda índice original); show file v2
con migración v1→v2 (añade `buses:[main]`, params intactos —migran lazy en los parsers),
conversores de cue expuestos en `show_io.h`; eventos `show_modified_changed`/`bus_level`,
API de modified en el Engine (`show_modified`/`mark_show_saved`/`mark_external_dirty`,
transiciones emitidas en execute/undo/redo/update_cue/remove_cue/load_show),
`CueType::default_params` + `CueTypeRegistry::all()`, main bus en el show por defecto.

Host (T5-T9): costura de bus en `ObsBackend` (11 virtuales) + `FakeObsBackend`; modo bus
en `MediaPlayback` (`create_for_bus`/`attach_to_bus`, pool a puntero para el ctor bus-only,
`set_volume`/`update` rutean a `set_member_gain` cuando hay bus); `BusManager` (reconcilia
show↔OBS por diff en show_loaded/show_edited vía poster al EngineThread, espejo del fader
con supresión durante restore, `live_levels`, fallback a main con warning); audio y vídeo
por bus (params v2 con migración legacy de `levels`→volumen máster, descriptors con
`bus`/`volume` en vez de matriz/monitoring, audio sin canal de pool); protocolo de edición
(`add/remove/edit/move_cue`, `renumber`, `undo/redo` con `CommandResult.data`), ciclo de
archivo (`new/save/open_show` con guards force/dirty, `save_show_on_engine`,
`autosave_on_engine`), ruta `/api/descriptors`, snapshot con `modified`/labels/`show_path`/
`bus_levels`, `sse_frame` con campos de bus, throttle por bus.

UI (T10-T12, validada en Chrome headless contra `dev_server.py` con SSE finito): store/api
con modified/undoLabel/redoLabel/busLevels/descriptors/confirm; transport con New/Open/Save/
Save As, punto de modificado y modal de confirmación; inspector por descriptores (commit
por campo, inputs no controlados keyed por id+valor que sobreviven repaints, widgets
number/bool/string/enum/file/bus, kind desconocido → JSON read-only); toolbar (add por
tipo/grupo, delete con confirm-si-suena compartido con tecla Delete, move up/down/indent/
outdent, renumber modal, undo/redo con tooltips), atajos Ctrl+Z/Ctrl+Shift+Z/Delete
guardando inputs, panel de buses (fader cúbico espejo de OBS, dB, mute, 6 tracks,
monitoring, rename, remove).

Plugin (T13-T14, compilado contra libobs 31.1.1, dll instalado en `%ProgramData%`): source
`spectra_bus` real (registro `obs_register_source`, mezcla por audio-capture-callbacks con
gain por miembro = volumen de la source, hilo bomba propio a 10 ms drenando rings a
`obs_source_output_audio`; regla de lock: ninguna llamada libobs bajo `bus_mx_`); espejo
del fader por signals `volume`/`mute`; `plugin_main` recableado (settings desde el config
dir con escritura de defaults, `BusManager` con poster al EngineThread, panic fade desde
settings, `BridgeServer` con registry/session/buses, autosave QTimer, orden de unload con
timer primero y buses tras el join del engine); `BridgeServer` con diálogos nativos
(open con recovery QMessageBox, save/save-as, pick_file), contexto `BridgeContext` en cada
apply_command, ruta de descriptors.

Dos correcciones durante la ejecución, ambas huecos del plan verificados contra el código:
(1) T9 `remove_bus` — el test esperaba `live_count==0` sin tick, pero `stop` marca la
instancia `done` swithout reap; se añadió `engine.tick()` antes del assert (el reap real
ocurre en el loop del EngineThread). (2) T14 build del plugin — `has_newer_autosave` sin
resolver en `bridge_server.cpp`; faltaba `#include <spectra/show_io.h>`.

Smoke-test parcial (misma sesión, plugin instalado y OBS lanzado): la parte funcional
conducida por API contra OBS vivo pasó (migración v1→v2, buses, edición, ciclo de archivo,
autosave+recovery), con **audio confirmado a oído por el usuario** a través del bus. Dos
bugs abiertos, documentados en `docs/debug-notes-3b-smoke.md`:
1. **Audio (Task 13):** el hilo bomba desincroniza — OBS loguea buffering creciente (hasta
   533 ms) para el bus/source. Fallback pre-autorizado: esquema clock-member de la PoC.
2. **UI al dar GO:** el usuario ve campos duplicándose + "reconnecting". No se reproduce en
   Chrome estándar con la secuencia exacta de eventos; root cause sin encontrar. La caza en
   vivo del CEF se contaminó con el QMessageBox de recovery (modal → bloquea el hilo Qt →
   0 frames SSE). Retomar con setup limpio (borrar el `.autosave` colgado, CEF debugging en
   :9222 —ya probado—, GO sin diálogos abiertos).

Handoff recomendado al 55% de contexto. Pendiente: cerrar los dos bugs y completar el
checklist manual antes de dar 3b por cerrado; luego plan 3c (timeline + cart + relink).
Limpieza pendiente: desinstalar `spectra-poc.dll` (carga en paralelo, requiere OBS cerrado).

### 2026-07-07 — Sesión 16: cerrados los dos bugs del smoke de 3b

Método común: cliente CDP puro en node (node 24, `WebSocket`/`fetch` globales, sin
Puppeteer) contra el CEF de OBS en `:9222`, tanto para root-cause como para verificación.
Scripts en scratchpad (`cdp_eval.mjs`, `live_probe.mjs`).

**Bug 2 (UI se rompe al dar GO) — commit 2be25ed.** Root cause hallado instrumentando el
CEF vivo: `go()` avanza el playhead a la cue de vídeo; el inspector renderiza sus campos
`number` `x`/`y`/`rotation`, cuyo descriptor del plugin serializa `extra: null`. El `Field`
(inspector.js) usaba `extra = {}` como default de parámetro, que en JS solo cubre
`undefined`, no `null` → `extra.min` lanza en pleno diff de preact → corrompe el árbol vdom
→ cada `cue_progress` cascada en `insertBefore` y acumula nodos (inputs 21→854) → SSE
colapsa ("reconnecting"). No reproducía offline porque `dev_server.py` daba `extra: {}`. Fix:
3 guards (`Field` con `extra || {}`, `enum` `prop.extra?.values`, `file` `prop.extra?.filters`),
alineado con spec 3b §C (descriptor desconocido se muestra, nunca rompe). Verificado en el
mismo CEF: DOM plano, 0 errores. Hardening secundario anotado (error boundary en `draw()`).

**Bug 1 (audio del bus) — commit 9519e3e.** Resultó ser DOS defectos, descubiertos al probar
con mp3 reales (el usuario aportó 4, copiados a `data/audio/` como lullaby/guitar/piano/
violin). (1a) Miembros creados públicos + hidden se colaban en el mixer como canales
unassigned con exclamación y colisionaban en el registro global ("duplicate name
spectra_audio"); fix: `obs_source_create_private` (patrón PoC). (1b) El mix corría sobre un
pump de wall-clock (`os_gettime_ns`) que no sigue el reloj de audio de OBS → buffering
creciente (533 ms en sesión 15); fix: clock-master (patrón PoC), sin hilo bomba — un miembro
por bus es el reloj (`Member::is_clock`, elegido en attach, promovido en detach), su callback
mezcla y emite con `out.timestamp = ad->timestamp`. Regla de lock intacta. Limitación
documentada: pausar por-cue la cue-reloj silencia el bus hasta promover otra (pausa de
transporte no afectada). Plugin recompilado (RelWithDebInfo) e instalado. Verificado en vivo
con 4 mp3 reales simultáneos en el bus main: sin duplicate-name, sin buffering creciente
(solo transitorio de arranque 85 ms estable); usuario confirma sin unassigned y audio limpio;
promoción del reloj verificada (parar la cue-reloj deja sonando las demás).

Decisión del usuario: NO desinstalar `spectra-poc.dll` (se mantiene por si hacen falta más
pruebas). Pendiente para cerrar 3b formalmente: resto del checklist manual
(`docs/smoke-test-editing-buses.md`). Nuevo TODO de UX: barras de progreso en las cues.

### 2026-07-08 — Sesión 17: UX de volumen y velocidad de la cue

El usuario recorrió el checklist manual de 3b: todo funciona salvo el volumen de la cue, y
no probó la edición de archivo (new/save/open). Dos síntomas del volumen: al teclear un
número "suena increíblemente alto", y ni el volumen ni el `rate` se entienden.

Debugging (systematic-debugging). Root cause del volumen: es ganancia lineal (`1.0` = unidad,
`obs_source_set_volume` amplifica por encima). El descriptor declaraba `min 0 / max 1` pero la
UI nunca recortaba: `num()` es un `parseFloat` puro y el `min`/`max` de `<input type=number>`
no limita lo tecleado. Teclear `10` → ganancia 10x. Confirmado que el camino modelo→re-GO sí
aplica (la mezcla del bus aplica gain por miembro vía `obs_source_get_volume`,
`real_obs_backend.cpp:412`; `set_member_gain` lo escribe). Confirmado también que editar el
volumen **con la cue sonando no lo cambia en vivo** — por diseño: `update_cue`/`EditCueCommand`
solo tocan el modelo, la instancia viva es una copia (`engine.cpp:595`); solo `fade_to` cambia
el volumen en caliente. No se tocó esa semántica.

Decisiones del usuario (AskUserQuestion): volumen = fader tipo buses (slider cúbico + dB, tope
en 0 dB, sin boost); `rate` renombrado "Speed (1 = normal)" con rango real 0.1–2.0.

Cambios (UI, sin lógica de motor): nuevo módulo compartido `data/ui/fader.js` con `toDb`/
`volToPos`/`posToVol` (extraídos de `buses.js`, que ahora los importa); `inspector.js` añade el
kind `"fader"` (slider cúbico, dB en vivo durante el arrastre por DOM, commit del volumen
lineal al soltar) y clampea el kind `"number"` a `extra.min`/`max`; descriptor `volume` de
audio y vídeo pasa de `"number"` a `"fader"`, y `rate` a "Speed (1 = normal)" 0.1–2.0
(`audio_cue.cpp`, `video_cue.cpp`); `dev_server.py` alineado; CSS `.fader-field`/`.fader-db`.

Verificado offline en Chrome headless por CDP (sin extensión de navegador, cliente node puro
contra `--remote-debugging-port`; el `--dump-dom` cuelga con el SSE infinito): el fader
renderiza a `0.0 dB` para volumen 1.0, el volumen ya no es un `input[type=number]`, cero
errores de consola. Plugin recompilado (RelWithDebInfo, solo `audio_cue`/`video_cue`), dll +
UI instalados en `%ProgramData%`, OBS relanzado. El usuario confirmó en OBS que volumen y
velocidad funcionan.

Limitación `preserve_pitch` promovida a TODO propio (la casilla no hace nada real en
ffmpeg_source). El usuario confirmó después el ciclo de archivo (new/save/open) OK: **3b
cerrado**; siguiente es plan 3c (timeline + cart + relink).

### 2026-07-08 — Sesión 18: play/pause/stop por fila (mini-transporte por cue)

El usuario detectó dos cosas en los controles de fila: el "play" reproducía copias
infinitas del audio, y pidió añadir pause.

Diagnóstico: el `▶` de la fila era `preview_cue` → `Engine::preview` (`engine.cpp:81`),
que arranca una instancia fuera de secuencia e **ignora la política de retrigger**, por eso
apilaba. El GO del transporte (`trigger`) sí respeta `retrigger` (default `restart` = corta y
reinicia). El pause por cue ya existía en el core (`Engine::pause`/`resume`/`is_paused`,
`engine.h:67-70`), el snapshot ya reportaba `paused` por instancia (`bridge_snapshot.cpp:59`) y
el store UI ya aplicaba `cue_paused`/`cue_resumed` (`store.js:74-79`); solo faltaba exponerlo.

Decisiones del usuario: el botón izquierdo de la fila es un mini-transporte de esa cue —
play cuando está parada, pausa cuando suena, reanuda cuando está pausada; el play arranca en
modo direct (respeta retrigger, sin next-action ni mover playhead), así el apilado infinito
desaparece por construcción (el botón se vuelve pausa en cuanto suena).

Cambios (TDD, sin lógica de motor nueva): tres comandos en `bridge_commands.cpp` —
`play_cue` (`engine.trigger(id, TriggerMode::direct)`), `pause_cue` (`engine.pause`),
`resume_cue` (`engine.resume`). Tests nuevos en `test_bridge_commands.cpp` con un cue-type
`HoldType`/`HoldInstance` que mantiene la instancia viva (el `StubType` devuelve `nullptr` y
la cue termina al instante); el caso de play verifica que un segundo play + `tick` reap deja
`live_count==1` (no apila). Suite host 396→409. UI: celda de acciones de `CueRow` (`app.js`)
reescrita al toggle play(▶)/pause(❚❚)/resume(▶) leyendo `live.paused`, con stop(■)
deshabilitado si no hay instancia viva; string `play` añadido a `strings.json`. Sintaxis JS
verificada con `node --check`.

Plugin recompilado (RelWithDebInfo, `spectra-obs.dll`), dll anterior archivado
(`%ProgramData%\...\bin\64bit\spectra-obs.dll.<stamp>.bak`), dll + UI instalados, OBS
relanzado. Usuario confirma en OBS: play/pause/resume/stop y no-apilado, todo OK.

No estaba en ningún plan: toma la semántica direct del cart (3c) pero aplicada a los
controles de fila que ya existían. Útil para el smoke-testing manual (arrancar/pausar/parar
una cue sin tocar el transporte global). La barra de progreso del TODO **ya existe**
(`app.js` `CueRow`, alimentada por `cue_progress`); el pendiente sigue siendo su rediseño
visual, no que falte.

### 2026-07-08 — Sesión 19: 3c troceado y 3c-1 (media import) diseñado y planificado

El usuario pidió ver "el plan 3c". No existía: 3c (timeline + cart + relink) nunca se había
especificado. También pidió antes explicación de los grupos: verificado contra el código que
los 4 modos (`timeline`/`start_first_enter`/`start_first_exit`/`playlist`) están implementados
en el core (`engine.cpp:188,255`) y expuestos en la UI (crear por el desplegable Add, anidar
con indent/outdent, cambiar modo en el inspector). Se quitó el TODO de la barra de progreso
(el usuario la dio por OK).

Brainstorming de 3c (superpowers:brainstorming). Decisión del usuario: trocear 3c en tres
slices — relink → cart → timeline — y empezar por relink. Al explorar, hallazgo que reencuadra
el slice: el relink por cue ya existe (Browse del inspector → `pick_file` → `target`), y el
hueco real es que **nada copia la media a la carpeta del show** (`diseno.md:123` la asume ahí
pero no dice cómo llega). El usuario pidió el modelo QLab: **copiar-al-importar por defecto,
avisando**. Decisiones (AskUserQuestion): show sin guardar → forzar guardar primero; destino
`<show>/media/`; se descartan el relink-por-carpeta (innecesario con copy-on-import) y la
"surface de broken" (artefacto de la conversación). El relink manual por cue se queda para
sustituir.

Spec escrito → `docs/superpowers/specs/2026-07-08-spectra-media-import-design.md`. Revisor de
spec (pre-autorizado, verificó contra código): 4 huecos plegados — el más grave, leer
`session_->show_path` desde el hilo Qt sería carrera (la carpeta la aporta la UI vía
`st.showPath`); modal de confirm necesita flag `discardButton:false`; detección "ya en la
carpeta" reusa el idiom `fs::relative` de `relativize_media`; y el badge broken no se limpia
al relinkar porque `validate_all` solo corre al cargar. Decisión del usuario: revalidar en el
core. Segunda caza a petición del usuario: 7 huecos más — el mayor, la revalidación se
engancha por `Engine::revalidate_cue(id)` llamado desde el `edit_cue` del bridge (usa
`EditCueCommand`→`execute_command`, no `update_cue`), y **sin evento nuevo**: el `show_edited`
existente dispara el `resync()` que re-pide el snapshot con `broken`. Más: registrar
`import_media` en el dispatch, `copy_failed`, pasar `show_path` completo, orden de reglas del
helper, stub de `import_media` en `dev_server.py`.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-08-spectra-media-import.md`:
7 tareas TDD, commit por tarea. (1) core `revalidate_cue`; (2) bridge `edit_cue` la llama;
(3) helper puro `import_into_show` (copia a `media/`, colisión con sufijo, referenciar-en-sitio
por el idiom `fs::relative`); (4) plugin `begin_import_media` (diálogo Qt + copia) + registro;
(5) UI notice transitorio + flags `discardButton`/`saveAs` del confirm modal; (6) Browse del
inspector importa + stub en dev_server; (7) smoke-test. Revisor de plan (pre-autorizado,
verificó cada afirmación contra el código): sin bloqueantes, compila; avisos menores plegados.
Self-review encontró un fallo antes de entregar: el Save del confirm modal posteaba `save_show`
sin `save_as`, que en show nunca guardado devuelve `need_path` sin diálogo — corregido con el
flag `saveAs`. Segunda caza del usuario: verificado que `dev_server.py` trae `show_path` (la
verificación offline funciona); único hueco, `fs::copy_file` corre en el hilo UI de OBS y
congela la interfaz en archivos grandes — aceptado y documentado (limitación conocida).

Decisión del usuario: **ejecutar 3c-1 inline en la sesión siguiente** (patrón de todos los
slices anteriores). Sin código tocado esta sesión; solo specs/plan/docs.

### 2026-07-08 — Sesión 20: auditoría de params del inspector (descriptores que mentían)

El usuario sospechó que había más ajustes rotos o confusos aparte del volumen/velocidad
(sesiones 17) y el `preserve_pitch` anotado. Auditoría cruzando cada param del descriptor
contra lo que el backend real aplica.

Hallazgo del "porqué": no se saltó ningún paso del plan ni está mal codificado. Ambos
problemas son fiel a lo que el plan 2 (`2026-07-05-spectra-host-audio.md`) especificó, pero
el plan dejó perillas en la UI para capacidades que el motor difirió o que la librería no
soporta:
- `play_count` (campo número "Play count"): el plan (líneas 813, 1687) difirió a propósito el
  "reproducir N veces" —`ffmpeg_source` solo tiene `looping` bool— pero mantuvo el campo
  numérico. El backend solo mira 0 vs no-0 (`real_obs_backend.cpp:50`); valores 2,3,5...
  reproducían UNA vez igual que 1, y `effective_media_duration` tampoco multiplicaba.
- `preserve_pitch`: param asumido en el plan; `ffmpeg_source` no tiene setting de pitch
  (descubierto sesión 11). UI muerta.

Arreglo en la capa de descriptor (sin tocar el motor):
- `play_count` (número) → **`loop` (bool "Loop")**. `audio_params_from_cue` mapea
  `loop? 0:1`, con lectura legacy: si no hay `loop`, deriva de `play_count==0`. Shows viejos
  cargan igual (`play_count` 0 → Loop, cualquier otro → una vez). Audio y vídeo.
- `preserve_pitch` quitado del descriptor y de `default_params`. Audio y vídeo. El plumbing
  interno (`AudioParams.preserve_pitch`, MediaSettings) se deja, inofensivo.
- Unidades en las etiquetas de geometría (vídeo e imagen): `X (px)`, `Y (px)`, `Scale (x)`,
  `Rotation (deg)`, `Opacity (0-1)`.
- `rate`/"Speed" sin cambios (ya capado y etiquetado por límite real, sesión 17).

TDD: tests de `loop` nuevos y legacy en `test_audio_params.cpp`; `test_audio_cue.cpp` verifica
`default_params` con `loop:false` y sin `preserve_pitch`. Suite host 409→415 asserts (99 casos).
`dev_server.py` alineado (descriptores para verificación offline). La UI (js) no se tocó: es
100% dirigida por descriptor, el kind `bool` renderiza "Loop" solo.

Plugin recompilado (RelWithDebInfo), dll anterior archivado
(`spectra-obs.dll.20260708-050822.bak`), dll instalado en `%ProgramData%`, OBS (Steam)
relanzado. Usuario cerró OBS él mismo para la instalación y confirmó OK tras relanzar.

### 2026-07-08 — Sesión 21: Plan 3c-1 ejecutado (media import) + dos arreglos del smoke

Plan 3c-1 ejecutado inline con superpowers:executing-plans, directo en master, un commit
por tarea. Las 7 tareas: (1) core `Engine::revalidate_cue` (re-chequea una cue tras editar,
actualiza `broken_` sin emitir); (2) bridge `edit_cue` la llama tras el `EditCueCommand`
(relink limpia el badge broken vía el resync de `show_edited`); (3) helper puro
`import_into_show` (copia a `<show>/media/`, colisión con sufijo `-N`, referenciar-en-sitio
si ya está bajo el show por el idiom `fs::relative`); (4) transporte `begin_import_media`
(diálogo Qt + copia, registrado en el dispatch); (5) UI notice transitorio + flags
`discardButton`/`saveAs` del confirm modal; (6) Browse del inspector importa (guard de show
sin guardar → modal Save-only) + stub en `dev_server.py`; (7) smoke-test. Suites: core 486→489,
host 415→431. Plugin compilado, instalado en `%ProgramData%`, OBS relanzado.

Smoke-test (`docs/smoke-test-media-import.md`): el usuario recorrió los 7 puntos, todo OK.
Dos cosas salieron del smoke:

1. **Modal reaparecía tras guardar (bug reportado).** Root cause (systematic-debugging,
   verificado por backend): `save_show` fija `session->show_path` y llama `mark_show_saved`
   (emite solo `show_modified_changed`), pero **no emite `show_loaded`/`show_edited`**, los
   únicos eventos que disparan `resync()` en la UI. Así `store.showPath` nunca se refrescaba y
   el guard del Browse (`if !st.showPath`) disparaba el modal siempre. El snapshot del backend
   sí traía `show_path` correcto (confirmado por curl). Fix: `saveShow` en `app.js` llama
   `resync()` en éxito, enrutando los tres call sites de save. Aislado y verificado en el CEF
   vivo por CDP (:9222): guardar por curl deja el nombre del transport obsoleto; pulsar el botón
   Save real lo refresca. Commit aparte.
2. **Save As crea carpeta por proyecto (petición del usuario).** Decisión (AskUserQuestion):
   una carpeta por proyecto con el `.spectra` y `media/` dentro (modelo bundle). Helper puro
   `show_bundle_path` (envuelve el nombre elegido en una carpeta homónima; no re-anida si ya
   está en su carpeta), test unitario; `begin_save_show` la aplica y crea el directorio en la
   rama del diálogo. El e2e del diálogo es manual (no drivable por CDP).

Método de verificación por CDP reusado de sesiones 16-17: cliente node puro (node 24,
`WebSocket`/`fetch` globales) contra el CEF de OBS en `:9222`, lanzado con
`--remote-debugging-port=9222`. Token extraído de index.html servido por el bridge.

Siguiente: 3c-2 (cart).

### 2026-07-09 — Sesión 22: 3c reordenado y 3c-3 (editor timeline) diseñado y planificado

El usuario cuestionó el orden de 3c: el cart (rejilla) parecía candidato a plugin, el timeline
es lo importante. Verificado contra `diseno.md`: la extensibilidad de spectra hoy es solo de
cue-types (líneas 110-116), no hay eje de plugins de superficie de UI; cart y timeline son ambos
vistas de la UI web (§4). El cart casi no toca C++ (dispara cues con `play_cue`→`trigger direct`,
que ya existe desde sesión 18; su layout ya tiene sitio en el show file, `diseno.md:121`), así que
es capa de UI, no core; "cart como plugin de verdad" obligaría a inventar el eje UI-plugins, un
rediseño mayor. El timeline arrastra offsets = `pre_wait` de las hijas, dato del modelo, acoplado
a edit_cue. **Decisión del usuario: reordenar — timeline (3c-3) antes que cart (3c-2); el cart,
cuando toque, como vista incorporada, no como plugin.**

Brainstorming del editor timeline (superpowers:brainstorming). Modelo del core confirmado leyendo
`engine.cpp`: grupo timeline arranca las hijas a la vez, `pre_wait` = offset, duración del grupo =
máx(`pre_wait`+duración) (`engine.cpp:195-198,318-327`). Decisiones del usuario (AskUserQuestion):
editor en el panel inferior con pestañas `[Buses] [Timeline]` (modelo QLab), conmutación manual, la
pestaña Timeline solo aparece con un grupo timeline en contexto; arrastre = mover offset **y**
acortar (nota del usuario sobre la opción "solo mover"); acortado con restauración hasta el natural
(media capa al final del archivo, imagen libre); playhead animado incluido.

Spec escrito → `docs/superpowers/specs/2026-07-08-spectra-timeline-editor-design.md`. Caza de huecos
a petición del usuario (verificada contra el código, no releyendo el doc): 5 cerrados. Los graves:
H1 — clic en bloque = `select` de la hija ocultaría la pestaña (se pisa con "pestaña solo si el
seleccionado es grupo timeline"); fix: la pestaña se ancla al **grupo timeline ancestro más cercano
de la selección, incluyéndose**. H2 — el spec decía "congela vía `timeline_.now()`", falso: `pause_all`
pausa por-cue y el reloj del transporte sigue corriendo (`engine.cpp:487-495`), y la instancia de
grupo no se tiquea (media null); fix: acumulador de tiempo gateado por `paused`, total del snapshot
vivo, el store guarda `progress` (no `position`, `store.js:79`). H3 playhead solo con total finito;
H4 editar en caliente mueve el bloque, no la reproducción; H5 `natural_durations` solo con override,
reusa la cache de probe.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-08-spectra-timeline-editor.md`:
7 tareas TDD, commit por tarea. Core: `Engine::cue_natural_duration` (duración con el override borrado)
y emisión de progreso del grupo timeline (acumulador en `tick`, seed en `begin_group`). Host:
`natural_durations` en el snapshot. UI: módulo puro `timeline_geom.mjs` con tests node (`anchoredGroup`,
conversiones ms↔px, clamps, snap); panel inferior con pestañas + `TimelinePanel` (regla, pistas,
bloques, zoom, playhead); arrastre mover/redimensionar (commit al soltar, un undo por gesto). Smoke
en OBS. Verificación offline por CDP contra `dev_server.py` (fixture de grupo timeline). Revisor de
plan (pre-autorizado, verificó contra el código real): core y host correctos; un fallo real cerrado —
el `dev_server` no refleja `select` de vuelta, así que la fixture preselecciona el grupo y los probes
actúan sobre el timeline ya renderizado. Self-review añadió: subgrupo hijo no redimensionable (su
duración es derivada; el override de grupo se ignora).

Decisión del usuario: **ejecutar 3c-3 inline en la sesión siguiente** (patrón de todos los slices).
Sin código tocado esta sesión; solo spec/plan/docs.

### 2026-07-10 — Sesión 23: Plan 3c-3 ejecutado (editor timeline) + opción B y dos mejoras

Antes de ejecutar, caza de huecos del plan a petición del usuario (verificada contra el código
real, no releyendo el doc): anclas de línea, APIs de fixtures (`FakeCueType.instance_duration`,
`build_group`), claves JSON (`pre_wait_ms`→`pre_wait`, `duration_ms`→`duration_override`,
`show_io.cpp:171-196`), semántica de pausa (`pause_all` marca `paused` en el grupo top-level) y
reenvío SSE genérico de `cue_progress` — todo correcto. Un hueco de diseño encontrado: el playhead
se anclaba solo a la selección, pero el GO de transporte adelanta la selección fuera del grupo
(`engine.cpp:36`), cerrando la pestaña Timeline y ocultando el playhead. **Decisión del usuario:
opción B** — el contexto del panel se resuelve por selección o, si la selección no tiene ancestro
timeline, por el primer grupo timeline **vivo**; además el play de fila (`trigger direct`) no mueve
la selección (`engine.cpp:64-79`, verificado), así se edita mientras suena. Resuelve la fricción de
QLab. Spec y plan actualizados a opción B antes de ejecutar (`liveTimelineGroup`/`timelineContext`).

Plan 3c-3 ejecutado inline con superpowers:executing-plans, directo en master, un commit por tarea
(7 de plan + 2 de mejoras + docs). Core (T1-T2): `Engine::cue_natural_duration` (duración intrínseca
ignorando el override, para el tope del acortado) y emisión de progreso del grupo timeline en `tick`
(acumulador gateado por `paused`, congela en pausa aunque el reloj del transporte corra; sin emisión
si el total es indefinido, H3). Host (T3): `natural_durations` en el snapshot. UI (T4-T6): módulo puro
`timeline_geom.mjs` con tests node (11), panel inferior con pestañas `[Buses][Timeline]`, `TimelinePanel`
(regla, pistas, bloques, zoom, playhead), arrastre mover (offset) y redimensionar (override) con commit
al soltar. Suites: core 489→498, host 431→435, node 11.

Verificación offline por CDP contra `dev_server.py`: render (`{tabs:2,tracks:2,blockLeft:"100px",
playhead:true}`), arrastre (move→`pre_wait_ms:2500`, resize→`duration_ms:2000` capado al natural).
Bug encontrado en la sonda CDP del plan: `JSON.stringify(promesa)` da siempre `{}`; corregido (resolver
la promesa con `awaitPromise` y serializar en node) en scratchpad y en el plan. Nota: el `dev_server`
falsea el progreso del grupo (emite `g1` a mano), así que la emisión real del core no se ejercitó
offline — se validó en el smoke.

Plugin compilado (RelWithDebInfo), dll anterior archivado (`.20260710-013715.bak`), dll + data
instalados en `%ProgramData%`, OBS relanzado por mí. Smoke-test superado por el usuario (todos los
ítems). El playhead no se veía al principio: era **caché del panel CEF**, no un bug — apareció solo
tras refrescarse, sin tocar código (la emisión del core es correcta con media finita).

Dos mejoras del smoke (petición del usuario, UI-only, sin rebuild de dll): etiqueta del bloque con
fallback al nombre de archivo (`cue.name || fileBase(cue.target)`), y **handle izquierdo** que recorta
el inicio manteniendo el borde derecho fijo (media no pasa del natural, imagen libre; commit de
`pre_wait_ms`+`duration_ms` juntos). Verificadas offline por CDP (2 handles izquierdos, etiqueta
"3.2 Hit", left-drag→`pre_wait_ms:1500,duration_ms:2500`). Redesplegadas copiando solo los .js/.css.

Diferido a TODO (decisión del usuario): timeline seek (clic en la regla para mover el playhead) —
necesita `Engine::seek_group` + `CueInstance::seek` + comando de bridge; slice propio.

### 2026-07-10 — Sesión 23 (cont.): 3c-3b (media in-point) diseñado y planificado

Tras el smoke de 3c-3, el usuario detectó que el handle izquierdo recortaba la ventana del bloque pero
el audio seguía empezando desde el principio del archivo: no hay in-point en el modelo. Verificado en
código: params de audio `file/bus/volume/loop/rate`, `Cue` con `pre_wait`/`duration_override`/`post_wait`;
ninguno arranca el archivo desde un punto interior. Backend viable: ya usa `obs_source_media_get_time`
(`real_obs_backend.cpp:141`), su contraparte `set_time` existe para ffmpeg_source.

Decisiones del usuario (AskUserQuestion): aplicar a **audio y vídeo**; **solo in-point primero**, la onda
después; opción B ya cerrada en 3c-3. Añadido a TODO por petición: **editor de clip de audio estilo
Reaper** (pestaña con onda grande, recorte por ambos lados, fades, loop start/release, keypoints de
automatización) y **loop-desde-in-point** (hoy el loop reinicia desde 0 cada vuelta). El usuario preguntó
si complicábamos de más; se simplificó quitando la conciencia de `rate` en v1.

Brainstorming (superpowers:brainstorming). Spec escrita →
`docs/superpowers/specs/2026-07-10-spectra-media-in-point-design.md`. Revisor de spec pre-autorizado
(verificó contra código): 4 técnicas plegadas — la más grave (ALTA), el seek en `create_media_source`
sería no-op (fuente sin activar); va en el seam **post-activación** (tras `attach_to_bus`/`attach_to_channel`).
También: los 4 callsites de `effective_media_duration` (incluido el que fija el `duration_` de la instancia
para el progreso), cableado de `start()`, fórmula `/rate`. Dos de diseño confirmadas por el usuario: D1
(handle izquierdo pasa a ser solo in-point; mover antes se hace con el cuerpo) y D2 (loop reinicia desde 0,
limitación aceptada v1).

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-10-spectra-media-in-point.md`:
6 tareas TDD. T1 param `media_in_ms`→`MediaSettings.start_ms`; T2 seam `ObsBackend::seek_media` aplicado
tras activar; **T3 impl libobs + PoC del seek en OBS (gate del riesgo)**; T4 duración/progreso restan el
in-point (4 callsites); T5 UI handle izquierdo modelo "pinchado" (commit de pre_wait+duration+media_in,
imagen sin in-point); T6 smoke. Self-review corrigió que el handle no escriba `media_in_ms` en imágenes.

**Pendiente para la próxima sesión: correr el revisor de plan pre-autorizado (no se llegó a lanzar) y luego
ejecutar 3c-3b inline** (T3 es un PoC manual en OBS que gate el resto). Sin código tocado en esta parte;
solo spec/plan/docs. Siguiente tras 3c-3b: 3c-2 cart.

### 2026-07-10 — Sesión 24: 3c-3b Tasks 1-2 + PoC del seek NO SUPERADO + BSOD

Revisión inline del plan de 3c-3b a petición del usuario (verificada contra el código, no releyendo el
doc): plan bien anclado. Cuatro huecos, arreglados en plan y spec: (1) [MEDIO] Task 3 solo conducía audio —
ampliado a audio+vídeo con nota de que los seams de activación difieren (bus vs canal); (2) rango de líneas
del progreso de vídeo 83-88→83-89; (3) inconsistencia spec↔plan en `usable<=0` (alineado a `nullopt`);
(4) ancla `return p;` 30→31. El revisor formal como subagente no se corrió (cubierto inline).

Ejecución inline (executing-plans) de Tasks 1-2, commit por tarea, master:
- **Task 1** (`d704c51`): `media_in_ms` param → `AudioParams.media_in` → `MediaSettings.start_ms`, cableado
  en audio y vídeo. TDD, host 435→439.
- **Task 2** (`c735bbf`): seam `ObsBackend::seek_media` (virtual puro) + `FakeObsBackend` override +
  `MediaPlayback::seek_to_start()` llamado tras activar (audio tras `attach_to_bus`, vídeo tras
  `attach_to_channel`). TDD, host 439→441.

**Task 3 (PoC del seek en OBS real) = GATE NO SUPERADO.** Método de medición objetivo (sin oído): montar el
show por API (`/api/cmd`, header `x-spectra-token`; `new_show`/`add_cue`/`edit_cue`/`play_cue`) y leer
`position` (= `media_time`) del SSE `cue_progress`. Media: guitar.mp3 (82 s) + clip.mp4 (3 s). Cuatro
intentos (detalle en `docs/poc-media-in-point.md`):
1. `set_time` inmediato tras attach → NO-OP (posición arranca en ~0; el ffmpeg_source no ha abierto el
   archivo, latencia ~70-250 ms).
2. Diferir a la señal `media_started` con `restart_on_activate=yes` → el audio del bus SE REAPA
   (`cue_finished` ~92 ms; `media_ended` al hacer seek en el miembro); el vídeo no aterriza (posición desde 0).
3. `restart_on_activate=false` + seek en `media_started` → el reap SE ARREGLA, pero **`media_started` no
   dispara** con `restart_on_activate=false` (confirmado por log): el handler nunca corre, seek nunca ocurre.
4. Reintento de `set_time` por tick desde `update()` hasta que `media_time` refleje el in-point (compilado,
   Debug verde, **NO instalado**). No validado: **BSOD** — BugCheck `0x0000000A` IRQL_NOT_LESS_OR_EQUAL
   (fallo de driver en kernel, DISPATCH_LEVEL, escritura a `0x48`; volcado en `C:\Windows\MEMORY.DMP`,
   14:24). Un plugin de usuario no BSODea por sí solo, pero el martilleo de OBS (callbacks de audio del bus,
   ciclos play/panic, y sobre todo tandas de seeks) puede gatillar un bug latente en un driver de audio/GPU.
   El patrón de reintento por tick es justo ese martilleo.

Cierre cauto: revertido el bucle de reintento (`media_playback.h` a la versión de Task 2) y el
`restart_on_activate=false` (sin seek activo no aporta y cambia comportamiento global). Master queda
compilable (plugin build exit=0) y suites verdes (host 441); `RealObsBackend::seek_media` es un `set_time`
mínimo que aún no aterriza. Los hallazgos y leads viven en `docs/poc-media-in-point.md`, no en código.
No se relanzó OBS tras el BSOD. Imprecisiones del plan verificadas y corregidas: endpoint `/api/cmd` (no
`/api/command`), header `x-spectra-token` (no `Authorization: Bearer`), header del backend en `host/src/`
(no `host/include/`).

Preferencia confirmada del usuario: puedo cerrar OBS yo en los ciclos de instalación (antes se lo pedía).

**Próxima sesión: diseñar el disparo del seek sin martilleo** — poll de `OBS_MEDIA_STATE_PLAYING` o señal
`media_play`, seek one-shot acotado, NUNCA por tick. Luego Tasks 4-6. `restart_on_activate=false` es un
lead válido (arregla el reap, seguro para reproducción normal).
