# plugin spectra v0 — History archivado (sesiones 1-77, 2026-07-01 a 2026-07-31)

Movido desde state.md: sesiones 1-21 el 2026-07-10, sesiones 22-33 el 2026-07-12, sesiones 39-61 el 2026-07-26, sesiones 62-77 el 2026-08-03 (mantenimiento animus). Sesiones 78+ siguen en state.md.

El archivo no está en orden cronológico: las sesiones 1-38 van ascendentes y cada bloque posterior se añadió al final tal como estaba en state.md, es decir descendente (61→39, luego 77→62). El título de este archivo decía "sesiones 1-33" hasta el 2026-08-03, cuando ya contenía hasta la 61.

### 2026-07-01 — Sesión 1: Arranque

Carpeta creada. Decisión del usuario: empezar fresco con plugin nativo en lugar de continuar con HTMLs. El proyecto `plugin OBS` queda como consulta de lo que funcionó.

Plan de investigación escrito (`docs/archive/plan-investigacion.md`) tras búsqueda web previa. Hallazgos que moldearon el plan: browser-panel API de obs-browser usable por plugins de terceros (vía híbrida nativo+UI web), obs-soundboard como proyecto de referencia prioritario, Vendor API de obs-websocket como mecanismo de extensibilidad, scripting Lua/Python pre-descartado (sin docks reales).

### 2026-07-01 — Sesión 2: Investigación ejecutada

Hallazgos en `docs/archive/investigacion-hallazgos.md`. Decisión recomendada: vía híbrida
(motor nativo C++ + UI en browser panel vía obs_browser_init_panel, patrón en
producción por Aitum/StreamElements). Hallazgo central: audio sin escena vía
obs_set_output_source (obs-soundboard, canal 63; MAX_CHANNELS=64). Gap: canal
JS→C++ no existe en la panel API, hay que construirlo. SQA descartado (muerto 2017).

Investigación 2 ejecutada (`docs/archive/plan-investigacion-2.md` → `docs/archive/investigacion-hallazgos-2.md`):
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
confirmada como arquitectura. Resultados: `docs/archive/poc-resultados.md`. Instalación de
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

Pendiente: smoke-test manual del plugin (`docs/archive/smoke-test-audio.md`) — construir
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

Smoke-test (checklist en `docs/archive/smoke-test-bridge-ui.md`): la parte API conducida por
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
bugs abiertos, documentados en `docs/archive/debug-notes-3b-smoke.md`:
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
(`docs/archive/smoke-test-editing-buses.md`). Nuevo TODO de UX: barras de progreso en las cues.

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

Smoke-test (`docs/archive/smoke-test-media-import.md`): el usuario recorrió los 7 puntos, todo OK.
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
intentos (detalle en `docs/archive/poc-media-in-point.md`):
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
mínimo que aún no aterriza. Los hallazgos y leads viven en `docs/archive/poc-media-in-point.md`, no en código.
No se relanzó OBS tras el BSOD. Imprecisiones del plan verificadas y corregidas: endpoint `/api/cmd` (no
`/api/command`), header `x-spectra-token` (no `Authorization: Bearer`), header del backend en `host/src/`
(no `host/include/`).

Preferencia confirmada del usuario: puedo cerrar OBS yo en los ciclos de instalación (antes se lo pedía).

**Próxima sesión: diseñar el disparo del seek sin martilleo** — poll de `OBS_MEDIA_STATE_PLAYING` o señal
`media_play`, seek one-shot acotado, NUNCA por tick. Luego Tasks 4-6. `restart_on_activate=false` es un
lead válido (arregla el reap, seguro para reproducción normal).

### 2026-07-10 — Sesión 25: 3c-3b ejecutado — seek resuelto (pause-seek-resume) + Media in/out en inspector

Mantenimiento de state.md al abrir (archivado sesiones 1-21 a `.archive/`, TODOs podados, 1066→275
líneas). Revisión previa: el cierre de la sesión 24 (Opus) verificado commit a commit contra el código
y el registro de eventos de Windows — sin invención; el BSOD (BugCheck 0xA) es fallo de driver en kernel
sobre una máquina con historial de LiveKernelEvent 141 (GPU Intel HD 530, driver 2022) desde nov 2025,
anterior al proyecto. El diálogo de modo seguro de OBS = cierres sucios; desde esta sesión cierro OBS
con `CloseMainWindow()` (validado: relanzar tras cierre limpio ya no pregunta).

Ampliación pedida por el usuario (feature básica, prerequisito de loops): **in/out por cue en el
inspector**. Spec §4b + plan Task 5b: `media_in_ms` entra al descriptor de audio/vídeo; "Media out"
es campo derivado (out = in + duration×rate) que comitea `duration_ms` — sin dato nuevo en el modelo,
`duration_override` sigue siendo la única verdad.

Ejecución inline de Tasks 3-6 (+5b), commit por tarea:
- **T3 (gate) SUPERADO tras dos iteraciones medidas por SSE contra OBS vivo.** v2 "seek armado"
  (gate `PLAYING && media_time>0` + deadline) aterrizaba en wav/mp4 pero dejaba ~100-200 ms sonando
  desde 0 y seguía reapeando guitar.mp3. Root cause leído en el código de OBS 31.1.1 (`media.c`,
  `obs-ffmpeg-source.c`): un seek con la media sonando flushea decoders en vuelo y puede disparar el
  detector de EOF (`stopping`→`media_ended`→reap); además `ffmpeg_source_update` con
  `restart_on_activate=false` arranca la reproducción EN LA CREACIÓN, así que los guards `m->active`
  aceptan pause/seek síncronos pre-attach. **v3: `apply_in_point()` = pause→seek→resume en el start**
  (en pausa el hilo de media procesa el seek sin pasar por el EOF check). Sin polling, sin deadline,
  1 set_time, nunca suena desde 0. Medido: mp3 con carátula 20112/20000; wav 20185/20000; mp4 con
  keyframes densos 4840/5000 (cae al keyframe anterior, `AVSEEK_FLAG_BACKWARD` — limitación v1);
  el clip.mp4 de la fixture tenía UN keyframe (no puede in-point) → regenerado 10 s con `-g 15`.
  Falsa pista descartada por medición: loop.wav dura 1000 ms y el primer test le pedía in de 2000
  (EOF legítimo). El seam `media_playing` de v2 se añadió y se retiró en la misma sesión (muerto).
- **T4**: `effective_media_duration(base, rate, play_count, media_in)` (usable ≤ 0 → nullopt), 4
  callsites, progreso emite `played = pos − media_in` (barra arranca en 0). Verificado en vivo:
  naturals 82104→62104 y 10000→5000.
- **T5**: handle izquierdo modelo pinchado (commit único pre_wait+duration+media_in; imagen sin
  in-point). CDP: +600 ms → {1600, 2400, 1100}; restaura; suelo exacto en in=0.
- **T5b**: descriptor `media_in_ms` (audio+vídeo) + `MediaOutField` derivado en el inspector +
  `dev_server` alineado (fixture preselecciona g1b). CDP: Media in 500, Media out 3500; commit de
  2500 → `duration_ms: 2000`. Trampa de verificación: caché de módulos del Chrome headless (reload
  normal servía el inspector.js viejo) → recarga con `Page.reload ignoreCache` por CDP; y huérfanos
  de `dev_server.py` acumulados en :8765 (allow_reuse_address en Windows permite doble bind) — matar
  por CommandLine antes de verificar.
- **T6**: checklist `docs/archive/smoke-test-media-in-point.md`; la mitad API verificada por mí contra OBS
  (aterrizajes, cascada de duración, persistencia save/open de `media_in_ms`, no-in-point intacto).
  **Pendiente: pasada manual del usuario (blip a oído, vídeo a vista, handles+inspector en el panel).**

Suites: host 446→457 (T5b) sobre 441 de la 24; core 498 sin cambios. El usuario recorrió el checklist
manual del smoke: todo OK. **3c-3b cerrado.** Siguiente: 3c-2 cart.

### 2026-07-10 — Sesión 26: gap-check diseño vs código + mini-slice "UI fixes"

Pasada diseño vs código a petición del usuario (leyendo el código, no los planes). Ya implementado
y verificado: autosave completo (atómico + `.bak` + timer + diálogo de recuperación), settings de
app, renumerado, retrigger con instancias múltiples, curvas, múltiples cue lists en el modelo, i18n.
Siete huecos anotados en TODO en orden de importancia (fades UI el primero). Aclarados al usuario:
next action se configura en la cue anterior igual que QLab (no es desviación); enter/exit = dónde
queda el playhead tras el GO. Nuevas peticiones del usuario a TODO: slice "ergonomía de layout"
(drag & drop, columnas y paneles redimensionables/ocultables, antes del cart), slice "playlist
repeat/shuffle", y el orden acordado: UI fixes → ergonomía → cart → fades UI.

Mini-slice "UI fixes" ejecutado (commit `116cc8f`, UI-only, sin rebuild de dll):
- Colores: `CueRow` pinta tinte translúcido (salvo fila playhead, la clase debe ganar) + franja
  izquierda de 3px. El bug era que el picker guardaba pero la fila no pintaba.
- Target a última columna de datos, con ellipsis (`td.target`).
- `timefmt.mjs` nuevo (formatMs/parseTime; número pelado = ms, sufijo `s` = segundos, `:` = m:ss
  o h:mm:ss; round-trip seguro; 11 tests node). Aplicado a columnas de la lista, campos de tiempo
  del inspector y params de descriptor `*_ms` (Media in/out).
- Doble click edita celdas (número, nombre, pre/duración/post): Enter/blur commitea (no-op si no
  cambia), Escape cancela. Lección CDP: el commit no puede depender de `blur()` programático (no
  dispara sin foco real en headless); `finish()` corre en el propio keydown con flag anti-doble.
Fixture del `dev_server` extendida (color en c1, duración >60 s). Sonda CDP completa en verde
(8 probes: render, orden de columnas, formatos, commits por dblclick, cancelación, inspector).
Suites node 22 (11 timefmt + 11 timeline_geom). UI copiada a `%ProgramData%` y OBS relanzado
(cierre limpio). Nit para el próximo rebuild de dll: las labels de descriptor aún dicen
"Media in (ms)" pero el campo ya acepta/muestra `m:ss`/`Ns`.

Smoke del usuario: todo OK. Tres retoques de su feedback (commit `a165e7b`, verificados por CDP
y redesplegados, OBS relanzado): elipsis del target al principio (rtl + text-align left, se ve
el nombre de archivo), altura de fila estable durante la edición (input con margen vertical
negativo), y doble click en la columna Next abre un select con las 5 opciones (change commitea,
Escape/blur cierra). Cuarto retoque (commit `e5e9541`): el input de edición ensanchaba la columna
(tamaño intrínseco ~20 chars); se congela el ancho de la celda capturado en el dblclick (input
`size=1`, también el select de Next). CDP: ancho estable en las 4 columnas editables.
Validado por el usuario en OBS: todo OK. **Mini-slice UI fixes cerrado** (sesión 26).
Siguiente: slice "ergonomía de layout" (brainstorming + spec corta antes de código).

### 2026-07-11 — Sesión 27: slice "ergonomía de layout" — brainstorming, spec, caza de huecos y plan

Sin código tocado; solo spec/plan/docs. Petición del usuario al abrir: añadir a TODO **renumerado
jerárquico por grupos** (grupo 2 → hijas 2.1, 2.2; siguiente top-level → 3; hoy `renumber` es plano).

Brainstorming (superpowers:brainstorming) del slice. Negociación de alcance: el usuario primero pidió
partir en dos, luego lo unió todo en un slice ("¿por qué no?") incluyendo el drag & drop. **Columnas
redimensionables descartadas** (autoajustan al crecer los nombres); en su lugar, **target legible por
ambos extremos** (truncado en medio por el último separador de ruta) + columna más estrecha, sin resize
de columna. Cinco piezas, todas UI-only (sin rebuild de dll): (1) persistencia en localStorage
`spectra.layout`; (2) inspector + panel inferior redimensionables (divisores pointer-based, clamps);
(3) ambos ocultables (toggles en Transport); (4) target middle-ellipsis; (5) drag & drop de cues,
pointer-based, línea indicadora entre filas, **modelo B** (entre filas = padre de la fila de debajo;
sobre cabecera de grupo = mete dentro; posición top-level = saca del grupo), un `move_cue` por gesto.

Spec escrita → `docs/superpowers/specs/2026-07-10-spectra-layout-ergonomics-design.md` (commit `e99d5b1`).

Caza de huecos a petición del usuario (verificada contra el código, no releyendo el doc). Siete, uno
grave (commit `97ba285`): **[ALTA] off-by-one del índice en `move_cue`** — `MoveCueCommand::apply`
quita-y-luego-inserta (`commands.h:81-84`), el índice se interpreta en la lista ya sin la cue arrastrada
(confirmado con el `down()` actual que mueve a `index+1`); el destino visual debe restar 1 en mismo
padre con posición posterior. [MEDIA] el panel inferior no tiene altura propia hoy (no hay `.bottom-panel`
en CSS; la fijan `max-height:220px` en `.bus-panel` y `.tl-scroll`) → reestructurar para que la altura
la lleve `.bottom-panel` y el interior rellene y haga scroll. [MEDIA] el inicio del arrastre debe excluir
hijos interactivos (botones ▶/❚❚/■, chevron de grupo, inputs/select de edición) y respetar el umbral, el
click de select y el dblclick. [BAJA] el `dev_server` no reaplica `move_cue` (solo guarda `LAST_POST`,
expuesto en `GET /api/lastpost`) → el CDP afirma el comando emitido, no el re-render; la corrección del
índice se valida en tests node de `dnd_drop.mjs`. [BAJA] target sin separador → fallback al string entero.
[BAJA] clamp contra el ancho de ventana (mínimo de cuelist). [BAJA] persistencia localStorage del panel
CEF solo verificable en smoke. Los siete plegados al spec.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-10-spectra-layout-ergonomics.md`
(commit `b54f770`): 8 tareas, un commit por tarea, todas UI-only. Módulos puros con tests node
(`layout.mjs`: defaults/parse/serialize/clamps; `dnd_drop.mjs`: `findCue`/`isSelfOrDescendant`/`computeMove`
con el off-by-one y el guard de descendiente). Wiring en `app.js`: layout como CSS vars `--inspector-w`/
`--bottom-h` sobre `.app`, divisores pointer-based, toggles, middle-ellipsis, drag & drop con línea
indicadora. Verificación offline: `node --test`, `node --check`, sonda CDP contra `dev_server.py`
afirmando por `/api/lastpost`. Fuente de strings verificada: único `host/data/ui/strings.json` (sin `.ini`).

Decisión del usuario: **ejecutar inline la próxima sesión** (patrón de todos los slices).

### 2026-07-11 — Sesión 28: slice "ergonomía de layout" ejecutado y cerrado

Plan de layout ergonomics ejecutado inline (executing-plans), directo en master, un commit por
tarea. 8 tareas UI-only (sin rebuild de dll): `layout.mjs` (persistencia+clamps, 6 tests node,
`bea2383`); inspector redimensionable + localStorage (`3523e37`); panel inferior con altura propia
`--bottom-h` + relleno interior (`0cb8883`); paneles ocultables con toggles en Transport (`6963a73`);
target middle-ellipsis (`t-start`/`t-end`, columna 150px, `b0dc5fe`); `dnd_drop.mjs` (off-by-one +
guard descendiente, 8 tests node, `cc9345e`); drag & drop cableado con línea indicadora (`bc533ac`);
checklist smoke (`d3863e9`). El `move_cue` emitido reusa la forma ya existente (`app.js:103`), backend
sin tocar. Suites node: 14 nuevas (layout 6 + dnd 8).

Verificación offline por CDP contra `dev_server.py` (fixture ya traía grupo timeline + `/api/lastpost`):
5 sondas verdes — resize 320→400, bottom 220→280, hide (ambos paneles + persistencia), target
`audio`+`/loop.wav`, dnd reorder→`index:1` (off-by-one) e into→`parent_id:g1,index:2`. Tres trampas
de la sonda (no del código de producto; plegadas a Build → "Sondas CDP"): (1) `evalJs` del plan leía
la respuesta CDP un nivel de anidamiento de menos → siempre `null` (misma clase que el bug de sesión 23);
(2) headless solo entrega el `pointerup` del primer gesto por sesión de página → navegar fresco antes
de cada arrastre; (3) ventana baja recortaba las filas del grupo tras el panel inferior → `--window-size
1400,1400`. El gesto de arrastre aislado siempre funcionó (código correcto).

UI desplegada a `%ProgramData%`, OBS (Steam) relanzado por mí. Smoke del usuario: todo OK. Un feedback:
al arrastrar se seleccionaba el texto de la tabla → fix acotado al gesto (`body.dragging { user-select:
none }`, clase puesta al superar el umbral y quitada en cleanup; cubre soltar y Escape; `60f9f41`),
CDP-verificado y redesplegado. Usuario validó: perfecto. **Slice cerrado.** Siguiente: 3c-2 cart
(vista web incorporada, no plugin).

### 2026-07-11 — Sesión 29: 3c-2 Action Buttons — brainstorming, spec, caza de huecos y plan

Sin código tocado; solo spec/plan/docs. Descubierto al abrir: el core **ya traía** `CartSlot`/
`cart_layout` (modelo + serialización + snapshot vía `show_to_json`), pero sin comando que lo mutara.

Brainstorming (superpowers:brainstorming). El usuario cuestionó plugin vs core: resuelto que el cart
**no es plugin** (el eje de plugins es solo cue-types; no aporta cue-type ni verbo; "plugin de UI"
sería rediseño mayor) ni del motor — es **vista incorporada respaldada por el show file**. Decisiones
(AskUserQuestion): teclas **locales del panel** (no hotkeys globales de OBS, eso es Plan 4); layout
**tres columnas `CueList | Action Buttons | Inspector`** redimensionables/ocultables (orden fijado por
el usuario: inspector a la derecha para configurar los botones); **modo Edit/Play** con toggle;
naming **"Action Buttons"/"button"** en UI + **renombrar el modelo interno** (`cart_layout`→
`button_layout`, `CartSlot`→`ButtonSlot`); **rejilla configurable + páginas**; **clic dispara,
clic-derecho para**.

Giro importante del usuario: los botones deben poder ser **independientes de las cues** (un audio/
vídeo/comando que no está en ninguna lista). Resuelto sin inventar ejecutor: un botón es siempre una
cue disparada con `play_cue`, **referenciada** (`cue_ref`) o **propia** (cue detached embebida en el
botón, editable con el inspector normal). El motor la ejecuta si `find_cue` la resuelve. Segunda
decisión (AskUserQuestion): superficie **única de show** (no por lista) → el modelo se mueve de
`CueList` a `Show`. MIDI concreto queda para un cue-type MIDI futuro (Plan 4); el modelo del botón lo
soporta en cuanto exista.

Spec escrito → `docs/superpowers/specs/2026-07-11-spectra-action-buttons-design.md` (commit `f1c464f`).

Caza de huecos a petición del usuario (leyendo el código, no el doc). Nueve cerrados (commit `fa0ae8d`),
el central: las cues propias deben entrar en **toda travesía de cues del show** (`find_cue`,
`duplicate_numbers`, `validate_all`, `next_auto_number`, dup-check de `edit_cue`, `remove_bus`,
duraciones del snapshot) o quedan sin broken/duración/número único/reasignación de bus → helper
`Show::for_each_cue`. El grave de UI: el `Inspector` toma la cue del playhead en `list.cues`
(`inspector.js:195-196`), no puede mostrar una cue propia → selección UI-local del botón + resolución
independiente del playhead. A favor (verificado): `trigger/preview/duration/edit/revalidate` resuelven
por `find_cue` (habilitar cues propias sin tocarlos); snapshot reusa `show_to_json`; `execute_command`
emite `show_edited` y para instancias de `cues_removed_on_apply`.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-11-spectra-action-buttons.md`
(commit `8c5ad1e`): 15 tareas TDD, un commit por tarea. Arnés verificado leyendo el código real
(`test_bus_commands.cpp` para comandos a nivel Show/UndoStack, `test_robustness.cpp` Fixture para
engine + FakeCueType, `bridge_snapshot.cpp:62` show_to_json, `commands.cpp` for_each_cue local). T1-6
core (modelo+serialización, for_each_cue, SetButton/SetButtonGrid, validate_all, RemoveBus), T7-9 host
(bridge + snapshot), T10 `action_buttons.mjs` puro con tests node, T11-14 UI (panel, tercera columna,
Edit/Play, teclas, sección inspector), T15 smoke + build.

Deviación anotada en el spec (a aplicar a `diseno.md` al cerrar el slice): §4 el cart ya no es "misma
cue list, distinta presentación" sino superficie de show con acciones propias; §3 layout a nivel de
show. Decisión del usuario: **ejecutar inline la próxima sesión** (patrón de todos los slices).

### 2026-07-11 — Sesión 30: caza de huecos del plan 3c-2 verificada contra el código y plegada

Sin código tocado; solo docs. Petición del usuario al abrir: nuevo TODO **buses sin balance L/R**
(no exponen paneo estéreo; core + UI).

Caza de huecos del plan Action Buttons a petición del usuario, verificada leyendo el código real (no
releyendo el doc). Las 15 tareas comprobadas. Bien anclado (confirmado): anclas del core (`show_io.cpp`
cart 224-227/248-250, `commands.cpp` for_each_cue helper 11-16 y RemoveBus 19-36, `engine.cpp`
validate_all 700-729, `show.cpp` find_cue 45/duplicate_numbers 116); firmas (Command base ya declara
`cues_removed_on_apply/_revert` virtuales con default `{}`; `RemoveBusCommand(bus_id, affected)`; Engine
API completa; CueType con `default_params`/`descriptor`/`validate`; `Cue::make`; `FakeCueType.instance_duration`);
bridge (`next_auto_number` 29-44, `edit_cue` dup-check 154-165); snapshot (`collect_durations/naturals`
23-37, loops de listas 74/76, firma `snapshot_json(engine,session,buses)`); UI (`inspector.js` cue-pick
194-197, `layout.mjs` patrón de clamps, `app.js` onRowPointerDown 37/onInspectorResizeDown 447/Space-Escape
por `e.code` 507-508, `st.live` objeto, `st.broken` Set, `st.descriptors` objeto).

Hallazgos, todos plegados al plan (commit de docs):
- **H1 [MEDIA]**: el comando `remove_bus` del bridge (`bridge_commands.cpp:250-258`) arma la lista
  `affected` (cuyas instancias vivas el engine detiene antes de borrar el bus) recorriendo solo
  `show.lists` con un walk manual. Un owned button cue **sonando** en el bus borrado no entra → su
  instancia queda huérfana (Task 6 reasigna su `params["bus"]` a main vía for_each_cue, pero no la para).
  El spec de la sesión 29 listaba `remove_bus` entre las travesías a cubrir; el plan solo cubría la
  reasignación. Plegado a **Task 8**: tercer walk convertido a `engine.show().for_each_cue` + test que
  lo aísla (`remove_bus stops a live owned button cue on the removed bus`, usando `HoldType`/`two_cue_show`
  ya presentes en el archivo de test). Files y Self-Review actualizados.
- **N2 [BAJA]** (nota de ejecución): los tests del plan usan `make_test_context()`/`make_snapshot_context()`
  que **no existen**. El harness real de `test_bridge_commands.cpp` es `struct EngineFixture` (`f.ctx`,
  `f.engine`, `f.registry`; su ctor ya registra `StubType("audio")`) + `two_cue_show()`; el de
  `test_bridge_snapshot.cpp` es `struct Fixture` que llama `snapshot_json(f.engine)` (session/buses por
  defecto) y **sin BridgeContext** → el owned cue se inyecta directo en `button_layout` y hace falta un
  tipo fake con `duration_of` finito (`AudioCueType` real no probea sin archivo). Fijado con código
  concreto en Tasks 7-8 (EngineFixture) y Task 9 (Fixture + `DurType` local).
- **N3 [BAJA]**: anclaje de Task 14 "194-206" es en realidad el cue-pick 194-197 (el cuerpo 198-213 se
  conserva). Corregido.
- **M1**: `clampButtonsWidth` es clamp absoluto min/max, no reserva `CUELIST_MIN` como
  `clampInspectorWidth(w, windowWidth)`; con dos columnas redimensionables la cuelist se puede exprimir.
  Anotado v1-aceptado en Task 11 (lo pilla el smoke).
- **M2**: el listener local de teclas (Task 13) coexiste con el keydown global de window; el global keya
  por `e.code` (Space/Escape/flechas/Delete), así una letra no colisiona, pero se añade `e.stopPropagation()`
  en la tecla manejada por robustez futura. Anotado en Task 13.

Decisión del usuario: **implementar inline la próxima sesión** (T1). Cierre con commit de docs.

### 2026-07-11 — Sesión 31: 3c-2 Action Buttons ejecutado (15 tareas + grid-config), smoke con 2 bugs abiertos

Plan 3c-2 ejecutado inline (executing-plans), directo en master, un commit por tarea. 17 commits: 15
del plan + grid-config UI + fix de smoke. Suites: core 507→529, host 461→478, node 7 nuevos
(action_buttons.test.mjs). Verificación offline por CDP contra `dev_server.py` en todas las tareas de UI.

Core (T1-T6): `CartSlot`→`ButtonSlot` movido de `CueList` a `Show` (`button_layout`+dims, show_io v3);
`Show::for_each_cue` (listas recursivas + owned cues) con `find_cue`/`duplicate_numbers` cubriéndolas;
`SetButtonGridCommand`; `SetButtonCommand`; `validate_all` y `RemoveBusCommand` vía `for_each_cue`.
Host (T7-T9): comandos `set_button_grid` y `set_button` (assign_ref/create/move/remove/set_key), con
`next_auto_number`/edit dup-check/remove_bus-affected re-enrutados a `for_each_cue`; snapshot de duraciones
sobre owned cues. UI (T10-T14): `action_buttons.mjs` puro (7 tests node), panel + tercera columna
redimensionable, edición (drag desde lista, crear, mover/intercambiar, eliminar), play (click dispara,
click-derecho para, teclas locales), sección de inspector con selección UI-local del botón.

**Tres correcciones de diseño del plan** (las cazas de sesiones 29-30 no las pillaron):
1. **T4 [MEDIO]**: el engine consulta `cues_removed_on_apply()` **antes** de `apply()` (`engine.cpp:649`
   antes de 655), así el `SetButtonCommand(label, after)` del plan devolvía vacío en el primer execute y
   **no detenía la instancia de una owned cue eliminada**. Cambiado a `(label, before, after)` como
   `RemoveBusCommand`; el bridge (T8) pasa `engine.show().button_layout` como before.
2. **v3 bump**: rompía tres aserciones de versión en `test_show_v2.cpp` (líneas 8/22/50) no mencionadas.
3. **Grid-config UI** (aprobado por el usuario, AskUserQuestion): `set_button_grid` estaba en el bridge sin
   nada que lo llamara; añadido inputs filas/cols + botón añadir-página en la cabecera de Edit. Cierra la
   decisión de sesión 29 ("rejilla configurable + páginas").

Plugin compilado (RelWithDebInfo; un `LNK1163` de `test_video_cue.obj` corrupto se arregló borrando el
.obj y recompilando — ajeno a los cambios), dll anterior archivada, dll + UI + test-show v3 copiados a
`%ProgramData%`, OBS relanzado (cierre limpio con `CloseMainWindow`). Plugin carga OK
(`[spectra-host] spectra host loaded 0.1.0`).

Smoke del usuario: mayormente OK. Tres feedbacks; **arreglados y verificados por CDP** (commit
`fix(ui): Action Buttons smoke feedback`, UI redesplegada sin rebuild de dll):
- **Botón nuevo no aparecía en vivo**: el `ref=${el=>el.focus()}` del `<select>` de crear (función nueva por
  render + efecto focus) corrompía la reconciliación de Preact de esa celda — la función `cell` **devolvía**
  el vnode `filled` correcto pero el DOM no se commiteaba (cazado instrumentando rama-decidida vs DOM real).
  Quitado el ref → filled 2→3 en vivo offline. **PERO el usuario sigue viéndolo en OBS real** (ver BUG en TODO).
- **Teclas solo con panel enfocado**: movido el manejo del `onKeyDown` local del panel al `keydown` global
  de window (`app.js`); disparan con la app enfocada en Play. Verificado con foco en fila de cues.
- **Feedback de arrastre débil**: la celda destino se resalta (`drop-target`, borde de acento) durante el
  arrastre de una cue. Verificado a mitad de gesto.

**Parado por el usuario para investigar con contexto limpio.** Dos bugs abiertos (ver TODO): (1) create no
refresca en vivo en OBS real pese al fix del ref; (2) entrar/salir de Edit duplica el botón `+` de añadir
página. Ambos apuntan a reconciliación de children del panel sin `key` — investigar holísticamente
(keys en `.ab-grid` y `.ab-pages`, y el resync real del bridge vs el dev_server).

Trampa de sondas CDP nueva (aplicada al arnés del scratchpad): el headless cachea módulos ES; añadido
`Network.setCacheDisabled(true)` en connect (misma clase que la trampa de sesión 25). El dev_server con
estado `SNAPSHOT` persistente entre sondas confunde el diagnóstico de refresco: reiniciarlo entre pruebas.

Deviación de `diseno.md` (anotada en el spec, sesión 29): §4 el cart ya no es "misma cue list, distinta
presentación" sino superficie de show con acciones propias; §3 layout a nivel de show. **Aplicada en
sesión 34.**

### 2026-07-11 — Sesión 32: causa raíz de los bugs de Action Buttons CAPTURADA (insertBefore en CEF); fix de keys sin confirmar

Petición del usuario: no asumir nada; dos sesiones enteras (5h) sin encontrar el origen apunta a una
asunción falsa en la doc. Debugging sistemático (systematic-debugging).

**Asunciones de la doc DESMONTADAS con evidencia:**
- "Las sondas CDP offline de sesión 31 verificaron el fix" — **imposible**: el `dev_server.py` stock ante
  `set_button` solo guarda `LAST_POST`, **no muta el snapshot ni emite `show_edited`** (`dev_server.py:153-171`).
  El camino real `show_edited→resync→applySnapshot→render` nunca se ejercitó offline. Verificación inválida.
- "Reconciliación keyless como causa" (interpretación de sesión 31) — no reproducía ni forzándola.
- Escribí un **dev_server fiel** (`scratchpad/dev_server_faithful.py`, :8766) que sí muta el snapshot y emite
  `show_edited` como el bridge, con la forma exacta de la owned cue (`cue_to_json`, `show_io.cpp:162-183` +
  `default_params` de image). Aun así: **create OK, sin flood, sin errores offline.** El bug NO reproduce
  offline por más fiel que sea el entorno (confirmado también con Chrome de sistema).

**Descartado con evidencia (leyendo código + log de OBS):** despliegue obsoleto (desplegado==repo byte a byte,
`md5` de 8 archivos MATCH; dll actual Jul-11 14:05); mecánica de refresco (log de OBS: solo 3 `show_edited`,
sin storm; `add_cue` normal refresca por la misma vía; `execute_command` emite `show_edited` `engine.cpp:656`;
SSE lo reenvía `bridge_events.cpp:8-22`); cuelgue por probe (`avformat_open_input("")` falla rápido,
`real_obs_backend.cpp:160`); serialización de la owned cue.

**Método que funcionó (el del precedente, sesiones 15-16):** CDP contra el CEF **vivo de OBS**. Relancé OBS
(Steam, `C:\Program Files (x86)\Steam\steamapps\common\OBS Studio\bin\64bit\obs64.exe`) con
`--remote-debugging-port=9222`; el websocket necesita `suppress_origin=True` (CEF 127 rechaza el Origin);
target por título "Spectra". Listener de excepciones a nivel protocolo en `scratchpad/obs_listen.py`.

**CAUSA RAÍZ (capturada del CEF real, el usuario reprodujo manualmente):**
`DOMException: Failed to execute 'insertBefore' on 'Node': The node before which the new node is to be
inserted is not a child of this node.` — fallo de **reconciliación de Preact en el commit al DOM**, no una
excepción de JS en un componente. Stack: `draw (app.js:521)` ← `setUi (app.js:19)` ← handler de
`ActionButtonsPanel`. **Idéntico patrón al commit `2be25ed` (sesión 16, "inputs 21→854 vía insertBefore"):**
un render falla a mitad de diff → vdom↔DOM se desincroniza → cada `draw` posterior re-lanza → el botón nuevo
no se pinta y **cada clic/toggle acumula un `+` de página**. Detonante: **CEF de OBS (Chromium 127) + el
`<select>` nativo del create**; NO lo dispara el pick sintético por CDP (mi create automático en OBS funcionó),
solo el desplegable nativo manual. La hardening "error boundary en `draw()`" anotada en `2be25ed` **nunca se
implementó** (`draw` en `app.js:521` sigue sin try/catch).

**Fixes aplicados y desplegados (`md5` MATCH), UI-only sin rebuild de dll:**
- `key` en todas las listas dinámicas de `action_buttons.js`: celdas (`page-r-c`, misma clave en ambas ramas
  de `cell()` para actualizar en sitio), botones de página (`pg-i`), `ab-addpage`, y header/grid-config/grid.
- Signo invertido del divisor cues↔botones: `onButtonsResizeDown` (`app.js`) pasa de `ev.clientX - startX`
  a `startX - ev.clientX` (como el inspector; arrastrar izquierda ensancha la columna de botones).

**Estado sin cerrar:** verificación CDP **sintética** tras el fix = limpia (0 excepciones, create OK, 6 toggles
`addpage=1`, nodos estables). PERO **el usuario dice "sigue igual" en prueba MANUAL**, y sospecha caché.
Sin resolver por cierre de OBS: (a) el CEF sirve JS viejo (probable — `http_response` en `bridge_routes.cpp:72-81`
**no manda Cache-Control/Last-Modified/ETag**; mi verificación usó `Page.reload{ignoreCache:true}`, la del
usuario quizá no), o (b) las `key` no bastan para el detonante del `<select>` nativo.

**Plan próxima sesión (arrancar por aquí):**
1. **Resolver caché primero (canary):** relanzar OBS con `--remote-debugging-port=9222`, recargar el panel
   cache-busted, comprobar que el `app.js` en ejecución tiene el signo del divisor arreglado. El divisor es
   trivial y seguro: si sigue al revés tras recarga limpia → es CACHÉ (los fixes nunca llegan al panel vivo,
   explicaría 2-3 sesiones de "fixes que no cuajan") → añadir cabeceras no-cache a `http_response` (rebuild dll)
   o cache-bust de los módulos. Si el divisor ya va bien pero el create sigue roto → las keys no bastan.
2. Si el código es actual y sigue roto: capturar la **PRIMERA** excepción (el origen, no la cascada) durante
   un create **manual** desde panel limpio: resetear `window.__errs`, un solo create con el desplegable, leer
   el stack de origen → nombra el detonante real (probable: el `<select>` desmontado durante su propio
   change/blur, `action_buttons.js` ramas de create).
3. Implementar el **error boundary en `draw()`** (la hardening de `2be25ed` nunca hecha) como red robusta.

Herramientas reusables: `obs_listen.py` (CDP→OBS :9222, captura de excepciones),
`obs_verify.py`/`obs_probe.py` (conducción del panel por CDP) — persistidas en `tools/debug/` en
sesión 33 (antes morían con el scratchpad por-sesión). El `dev_server_faithful.py` se fusionó en
`host/tools/dev_server.py` en sesión 33 (verificado 13/13 en ejecución) y se borró.
Sin commits de código verificado como funcional: el fix de keys + divisor está desplegado pero NO confirmado.

### 2026-07-11 — Sesión 33: bug de Action Buttons RESUELTO (select nativo en CEF); tooling persistido

Apertura: 3 sesiones de contexto gastadas en el bug; preocupación del usuario por cambios-relleno y por
la memoria de conexión OBS/backend (20 min perdidos reconectando). Acciones de infraestructura:
- Recuerdo `spectra-obs-cdp-backend-recipe` escrito (receta verificada contra código; grados de
  verificación explícitos). Herramientas de sondas persistidas del scratchpad por-sesión (morían entre
  sesiones) a `tools/debug/` (commit `2d71dae`).
- `dev_server_faithful.py` fusionado en `host/tools/dev_server.py` tras verificarlo en ejecución
  (sonda HTTP 13/13: mutación set_button/set_button_grid + SSE `show_edited`, stock intacto) y borrado
  (commit `2e23e3c`). Límite anotado: no invertir más en fidelidad del dev_server; bugs de CEF solo
  reproducen en OBS vivo.

Canary de caché (plan sesión 32) respondido en minutos: el CEF corría el código actual (divisor OK
manual + `Debugger.getScriptSource` con las keys y sin el focus-ref) → **no era caché; las keys no
eran el fix**.

Diagnóstico en el CEF vivo (CDP :9222), descartando eslabón a eslabón con evidencia:
- Comando y bridge sanos: el create manual siempre llegó (`button_layout` mutado en server).
- Render sano: tras `Page.reload` el botón aparece.
- Tubería viva sana: create sintético por fetch → SSE `show_edited` → resync → DOM actualiza (espía
  EventSource + logger de fetch in-page).
- Listener CDP a nivel de protocolo (red+navegaciones+crash+excepciones, sobrevive recargas;
  `tools/debug/` + scratchpad `obs_netlisten2.py` con captura de cuerpos): en la reproducción manual
  el panel RECIBE el snapshot correcto (`slots=1` capturado con `Network.getResponseBody`) pero el DOM
  no lo pinta, y la excepción `insertBefore` **seguía ocurriendo pese a las keys**, la primera vez al
  interactuar con el `<select>` (antes del create). Pistas falsas descartadas por el camino: caché
  HTTP del snapshot (fetch plano == no-store), carrera FIFO en `engine_.post` (orden correcto leído
  en `bridge_server.cpp:127-161`), `resync`/`applySnapshot` (código correcto; Play/Edit re-render
  probó que el store no tenía el dato).

**Causa raíz confirmada:** interacción manual con el `<select>` nativo en CEF 127 corrompe el commit
de Preact → primera excepción `insertBefore` → vdom↔DOM desincronizados → todo render posterior pinta
mal (botón invisible, `+` duplicado) hasta recargar la página. Solo el gesto humano sobre el menú
nativo lo dispara (ni Chrome ni CDP sintético).

**Fix (commit `ad16d74`, UI-only):** picker de tipos con botones planos (fuera el select nativo) +
error boundary en `draw()` (si un commit lanza: `render(null)` + `replaceChildren` + re-render; la
hardening anotada en `2be25ed` que nunca se implementó). Verificado offline (probe.py adaptado:
create en vivo 2→3, addpage estable, 0 errores) y desplegado con recarga cache-busted. **Smoke del
usuario en OBS: "va perfectamente".** Con esto el slice 3c-2 queda funcionalmente completo. La
deviación de `diseno.md` anotada en sesión 29 se aplicó en sesión 34 (§3 layout a nivel de show,
§4 fila Cart → Action Buttons): **3c-2 cerrado del todo.**

**Segunda parte (pulido a petición del usuario, todo UI-only, smoke OK "va perfecto"):**
- Commit `53d0529`: resaltado `drop-target` también al mover botones dentro de la rejilla (antes solo
  al arrastrar desde la cuelist); badge de cadena (`.ab-ref`, `⛓`) en botones `cue_ref` — los owned no
  llevan nada; columna Next en blanco para `do_nothing`; limpieza de `tools/debug/` (fuera
  `obs_verify.py`/`obs_probe.py` de la era del select, dentro `obs_netlisten.py`).
- Commit `6bbc297`: **el editor de la columna Next (select nativo) cayó en la misma patología CEF**
  (dejaba elegir pero la celda no actualizaba). Nuevo `dropdown.js`: desplegable propio (botón + lista
  posicionada, cero `<select>`), un solo abierto a la vez, cierra con click fuera/Escape. Sustituye:
  Add… del toolbar, celda Next (doble clic abre; caret discreto al hover) y monitoring de buses.
  **Decisión del usuario: el inspector conserva sus selects nativos** (le funcionan). Y la "línea" en
  la columna target (visible en captura CDP del panel vivo): `display:flex` directamente sobre el `<td>`
  rompe el layout de tabla en CEF y pinta el borde a media altura — el flex vive ahora en `.t-wrap`.
- **Regla de proyecto:** ningún `<select>` nativo nuevo en el panel (CEF lo corrompe); usar
  `dropdown.js`. Si los selects del inspector dan síntomas, migrarlos igual.
- Verificación: sondas CDP offline (7/7 pulido + 13/13 dropdowns/target) + regresión del create de
  Action Buttons en cada tanda + comprobaciones en el CEF vivo (código servido, Next en blanco).


### 2026-07-11 — Sesión 34: deviación de diseno.md aplicada (3c-2 cerrado) + tanda quirúrgica (3 slices)

Apertura: deviación de Action Buttons aplicada a `diseno.md` (§3 layout a nivel de show, §4 fila
Cart → Action Buttons; commit `61b42e5`) — **3c-2 cerrado del todo**. Pregunta del usuario sobre
plugins: hoy el único eje de terceros son cue-types; su visión (plugins de UI y de core) quedó
como TODO "ejes de extensibilidad" con spec propia (commit `94c611a`). "Mostrar HTML" cabe ya como
cue-type futuro.

Tanda quirúrgica a petición del usuario ("uno a uno, sin specs ni planes"), TDD por pieza, un
commit por pieza, verificación CDP offline de cada UI:
- **Playlist repeat/shuffle** (`b5ecf14`): decisiones del usuario — permutación por pasada
  (rebaraja cada vuelta, la nueva no abre con la que acaba de sonar) y repeat infinito hasta stop.
  `Live.playlist_order` + `build_playlist_order` (mt19937 del engine), duración indefinida con
  repeat, flags serializados solo cuando true, checkboxes en inspector para grupos playlist.
- **Renumerado jerárquico** (`b9184d4`): decisión del usuario — recursivo con dígitos.
  `child_suffix(k, n)`: ancho por nivel según n, sufijos nunca acaban en '0' (CueNumber normaliza
  recortando ceros finales → fusionaría ramas anidadas); 10+ hermanos van 01..09, 11..19, ...
  `RenumberCommand` guarda (id, número) de todo el árbol y revert restaura por find_cue.
- **Balance L/R de buses** (`3e084b2`): `Bus.balance` -1..+1 en el show file, seam
  `set_bus_balance`/`bus_balance` en ObsBackend, aplicado en la mezcla del clock member de
  `spectra_bus` (atenúa el lado contrario; atomic leído en el hilo de audio) — independiente del
  balance nativo de OBS (su columna gris en props avanzadas es global de OBS, no nos afecta).
  Sin señal nativa que lo espeje: `set_level` marca dirty él mismo. Slider en el panel de buses
  (throttle 80 ms como el fader), doble clic centra; `bus_levels` y read-back al guardar lo llevan.

Suites: core 529→585 aserciones (160 casos), host 478→485 (120). Sondas CDP: checkboxes playlist
(edit_cue correcto por click) y balance (2 sliders, native 0.25 leído, move → balance -0.5,
dblclick → 0). Trampa menor de sonda: esperar por el elemento concreto, no por `.inspector`
(timing del primer render). Plugin recompilado, dll archivado (`.20260711-232453.bak`), desplegado,
OBS relanzado (bridge :57866). **Smoke del usuario: todo OK en las tres piezas.**

### 2026-07-12 — Sesión 35: tanda de TODOs sencillos — preview fuera, cue de control, fades UI cerrado

Tanda a petición del usuario ("los más sencillos, uno a uno, sin spec ni plan"), TDD por pieza,
un commit por pieza, sonda CDP offline por cada cambio de UI. Todo con smoke del usuario OK.

- **Preview eliminado** (`048cbcd`): gap-check nº 2 resuelto por eliminación — el ▶ de fila
  (`play_cue` → `trigger direct`) ya cubría la audición; `preview` solo añadía apilar instancias
  ignorando retrigger. Decisión del usuario: quitarlo. `Live::preview` renombrado a
  `out_of_sequence` (el flag es esencial: lo usan la propagación a hijos de grupo, la no-selección
  en start_first_enter y la supresión de next actions).
- **Fade cue → cue de control** (gap-check nº 1, slice "fades UI" cerrado entero):
  - `626cac7`: fade cue expuesta en la UI (FadeCueType metadata-only; el engine ya ejecutaba
    `begin_fade`). Corrección de rumbo del usuario: quería una cue de modificación genérica.
  - `7735bd6`: tipo `control` con `action` fade/start/stop/pause/resume (`begin_control`;
    instantáneas terminan al momento). `show_when` genérico en descriptor (el inspector lo honra),
    kind `cue` (picker con dropdown.js → `cue.target`), `curve_from_json` acepta string plano,
    columna Target resuelve número·nombre. Sin migración (no existían shows con fades).
  - `11cc723`: start+Duration fuerza fade-in en el target (inyección en el snapshot de la
    instancia vía `trigger_cue`, refactor de `trigger`; el show no se toca). Petición del usuario:
    poder relanzar con fundido cues que no tienen fades propios.
  - `b058300`: campo "Fade time" en la sección control (kind genérico `duration` = mismo valor
    que Duration de Basics; "así es más claro" — usuario) y label "Param to fade (volume/opacity;
    blank = auto)".
- **Fade in/out por cue** (`aea5427`, UI-only): la tubería entera ya existía (audio/vídeo/imagen
  aplican `fade_in` al arrancar; el engine rampa `fade_out` al parar) — solo faltaban los dos
  TimeFields en Basics. La nota de sesión previa que decía que faltaba en audio/vídeo era errónea.
- **dev_server extendido**: refleja `select` y `edit_cue` (necesario para sondear el inspector
  y la UI condicional offline). Trampa de sonda: commits de inspector via
  `dispatchEvent(new FocusEvent('blur'))`, no `blur()`.

Suites finales: core 601 aserciones (162 casos), host 501 (122). Cuatro despliegues de dll
(backups `.20260712-002531/-020759/-022758/-023242.bak`), OBS relanzado en cada uno.
TODO nuevo: revisar next actions (semántica/labels/utilidad de select_after). Próxima sesión:
documentar backend o varias cue lists.

### 2026-07-12 — Sesión 36: tanda quirúrgica — relink automático + hotkeys de transporte

Revisión de los 5 gap-checks restantes contra el código. Decisiones del usuario: varias cue
lists aplazado (una lista por show por ahora); relink y teclado, quirúrgicos con brainstorming
previo (sin spec/plan). TDD por pieza, un commit por pieza, ambos smoke OK ("funciona
perfectamente los dos").

- **Relink automático de media** (`81b3c1c`): corrección de rumbo del usuario durante el
  brainstorming — nada de diálogos ni operación por carpeta: los archivos se esperan en la
  carpeta del show y el relink es automático, como QLab. Core: `relink_missing_media` en
  `load_show` (búsqueda recursiva por nombre de archivo; menos profundo gana, luego alfabético;
  `LoadResult.relinked` informa). Host: `open_show_on_engine` marca dirty si hubo relinks
  (el guardado persiste el fix) y saca la lista; `bridge_server` la loguea con `obs_log`.
  El relink por cue ya existía (Browse… del inspector revalida broken) — el usuario no lo conocía.
- **Hotkeys select prev/next** (`417414c`): `Engine::select_next/select_prev` (DFS aplanado
  como las flechas del panel, clamp en extremos, sin playhead arranca en la primera),
  registrados como hotkeys frontend "Spectra: Select previous/next cue". Petición del usuario
  de categoría propia en Ajustes → Atajos investigada contra el código fuente de OBS
  (`LoadHotkeySettings`, `obs-hotkey.c`): los hotkeys frontend se pintan planos sin encabezado,
  y el encabezado por source exige source pública (libobs rechaza privadas) — el hack de la
  source dummy pública exigiría además persistir bindings a mano. Decisión del usuario:
  prefijo "Spectra:" (contiguos + filtrables) y sin hack. Los defaults del panel
  (Space/Escape/flechas) se quedan como están.

Suites: core 613→623 aserciones (168 casos), host 505 (123). Plugin desplegado (backup
`.20260712-035709.bak`), OBS relanzado. Gap-check: quedan logging propio (nº 5) y crosspoints
(nº 6, fusionar con multi-bus). Nota: state.md supera las ~400 líneas; toca proponer archivado
de History en una próxima apertura.

### 2026-07-12 — Sesión 37: mantenimiento de History + next actions simplificadas + doc del backend

Apertura: archivado de History (sesiones 22-33 movidas a `.archive/state-history-2026-07.md`,
commit `cc5b473`); state.md de 921→331 líneas. Tanda quirúrgica de TODOs (petición del usuario,
"uno a uno").

- **Next actions simplificadas** (`c26dc6a`, TDD): decisión del usuario (AskUserQuestion) —
  eliminar `select_after_postwait`/`select_after_end` del core (enum `cue.h`, `show_io.cpp`,
  `engine.cpp`). Razón: el GO ya adelanta el playhead, así que los `select_after_*` eran
  redundantes y además lo tiraban hacia atrás si el operador lo había movido. Shows viejos que
  los lleven cargan como `do_nothing` (test RED→GREEN en `test_show_json.cpp`; el test de
  sequencer de select se retiró con la feature). `trigger_after_postwait` se queda (auto-continue
  clásico, ancla al post-wait que corre desde el arranque; `trigger_after_end` ancla al fin real).
  Verificado: core 625 / host 505 verdes, sonda CDP offline en verde. Tras el smoke OK del usuario,
  **renombrado de labels a nomenclatura QLab** (petición del usuario, UI-only `strings.json`):
  campo `Next action`→`Continue`; `Do not continue` / `Auto-continue` / `Auto-follow`. QLab llama
  al campo "Continue mode" con esos tres valores; términos estándar de cues de teatro, no marca.
- **Doc del backend** (`docs/backend.md`): referencia trazada al código real (no a los planes) —
  capas core/host/seam/UI, hilos (engine ~5 ms vs Qt main), `ObsBackend` (Real toca libobs con
  mix de buses por callback del clock member; Fake para tests), ChannelPool, BusManager, los 4
  cue-types registrados (`audio`/`video`/`image`/`control`) + contrato `CueType`/`CueInstance`,
  bridge (rutas, token `X-Spectra-Token`/`?token=`, lista de comandos, snapshot, eventos SSE),
  ciclo de vida de `plugin_main` (orden crítico de unload).

Plugin recompilado por el cambio de core (dll 22:14, backup `.20260712-221624.bak`), desplegado,
OBS relanzado; strings del renombrado copiadas aparte (UI-only). **Smoke del usuario: "funciona
todo perfectamente".**

### 2026-07-12 — Sesión 38: gap-check nº 1 cerrado en el registro + diseño del event logger (nº 5)

Sesión de diseño, sin código de producción. Dos cosas:

- **Gap-check nº 1 (fades UI)**: el usuario notó que parecía hecho. Verificado en código
  (`ControlCueType` registrado en `plugin_main.cpp`; `fade_in`/`fade_out` commitean en
  `inspector.js:78-92`, ocultos para grupos y control cues). Era un descuido de redacción: el slice
  "fades UI" (= nº 1) estaba cerrado en sesión 35 pero el punto de la lista quedó sin tachar. Tachado
  con traza a los commits.
- **Event logger (gap-check nº 5)**: brainstorming → spec → plan.
  - Propósito (decisión del usuario): canal observable de lo que la app hace por dentro, para tres
    consumidores — debug propio/asistido por IA, autores de cue-types de terceros, y una IA que opere
    la app. Divergencia con diseño §5 (que lo pedía como post-mortem) registrada en el spec.
  - Decisiones del usuario: V1 = eventos que el engine YA emite, enriquecidos con número/nombre de cue,
    sin tocar el core; un archivo por sesión de OBS.
  - Diseño: `EventLogger` host en C++ puro (testeable sin Qt/OBS), suscrito al `EventBus`, escribe
    JSONL con hilo escritor propio (el hilo del engine nunca bloquea, `engine_thread.h:15-16`); índice
    id→(número,nombre) cacheado y refrescado vía el poster en `show_loaded`/`show_edited` (patrón
    `BusManager`, porque `EngineThread` encapsula el `Engine`).
  - Búsqueda web (a petición del usuario): `OBSInfoWriter` (partouf) es el precedente directo y valida
    el enfoque (archivo strftime propio + timestamps relativos al arranque). Alternativa
    `base_set_log_handler` evaluada y descartada (es global — captura todo OBS — y texto, no eventos
    estructurados; el `EventBus` tipado es superior).
  - Huecos cerrados en spec/plan durante el diseño: no-bloqueo del hilo del engine (hilo escritor),
    resolución cue vía índice cacheado (no leer el show por evento), ruta `obs_module_config_path("logs")`,
    orden de teardown (contrato del `BridgeServer`: `shutdown()` antes del join, destruir después),
    modelo real del `Show` (`for_each_cue`, no `show.cues` — que no existe), `dump()` con
    `error_handler_t::replace` + try/catch (UTF-8 inválido lanzaría en el hilo del engine), y que el
    logger es C++ puro (el reporte a `obs_log` lo hace `plugin_main` mirando `active()`).
  - Commits: `f749c9f`, `0bf1ea6`, `bf67640` (spec), `eeae81f`, `9d6d05d` (plan).

Próxima sesión: **ejecución inline del plan del event logger** (5 tareas TDD). Tras el smoke OK,
cerrar gap-check nº 5 en el TODO y añadir entrada en History. Quedan abiertos crosspoints (nº 6,
fusionar con multi-bus) y logging ya en marcha.


---

_Sesiones 39-61 movidas desde state.md el 2026-07-26 (sesión 68, mantenimiento).
Aparecen en orden inverso (61 → 39), como estaban en state.md._

### 2026-07-22 — Sesión 61: gap-check roadmap + features de QLab no cubiertas (investigación 3)

Sesión de análisis, sin código. Arranca leyendo `state.md`; deriva a revisar el roadmap y qué queda
diseñado por implementar.

- **Roadmap**: confirmado en `.archive/state-history-2026-07.md` (sesión 4) que eran **4 planes
  secuenciales** (core / host / bridge+UI / control externo). **No hay Plan 5**: el Plan 4 (§7 control
  externo, MIDI/OSC) es el último. Todo lo posterior fueron slices de gap-check, no planes numerados.
- **Gap-check dominio QLab (inv 1 y 2)**: todo implementado o en TODO. Verificado en código que faltaba
  confirmar: fill modes fit/fill/stretch **sí existen** (`enum FillMode` en `obs_backend.h`, en host no
  en core — por eso un grep a core dio vacío); campo `notes` existe (`cue.h:65`); arm/disarm existe en
  core (`cue.armed`). Curvas de fade separadas subida/bajada: **subsumido en los keypoints** (decisión
  del usuario), sin TODO propio; los fades actuales (modos + tiempos) se quedan como están.
- **Choke groups**: idea del usuario (no es de QLab). Exclusividad estilo drum pads para Action Buttons.
  Apuntado como TODO nuevo. Decidir si group mode nuevo, flag de button set, o ambos.
- **Investigación 3** (`docs/archive/investigacion-hallazgos-3.md`, nueva): el usuario detecta que las
  investigaciones 1/2 no barrieron todo QLab. Búsquedas web (docs oficiales v5 + foros/GitHub OBS):
  - **Modelo de vídeo QLab v5**: jerarquía Stage → Region → Output Route → Device; stages ilimitados;
    cues targetean stages no devices; warp Perspective/Linear/Bézier; edge blending; masking; per-region
    warping. Spectra hoy = un stage con una region rectangular sin warp.
  - **Viabilidad OBS**: corner-pin viable (shader `obs-shaderfilter`/StreamFX); bézier/mesh y edge-blend
    difíciles (shader propio); masking viable (filtro nativo); multi-device no encaja (OBS ya es la capa
    de salida); multi-surface viable pero complejo.
  - **Tipos de cue v5**: ~20 (Audio, Mic, Video, Camera, Text, Light, Network, MIDI, MIDI File, Timecode,
    Group, Start/Stop/Pause/Load/Reset, Devamp, GoTo, Target, Arm, Disarm, Wait, Memo, Script).
- **Decisiones del usuario**: multi-device **descartado**; corner-pin de una superficie **recomendado**
  (mejor valor/coste, filtro shader, no toca el modelo de cue); multi-surface **idea parada** (sin cola);
  nuevos cue-types afines **Camera/Text/Mic** a TODO (fáciles en OBS, altos en valor); familia
  action/integration restante (Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo) bajo el
  paraguas §7/Plan 4.
- **5 TODOs nuevos** en `state.md`: choke groups, cue-types afines, corner-pin, multi-surface parado +
  multi-device descartado, familia action/integration.
- Sin cambios de código; árbol solo con `state.md` + `docs/archive/investigacion-hallazgos-3.md`.

### 2026-07-22 — Sesión 60: gap-check diseño vs código, `preserve_pitch` eliminado

Revisión de `diseno.md` completo contra los TODO buscando huecos perdidos (petición del usuario).
Cubierto ya: crosspoints, geometría vídeo/imagen (`geometry_params.cpp`), autosave + recuperación
de crash (§3, en `bridge_server.cpp`/`plugin_main.cpp`), multi-listas, Action Buttons, logging,
hotkeys. Tres huecos reales encontrados:

- **`preserve_pitch` (flag que miente) — ELIMINADO del código vivo.** No era código muerto: el rate
  es una feature viva (campo "Speed" en el descriptor de audio y vídeo, 0.1–2.0, aplicado vía
  `speed_percent`). Lo falso era `preserve_pitch`: parseado, guardado y pasado al backend, pero
  **nunca honrado** (ffmpeg no preserva pitch), sin UI, default `true`. Decisión del usuario:
  preservar pitch (time-stretch) **descartado totalmente** (territorio de DAW, no se hará bien); el
  **varispeed se conserva** (control de velocidad con el tono desplazándose, útil en directo; el
  usuario lo retomará al construir los envelopes). Quitado de `audio_params.{cpp,h}`, `obs_backend.h`,
  `audio_cue.cpp`, `video_cue.cpp`, `test_audio_params.cpp`, `test-show.spectra`; nota falsa de
  `real_obs_backend.cpp` (que decía "recorded in state.md TODO" sin existir) corregida a la realidad;
  campo relabelado a "Speed (1 = normal; pitch shifts)" en ambos descriptores y en `dev_server`.
  `diseno.md` §1b actualizado. Behavior-preserving → **sin redeploy del dll** (sale con el próximo).
  Verificación: host 707 assertions / 180 test cases PASS (−1 assertion vs s59, la de `preserve_pitch`).
- **Slices de audio** — verificado como feature real de QLab (`qlab.app/docs/v5`), no relleno del
  diseño. Añadido como TODO nuevo (ver TODO). Sin abrir.
- **Rate 0.03–33** del diseño: inalcanzable (ffmpeg clampa 1..200 → 0.1..2.0). Anotado en `diseno.md`.

### 2026-07-22 — Sesión 59: loop points + devamp (diferido nº2 del editor de audio)

Cuarto y último slice del grupo A+B (orden 7→5→1→2). Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (17 tasks TDD), todo en una sesión. **No UI pura**: toca core, host
y UI, con recompilación de dll. Commits `172a153`…`d64710b` (spec `dc68cf8`, plan `3a69de4`).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-21-spectra-loop-devamp*`.

- **Precedente QLab** (verificado en docs durante brainstorming): slices con cuenta de repeticiones;
  salir del loop es un verbo propio (Devamp cue), no el stop; salida precisa al final del loop. Se
  copió el verbo aparte; NO los slices de N tramos (una región + cola basta). El usuario validó QLab
  como referencia ("mucho mejor").
- **Diseño** (decisiones del usuario, una a una): región de loop gateada en Loop on; devamp por dos
  vías (cue control + botón Active Cues), sin hotkey; el out corta la cola; seek más allá de loop end
  = devamp implícito. La costura del salto ya estaba medida (spec s45: ~44 ms, inapreciable) → sin
  spike. El usuario paró a preguntar "¿es lo mejor para la app?" cuando el spec creció; se acordó
  **partir en parte A (mover el out) + parte B (loop/devamp)** dentro de un solo slice/deploy.
- **Parte A — el out-point deja de ser `duration_override`**: hallazgo crítico del gap-check del spec.
  El override no solo daba duración finita (cortaba el vamp) sino que programaba una **parada dura**
  (`engine.cpp:254`). Cuarta vía elegida (recomendación mía sobre las 3 del spec): sacar el out a
  `media_out_ms` **siempre** (simétrico con `media_in_ms`), no solo con Loop on. Migración de esquema
  en `show_io.cpp` (`duration_ms`→`media_out_ms`, suma el in-point porque pasa de longitud a posición
  absoluta); `duration_of` deriva de `media_out−media_in`. El show real (`test-show.spectra`) intacto:
  su único `duration_ms` está en una cue image, que conserva el override. Consecuencia: el corte en
  out lo hace ahora el sondeo de posición de `update()` (Task 8), no el reloj del engine.
- **Parte B — el loop vuelve por posición**: `MediaSettings` transporta loop+out; `MediaPlayback`
  gana `setup_region` (clamp a [in,out], región efectiva solo con play_count 0 y end>start),
  `update()` sondea `media_time` y salta a loop_start con `seek_file` (coordenadas de archivo, sin
  sumar in-point — por eso helper aparte de `seek()`); `devamp()` baja la bandera; el bucle de
  `pending_ends_` gana `devamped_end` (una cue de región devampeada cuya cola llega al fin del archivo
  termina en `media_ended`, no reinicia — el loop infinito sin región de s45 queda intacto).
- **El verbo por las capas**: `CueInstance::devamp/vamping` (virtuales no-op); `Engine::devamp` +
  evento `cue_devamped`; acción `devamp` en la cue control; comando `devamp_cue`; flag `vamping` en
  `LiveInfo`→snapshot JSON→`store.js` (reset por `cue_devamped`, preservado entre ticks de progreso);
  `flattenActive` lo lleva a la fila; botón ⤼ en Active Cues solo si vampea.
- **Gap-check del plan** (7 huecos corregidos antes de ejecutar): cadena de `vamping` rota (el bridge
  no ve `live->media`, el flag debía nacer en core); corte del devamp roto para colas al fin del
  archivo; el out sin funcionar entre tasks 1 y 8; `pass_ms_` en `create_instance` no en `start()`;
  `Engine::devamp` con `live_of`/`live_` reales; 3 llamadas a `effective_media_duration` por archivo
  no 2; forma de fila `row.cue.id`. Hallazgo extra en ejecución: **vídeo comparte `AudioParams`**, no
  hay params separados.
- **Verificación**: core 759, host 708, node 97, sondas `probe_loop_devamp` (nueva) +
  `probe_waveform`/`probe_fade_curve`/`probe_stereo_waveform`/`probe_waveform_zoom` PASS en
  aislamiento. dev_server refleja `devamp_cue` + flag `vamping` en `_set_live`; la sonda activa Loop
  vía `edit_cue` para no tocar el fixture (probe_waveform sigue viendo 4 handles).
- **Deploy**: dll recompilado (backup `spectra-obs.dll.20260722-134924.bak`) + 6 archivos UI
  (`waveform.js`, `sidebar.js`, `active_cues.mjs`, `styles.css`, `strings.json`, `store.js`), OBS
  (Steam) relanzado.
- **Smoke del usuario**: destapó que los handles de loop nacían **sobre** los de in/out (loop_start=in,
  loop_end=out por defecto) y pintados debajo → se veían azules, parecía que in/out desaparecían; y sin
  poder mover loop_end hacia dentro no había cola. Fix (commit `d64710b`, UI pura): handles de loop a
  la banda inferior, verdes, pintados encima (z-index 3). Redeploy de `waveform.js`+`styles.css`.
  **Revalidación del usuario OK ("ahora está perfecto").** Aclarado al usuario: in/out (recorte del
  clip) y loop (subtramo que repite) conviven, no se sustituyen; la cola es el tramo loop_end→out.

**Grupo A+B COMPLETO (7→5→1→2, sesiones 56/57/58/59).** Diferidos del editor que quedan fuera del
A+B: (3) automatización de keypoints, (4) thumbnails de vídeo, (6) precomputar peaks al importar.

### 2026-07-21 — Sesión 58: zoom + scroll en la onda (diferido nº1 del editor de audio)

Tercer slice del grupo A+B (orden 7→5→1→2). Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (5 tasks), todo en una sesión. UI pura (el host ya entrega los
bytes por `/api/media`; decode, peaks y vista viven en JS). Commits de ejecución `22ab3e8`…`697bcf2`;
spec `44a867f`/`dff1f51`, plan `f025e29`/`1930f11`. Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-21-spectra-waveform-zoom*`.

- **Diseño**: ventana visible `[startMs,endMs] ⊆ [0,fileMs]`, todo el pintado/interacción mapea
  contra ella. Decisiones del usuario (una pregunta a la vez): rueda (zoom al cursor) + botones +/−;
  nitidez recomputando peaks desde las muestras crudas (no estirando los 2000); estado **efímero**
  (al cambiar de cue vuelve a full, no recuerda); sin auto-scroll del playhead (YAGNI).
- **Ejecución**: (1) `waveform_peaks.mjs` puro (`computePeaksRange`/`zoomWindow`/`clampWindow`, 11
  tests node); (2) `envelopePoints` gana `viewStartMs`/`viewSpanMs` retrocompatibles; (3) retención
  de `rawChannels`+`mono`+`sampleRate` en el decode y `paint` reescrito a ventana con **memo** de
  peaks por `(target,ventana,canales,ancho)` (playback no recomputa cada frame), `overflow:hidden`
  en `.wf-lane`, refactor fijado a full verificado por las sondas existentes; (4) vista efímera en
  `uiState.waveformView` con **reset por cambio de selección en `draw`** (no por escritura en
  render → evita `draw` re-entrante), controles rueda/botones/barra/shift-rueda + estilos + strings
  + sonda `probe_waveform_zoom.py`; (5) verificación + deploy.
- **Gap-checks**: spec — vista en `uiState` (precedente del timeline zoom) no en variable de módulo;
  memo de peaks por perf; retener `mono` completo además de `rawChannels`; firma de `envelopePoints`
  fijada; `.wf-lane` sin `overflow:hidden` hoy. plan — aserción de seek contra la ventana **actual**
  (post-scroll `s3,e3`) no la previa; `view()` de la sonda defensivo ante remonte del canvas;
  `fileMs≈500` (WAV fixture) aunque `durations["c1"]=83500`; `c2` (video) para el reset, no un grupo.
- **Tropiezo en ejecución**: `probe_waveform` falló una vez en el drag de fade-in (`select` en vez de
  `edit_cue`) — flake de timing (PASS al reejecutar sobre los mismos cambios y sobre baseline). No era
  regresión.
- **Verificación**: node 96/96; `probe_waveform_zoom` PASS (wheel 500→334, +botón →222 centrado,
  scroll mantiene span, seek dentro de ventana, reset a full, sin errores); regresiones
  `probe_waveform`/`probe_fade_curve`/`probe_stereo_waveform` PASS en aislamiento.
- **Smoke del usuario OK ("todo ok").** Deploy: 7 archivos UI (`waveform_peaks.mjs`, `curves.mjs`,
  `waveform_data.js`, `waveform.js`, `app.js`, `styles.css`, `strings.json`) al plugin instalado, sin
  recompilar dll, OBS relanzado.
- **Bug post-smoke: el thumb de la barra no se desplazaba** (la onda sí). Causa: el thumb usaba
  `pct()`, que es relativo a la **ventana visible**, así `pct(v.startMs)` valía 0 siempre y quedaba
  clavado en `left:0%`. Fix (commit `4f5b701`): posicionar el thumb contra el eje del **archivo**
  (`v.startMs / fileMs`). La sonda no lo cazó porque solo miraba `dataset.viewStart/viewEnd` (el
  estado, correcto), no la posición visual; ampliada con aserción de que el `left` del thumb crece
  tras el scroll (27.8% → 36.5%). **Revalidación del usuario OK ("va todo perfecto").**
- **Incidente de proceso**: reinicio del PC del usuario a mitad de sesión, sin poder atribuirlo a un
  comando concreto (no se ejecutó ninguno en ese turno). Precedente relacionado: BSOD en sesión 24.
  Candidato con más filo en el ciclo actual: el `taskkill /F /T /PID <chrome>` del `finally` de las
  sondas CDP (mata el árbol; sin verificar que el PID siga siendo Chrome). Sin endurecer.

**Próximo del grupo A+B: #2 loop start / release points sobre la onda.**

### 2026-07-21 — Sesión 56: fade handles como curva (diferido nº7 del editor de audio)

Primer slice del grupo A+B (orden 7→5→1→2, decisión del usuario) de los 7 diferidos del editor de
audio. Brainstorming → spec → gap-check spec → plan → gap-check plan → ejecución inline (4 tasks),
todo en una sesión. UI pura (el backend ya aplicaba `curve` en los fades por-cue). Commits de
ejecución `5a6e085`…`0855b9b`; spec `7d344f8`/`850c103`, plan `b7f2eb9`/`f40d88b`. Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-20-spectra-fade-curves*`.

- **Diseño**: (A) elegir la forma de `fade_in`/`fade_out` desde el inspector; (B) dibujar la rampa
  como línea de envelope sobre la onda **intacta** (decisión del usuario: opción envelope, no atenuar
  la onda — "se ve lo original que es más útil"). 4 presets del core (linear/ease_in/ease_out/s_curve),
  `custom` no se crea desde UI. Hallazgo clave: el engine y los cue-types **ya aplican** `curve`
  (`audio_cue.cpp:56`, `video_cue.cpp:70`, `image_cue.cpp:38`, `engine.cpp:608`) → item 7 = UI pura.
- **Ejecución**: (1) `curves.mjs` puro (`curveValue` espejo de `core/src/curve.cpp` + `envelopePoints`,
  11 tests node); (2) `Dropdown` de curva por fade en el inspector + fix de que commitear la duración
  descartaba la curva; (3) envelope en `waveform.js` (`paint` extendido con fades+curvas); (4) sonda
  `probe_fade_curve.py` PASS + regresión `probe_waveform` PASS + node 80/80.
- **Gap-checks**: spec — `edit_cue` del dev_server muta (no enlatado), sonda no toca el fixture por
  defecto, geometría de envelope como función pura (canvas no inspeccionable por DOM), `custom` con
  objeto `{shape,points}`. plan — hueco crítico: el panel inferior monta SOLO la pestaña activa
  (Inspector y Waveform mutuamente excluyentes, app.js:579-585) → sonda partida en 2 fases.
- **Tropiezo en ejecución**: un test de `envelopePoints` asumía un punto de muestreo exacto (`x===500`)
  que con fades de 700 no cae en la rejilla; reescrito a "ningún punto alcanza el tope". Implementación
  correcta.
- **Smoke OK** ("todo ok"). **Dos ajustes post-smoke** (commit `0855b9b`): (a) baseline de la envelope
  al **fondo** (`y=height·(1−g)`, silencio=−∞ como los DAW) en vez del centro; (b) preservar la curva al
  arrastrar el handle de fade en el waveform — `onFadeIn`/`onFadeOut` la reseteaban a linear (mismo bug
  que tenía el inspector). Sonda ampliada con aserción del arrastre (`drag_curve==ease_out`). Redeploy
  de `curves.mjs`+`waveform.js`, OBS relanzado. **Smoke final OK ("todo está ok").**
- Deploy: 4 archivos UI (`curves.mjs` nuevo, `waveform.js`, `inspector.js`, `strings.json`) al plugin
  instalado, sin recompilar dll (servido estático por path, `bridge_routes.cpp:resolve_static`).

### 2026-07-21 — Sesión 57: onda estéreo/multicanal toggleable (diferido nº5 del editor de audio)

Segundo slice del grupo A+B (orden 7→5→1→2). Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (8 tasks), todo en una sesión. UI pura (el host ya entrega los
bytes del media por `/api/media`; decode y peaks viven en JS). Commits de ejecución
`59a4f5f`…`a545051`; spec `d9ecf39`/`5e3e357`, plan `67554a8`/`4220727`. Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-21-spectra-stereo-waveform*`.

- **Diseño**: toggle mono/canales como **preferencia global de UI** (no por-cue), archivo mono →
  una sola onda, y **generalizado a N canales** (petición del usuario: hay audios de 3+ canales;
  5.1/7.1 → una banda por canal, alto repartido a partes iguales, sin scroll, el panel es
  redimensionable). La vista mono actual (`mixdown`) se conserva.
- **Ejecución**: (1) `channelBands(height,n)` puro en `waveform_peaks.mjs` (geometría de bandas
  apiladas, `n===1` = geometría mono, 3 tests node); (2) flag `waveformStereo` en `layout.mjs`
  (default false, persistido); (3) peaks por canal en `waveform_data.js` (`channelPeaks[]` +
  `channels`, junto al `peaks` mono); (4) `paint` de `waveform.js` reescrito a N bandas en un
  **canvas único** (overlays —handles/seek/playhead/envelope— a altura completa del stack,
  separador fino entre bandas, `dataset.view`/`dataset.channels`); (5) wiring del prop desde
  `BottomPanel` (patrón `zoom`/`setZoom`, `toggleWaveformStereo`→`setLayout`) + strings + CSS;
  (6) fixture WAV del dev_server pasado a estéreo (L base, R octava a media amplitud); (7) sonda
  `probe_stereo_waveform.py` PASS + regresiones `probe_waveform`/`probe_fade_curve` PASS + node
  84/84; (8) deploy 7 archivos UI + smoke.
- **Gap-checks**: spec — `WaveformPanel` recibe solo `st` (el layout vive en `uiState.layout`) →
  props desde `BottomPanel`; init de `channelPeaks/channels` en loading/error; el toggle solo con
  onda lista (panel contextual) + deshabilitado en mono; fixture mono confirmado → pasarlo a
  estéreo sin regresar sondas. plan — ubicación del helper `toggleWaveformStereo` (hoisting, movido
  tras `setLayout`).
- **Tropiezo en ejecución**: `probe_waveform` falló al correrlo encadenado (`&&`) justo tras
  `probe_stereo` — contención del puerto 8765 (cada sonda arranca su propio dev_server, el teardown
  no libera el puerto a tiempo). En aislamiento PASS; no era regresión del código.
- **Smoke del usuario OK ("todo ok").** Deploy: 7 archivos UI (`waveform_peaks.mjs`,
  `waveform_data.js`, `layout.mjs`, `waveform.js`, `app.js`, `strings.json`, `styles.css`) al plugin
  instalado, sin recompilar dll, OBS relanzado.

**Próximo del grupo A+B: #1 zoom + scroll en la onda.**

### 2026-07-20 — Sesión 55: iconos por tipo de cue ejecutados (columna izquierda)

Repaso de estado (multi-listas, MIDI/OSC) → brainstorming → spec → gap-check spec → plan → gap-check plan
→ ejecución inline (5 tasks), todo en una sesión. UI-only (`host/data/ui/**` + `dev_server.py` + sonda).
Commits de ejecución `bea6dce`…`68f843c`; spec `78adfd8`/`b2f2379`, plan `831b8c0`/`a9b2777`.

- **Repaso previo**: aclarado que el fade-handles-como-curva es el diferido nº7 del editor de audio (no
  task aparte); que el "sidebar tipo QLab" tiene solo 3 slices (1/2/2b/3, completo s52), sin slice 4; y
  que MIDI/OSC vive solo en `diseno.md` §7 ("Plan 4"), sin spec/plan/código — **anotado como TODO nuevo**
  de integraciones para no perderlo.
- **Diseño**: decisiones del usuario (una pregunta a la vez): solo tipo base (5 iconos), cada cue muestra
  su icono incluidas las hijas de grupo, monocromo `currentColor`, columna propia a la extrema izquierda
  (no se indenta), Lucide inline sin dependencia. Enfoque "preparado para tipos futuros" resuelto barato:
  fallback genérico + hook opcional `descriptors[type].icon` (sin abrir la API C++ de extensibilidad).
  Gap-check del spec (5 huecos: franja de color a la celda de icono, `<th>` vacío, `currentColor` en SVG,
  grupos sin descriptor, fixture de la sonda). Gap-check del plan (5: forma real de la cue del fixture sin
  `duration_ms`/`notes`/`color`, `tdStyle` opcional verificado, `descriptors` inicial `{}`,
  `dangerouslySetInnerHTML` sin precedente, regresiones ampliadas).
- **Ejecución**: (1) `cue_icons.mjs` puro + 5 tests node; (2) celda de icono como primera de `CueRow` +
  franja movida + `<th>` + selector running a `nth-child(2)` + CSS `.cue-icon`; (3) cue `image` (`i1`) al
  fixture del dev_server (los otros 4 tipos + grupo con hija ya estaban); (4) `probe_cue_icons.py` PASS
  (9 headers, svg por fila, 6 `data-icon` correctos incluida la hija g1a=audio, `currentColor`);
  (5) suite node 65/65, deploy de 3 archivos UI al plugin instalado (sin recompilar dll), OBS relanzado.
- **Tropiezo en las regresiones**: 3 sondas parecían fallar; causa = las sondas **antiguas** (seek_row,
  seek_ruler, inspector_bottom) asumen un `dev_server` externo ya corriendo (las nuevas lo arrancan solas),
  y el comando de regresión del plan no lo contemplaba. Con server externo las 3 PASS. Descartada regresión
  de código restaurando los archivos a pre-ejecución (fallaban igual sin server). Y `node --test <dir>` no
  descubre en Node 24: usar glob `host/data/ui/*.test.mjs`.
- **Smoke del usuario OK** ("me encanta cómo está"). **Ajuste post-smoke**: icono de audio cambiado de
  `audio-lines` (onda de líneas) a `volume-2` (altavoz con ondas) por preferencia del usuario; redeploy +
  OBS relanzado.

### 2026-07-20 — Sesión 55 (cont.): paleta de iconos para añadir cues (click + drag)

Segunda feature de la sesión, salida del smoke de iconos. Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (4 tasks). UI-only. Commits de ejecución `9bdd04f`…`fec8d9e`; spec
`8ea5491`/`0a59bbd`, plan `357b556`/`0fb88d1`.

- **Diseño**: reemplazar el dropdown "add-cue" por una fila de 5 iconos (`cue_icons.mjs`). Decisiones del
  usuario: grupo = un icono con modo `timeline` por defecto (ajustable en inspector), no submenú de modos;
  click = añadir tras la selección; drag = drop-zones before/after/into del D&D de mover cues; soltar fuera
  = cancela. Gap-check del spec (4: `add_cue` del dev_server es enlatado → verificar por `/api/lastpost`;
  `group` no es descriptor, se añade aparte; `uiState.drag` render-safe; click sin selección hereda el add
  actual). Gap-check del plan (5: espera del playhead en la sonda tras `select`; `LAST_POST`/endpoints;
  import `Dropdown` se mantiene; orden `DESCRIPTORS`; propagación de `select`).
- **Ejecución**: (1) `resolveDropTarget(show, overId, zone)` extraído de `computeMove` (DRY), 12/12 dnd
  tests; (2) `Toolbar` con la paleta (`onPalettePointerDown` + `addCueOfType`), quitados los locals
  `add`/`groupModes`, CSS `.cue-palette`; (3) `probe_cue_add_palette.py` PASS (5 iconos en orden, click
  tras c1, drags before/after/into resuelven la location, drop-fuera no postea); (4) node 69/69, regresión
  `probe_seek_row` PASS, deploy de 3 archivos UI, OBS relanzado.
- **Tropiezo en la sonda**: los drags no posteaban porque dispatchaba `pointermove`/`pointerup` en `window`,
  y el handler (como `onRowPointerDown`) escucha en `document` — un evento sintético en `window` no baja a
  `document` (window es su ancestro). Arreglado dispatchando en `document`; el código de producción era
  correcto. `add_cue` del dev_server es enlatado (no muta), así que la sonda verifica el comando por
  `/api/lastpost`.
- **Smoke del usuario OK** ("todo está perfecto").

### 2026-07-20 — Sesión 54: editor de clip de audio ejecutado (onda + in/out + fades)

Ejecución inline del plan del editor de audio (9 tasks TDD, 10 commits `ac94a61`…`1052a86`).
Interfaces verificadas contra el código real antes de cada task.

- **Task 1 (`ac94a61`)**: `waveform_peaks.mjs` puro (`mixdown` + `computePeaks`), 6 tests node.
- **Tasks 2-3 (`6767933`/`a078e7e`)**: ruta `GET /api/media?cue=<id>` + MIME audio/vídeo en
  `bridge_routes`; `BridgeServer::begin_serve_media`/`serve_media` sirven los bytes del target de la
  cue cruzando al hilo del engine para resolverla (mismo hop que `api_snapshot`), 404 si falta.
  Plugin recompila con el switch exhaustivo.
- **Task 4 (`6381270`)**: `resolveBottomTab(chosen, canTimeline, canWaveform)` honra `waveform`.
- **Tasks 5-6 (`4b5e682`/`4b12eaf`)**: pestaña Waveform contextual (audio/vídeo, sticky como
  Timeline); `waveform_data.js` (fetch + `decodeAudioData` + cache de peaks por target, redraw async
  vía `setRedraw`); `waveform.js` pinta la onda en canvas por callback `ref` (eje = archivo, región
  fuera de in/out atenuada) y añade handles de trim in/out, fades in/out, seek por click y playhead
  vivo (`inMs + live.position`), reusando el patrón drag+`edit_cue`/`seek_cue` del timeline.
- **Task 7 (`6c4ea98`)**: `dev_server` genera un WAV fixture en memoria y lo sirve en `/api/media`.
- **Task 8 (`1052a86`)**: sonda `tools/debug/probe_waveform.py` (dev_server propio + Chrome headless),
  PASS 8/8: tab para audio y no para grupo, canvas + 4 handles tras el decode, drags in/out/fade →
  `edit_cue`, click a media onda → `seek_cue`, sin errores.
- **Task 9**: suite offline verde (node 60/60, host 661 aserciones, sonda PASS). Plugin recompilado
  (RelWithDebInfo), backup `spectra-obs.dll.20260717-191642.bak`, dll + 7 archivos UI
  (`waveform_peaks.mjs`/`waveform_data.js`/`waveform.js`/`layout.mjs`/`app.js`/`strings.json`/
  `styles.css`) copiados al instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("está todo ok").**

Dos desviaciones del plan cazadas en ejecución: (1) el test single-channel de `mixdown` comparaba un
`Float32Array` contra literales dobles (0.2 no es representable en f32) — corregido a comparar contra el
input roundtrippeado; (2) **bug real destapado por la sonda** (`4470ba4`): en el primer render `st.show`
es `null` y `waveformAvailable`→`findCue` desreferenciaba `show.lists`, reventando todo el árbol de
render — añadido guard `if (!st.show) return false;` (el gap-check del plan no cubrió ese primer render).
La ruta va en `tools/debug/`, no `host/tools/debug/` como decía el plan.

**Petición del usuario tras el smoke** (nuevo diferido nº7 del editor): los fade handles deben dibujar
la rampa como **curva** sobre la onda (para ver que hacen un fade) y la forma ser elegible entre las 3
típicas (ease in / ease out / linear). Anotado en el TODO del editor.

### 2026-07-17 — Sesión 53: diseño del editor de clip de audio (spec + plan), sin código de producción

Brainstorming → spec → gap-check del spec → plan → gap-check del plan, todo en una sesión. Cero
código de producción. Commits: `a8b27ad` (spec), `e201465` (gap-check spec), `34a494d` (plan),
`565b7be` (gap-check plan).

- **Decisiones del usuario** (brainstorming, una pregunta a la vez): alcance recortado a **onda +
  in/out + fades**, para **audio Y vídeo** (solo la onda; thumbnails de vídeo a diferidos);
  **fit-to-width sin zoom**. Regla explícita del usuario: todo lo diferido va a un TODO propio
  (cumplido, 6 ítems).
- **Investigación (a petición del usuario, no de memoria)**: (1) sacar la onda vía C++/OBS media
  source queda **descartado por diseño** — el audio de libobs es tiempo real pull-based (1024
  muestras/tick), no decode offline del archivo entero. (2) Estado del arte = eje decode-al-vuelo
  vs precomputar (BBC waveform-data/peaks.js). (3) **WaveSurfer v7** (BSD-3, plugins Regions +
  Envelope que cubrirían in/out y fades/automatización) evaluado y **descartado**: el host es el
  motor único (sincronizar el cursor de la lib sería costura viva), el modelo de fade del core es
  simple (Envelope es puntos arbitrarios), y una lib imperativa de canvas rompe la metodología de
  módulos puros + test node. Decisión tomada con criterio y validada por el usuario ("hazlo todo
  nosotros").
- **Spec** (`...specs/2026-07-17-spectra-audio-clip-editor-design.md`): hand-rolled; ruta
  `/api/media?cue=<id>` sirve los bytes por id de cue (confinamiento natural); decode en JS al
  seleccionar → `waveform_peaks.mjs` puro; pestaña Waveform contextual (audio/vídeo) en el panel
  inferior, sticky como Timeline; edición reusando el patrón drag+`edit_cue` del timeline;
  playhead reflejado de `st.live`. **Gap-check (7 huecos)**: cruce de hilos `engine_.post` para
  resolver la cue (el show vive en el Engine); `case` en el switch de `handle()`; el snapshot
  `live` no trae position (playhead arranca en el in-point hasta el primer `cue_progress`);
  playhead dibujado en `media_in_ms + position` (eje = archivo, position = elapsed); `canWaveform`
  reusa `findCue` de `dnd_drop.mjs`; `decodeAudioData` en el CEF es **asunción a validar en el
  smoke** (la sonda headless sí lo tiene); clamps de fade.
- **Plan** (`...plans/2026-07-17-spectra-audio-clip-editor.md`, 9 tasks TDD): (1) `waveform_peaks.mjs`
  puro; (2) ruta + MIME; (3) servido cross-thread en `bridge_server`; (4) `resolveBottomTab` gana
  `canWaveform`; (5) milestone de render (`waveform_data.js` cache/decode + `waveform.js` +
  wiring); (6) edición (trim/fades/seek/playhead); (7) fixture WAV en `dev_server`; (8) sonda CDP;
  (9) deploy + smoke. **Gap-check del plan (3 arreglos)**: verificado que los tests de 2 args de
  `resolveBottomTab` en `layout.test.mjs` siguen verdes con la firma de 3 args y que `app.js:502`
  es el único call site de producción; arreglado el desajuste `durations` (83500 en el fixture) vs
  duración real del WAV de prueba (500 ms) clampando `outMs` al eje del archivo (Task 5) y los
  fades a la ventana real `winMs` (Task 6).

**Próxima sesión: ejecución INLINE del plan** (9 tasks con checkpoints, como sesiones
41/43/45/47/49/51/52). El riesgo del codec en el CEF se cierra solo en el smoke (Task 9).

### 2026-07-17 — Sesión 52: slice 3 ejecutado (Active Cues) — sidebar tipo QLab completo

Brainstorming → spec → gap-check del spec → plan → gap-check del plan → ejecución inline (6 tasks), todo en
una sesión. Cero backend nuevo (solo `host/data/ui/**` + `dev_server.py` + sonda). Commits de ejecución
`12cbada`…`a4c1bd2`; spec `1282977`, plan `b69d5de`.

- **Diseño**: decisiones del usuario vía preguntas — controles Pause/Resume + Stop + scrub (reusan comandos
  existentes, sin fader de volumen en vivo); jerarquía ligera para grupos; extras Pause/Resume/Stop All +
  click-to-select + tiempo restante. Gap-check del spec cerró 4 huecos verificados en código: click-select
  no basta con `select` para listas no activas (postear `set_active_list` primero) ni para cues de button
  set (`list_of` null → inerte); `applySnapshot` fija `progress:0`; Stop All = panic (fade + doble corte);
  recorrido de button sets solo por slots con `cue` embebida (los `cue_ref` ya van por las listas).
- **Gap-check del plan (crítico)**: la versión previa sembraba `g1` live en el SNAPSHOT por defecto →
  habría roto `probe_seek_armed`/`probe_seek_ruler` (exigen g1 parado) que usan ese fixture; y el ticker
  `("c1",)` resucitaba cues tras Stop. Rediseñado a comando dev-only `_set_live` + `TICK_IDS` (default
  `["c1"]`, byte-idéntico para las sondas existentes); los handlers de transporte mantienen `TICK_IDS`.
- **Task 1** (`12cbada`): `active_cues.mjs` puro. El test destapó un fallo de diseño: una hija disparada
  directa está viva con su grupo parado; `flattenActive` recorre todo el árbol con `depth` = nº de ancestros
  vivos (no "descender solo bajo grupo vivo", que la habría ocultado). 5 tests node.
- **Tasks 2-3** (`c0dabeb`/`31ca7a5`): `ActiveCuesPanel`+`ActiveCueRow` en `sidebar.js` (cabecera global,
  fila con estado/indent/nombre/restante/⏸▶⏹/barra), strings y CSS. `listOfCue` no la usa el panel (el
  `listId` viaja en la fila); queda para su test.
- **Task 4** (`a370927`): `dev_server` con `_set_live`, `pause_cue`/`resume_cue`/`stop_cue`/`pause`/`resume`/
  `panic` y ticker por `TICK_IDS`. Smoke por curl OK; `panic` deja `live` vacío.
- **Task 5** (`a4c1bd2`): `tools/debug/probe_active_cues.py` instala la jerarquía por `_set_live` y verifica
  cabecera, `row_ids` `["1","3","3.1","3.2"]`, indents `[0,0,14,14]`, grupo indefinido con `.ac-track.loop`,
  pausa, click-select (playhead→c1), stop quita fila, Stop All → vacío + botones deshabilitados. PASS 11/11.
- **Task 6**: node 53/53, regresión `probe_sidebar_lists`/`probe_button_sets` PASS (fixture por defecto
  intacto). Desplegados 4 archivos UI (`active_cues.mjs`/`sidebar.js`/`strings.json`/`styles.css`) al plugin
  instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("va todo perfecto").**

Con el slice 3 cerrado, el **esfuerzo "sidebar tipo QLab" (slices 1, 2, 2b, 3) queda completo**. Sin
próximo slice definido; TODOs abiertos: iconos por tipo de cue, editor de clip de audio, ejes de
extensibilidad, migrar selects nativos si dan síntomas.

### 2026-07-16 — Sesión 51: slice 2b ejecutado (Button Sets)

Ejecución inline del plan del slice 2b (10 tasks TDD, 9 commits `ac15cc6`…`fa58939`). Interfaces
verificadas contra el código real antes de cada task.

- **Task 1 — swap del modelo (`ac15cc6`)**: `ButtonSet{id,name,rows,cols,pages,layout}` +
  `Show.button_sets`/`active_set_id`/`find_set`/`active_set`; `find_cue`/`for_each_cue` recorren todos
  los sets; engine siembra "Set 1" en el constructor y normaliza en `load_show`; `SetButtonCommand`/
  `SetButtonGridCommand` con `set_id` primero; `show_io` migra el formato plano legacy a un único
  "Set 1" (helpers `slot_to_json`/`slot_from_json`); bridge `set_button`/`set_button_grid` resuelven
  set (default activo, `no such set` si no existe).
- **Tasks 2-3 (`11d088d`/`1fbb95a`)**: `EventType::active_set_changed` con `Event::set_id` dedicado,
  `Engine::set_active_set` (navegación), `EngineSnapshot::active_set_id`; `sse_frame` lleva `set_id`
  y el snapshot del bridge `active_set_id`.
- **Tasks 4-5 (`d416a68`/`e3341d3`)**: `AddSetCommand`/`RenameSetCommand`/`ReorderSetCommand`/
  `RemoveSetCommand` (out-of-line, reactiva vecina, `cues_removed_on_apply`); 5 handlers de bridge con
  `unique_set_name` ("Set N") y guarda de último set; `remove_set` recolecta owned cues (con hijos)
  para parar instancias vivas.
- **Tasks 6-7 (`7a494d6`/`82c505f`)**: helper puro `activeSet(show, activeSetId)` (fallback al primero);
  panel de botones lee el set activo y todos los posts llevan `set_id`; hotkeys locales miran solo el
  set activo; store `activeSetId` + caso `active_set_changed`; sidebar con `SetRow` (activar/renombrar/
  reordenar/borrar, ✕ deshabilitado en el último), strings "Lists & Sets"/"Button Sets"/"+ New Set".
- **Tasks 8-9 (`55e2ee4`/`fa58939`)**: dev_server reformado a `button_sets` + 5 comandos de set; sonda
  `tools/debug/probe_button_sets.py` PASS (sección, add/activar con el panel siguiendo el set, drag
  reorder vía DataTransfer sintético, borrar, sin errores); sonda de listas re-scoped y re-PASS.
- **Task 10 — deploy**: plugin recompilado (RelWithDebInfo), backup `spectra-obs.dll.20260716-203047.bak`,
  dll + 8 archivos de UI copiados al instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("todo ok").**

Desviaciones del plan cazadas en ejecución: dos consumidores más del modelo plano que el grep del plan
no listaba (`host/tests/test_bridge_commands.cpp:484-549` y el lookup de botón seleccionado de
`inspector.js:295`), migrados en Tasks 1/6; y `SetRow` compartía la clase `.list-row` con las filas de
lista, ambiguo para las sondas → clase adicional `.set-row` y sonda de listas ajustada a `:not(.set-row)`.

Suites finales: core 742 aserciones (199 casos), host 656 (163), UI node 48/48.
**Próximo: slice 3 (Active Cues)** — la otra pestaña del sidebar, sin diseñar aún.

### 2026-07-16 — Sesión 50: diseño del slice 2b (Button Sets), sin código de producción

Brainstorming → spec → plan del slice 2b, con gap-check del spec y del plan contra el código real.
Cero código de producción. Commits: `3816b12` (spec), `d0630fc` (gap-check spec), `737496b` (plan),
`89aac2a` (gap-check plan).

- **Decisiones del usuario** (brainstorming): nada de "cart" (término QLab) — cada grid conmutable es un
  **Button Set** ("Set N", sección del sidebar "Button Sets"; internos `button_sets`/`active_set_id`);
  **páginas se mantienen por set** (páginas paginan una superficie; sets son superficies con nombre);
  puntero `active_set_id` independiente de la lista activa; cambiar de set = navegación, no dirty;
  no se puede borrar el último set; hotkeys locales de botones miran solo el set activo.
- **Spec** (`...specs/2026-07-16-spectra-button-sets-design.md`): swap del modelo plano a
  `vector<ButtonSet>{id,name,rows,cols,pages,layout}`; migración legacy → único set "Set 1" en
  `show_io`; 4 comandos con undo espejando los de lista; 5 handlers de bridge (`unique_set_name`,
  guarda de último set); panel/hotkeys/sidebar/store en UI. **Gap-check del spec (5 huecos, `d0630fc`)**:
  `active_set_changed` necesita plumbing dedicado (`Event::set_id` + `sse_frame` +
  `EngineSnapshot::active_set_id` — las listas reusaron el `list_id` que el frame ya llevaba, los sets no);
  `find_cue` debe recorrer los owned cues de todos los sets (es la ruta de disparo de un botón:
  `play_cue`→`trigger`→`find_cue`), `erase_cue` no cambia (solo listas); fallback de `active_set_id` en
  `show_io` para round-trip sin Engine; SNAPSHOT del `dev_server` reformado a `button_sets`; tests con el
  modelo plano a migrar.
- **Plan** (`...plans/2026-07-16-spectra-button-sets.md`, 10 tasks TDD): Task 1 = swap del modelo
  (refactor C++ atómico: struct + serialización + migración + comandos SetButton* con `set_id` + bridge +
  tests existentes + siembra del set por defecto en el Engine); 2 = evento + `set_active_set` + snapshot;
  3 = wiring host (sse_frame/bridge_snapshot); 4 = comandos core; 5 = handlers bridge; 6 = panel UI +
  hotkeys + store; 7 = sección del sidebar + strings + css; 8 = dev_server; 9 = sonda CDP
  `probe_button_sets.py`; 10 = deploy + smoke. **Gap-check del plan (8 huecos, `89aac2a`)**:
  `ShowParseResult` es `{ok,show,error}` (no optional); registro de tests en `core/CMakeLists.txt`
  (lista explícita, no `tests/CMakeLists.txt`); valores reales de strings ("+ New Cart",
  `tab_lists`="Lists & Carts" → "Lists & Sets"); `test_bundled_show.cpp` limpio (fuera del plan) y el
  que sí toca botones es `test_bridge_snapshot.cpp:165`; receta concreta para `test_action_buttons.cpp`
  (los Shows a mano deben sembrar un set; comandos con `set_id` primero); setter `editingSetId` concreto
  en `app.js`; aserción de snapshot ubicada en el test real; y **la siembra del set por defecto movida de
  Task 2 a Task 1** (los fixes de tests basados en Engine del propio Task 1 llaman `active_set()`, que
  sería null sin ella).

**Próxima sesión: ejecución INLINE del plan del slice 2b** (10 tasks con checkpoints, como sesiones
41/43/45/47/49). Al cerrar el smoke, tachar el slice 2b, añadir History y encarar el slice 3 (Active Cues).

### 2026-07-16 — Sesión 49: slice 2 ejecutado (sidebar + listas múltiples, gap-check nº3 cerrado)

Ejecución inline del plan del slice 2 (12 tasks TDD, 11 commits `2e5274d`…`226f4ec`). Interfaces
verificadas contra el código real antes de cada task.

- **Core (Tasks 1-5, commits `2e5274d`/`27f2f72`/`62f718d`/`217d83f`/`076fe25`)**: `EventType::active_list_changed`
  y `Engine::set_active_list` lo emite (navegación, no dirty). Cuatro comandos con undo espejando los de bus:
  `AddListCommand` (append + activa, revert restaura activa previa), `RenameListCommand`, `ReorderListCommand`
  (mueve a índice, no toca activa), `RemoveListCommand` (out-of-line en `commands.cpp` como `RemoveBusCommand`;
  reactiva vecina por índice, `cues_removed_on_apply` para que el engine pare instancias). Test nuevo
  `test_list_commands.cpp` (7 casos `[lists]`). Suite core 700 aserciones (188 casos).
- **Bridge (Tasks 6-7, commits `fc7fd47`/`2b3a301`)**: 5 handlers en `bridge_commands.cpp` con helpers
  `unique_list_name` (auto-nombre "Cue List N" sin colisión) y `collect_cue_ids` (recursivo para grupos);
  `remove_list` rechaza la última lista. Suite host 634 aserciones (159 casos).
- **UI (Tasks 8-9, commits `407f90e`/`32e23a4`)**: `layout.mjs` gana `sidebarWidth`/`sidebarHidden`/
  `clampSidebarWidth` (180..480, node 11 tests). `sidebar.js` nuevo (pestañas Lists & Carts | Active Cues;
  filas de lista con activar/renombrar-doble-clic/arrastrar-reordenar/borrar; secciones Carts y Active en stub);
  store maneja `active_list_changed`; `app.js` añade 3ª columna, toggle Sidebar en el Transport, resize handler,
  `sidebarTab`/`editingListId`, registro de strings; strings + CSS. Node UI 47/47.
- **Verificación offline (Tasks 10-11, commits `c4cddd1`/`226f4ec`)**: `dev_server.py` refleja los 5 comandos
  (mutación de SNAPSHOT + `GENERATION`); sonda `probe_sidebar_lists.py` (arranca su propio dev_server, Chrome
  headless) PASS en 14 aserciones: estructura, secciones, add/activar/reordenar-implícito/borrar, cuelist sigue la
  lista, toggle oculta/restaura, sin errores de página.
- **Task 12 — deploy**: plugin recompilado (RelWithDebInfo), backup `spectra-obs.dll.20260716-164831.bak`, dll +
  6 archivos de UI (sidebar.js/app.js/store.js/strings.json/styles.css/layout.mjs) copiados al `data\ui\`
  instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("va todo perfectamente").**

Tropiezos resueltos durante la ejecución: build de host inconsistente por dos `cmake --build` concurrentes
(error C1041 de PDB) → rebuild limpio; huérfano de `dev_server` de una prueba con curl secuestró el 8765 → matado
por CommandLine; en la sonda, `REPO` mal calculado (`dirname` una vez en vez de dos), `finally` sin guarda para
`chrome` (dejaba huérfanos ante fallo temprano), y espera de readiness sobre `.list-row` (las pestañas estáticas
renderizan antes de cargar el show).

**Próximo: slice 2b (carts múltiples), aún sin diseñar** — segundo eje simétrico: `button_layout` plano →
`vector<ButtonGrid>` + `active_cart_id`, comandos Add/Rename/Remove/Reorder espejando los de lista, rellena la
sección Carts del sidebar. Luego slice 3 (Active Cues).

### 2026-07-16 — Sesión 48: diseño del slice 2 (sidebar + listas múltiples), sin código de producción

Brainstorming → spec → plan del slice 2, con dos gap-checks (spec y plan) contra el código real. Cero
código de producción. Commits: `a93dd11` (spec), `0e2ceba` (gap-check spec), `28a6d05` (plan), `c239763`
(gap-check plan).

- **Investigación QLab (no de memoria, a petición del usuario)**: el sidebar de QLab va a la **derecha**
  (⌘L), con pestañas **Lists & Carts** y **Active Cues**; lists y carts conviven; un cart es una cue list
  mostrada como rejilla que ocupa el área principal al activarse (docs v5). Fuentes en el spec.
- **Decisiones del usuario** (brainstorming): sidebar a la **extrema derecha** → 3 columnas cuelist |
  action-buttons | sidebar. Desviación deliberada de QLab: **se conserva ver cuelist y botones a la vez**
  (QLab reemplaza el área principal con el cart; nosotros no). El toggle de botones ya permite recuperar
  ese ancho. Pestaña sticky no aplica aquí (es del panel inferior, slice 1).
- **Eje de carts partido**: la idea del usuario de "múltiples botones como los carts de QLab" dobla el
  alcance (segundo eje simétrico: `button_layout` plano → `vector<ButtonGrid>` + `active_cart_id`).
  Decisión: **dividir** en slice 2 (listas; sección Carts en stub) y **slice 2b** (multi button-grids,
  rellena Carts). Dos punteros de activo independientes (lista activa ↔ columna izq; cart activa ↔ columna
  media).
- **Spec** (`...specs/2026-07-16-spectra-sidebar-multi-lists-design.md`): core ya casi hecho
  (`Show.lists`, `active_list_id`, playheads por lista, `set_active_list`); faltan comandos con undo,
  bridge y UI. **Gap-check (5 huecos, commit `0e2ceba`)**: `set_active_list` hoy no emite nada → la UI no
  refrescaría → evento nuevo `active_list_changed` manejado directo en el store (navegación, **no** marca
  dirty, decisión del usuario); auto-nombre único (no `size()+1`); refs colgantes al borrar (consistente
  con borrar cue suelta, sin poda); `dev_server` obligatorio para la sonda; fallback de nombre vacío.
- **Plan** (`...plans/2026-07-16-spectra-sidebar-multi-lists.md`, 12 tasks TDD): evento + 4 comandos core
  (Add/Rename/Reorder/Remove, plantilla comandos de bus) + 5 comandos bridge + `layout.mjs` + `sidebar.js`
  nuevo + store + wiring + `dev_server` + sonda CDP + deploy/smoke. **Gap-check del plan (commit
  `c239763`)**: `.sidebar-col` necesitaba `flex:none` (si no, se encoge como no hace `.buttons-col`);
  fixture del Task 1 corregido (`EngineFixture`, el Engine siembra lista "Main"); anclas exactas para
  strings.json y el bloque de boot; auto-nombre esperado "Cue List 1" (la lista sembrada no tiene nombre);
  reorder-drop off-by-one documentado como v1. Verificado sin cambio: `sse_frame` ya lleva `list_id` (el
  evento no toca `bridge_events.cpp`), `execute_command` ya para instancias por `cues_removed_on_apply`.

**Próxima sesión: ejecución inline del plan del slice 2** (12 tasks con checkpoints, como sesiones
41/43/45/47). Al cerrar el smoke, tachar el slice 2, añadir History y encarar el slice 2b.

### 2026-07-16 — Sesión 47: slice 1 del sidebar ejecutado (inspector → panel inferior)

Ejecución inline del plan del slice 1 (7 tasks UI-only, 6 commits `2ff0829`…`3dac1e6`; la Task 7 es
deploy+smoke, sin commit de código). Interfaces verificadas contra el código real antes de cada edición.

- **Task 1** (`2ff0829`): helper puro `resolveBottomTab(chosen, canTimeline)` en `layout.mjs` + 3 tests
  (honra la elegida; timeline sin contexto cae a inspector, no a buses; valor desconocido → inspector).
- **Task 2** (`746f3e5`): `BottomPanel` gana la pestaña Inspector (orden Inspector | Timeline | Buses),
  `bottomTab` default `inspector`, string `tab_inspector`; entrar en Edit de Action Buttons pone
  `bottomTab:"inspector"`. Estado transitorio esperado: inspector duplicado (abajo y al lado).
- **Task 3** (`ca4a400`): retirado el inspector del lateral — fuera el toggle `toggle_inspector` del
  Transport, `onInspectorResizeDown`, la columna Inspector y `--inspector-w`/`effInspW` de `App`, y
  `clampInspectorWidth` del import.
- **Task 4** (`d9f2d3d`): CSS — `.inspector` pasa a `flex:1` llenando el panel (sin `--inspector-w`,
  sin `border-left`); `.insp-fields` reflowa a `grid` `repeat(auto-fill, minmax(260px,1fr))`.
- **Task 5** (`1687167`): `layout.mjs` sin `inspectorWidth`/`inspectorHidden`/`clampInspectorWidth`/
  `INSP_MIN/MAX`/`CUELIST_MIN`; `parseLayout` descarta las claves viejas del inspector (test dedicado).
  Suite UI completa 46/46.
- **Task 6** (`3dac1e6`): sonda `tools/debug/probe_inspector_bottom.py` (offline, dev_server). PASS:
  inspector en `.bottom-panel` y no en `.main-row`, pestañas Inspector|Timeline|Buses, sticky en Buses
  (ni select ni GO conmutan), sticky en Inspector con contenido siguiendo la selección, Edit enfoca
  Inspector, sin errores de página.
- **Task 7**: UI copiada al `data\ui\` instalado (5 archivos idénticos), OBS (Steam) relanzado. **Smoke
  del usuario OK ("va todo perfectamente").**

Sin tocar core, bridge, persistencia de show ni comandos. El lateral derecho queda libre para el
sidebar del slice 2. **Próximo: slice 2 (sidebar + listas múltiples), aún sin diseñar** — cubre el
gap-check nº3.

**Fix post-smoke 1** (`ef06710`): en modo Edit de Action Buttons el inspector daba prioridad absoluta al
botón seleccionado (`abSelected`) e ignoraba la cuelist hasta salir del modo (comportamiento
preexistente, más visible ahora con inspector y cuelist juntos). Ahora seleccionar una cue en la
cuelist limpia `uiState.abSelected` → "last click wins" simétrico (clicar botón ya tenía prioridad;
clicar cue ahora la limpia), sin salir del modo edit. UI-only, `app.js:397`. Smoke del usuario OK.

**Fix post-smoke 2** (`58973b5`): la pestaña Timeline ahora **sigue solo a la selección**. Se eliminó el
fallback `liveTimelineGroup` de `timeline_geom.mjs` (mantenía visible el grupo timeline en
reproducción tras mover la selección — decisión previa "editar el timeline mientras suena", que el
usuario juzgó confuso). Ahora: seleccionar una cue sin ancestro timeline → la pestaña Timeline
desaparece (salta a Inspector vía `resolveBottomTab`); volver a seleccionar el grupo, aunque esté
live, lo reabre con progreso (`anchoredGroup` + `st.live`). `timelineContext(show, selectedId)`
sin `liveIds`; dos call sites en `timeline.js` actualizados; test del nuevo contrato en
`timeline_geom.test.mjs`. Suite UI 45/45. Nota QLab-like aceptada: al hacer GO la selección avanza,
así que el timeline sigue a la nueva cue (desaparece o cambia). Smoke del usuario OK ("va todo perfecto").

### 2026-07-16 — Sesión 46: diseño del "sidebar tipo QLab" (spec+plan slice 1), sin código de producción

Sesión de decisiones + brainstorming + spec + plan. Cero código de producción.

- **Pitch real: descartado** (commit `093e480`). Decisión del usuario con acuerdo técnico: el time-stretch de
  calidad lo hacen mejor otros softwares; nunca daríamos algo fiable en vivo con material arbitrario. TODO
  eliminado (las menciones en History s44/s45 se conservan como registro).
- **Multi-listas: reactivado.** El usuario primero quiso cerrar "una lista por show", luego cambió al ver su
  utilidad. Verificado en docs de Figure 53 que **QLab sí soporta varias cue lists por workspace** (arranca con
  una por defecto; de ahí que en sus shows siempre tuviera una). Gap-check nº3 pasa de aplazado a en curso.
- **Brainstorming del sidebar**: el alcance creció de "listas múltiples" a **sidebar tipo QLab (Lists + Active
  Cues) + reorg de layout**. Descompuesto en **3 slices** (orden 1→2→3, cada uno spec→plan→ejecución):
  1 = inspector→panel inferior; 2 = sidebar + listas múltiples; 3 = Active Cues. El core de listas ya está casi
  hecho (modelo `Show.lists`, `active_list_id`, playheads por lista, UI que ya renderiza solo la activa;
  reproducción paralela ya funciona porque `set_active_list` no hace teardown).
- **Slice 1 — spec** (`docs/superpowers/specs/2026-07-15-spectra-layout-inspector-bottom-design.md`, commits
  `093e480`/`3014feb`/`9bcdcc4`): mover el inspector a pestaña del panel inferior (Inspector | Timeline | Buses),
  Buses como pestaña global (decisión: los buses con nombre son concepto propio de spectra, sin equivalente QLab).
  Decisión clave del usuario: **pestaña sticky** (el contenido sigue la selección, la pestaña nunca conmuta, ni
  con GO) — modelo QLab confirmado en docs. Eso **eliminó** la maquinaria de auto-focus que en la 1ª pasada del
  spec habría saltado en cada GO (el playhead ES la selección y GO lo mueve). Gap-check en 2 pasadas.
- **Slice 1 — plan** (`docs/superpowers/plans/2026-07-15-spectra-layout-inspector-bottom.md`, commits
  `a91a94a`/`10c674c`): 7 tasks UI-only (helper puro `resolveBottomTab` + test, inspector como pestaña, retirar
  lateral, CSS reflow, limpiar `layout.mjs`, sonda CDP, deploy+smoke). Gap-check del plan verificado contra el
  código real: ruta de deploy `data\ui\` (`obs_module_file("ui")`), `dev_server` refleja `select`, imports y
  selectores OK; arreglados 2 huecos CSS (regla base `.inspector` con `--inspector-w` muerto; `.insp-fields` que
  no reflowaba).
- **TODO nuevo**: investigar iconos por tipo de cue como columna de la cuelist. Petición del usuario.

**Próxima sesión: ejecución INLINE del plan del slice 1** (7 tasks, con checkpoints). Al cerrar el smoke, tachar
el slice 1 y añadir History.

### 2026-07-15 — Sesión 45: loop contado / desde in-point ejecutado + barra por-vuelta

Ejecución inline del plan loop-counted/in-point (8 tasks TDD host-only, commits `2c2e537`…`0f57c36`) más
un mini-slice de UI salido del smoke (barra por-vuelta, commits `32837aa`/`d2e800f`). Interfaces
verificadas contra el código real antes de cada task; el core no se tocó.

- **Tasks 1-2** (`2c2e537`, `9a7838f`): `effective_media_duration` multiplica la ventana usable por N;
  mapeo `play_count` en `audio_params` con schema nuevo (`loop` bool + `play_count` finito ≥1) y legacy
  preservado (shows sin clave `loop`: 0→loop, resto→single).
- **Task 3** (`5be563c`): motor de loop host-driven en `MediaPlayback`. La señal `media_ended` (hilo OBS)
  solo incrementa un atómico `pending_ends_`; `update()` (hilo engine) procesa las pasadas: cuenta,
  `media_restart`+`apply_in_point()` entre vueltas, `on_finished_` solo en el fin verdadero. Guard
  `handle_ && !done_` cubre la carrera tras `stop()`. El caso nativo infinito-sin-in-point deja el loop a
  ffmpeg (on_ended nulo).
- **Tasks 4-5** (`066dcf7`, `c9a0445`): audio y vídeo cablean el loop host-driven (`looping` nativo solo
  si infinito Y sin in-point), guarda `startable_` (in-point ≥ duración → `start()` false, cue broken sin
  restart storm), y progreso acumulativo para N finito (evita diente de sierra). Vídeo mantiene geometría
  y fade de opacidad intactos.
- **Task 6** (`7e2a2a5`): campo "Play count" (`number`, min 1, `show_when {loop:false}`) en los
  descriptores audio/vídeo y en `default_params`; reflejado en `dev_server.py`.
- **Task 7** (`0f57c36`): corregido el comentario de `media_ended` en el real backend; TODOs de loop
  reencuadrados como hechos (eran límites de implementación, no de ffmpeg).
- **Mini-slice barra por-vuelta** (feedback del smoke: "en loop se pierde la barra de progreso"). Causa:
  loop infinito → `duration_` nulo → `seekable()` falso → sin barra (comportamiento previo, no regresión).
  Fix host (`32837aa`): guardar la ventana de una pasada (`pass_ms_`) y reportar `progress` = fracción
  dentro de la pasada cuando no hay total finito (resetea cada vuelta); N finito sigue acumulativo. Fix UI
  (`d2e800f`): `showBar()` dibuja la barra para cualquier cue viva aunque no haya duración; el scrub sigue
  gated a duración finita (loop no arrastrable, clase `.seektrack.loop` con cursor default). Decisión del
  usuario: visual-only, no scrubbable.

Gaps críticos cazados en gap-check del plan y respetados: restart fuera del hilo de la señal (atómico);
progreso acumulativo; guard de in-point≥duración; `done_` contra `media_ended` extra.

Suites finales: core 671 aserciones (181 casos, sin cambios — core intacto), host 615 (156). Plugin
desplegado 2 veces (backups `.20260715-220730.bak` y `.20260715-225053.bak`), UI (`app.js`/`styles.css`)
copiada al `data\` instalado, OBS relanzado. **Smoke del usuario OK en ambas rondas** ("funciona todo
perfectamente" y "va todo perfecto" tras la barra por-vuelta). `preserve_pitch` sigue como único límite
real de ffmpeg pendiente (TODO propio).

### 2026-07-15 — Sesión 44: investigación ffmpeg + spike + diseño de loop contado / desde in-point (solo docs)

Investigación de las "limitaciones de ffmpeg_source" del TODO, leyendo el source real de OBS 31.1.1
(`poc/.deps/obs-studio-31.1.1/plugins/obs-ffmpeg/obs-ffmpeg-source.c` y `shared/media-playback/.../media.c`)
y el código host. Veredicto:
- **Loop desde in-point** y **play_count N>1**: NO son límites de ffmpeg. El loop nativo reinicia a
  `start_time` (=0, cableado) y no da hook por vuelta, pero con `looping=false` la señal `media_ended`
  permite dirigir el loop desde el host. Implementables.
- **Pitch preservado**: SÍ es límite real. El `speed` reetiqueta el samplerate (`audio.samples_per_sec =
  sample_rate * speed/100`) → el pitch se desplaza; no hay time-stretch y los `ffmpeg_options` son
  opciones de demux, no filtros (no se puede inyectar `atempo`). Queda fuera del slice.

**Spike en OBS 32.1.1 vivo** (`tools/debug/spike_loop_seam.lua`, script Lua autónomo sobre un Media
Source normal, sin tocar spectra; la versión .py no arrancó por config de Python):
- Modo A (restart + seek al in-point): funciona, reentra exacto en el in-point, costura ~40-50 ms
  (media ~44). El usuario la juzgó **inapreciable** → no hace falta vía gapless de doble fuente.
- Modo B (seek+resume sin restart): no re-arma, descartado.
- Loop nativo: **cero** `media_ended` por vuelta (34 s sobre archivo ~16 s) → los comentarios de código
  que decían lo contrario están equivocados. Y volvió al principio del audio (ignora el in-point,
  confirmado de oído).

**Brainstorming → spec → plan** (todo commiteado, sin código de producción):
- Spec `docs/superpowers/specs/2026-07-15-spectra-loop-counted-in-point-design.md` (commits `42ee3a6`,
  `235ce81`, `b8ce793`). Gap-check en 2 pasadas: progreso acumulativo para N finito (evita diente de
  sierra), migración legacy de `play_count` preservada, guarda in-point≥duración → broken, `done_`
  contra `media_ended` extra, reposición vía `apply_in_point()` (contrato "seek_media solo en pausa").
- Plan `docs/superpowers/plans/2026-07-15-spectra-loop-counted-in-point.md` (commits `6676501`,
  `b8ce793`), 8 tasks TDD host-only. **Gap crítico cazado en el gap-check**: el restart no puede correr
  en el hilo de la señal `media_ended` (carrera con `stop()`/`update()` del hilo engine → use-after-
  release). Fix: la señal solo incrementa un atómico `pending_ends_`; `MediaPlayback::update()` (hilo
  engine, tick ≤5 ms, `engine_thread.cpp:41`) procesa las pasadas. Todo el control de la source en un
  solo hilo.

**Decisión de diseño (bifurcación validada con el usuario)**: conservar el loop nativo gapless solo para
el caso infinito-sin-in-point; host-driven cuando hay in-point o N finito.

**Próxima sesión: ejecución inline del plan** (8 tasks). Al cerrar el smoke, tachar los dos TODO de abajo
y añadir History. OBS quedó abierto con el script del spike cargado (throwaway, en `tools/debug/`).

### 2026-07-15 — Sesión 43: timeline seek ejecutado + feedback de playhead + broken seekable

Ejecución inline del plan de timeline seek (10 tasks TDD) más dos rondas de arreglos salidos del
smoke del usuario. Interfaces verificadas contra el código real antes de cada task.

- **Seek base (Tasks 1-9, commits `4187524`…`d78f6f9` + `cbb6cf9`/`6f198d3`)**: `CueInstance::seek`
  virtual → `MediaPlayback::seek` (reusa el gate del in-point, `t + start_ms_`) → override en
  audio/video; `Engine::seek` (hoja viva; `seek_group` reconcilia hijos de grupo timeline;
  Load-to-Time con `armed_` aplicado en `begin`/`begin_group`); `start_instance` con `delay_override`;
  comando bridge `seek_cue`; UI scrub de barra de fila y regla (commit al soltar). Desviaciones del
  plan: `test_media_playback.cpp` ya existía (ampliado); las sondas viven en `tools/debug/` (no
  `host/tools/debug/`); el `live` del dev_server es lista, no dict; las sondas necesitaban desactivar
  la caché del `cdp_profile` (`Page.reload{ignoreCache}`) — el ruler pasó de FAIL a PASS. **Smoke del
  usuario OK.**
- **Feedback de playhead (commits `d58c76b`/`ecfa857`/`e00c66f`)**: el smoke destapó que (1) con una
  cue broken en el grupo no salía la línea roja, y (2) un grupo parado no daba feedback de dónde
  arrancaría. Raíz común: el playhead se dibujaba por `progress × total`, que falla sin `total`. Fix:
  el grupo timeline emite `cue_progress` con `position=elapsed` **siempre** (aunque el total sea
  indefinido: hijo broken/imagen/loop); `armed_` se expone en el `EngineSnapshot` y se refleja en
  vivo con un evento nuevo `EventType::cue_armed` (patrón snapshot+evento, como el playhead); la UI
  pinta la línea por ms absolutos (`live.position`, si no `armed`). Centralizado en `Engine::set_armed`.
  Un test viejo (`timeline group ... emits no progress`) se actualizó al nuevo contrato. Sonda nueva
  `probe_seek_armed`. **Smoke OK.**
- **Broken seekable (commit `db801c5`)**: el smoke destapó que un grupo con hijo broken no dejaba ni
  preposicionar ni reposicionar. `Engine::seek` cortaba con `if (!total) return`. Fix: solo las
  **hojas** exigen duración finita; un grupo timeline reconcilia por posición absoluta sin total. La
  regla (`onRulerDown`) relaja el clamp a `contentMs` cuando el total es indefinido. `probe_seek_ruler`
  corre ahora contra un `g1` sin duración (con el guard viejo no habría posteado). **Smoke: "funciona
  todo".**

Suites finales: core 671 aserciones (181 casos), host 566 (140). 3 sondas CDP offline PASS (cada una
con su perfil CDP; recordar reiniciar el dev_server entre sondas — el SNAPSHOT muta). Plugin desplegado
3 veces (backups `.20260713-215923`, `.20260715-164231`, `.20260715-165931`).

### 2026-07-13 — Sesión 42: diseño de timeline seek (spec + plan), sin código de producción

Brainstorming → spec → plan de "Timeline seek / scrubbing" (commits `2f61ff4`/`a5316e6`/`ddb9b52`/
`c0ae2c0`, solo docs). La sesión se cerró **sin registrar History ni tocar el TODO** — de ahí que el
state marcara sesión 41 al abrir la 43. Spec `docs/superpowers/specs/2026-07-13-spectra-timeline-seek-design.md`,
plan `docs/superpowers/plans/2026-07-13-spectra-timeline-seek.md` (10 tasks TDD). Decisiones: seek en
vivo (hoja + grupo) y Load to Time; primitivo `Engine::seek` que reposiciona si hay instancia viva o
arma un offset transitorio si no; scrub por barra de fila y regla, commit al soltar. Ejecutado en la 43.

### 2026-07-13 — Sesión 41: multi-bus sends ejecutado (gap-check nº6 cerrado)

Ejecución inline del plan de multi-bus sends (12 tasks TDD, un commit por task salvo Tasks 3-5 que
landan juntas). Interfaces verificadas contra el código real antes de cada task.

- **Tasks 1-2** (`6137a63`, `ce380e9`): `AudioParams.sends:[{bus,level}]` + master con migración
  (`sends` explícito gana; `bus` legacy → un send a unity; ninguno → main), aditiva conservando
  `bus` para no romper el build. Seam `set_send_gain(bus,member)` + `set_source_master(member)`;
  fake con `SourceRec.sends` (map bus→trim) + `master`; real backend con `capture_ctx_` reindexado a
  `(member,bus)` y `CaptureCtx.gain` atomic (audio thread lee, engine escribe), mix `master × trim`.
- **Tasks 3-5** (`e6a0144`, `26ad82a`, `0f0e7c2`): la API de MediaPlayback (`attach_send`/`set_master`,
  fade rampa el master; `stop` desadjunta todos los buses) elimina `attach_to_bus`, así que el binario
  de tests solo linka cuando audio_cue y video_cue migran — las tres tasks se compilan y verifican
  juntas (como anticipaba el propio plan en Task 5), commits separados. audio/video resuelven+dedupan
  sends (fallback a main puede colisionar, último gana), attach_send cada uno, set_master.
- **Task 6** (`c39625e`): descriptor property `sends` (kind `sends`) sustituye a `bus`;
  `default_params` llevan un send único a main; comentario de kinds en `cue_type.h`.
- **Task 7** (`eb850b3`): limpieza — fuera `set_member_gain` del seam, mirrors `bus`/`member_gain`
  del fake, y `AudioParams::bus`.
- **Tasks 8-9** (`48f41cb`, `ea5c886`): `RemoveBusCommand` (core) hace **drop** de los sends al bus
  borrado con undo (reinserción en orden ascendente); el bridge detecta las cues afectadas escaneando
  `params["sends"]`. Borrar un bus deja la cue muda y honesta, no la re-rutea a main.
- **Task 10**: plugin recompilado (RelWithDebInfo) — el real backend compila con el ctx reindexado.
- **Task 11** (`6df6476`): editor de sends en el inspector — `case "sends"` en `TypeField` con
  `Dropdown` propio (no `<select>` nativo, regla CEF s33) + fader dB unity, add/remove, commit del
  array por `edit_cue`. `dev_server` refleja el descriptor y round-trip de `sends`. CSS y string
  `pick_bus`. Sonda CDP offline 6/6 (editor presente, add→2 filas+servidor, fader→0.125, remove→1
  fila, sin errores de Preact).

Desviaciones del plan corregidas sobre la marcha: Task 3 requería migrar 4 tests de MediaPlayback y
uno de audio_cue no listados (el fade ahora mueve el master, no `member_gain`); Task 6, el test
`descriptors_json` de bridge_snapshot asertaba kind `bus`; Task 8, el test del plan usaba `s.lists[0]`
sobre un Show sin listas (añadida una); Task 9, un segundo test de botón por bus también migrado.

Suites finales: core 626 aserciones (168 casos), host 552 (135). Plugin desplegado (backup
`.20260713-174645.bak`), OBS relanzado. **Smoke del usuario: "funciona todo perfectamente".**

Gap-check: todos cerrados salvo nº3 (varias cue lists, aplazado por decisión — una lista por show).

### 2026-07-13 — Sesión 40: diseño de multi-bus sends (spec + plan), sin código de producción

Brainstorming → spec → plan para "cues a más de un bus", que absorbe el gap-check nº6 (crosspoints):
un envío cue→bus con su nivel es una fila de la matriz, así que son la misma feature.

- **Decisiones del usuario** (brainstorming): nivel por envío (funde nº6); modelo master × por-envío
  (el `volume` de la cue sigue siendo el master, no rompe fades ni el control cue); audio y vídeo;
  editor de sends en el inspector (no matriz global); borrar bus = **drop** del send, no reasignar a
  main (evita reruteo silencioso a la PA en vivo y fusiones de nivel).
- **Spike (a petición implícita del enfoque "offline pasa, real falla"):** verificado leyendo el
  libobs 31.1.1 exacto (`poc/.deps/obs-studio-31.1.1/libobs/obs-source.c`), no el arnés. Dos riesgos
  despejados: `obs_source_add_audio_capture_callback` hace `da_push_back` sin dedup y dispara todas
  las callbacks (varias por source con ganancias distintas OK); `obs_source_add_active_child` solo
  rechaza ciclos y activa por `activate_refs` atómico (mismo source hijo de N buses, refcontado). Un
  decode, N sends. No se compiló spike runtime: la fuente es incondicional, mayor señal que el arnés.
- **Spec** (`docs/superpowers/specs/2026-07-13-spectra-multi-bus-sends-design.md`, commits `f2bc2e0`,
  `85c4695`, `6cfc1fa`, `c1006aa`): modelo `sends:[{bus,level}]` + master; migración del `bus` único;
  backend seam (`set_send_gain` por (bus,member) + `set_source_master`, `capture_ctx_` reindexado);
  dedup por bus resuelto en el host; UI con `Dropdown` propio (no `<select>` nativo, regla CEF s33) y
  fader unity. Huecos cerrados en dos pasadas: el borrado de bus es **core** (`RemoveBusCommand`),
  invalidó el "Core: ninguno" inicial.
- **Plan** (`docs/superpowers/plans/2026-07-13-spectra-multi-bus-sends.md`, commits `50bd77d`,
  `60107f8`): 12 tasks TDD, código completo. Correcciones tras cazar huecos: Task 1 aditiva (conserva
  `AudioParams::bus` para no romper build hasta Task 7); `CaptureCtx` init campo a campo (el
  `std::atomic gain` rompe la asignación agregada del código real); fader de send commitea en release,
  no por frame.

Próxima sesión: **ejecución inline del plan** (12 tasks, con checkpoints). Al cerrar el smoke, tachar
gap-check nº6 y el TODO "cues a más de un bus", y añadir History.

### 2026-07-12 — Sesión 39: event logger ejecutado (gap-check nº 5 cerrado)

Ejecución inline del plan del event logger (5 tareas TDD, un commit por task). Interfaces del plan
verificadas contra el código antes de arrancar (bus, `Show::for_each_cue const`, `Engine::show()`,
`Cue::make`, orden de teardown de `plugin_main`) — todo coincidía.

- **Tasks 1-3** (`event_logger.h/.cpp` + `test_event_logger.cpp`, host puro sin Qt/OBS): esqueleto
  con apertura de archivo y degradado a no-op ante path inválido; formateo JSONL con filtro de spam
  (`cue_progress`/`bus_level`) y regla de `rel` (t0 = creación del logger, reset en `show_loaded`);
  enriquecimiento `cue_id`→número/nombre vía índice cacheado (`refresh_index` con `for_each_cue`).
  Hilo escritor propio (mutex+cv), `dump()` con `error_handler_t::replace` + try/catch (el hilo del
  engine nunca lanza). 5 casos EventLogger, suite host 521 aserciones (128 casos) verde.
- **Task 4** (`plugin_main.cpp`): global `g_logger`, construcción tras `g_engine`/`set_poster` con
  poster `g_engine->post([fn](Engine& e){ fn(e.show()); })`; ruta `obs_module_config_path("logs")`
  con nombre `spectra-%Y%m%d-%H%M%S.log`; telemetría inline sustituida por breadcrumb de solo
  errores en `obs_log`. Orden de unload replicando el contrato del `BridgeServer`: `shutdown()`
  (unsubscribe) antes del join del engine, `g_logger.reset()` (join escritor + close) después.
- **Task 5** (despliegue): dll recompilado (RelWithDebInfo), archivado
  (`spectra-obs.dll.20260712-234143.bak`), desplegado, OBS (Steam) relanzado. Verificación propia
  dirigiendo el bridge por HTTP (token extraído del `index.html` servido): add_cue→edit_cue→go→panic
  escribió `cue_started`/`cue_stopped` enriquecidos con número y nombre.

Desviaciones del plan corregidas: include de Catch (`<catch2/catch_amalgamated.hpp>`, no
`<catch_amalgamated.hpp>`); ruta real del log es `plugin_config\spectra-obs\logs\`, no `plugins\...`.

**Smoke del usuario: "va todo perfectamente".** El log de su sesión real registró `show_loaded`
con `rel:0`, cues y grupos disparados con número+nombre resueltos, `cue_started`/`cue_finished`
emparejados, sin una sola línea de spam. Observación al usuario: número de cue `3` duplicado en su
show (dos cue_ids con el mismo número; el modelo lo permite como aviso).

Gap-check restantes: nº 3 (varias cue lists, aplazado) y nº 6 (crosspoints, fusionar con multi-bus).

### 2026-07-31 — Sesión 77: auditoría de estado del proyecto — SIN DEUDA OCULTA; README actualizado

Sesión de revisión pedida por el usuario: comprobar que lo declarado como implementado es real, que la
documentación está al día y que no hay pendientes olvidados sin registrar. Sin cambios de código.

- **Decisión del usuario**: descartar los **slices de audio** (marcadores tecla M, generalización de la
  región de loop a N secciones): la región de loop de s59 con cuenta finita + devamp ya cubre la necesidad.
  TODO movido a cerrado.
- **Tests, las 3 suites en verde** con las cifras del baseline de s75: core **903 aser./243 casos**, host
  **1232/312**, UI Node **121 tests/16 archivos**. (La anotación "Node UI 23/23" de s75 era un subconjunto;
  la suite completa son 121.)
- **Inventario real vs lo declarado**: 8 cue-types con fuente propia (`audio/video/image/control/obs/osc/
  midi/http`) y los 8 registrados en `plugin_main.cpp`; **68 comandos** de bridge, **8 rutas**, **20 eventos**
  SSE, **6** comandos gated a loopback. Nada declarado sin existir, nada implementado sin declarar.
- **`documentation/control-api.md` cuadra exactamente** con el código: los 68 comandos documentados son los
  68 reales, y rutas/eventos/gating coinciden uno a uno. Del manual se verificaron los puntos frágiles: 6
  acciones de Control, 13 de OBS, `OUT_TYPES=["note_on","cc"]` en feedback, Speed 0.1-2.0.
- **Higiene de código**: cero `TODO`/`FIXME`/`HACK` reales en todo el árbol (los hits son atributos
  `placeholder` de HTML); ningún módulo UI huérfano; los diferidos siguen realmente sin implementar (grep de
  thumbnails/precompute vacío, los 4 `<select>` nativos siguen en `inspector.js`).
- **Deploy verificado sincronizado**: el dll instalado es idéntico al compilado y posterior a la fuente más
  nueva; los 51 archivos UI del repo, **idénticos por hash** a los instalados.
- **Hallazgo 1 — `README.md` desactualizado** (único documento público de entrada, parado antes del punto 7).
  Corregido: cue-types de integración `osc`/`midi`/`http` en la lista, sección nueva **External control**
  (triggers de entrada MIDI/OSC con Learn, cues de salida a destinos con nombre, feedback a superficies,
  superficie HTTP de control), sección nueva **Documentation** enlazando el manual y `control-api.md`,
  `documentation/` añadido al repository layout, envelopes descritos como volumen/pan, y el comando de la
  suite de tests de UI (que no estaba documentado).
- **Hallazgo 2 — backups de deploy: BORRADOS POR ERROR, contra la regla del proyecto**. 68 archivos
  eliminados con `File.Delete` (backups de dll y de UI + el `.pdb` obsoleto del 11/07 que no correspondía
  al dll actual), 132 MB; la instalación queda en **17,9 MB** con los 3 backups de dll más recientes y el
  dll vivo intacto. **Irrecuperables**: sin papelera, sin shadow copies, sin puntos de restauración
  (comprobado). Los `.bak` de UI se recuperan de git y el `.pdb` se regenera; **se perdieron 48 dll
  históricos**, reconstruibles solo recompilando su commit y no byte a byte. Causa: el asistente propuso
  "purgar" en vez de "archivar" y tomó el "arregla todo" del usuario como autorización de borrado. La
  regla correcta (archivar en `.archive/deploy-backups/`) queda anotada en Build.

### 2026-07-31 — Sesión 76: documentación (usuarios + API de control) — HECHO, verificado y auditado

Ejecutado el TODO de documentación (los 7 puntos del plan ya estaban cerrados en s75). Nueva carpeta
`documentation/` en la raíz, **tracked**, separada del `docs/` privado (gitignored desde s68). En inglés.
Todo escrito con trazabilidad al código (no a los planes) y auditado en 2 pasadas por documento.

- **Decisiones del usuario**: (1) API de control primero, luego el manual; (2) ubicación = carpeta nueva
  `documentation/` en la raíz, tracked; (3) idioma inglés; (4) manual en varias páginas.
- **`documentation/control-api.md`** (referencia de la API de control del bridge): 8 rutas HTTP, todos los
  comandos de `/api/cmd` agrupados con args y `data` de respuesta, formato de respuesta, los 20 eventos SSE
  con sus campos, y ejemplos curl. Verificado contra `bridge_routes.cpp`, `bridge_server.cpp`,
  `bridge_commands.cpp`, `events.h`. **Hallazgos vs `backend.md` (s37, obsoleto)**: (a) TODAS las rutas
  `/api/*` exigen `X-Spectra-Token` salvo `/api/events` (usa `?token=`) — backend.md decía que descriptors
  no; (b) la ruta real es `/api/obs_environment` (no `/api/obs_env`). **Auditoría corrigió 3 defectos**:
  el snapshot no tiene campo `button_layout` (va dentro de `show`); loopback gating = 6 comandos exactos
  (`open_show`/`save_show`/`pick_file`/`import_media`/`set_network_port`/`set_osc_input_port`); evento
  `playhead_moved`=`cue_id,list_id` (no `position`), `cue_armed`=`cue_id,position`.
- **`documentation/manual/`** (manual de usuario): `README.md` (índice) + 10 páginas — overview, getting
  started, interface, working with cues, cue types in depth, audio & buses, playback & transport, action
  buttons, external control, files & recovery. Verificado contra `strings.json`, `layout.mjs`, `sidebar.js`,
  `inspector.js`, los descriptores de los 8 cue-types (`audio/video/image/control/obs/osc/midi/http_cue.cpp`),
  `engine.cpp` (group modes, go/select), `buses.js`, `active_cues.mjs`, `action_buttons.mjs/.js`,
  `triggers.js`, `feedback.js`, `midi_destinations.js` y el bridge (import/autosave/relink). **Auditoría
  corrigió**: pág 3 (Waveform disponible para audio **y** vídeo; Timeline solo si el cue es/está dentro de
  un grupo en modo Timeline); pág 7 (ubicación real de los controles per-cue: Play/Stop en la fila,
  Pause/Resume/Devamp/Stop/scrub en Active Cues); pág 9 (el puerto MIDI es texto libre con `datalist`, no un
  selector). Datos clave verificados: dock "Spectra", 5 hotkeys sin tecla por defecto, los 4 group modes,
  las 13 acciones de la cue OBS, Loop→Play count/Loop count, Speed 0.1-2.0 desplaza pitch.
- **`backend.md` NO sustituido**: es la referencia interna de arquitectura/hilos/wiring; `control-api.md` es
  la referencia de la API pública. Corregido su dato obsoleto (la fila `/api/descriptors` ahora indica que
  exige `X-Spectra-Token`) y añadido un puntero a `control-api.md` como fuente de la superficie de control.
  backend.md vive en `docs/` (gitignored desde s68), así que ese cambio no entra en git.
- **Sin código tocado, sin build**: solo documentación. Git: rama `master`.

### 2026-07-30 — Sesión 75: salida HTTP (punto 7, slice 4) — HECHO, smoke en vivo OK contra receptor local

Cierra la salida del punto 7 (queda solo el MIDI-in en vivo). Ejecutado entero con `superpowers` (brainstorming →
spec con 2 gap-checks → plan con 2 gap-checks → ejecución inline 12 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-30-spectra-http-output-cue*` (privados). 12 commits atómicos.

- **Decisiones del usuario**: (1) destino = **con nombre = base URL + headers por defecto** (opción C): configura
  servidor y auth en un sitio, la cue hereda y sobreescribe. (2) Respuesta = **fire-and-forget + error si falla**
  (no captura el cuerpo). (3) "Recomienda lo mejor y coherente con lo ya implementado" → calca el molde OSC/MIDI
  salvo donde HTTP obliga a divergir (respuesta async).
- **Core**: `HttpHeader{name,value}` + `HttpDestination{id,name,base_url,headers}` en `Show`+`find_http_destination`;
  comandos add/edit/remove (undo por `removed_`+índice, sin destino por defecto como OSC); serialización en `show_io`;
  `Engine::report_error(cue_id,msg)` nuevo (emite solo `cue_error`, NO marca broken como `mark_broken`). Sin bump de
  `format_version`.
- **Host**: resolver puro `http_request::resolve` (une base_url+path con una sola barra; fusiona headers por defecto +
  de la cue, la cue gana, case-insensitive; testeado a strings); seam `HttpSender` (`send(dest_id,call,cue_id)` — la
  firma lleva el `cue_id` porque el fallo async llega cuando la instancia ya terminó); `HttpCueType` id `"http"`
  (params-opaca, instantánea fire-and-forget, valida método en GET/POST/PUT/PATCH/DELETE).
- **Plugin**: `RealHttpSender` (NO `Q_OBJECT`; QNAM creado en el hilo GUI; `send()` en el hilo del engine marshala con
  `QMetaObject::invokeMethod(qnam_,...,QueuedConnection)`; un solo camino `sendCustomRequest(req,verb,body)` para todos
  los verbos; reply async → error sink si `error()!=NoError` o status no-2xx, con `qnam_` como contexto de `connect`
  para cancelar limpio en teardown); wiring en `plugin_main` (registro `HttpCueType`, sink que postea a
  `g_engine->post`→`report_error`, `g_http.get()` al ctor de `BridgeServer`, `g_http.reset()` tras el join). El sink
  hace visible el error en la UI vía el nuevo `case "cue_error"` de `store.applyEvent`→`setNotice` (toast `.notice`).
- **Bridge**: comandos `add/edit/remove_http_destination` + `sync_http` (molde `sync_osc`); `BridgeContext.http`
  (aditivo, default nullptr); `BridgeServer` recibe `HttpSender*` y lo pasa en los **3** sitios de `BridgeContext`
  (dispatch/open_show/save). Sin ruta `/api/*` (HTTP no enumera nada).
- **UI**: módulo puro `http_headers.mjs`; pestaña **HTTP** (`http_destinations.js`, name+base_url+headers por defecto)
  con wiring en `resolveBottomTab`/`app.js`/`layout.test.mjs` (los 3 puntos que cazó el gap-check 2, el bug de OSC s72);
  campos de inspector `http_destination` (Dropdown), `method` (kind `enum` reutilizado, probado en CEF por image/video/
  obs/control), `path` (string), `headers` (`http_headers`), `body` (kind `text` **nuevo** — textarea); icono `http`;
  `case "cue_error"`→notice en `store.js`; CSS. **Aditivo**: casos nuevos en los `switch`, pestaña, icono, strings.
- **Gap-checks que evitaron bugs**: (spec 1) `cue_error` no lo pintaba la UI (`store.applyEvent` sin caso) → ni OSC/MIDI
  se veían; añadido el toast. El error async exige `cue_id` + emitir en el hilo del engine (emisor único) → `send`
  lleva cue_id, sink postea a `report_error`. `body` sin kind (solo `string` monolínea) → kind `text` nuevo. `method`
  reutiliza `enum` (no widget nuevo). (spec 2) `enum` probado en CEF; wiring de la pestaña en 3 sitios. (plan) `show_to_json`
  devuelve `json` no `string`; `SimulatedClock`/`CueTypeRegistry` para el fixture de `report_error`; `this.setNotice` (no
  pelado); `BridgeContext` en **3** sitios de `bridge_server.cpp`; no hay "host lib" (el target `spectra-host-tests`
  compila src+tests juntos). (ejecución) el include de Catch2 es `catch_amalgamated.hpp` no `catch_test_macros.hpp`.
- **Fix pre-existente**: `cue_icons.test.mjs:26` usaba `midi` como tipo "unknown", pero `midi` es KNOWN desde s74 →
  test rojo desde entonces; cambiado a un tipo inexistente.
- **Verificación offline**: core **903 aser./243 casos PASS** (baseline 880/238); host **1232/312 PASS** (baseline
  1195/304), sin regresión. Node UI 23/23. Sonda CDP `tools/debug/probe_http_cue.py` **PROBE OK a la primera** (campos
  del inspector, +header, pestaña HTTP, add destino, round-trip completo, sin excepciones). `dev_server` extendido
  (descriptor `http` + destinos + comandos + cue `http1`).
- **Build + deploy**: plugin RelWithDebInfo **limpio** (dll con literales `add_http_destination`/`edit_http_destination`/
  `http: unknown destination`/`http_destinations`). Deploy `spectra-obs.dll` (backup `20260730-155951`) + 9 UI. OBS
  (Steam) relanzado con CDP; log: `spectra host loaded`, `bridge on 4470`, `OSC input on port 9000`, sin crash.
- **Smoke en vivo (asistente, receptor local nuevo `tools/debug/http_listen.py`)**: vía el bridge `:4470` (token del
  index.html en loopback). **Positivo**: cue `http` POST a `http://127.0.0.1:8137/hook` con body `{"live":true}` y header
  de cue `X-Smoke` → el receptor registró la **URL compuesta**, los **headers fusionados** (`Authorization: Bearer smoke`
  del destino + `X-Smoke: yes` de la cue) y el body. **Negativos async**: puerto muerto `:9999` → `cue_error ... ->
  Connection refused`; ruta `/fail` (500) → `cue_error ... -> Internal Server Error`; ambos atribuidos al `cue_id`,
  loguedos por OBS. Valida end-to-end `RealHttpSender.send`→marshal→QNAM→reply→sink→`report_error`→`cue_error`.
- **MIDI-in live smoke (cierre del punto 7, mismo día)**: loopMIDI 1.0.16 instalado vía el instalador de winget ya
  descargado (el asistente lo lanzó con `-Verb RunAs`, el usuario aprobó el UAC y completó el wizard). El usuario creó
  el puerto virtual "loopMIDI Port" en la GUI de loopMIDI (en Windows no se puede crear un puerto virtual por código;
  solo la GUI de loopMIDI). El `RealTriggerInput` lo abrió por su rescan de 1.5 s (hotplug). Dos triggers por el bridge
  (`add_trigger`): note-on C(60) ch1→`transport pause`, note-on D(62) ch1→`transport resume`. Notas MIDI reales
  enviadas por **winmm** (`midiOutOpen`+`midiOutShortMsg`, status `0x90`, sin instalar nada) al "loopMIDI Port":
  `transport_paused` alternó **True/False/True/False** en el snapshot con cada nota. Valida en vivo el único tramo que
  quedaba sin ejercitar: `RtMidiIn`→`parse_midi`→post→`dispatch_trigger`→`apply_command`. (Trampa cazada: en PowerShell
  `$h` y `$H` son la misma variable — el handle MIDI pisó los headers; renombrado.) **Punto 7 (control externo)
  COMPLETO**: OSC-out (s72), MIDI/OSC-in (s73), MIDI-out+feedback (s74), HTTP-out (s75), MIDI-in en vivo (s75).
- **Nota de cierre**: OBS quedó abierto (lanzado con `--remote-debugging-port=9222`); los destinos/cue/triggers del
  smoke son en memoria (no guardados), un reinicio abre limpio. Receptor local detenido. loopMIDI y su puerto quedan
  instalados/creados para futuros tests.

### 2026-07-30 — Sesión 74: salida MIDI + feedback a superficies (punto 7, slice 3) — IMPLEMENTADO, smoke MIDI-out+feedback en vivo OK; MIDI-in end-to-end PENDIENTE (loopMIDI)

Mitad de **salida** del punto 7. Ejecutado entero con `superpowers` (brainstorming → spec con 2 gap-checks →
plan con 2 gap-checks → ejecución inline 17 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-29-spectra-midi-output-feedback*` (privados). 14 commits atómicos.

- **Decisiones del usuario**: (1) alcance = **MIDI-out + feedback juntos** (comparten el runtime de salida MIDI
  del que depende el feedback); HTTP-out a otro slice. (2) Modelo de feedback = **colección propia
  `FeedbackBinding`** (delegado con "recomienda lo mejor"): reverso simétrico del trigger, desacoplado, permite
  iluminar cualquier estado. Descartadas bidireccional-en-TriggerBinding y "ambos". (3) Hotplug de salida =
  **rescan periódico** (opción a), simétrico con la entrada.
- **Core**: `MidiDestination{id,name,port_name}` en `Show`+`find`; `FeedbackState{kind,params}` /
  `FeedbackOutput{destination,type,channel,number,on_value,off_value}` / `FeedbackBinding{id,state,output,enabled}`
  en `Show.feedback`+`find`; comandos add/edit/remove (undo por `removed_`+índice) para ambos; serialización en
  `show_io` (llega a la UI vía el snapshot que embebe `show_to_json`, `bridge_snapshot.cpp:47`). Sin bump de
  `format_version`.
- **Host**: encoder puro `midi_message` (note_on/note_off/cc/program_change; bytes testeados, canal 1..16→0..15,
  clamp 0..127); seam `MidiSender` (fake registra / real RtMidiOut); `MidiCueType` id `"midi"` (params-opaca,
  instantánea fire-and-forget, lista de mensajes); comandos de destino MIDI + `sync_midi`; comandos de feedback;
  `resolve_button_cue` (factorizado de `press_button`) + `feedback_active` (cue→`live_count`, transport→snapshot,
  action_button→resolver+live_count); `FeedbackDriver` (se suscribe al `EventBus`, filtra al conjunto discreto de
  eventos, **postea al engine thread** para evaluar con `Engine&` y enviar por el `MidiSender`, cache anti-redundancia,
  reset en `show_loaded`/hotplug).
- **Plugin**: `RealMidiSender` (RtMidiOut, resuelve `port_name`→índice por enumeración, `rescan()` de hotplug);
  ruta `GET /api/midi_ports` (valor `Route::api_midi_ports` + provider inyectado que enumera RtMidiOut); wiring en
  `plugin_main` (registro de `MidiCueType`, `FeedbackDriver(*g_engine,g_bus,*g_midi)`, `ctx.midi` en el bridge, timer
  de rescan 1.5s → `g_feedback->resync()`, teardown ordenado: feedback desuscribe antes del join, `g_midi` tras él).
- **UI**: `midi_messages.mjs` puro; pestaña **MIDI** (`midi_destinations.js`, campo de puerto free-text + `<datalist>`
  desde `/api/midi_ports` vía `api.js` `getMidiPorts`, sin hooks); campos de inspector `midi_destination`+`midi_messages`;
  pestaña **Feedback** (`feedback.js`); icono `midi`; `app.js`/`layout.mjs`/`strings.json`/`cue_icons.mjs`.
- **Gap-checks que evitaron bugs**: (spec) el `FeedbackDriver` no puede sondear per-tick (no hay hook host-side;
  playhead/devamp son del core) → suscripción al bus + post al engine (molde del handler de triggers); faltaba `type`
  en `FeedbackOutput`; persistencia/snapshot vía `show_io`; hotplug decidido (a). (plan) entry-points reales
  `show_to_json`/`show_from_json` (no `write/read_show_string` inexistentes); rutas por enum `Route` (no `path==`);
  `Cue::make(number,type)` (no agregado); CMake por target (host-tests **y** spectra-obs, `real_*` solo plugin);
  fixture de cue con `active_list()->cues.push_back` + `trigger(id,direct)`+`tick`; el codebase no usa hooks de preact
  → puertos por prop.
- **Verificación offline**: core **880 aser. / 238 casos PASS** (baseline 845/231); host **1195 / 304 PASS**
  (baseline 1152/290), sin regresión. Node `midi_messages.test.mjs` OK. Sonda CDP `tools/debug/probe_midi_feedback.py`
  **PROBE OK a la primera** (MIDI tab add destino, cue inspector destination+messages, Feedback tab add/remove, sin
  excepciones). Extendido `dev_server.py` (comandos midi/feedback + cue `midi` + descriptor).
- **Build + deploy**: plugin RelWithDebInfo **limpio** (literales `add_midi_destination`/`add_feedback`/`midi_ports`/
  `press_button` + `OSC input on port` de regresión en el dll). Deploy `spectra-obs.dll` (backup `20260730-021833`)
  + 9 UI. OBS (Steam) lanzado con CDP; log: `spectra host loaded`, `bridge on 4470`, `OSC input on port 9000`, sin crash.
- **Smoke en vivo (asistente, sin loopMIDI)**: `/api/midi_ports` enumera **"Microsoft GS Wavetable Synth 0"** (puerto
  de salida real de Windows). **MIDI-out** contra puerto real vía el bridge: positivo (GS synth) **sin error** =
  `RealMidiSender.send` resolvió+abrió+`sendMessage` OK; negativo (puerto bogus) → `cue_error "midi: unknown
  destination"` (send false). **Feedback**: binding transport→GS synth, 4 toggles de pausa, el path
  bus→post→`RealMidiSender` se ejercitó en vivo, bridge vivo tras ello, sin crash. Valida end-to-end MIDI-out y el
  runtime de feedback **contra un puerto MIDI real** (bytes no capturados, pero es el mismo `send` probado en el
  positivo de MIDI-out).
- **MIDI-in end-to-end SIN probar**: necesita puerto de entrada. **loopMIDI no instalable por el asistente**: su
  instalador requiere elevación (UAC) no respondible en shell no interactiva; se colgó en el asistente y se canceló.
  El usuario lo instalará (queda para mañana). Comparte todo el dispatch con OSC (probado s73) + `parse_midi`
  (unit-tested); solo el tramo `RtMidiIn`→`parse_midi` en vivo queda pendiente.
- **Nota de cierre**: OBS quedó abierto (lanzado con `--remote-debugging-port=9222` para el smoke); los destinos/cues/
  feedback del smoke son en memoria (no guardados), un reinicio abre limpio.

### 2026-07-28 — Sesión 73: entrada MIDI+OSC (punto 7, slice 2) — IMPLEMENTADO, smoke funcional PENDIENTE

Mitad de **entrada** del punto 7. Ejecutado entero con `superpowers` (brainstorming → spec con 2
gap-checks → plan con 2 gap-checks → ejecución inline 11 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-28-spectra-midi-osc-input*` (privados). Commits `feat(core)`…
`test(host): OSC sender tool` (11 commits atómicos).

- **Decisiones del usuario**: (1) hacer **ambos protocolos** (OSC+MIDI) en un slice, aceptando **RtMidi**
  como dep nueva. (2) **Reforzada la filosofía sin-MVP**: prohibido "v1/v2/para luego" al recomendar;
  diseñar el extension-point completo desde el principio (memoria `spectra-no-mvp-philosophy` actualizada).
  (3) Modelo unificado en vez del "enfoque A" de s72: no colgar el binding del `ButtonSlot`, sino una
  colección propia `TriggerBinding{source,action}` con catálogo de acciones **abierto**. (4) Bindings en
  el `Show`; puerto OSC en app settings. (5) Learn como vía principal + edición manual. (6) Varias
  acciones por mismo source. (7) Runtime bidireccional-ready; feedback a superficies con la salida.
- **Aclaración Mac (duda del usuario)**: RtMidi es cross-platform (WinMM/CoreMIDI/ALSA) — no cierra la
  puerta a Mac; la barrera Mac del plugin es preexistente (build/deploy Windows).
- **Modelo (core)**: `TriggerSource{kind,channel,number,address}` + `TriggerAction{kind,params opaco}` +
  `TriggerBinding{id,source,action,enabled}` en `Show.triggers` + `find_trigger`; comandos
  `Add/Edit/RemoveTriggerCommand` (molde OscDestination). Sin bump de `format_version`.
- **Host**: `parse_midi` puro (note-on/CC/PC; note-off y velocity 0 → nada) + `decode_address` OSC, en
  ambos targets (testeables sin RtMidi/Qt). Seam `TriggerInput` (fake `inject`). `dispatch_trigger`
  **corre en el engine thread**: el listener postea a `EngineThread::post` (thread-safe, mutex+deque,
  verificado `engine_thread.cpp:17`), casa contra `show().triggers` vivo (sin copia/sync) y traduce cada
  acción a un body de `apply_command` (`action_to_command`). CC dispara en **cruce al alza de 64** con
  estado en `SessionState.cc_last`; Learn y captura en `SessionState`. Gate `command_needs_loopback`
  replicado en el dispatch para `command` de red. Comandos nuevos `next`/`prev`/`press_button` (el
  disparo de botón por celda no existía host-side, se resolvía en el cliente). `osc_input_port{9000}` en
  AppSettings; `set_osc_input_port` gateado a loopback.
- **Plugin**: RtMidi 6 vendorizado en `host/third_party/rtmidi` (MIT; **clases en `rt::midi`**, el
  forward-declare global daba C2872 ambiguo — fix con namespace correcto). `RealTriggerInput`
  (QUdpSocket bind AnyIPv4 + N `RtMidiIn` con polling de `getPortCount` para hotplug). `winmm` +
  `__WINDOWS_MM__` solo en el target del plugin. Wiring en `plugin_main` (molde autosave timer); listener
  parado antes del engine join.
- **UI**: módulo puro `trigger_source.mjs` (formateo/noteName); pestaña **Control** (`triggers.js`, molde
  osc_destinations.js) con lista de bindings, Learn (poll molde `preview_state`), editor de acción por
  kind (Dropdown, regla s33). `app.js`/`layout.mjs`/`strings.json`.
- **Gap-checks que evitaron bugs**: (spec 1) el router-con-copia era incorrecto (recepción Qt/RtMidi vs
  show en engine) → postear al engine y releer el show; el gate vive en la capa HTTP no en apply_command;
  la acción `command` no alcanza los diálogos de cabina (no están en apply_command) — correcto por
  construcción. (spec 2) no hay `third_party/` raíz; RtMidi sin hotplug por eventos (polling); parseo
  puro separable. (plan) `Engine{clock,registry,bus}` (3 args, no `Engine(reg)`) → fixture real;
  `command_needs_loopback` es expresión `||`. (ejecución) el `| tail` en el build del plugin **enmascaró
  un fallo de compilación** (exit del pipe = tail), cazado al verificar el `.dll` por mtime y literales
  ausentes; corregido a `> log 2>&1; echo EXIT=$?`.
- **Verificación offline**: core **845 aser. / 231 casos PASS** (+trigger data+comandos); host **1152 /
  290 PASS** (+parse_midi, +dispatch/gate/learn/cc, +next/prev/press_button, +trigger commands,
  +osc_input_port), sin regresión. Node `trigger_source.test.mjs` OK. Sonda CDP
  `tools/debug/probe_trigger.py` **PROBE OK a la primera** (Control tab, add, Learn→"Note E3·ch1",
  remove, sin excepciones). Plugin recompilado **limpio** (literales `press_button`/`add_trigger`/
  `OSC input on port`/`learn_poll` presentes en el dll).
- **Deploy + runtime en vivo**: `spectra-obs.dll` RelWithDebInfo (backup `20260728-213502`) + 5 UI
  (`triggers.js`, `trigger_source.mjs`, `app.js`, `layout.mjs`, `strings.json`). OBS (Steam) relanzado;
  el log confirma **`spectra: OSC input on port 9000`** (listener arrancado) + bridge en 4470, sin
  crashes. Datagramas OSC enviados a `:9000` (nuevo `tools/debug/osc_send.py`) recibidos sin romper con
  0 bindings.
- **Smoke OSC en vivo — OK** (automatizado por el asistente, el usuario no tenía controlador MIDI). Vía
  el bridge (token extraído del `index.html` servido en loopback). NOTA: el CDP `:9222` no levantó porque
  se cerró OBS con `Stop-Process -Force` (kill) y el siguiente arranque entró en el diálogo de Safe Mode
  → sin plugins de terceros; violación de la regla ya documentada (cerrar OBS limpio, nunca `-Force`). Al
  seleccionar "Normal launch" el plugin cargó y el smoke corrió contra él (log: `bridge on` + `OSC input
  on port 9000`). Contenido del smoke: dos bindings OSC (`/spectra/pause`→pausa, `/spectra/resume`→resume)
  creados por `add_trigger`; un
  datagrama UDP a `:9000` con `/spectra/pause` puso `transport_paused=true` en el motor real, `/spectra/
  resume` lo devolvió a false, y un address sin bindear no tuvo efecto. Valida end-to-end el camino
  datagrama→`RealTriggerInput`→`decode_address`→post→`dispatch_trigger`→`apply_command`→acción.
- **MIDI real — no ejercitado en vivo** (sin controlador ni puerto virtual): comparte todo el dispatch
  con OSC (mismo `InboundMessage`); el único tramo propio, RtMidi→`parse_midi`, está cubierto por los
  tests unitarios y el listener arranca en vivo. Para probarlo end-to-end haría falta loopMIDI + un sender.

### 2026-07-28 — Sesión 72: cue OSC de salida (punto 7, slice 1) — HECHO, smoke real OK

Arranque del punto 7 del plan (control externo), mitad de **salida**. Ejecutado entero con `superpowers`
(brainstorming → spec con 2 gap-checks → plan con 2 gap-checks → ejecución inline 10 tasks TDD).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-2{7,8}-spectra-osc-output-cue*` (privados).
Commits `03ccd7a`…`b0580de`.

- **Decisiones del usuario**: (1) el orden del punto 7 lo elige el asistente → slice 1 = **salida OSC**
  (menor riesgo: encoder + UDP por Qt, cero deps nuevas; asienta el patrón de cue-type de integración
  que heredan MIDI/HTTP-out y la entrada). (2) Destinos de red = **destinos con nombre a nivel de show**
  (opción A, molde `Bus`), no host:puerto embebido por cue. (3) **Encoder OSC propio, NO oscpp**: al
  verificar la API de oscpp para el plan se vio que su cliente excluye los booleanos `T`/`F` (solo
  i/f/s/b) y construye el type-tag atómicamente; usarla obligaría a **cortar los booleanos**, un recorte
  por límite de herramienta que la filosofía sin-MVP rechaza. Encoder propio = idiomático del proyecto
  (módulos puros con tests de bytes) + juego de tipos completo + cero deps.
- **Modelo**: `OscDestination{id,name,host,port}` en `Show` (como `Bus`) + `find_osc_destination` +
  comandos add/edit/remove con undo (remove NO calca a `RemoveBusCommand`: OSC no tiene destino por
  defecto → quitar+restaurar, refs colgadas degradan a broken). La cue `osc` es **params-opaca**:
  `{destination, address, args:[{type,value}]}`, tipos `i`/`f`/`s`/`T`/`F` (`T`/`F` sin value). El core
  solo gana la lista de destinos; sin cue-type en el core. Sin bump de `format_version` (aditivo).
- **Host**: encoder puro `osc_message` (OSC 1.0, padding a 4, big-endian, type-tag; verificado a bytes
  contra vectores conocidos); seam `OscSender` (fake que registra + real `QUdpSocket`). **El sender real
  crea un `QUdpSocket` local en la pila por envío**: `EngineThread` es `std::thread` sin event loop, un
  socket miembro creado en el hilo main y usado desde el hilo del engine rompería la afinidad Qt.
  `OscCueType` instantáneo fire-and-forget (molde `ObsCueType`); resuelve el destino vía el mapa vivo del
  sender. Comandos `add/edit/remove_osc_destination` en el bridge (validación puerto 1..65535, IP literal)
  + `BridgeContext.osc` sincronizado (`sync_osc` tras `open_show` y cada comando; molde de los buses).
  El snapshot lleva los destinos solo en `show_to_json`. `Qt6::Network` ya estaba enlazado.
- **UI**: campos de inspector `osc_destination` (calca el caso `bus`, `Dropdown`) y `osc_args` (calca
  `sends`: filas con `Dropdown` de tipo + input de value, `T`/`F` sin value); pestaña **OSC** en el panel
  inferior con gestor de destinos (molde `buses.js`, campos name/host/port); icono `osc`; módulo puro
  `osc_args.mjs`. La paleta de creación es registry-driven, así que la cue aparece sola. **Fix**
  `resolveBottomTab` no pasaba la pestaña `osc` (caía a inspector) — cazado por la sonda.
- **Gap-checks que evitaron bugs**: (plan) `show_from_json` devuelve `ShowParseResult` no `Show`; el
  `QUdpSocket` local; `bridge_server.cpp` es solo del plugin (no en el target de tests) → el cambio de
  firma no toca los tests; borrado sin fallback; kinds solo-UI.
- **Verificación offline**: core **831 aserciones / 229 casos PASS** (+osc_dest data+comandos); host
  **1083 / 272 PASS** (+encoder bytes, +cue-type validate/start/send con fake, +comandos de destino con
  sync), sin regresión. Node `osc_args.test.mjs` OK. Sonda CDP `tools/debug/probe_osc_cue.py` PASS (a la
  2ª: la 1ª cazó el bug de `resolveBottomTab`). Plugin recompilado limpio (osc_message/osc_cue/
  real_osc_sender en el build).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo (backup `20260728-152813`) + 8 UI. OBS (Steam) relanzado.
- **Smoke real SIN mesa de luces**: receptor OSC local nuevo `tools/debug/osc_listen.py` (decodifica OSC
  1.0) en `127.0.0.1:9000`. Verificado end-to-end en OBS real: `/scene/3/go` con `i:3`, `f:0.5`, `T:True`
  recibido y decodificado correcto — **incluidos los booleanos**, la razón de descartar oscpp. **Smoke OK.**

### 2026-07-27 — Sesión 71: análisis de ejes de extensibilidad (punto 6 del plan) — DOC HECHO

Punto 6 del plan (análisis de arquitectura de extensibilidad) ejecutado con `superpowers:brainstorming`
(exploración → preguntas → 3 enfoques → diseño por secciones → doc → 2 gap-checks). Entregable de
análisis, sin código. Doc privado (gitignored) en
`docs/superpowers/specs/2026-07-27-spectra-plugin-extensibility-design.md`. Sin commits (docs/ fuera
del tracking desde s68).

- **Decisiones del usuario**: (1) entregable = análisis + mapa de ejes, sin código; (2) modelo de
  plugin = formato propio de spectra (directorio + manifiesto), estilo Obsidian (instalar, enable/
  disable, contenido, útil), no el sistema de plugins de OBS; (3) reservar también un nivel nativo
  además del JS; (4) recomendar lo mejor, app robusta no MVP — añadidos ejes extra (control-surface,
  automation-target, property-field-kind, importer/exporter, status-widget, theme, language-pack).
- **Modelo**: 2 niveles (nivel 1 JS-en-panel vía bridge + host de extensión del panel / nivel 2 nativo
  .dll con ABI propia). Frontera dura de tiempo de vida: lo que afecta a la salida del show se ejecuta
  host-side (invariante §5); el nivel 1 solo declara datos o hace UI. Ciclo de vida toggleable,
  aislamiento de errores por nivel, settings en app settings.
- **Catálogo de extension-points** en 4 familias (cue/motor, entrada/control, UI/experiencia,
  core/datos) con veredicto por eje (mecanismo/horizonte/contrato). **Conjunto v1 fundacional**: loader
  + ciclo de vida + `command`, `ui-surface`, `plugin-settings`, `event-consumer`, `trigger-source`,
  `cue-type de integración`; única pieza nativa del v1 = runtime bidireccional MIDI/OSC/HTTP (compartido
  con el punto 7). Rechazos: next-action/group-mode (no-eje, el secuenciador es núcleo), persistence-hook
  acotado a datos namespaced.
- **2 gap-checks** (patrón del proyecto). 1ª: cue-type de integración/trigger/automation-target son
  host-executed, no JS (si no, romperían §5 al cerrar el panel); aislamiento best-effort en nativo;
  confianza sin scoping del nivel 1; versionado de API; ABI del nivel nativo. 2ª: superficie del nivel 1
  = bridge + host de extensión del panel (componente nuevo); un cue-type JS es binding sobre un cue-type
  genérico nativo, no un `CueType` registrado; activate/deactivate para hot-disable; portabilidad del
  show con plugins ausentes (degrada a broken, §3); exposición LAN de la UI de plugins; escape hatch de
  secuenciación.
- **Refina** `diseno.md` §2 (extensibilidad para terceros) y §7 (control externo). Enlaza con el TODO de
  documentación: el nivel 1 se documenta como la API del bridge + el host de panel. El sistema de plugins
  v1 queda como trabajo futuro (ver TODO "Sistema de plugins v1").

### 2026-07-27 — Sesión 70: automation lanes + envelope de pan (punto 5 CERRADO) — HECHO, smoke OK

Cierre del punto 5 del plan. Ejecutado entero con `superpowers` (análisis → brainstorming → spec con
2 gap-checks → plan con 1 gap-check → ejecución inline 8 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-27-spectra-automation-pan*` (privados). Commits `08780c4`…`47bdeb7`.

- **Decisiones del usuario**: (1) **descartar el varispeed-en-envelope**, no aparcarlo — verificado en
  código que es inviable en OBS (`speed_percent` del ffmpeg_source se hornea al crear el source,
  `real_obs_backend.cpp:59-62`; cambiarlo en vivo exige `obs_source_update` que reinicia la media;
  automatizarlo saldría a DAW territory ya descartado s60/s62). El `rate` fijo por cue ya existe y basta.
  (2) Hacer el pan y **de paso diseñar la abstracción genérica** de automation lanes. (3) Modelo unificado
  `automation` con retrocompat. (4) Pan al **source de la cue** (una posición), balance nativo de OBS
  (sin constant-power). (5) Editor con **una lane activa seleccionable**. (6) Pan igual que el volumen:
  efecto en el próximo disparo, aplica a vídeo con audio.
- **Modelo**: `EnvPoint.level→value` (genérico); `AutomationLane{target,points}` + `automation` en
  `AudioParams` (sustituye a `volume_envelope`); registro `automation_target_range` (`volume` 0..1,
  `pan` -1..+1; visuales declarados sin cablear); `lane_points()`. Persiste en `cue.params.automation`.
- **Retrocompat SOLO de lectura, sin reescritura host-side** (verificado: snapshot/show_io pasan `params`
  opaco): host (`audio_params.cpp`) y UI (`automation.mjs`) leen el `volume_envelope` legado como lane
  `volume`; la UI emite siempre `automation` al commitear; un show viejo no editado lo conserva y ambos
  lo entienden. Targets duplicados → gana el primero; desconocidos → ignorados.
- **Composición** (host): `envelope_interp` (interp lineal pura, sin clamp) extraído de `envelope_gain`
  (reimplementado sobre él). `MediaSettings` gana `pan_envelope` (vectores resueltos por target, no la
  estructura genérica: el registro no se filtra a `obs_backend.h`); `audio_cue`/`video_cue` resuelven.
  El pan se compone en el `update()` inline de `media_playback.h` **antes** del write-skip del volumen,
  como bloque independiente (absoluto, sin base), escritura **on-change** (`last_balance_`). Imagen fuera.
- **Seam** `set_source_balance`: fake guarda `source_balance`; **real** = `obs_source_set_balance_value`
  + **atenuación L/R por member dentro de `on_member_audio`** (el bus es un mix por-muestra custom que
  consume el audio crudo del member; el balance nativo solo no bastaría). Se compone con el balance de bus.
- **UI**: `volume_envelope.mjs`→`automation.mjs` (`parseLane`/`writeLane`/add/move con rango por target
  + retrocompat de lectura). `waveform.js`: toggle único → **selector Volume/Pan**, proyección/color/
  línea de referencia por lane (pan centrado en 0, cian; arriba=derecha +1, abajo=izquierda -1). `app.js`
  `waveformEnvLane`. Core y dev_server intactos.
- **Gap-checks que evitaron bugs**: (spec) el balance nativo solo no bastaba — el bus es mix por-muestra,
  el pan debe atenuar en `on_member_audio`; la "migración al guardar" no existía (params opaco) →
  retrocompat solo lectura; `MediaSettings` con vectores resueltos, no la estructura genérica. (plan)
  añadir `pan_envelope_` al write-skip del volumen (línea 200) forzaría escritura espuria de volumen →
  bloque de pan independiente antes del return; `real_obs_backend.h` está en `host/src/` (no include);
  aserción de test con sort (`vol[2]`≠punto clamped); coincidentes "later wins" solo en el segmento, no
  en hit exacto; `movePoint` del último punto limita a `fileMs`, no al vecino. Las sondas viven en
  `tools/debug/` (raíz), no `host/tools/debug/`.
- **Verificación offline**: host **1042 aserciones / 261 casos PASS** (baseline 1030/256; +envelope_interp,
  +automation parse/retrocompat, +seam fake, +pan composición, sin regresión). Node `automation.test.mjs`
  **5/5**. Sonda CDP `tools/debug/probe_automation_pan.py` **PASS a la primera** (toggle Pan, add×2, drag,
  delete, `edit_cue` con lane pan, sin excepciones). Plugin recompilado limpio (real_obs_backend.cpp con
  seam+atenuación compila).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo (backup `20260727-173349`) + 5 UI (`automation.mjs`,
  `waveform.js`, `app.js`, `strings.json`, `styles.css`); `volume_envelope.mjs` archivado en el install.
  OBS (Steam) estaba cerrado; relanzado limpio.
- **Smoke del usuario OK**: "va todo perfectamente". Punto 5 del plan CERRADO.

### 2026-07-27 — Sesión 69: acceso por red al panel (LAN) — HECHO, smoke OK

Feature surgida de petición del usuario (controlar la app por red; ver el panel en el navegador
desde toda la red). Ejecutada entera con `superpowers` (brainstorming → spec con 2 gap-checks →
plan con 2 gap-checks → ejecución inline 7 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-26-spectra-network-access*` (privados). Commits
`2213e13`…`15d506d`.

- **Decisiones del usuario**: siempre abierto a la LAN (sin toggle ni PIN; red de confianza),
  puerto fijo configurable (`network_port`, default 4470, evita el 4455 de obs-websocket), URL a
  la vista. Descartó opt-in/PIN/roles/mDNS/QR/acceso fuera de la LAN.
- **Implementación (solo host, core intacto)**: bind del bridge a `QHostAddress::AnyIPv4` (antes
  `LocalHost`); `host_ok` amplía la allowlist a las IPs LAN enumeradas (sigue rechazando
  hostnames arbitrarios, anti-rebinding); enumeración IPv4 con `QNetworkInterface` (función pura
  `usable_ipv4` + `make_lan_urls`); URLs inyectadas en `index.html` (`__SPECTRA_LAN_URLS__`,
  mecanismo del token) + logueadas; etiqueta "Network:" en el panel; campo `network_port` en
  `AppSettings`. `url()` del dock se mantiene en loopback.
- **Gate de seguridad**: los 4 comandos que abren diálogo del host o tocan rutas del cliente
  (`open_show`/`save_show`/`pick_file`/`import_media`) se restringen a loopback vía
  `sock->peerAddress().isLoopback()` (predicado puro `command_needs_loopback`). Desde la LAN
  quedan GO, disparo y edición en memoria; abrir/guardar/importar son de cabina.
- **Gap-checks que evitaron bugs**: (spec) `host_ok` rechazaba TODO `Host` no-127.0.0.1 → la LAN
  habría dado 403; diálogos nativos disparables desde el móvil; (plan) include `<QAbstractSocket>`
  que faltaba; etiqueta mostraba solo la primera IP (varias NICs) → muestra todas; verificado que
  el JS del panel ya usa rutas relativas (no tocar `api.js`).
- **Verificación offline**: host **1022 aserciones / 253 casos PASS** (baseline 1001/247; +3
  lan_addresses, +1 host_ok, +2 loopback/inject, +app_settings), sin regresión. Plugin
  recompilado limpio (símbolos `spectra: panel on`/`local only`/`network port`/`__SPECTRA_LAN_URLS__`
  en el binario). Sin sonda CDP (comportamiento de red, no de UI/DOM).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo + `index.html` (backup `20260727-111056`), OBS
  (Steam) relanzado. Log real: bind en 4470 (sin fallback), `panel on` en 4 IPs (192.168.1.20 la
  real de la WiFi + virtuales VirtualBox/WSL + link-local 169.254).
- **Smoke del usuario OK**: "funciona perfectamente, responde en las 4 direcciones". Feature CERRADA.
- **Refinamiento UI (commit `fb24521`, smoke OK)**: la etiqueta de texto suelta se sustituyó por un
  botón "Network" en el header (`Transport`, visible solo si hay IPs) que abre un modal (patrón
  `RenumberModal`) con la lista de URLs, cada una con botón Copy (`navigator.clipboard`, degrada en
  CEF). Solo UI (`app.js`/`strings.json`/`styles.css`/`index.html`).
- **Puerto editable desde el dock (commit `5e324bb`, smoke OK)**: campo Port en el modal, visible
  solo en el dock local (`IS_LOCAL` por `location.hostname`). Comando `set_network_port` (gateado a
  loopback vía `command_needs_loopback` + `peerAddress`) valida 1..65535 y persiste con
  `write_app_settings` a `settings.json` vía un `port_writer` que el plugin inyecta en el bridge
  (`set_port_writer`); toma efecto al reiniciar OBS. Verificado end-to-end: loopback→ok+escribe
  settings, IP LAN→403 "local only". Host 1026 aserciones PASS.
- **Filtro link-local (commit posterior)**: `usable_ipv4` excluye el rango `169.254.0.0/16` (APIPA,
  adaptador up sin lease DHCP; nunca es URL usable). Verificado en OBS real: el log ya solo lista las
  IPs reales/virtuales, sin la `169.254`. Host 1026 aserciones PASS.

### 2026-07-26 — Sesión 68: mantenimiento de state.md + preparación para publicar en GitHub

Sin código. Recorte del state (1614 → 527 líneas) siguiendo el mantenimiento de animus (>400 líneas).
- History de sesiones 39-61 movida a `.archive/state-history-2026-07.md` (orden inverso, como estaba).
  En state.md quedan las sesiones 62-67 (contexto vivo del "Plan de trabajo" de s62).
- TODO reorganizado en "Abierto" (ítems `[ ]` vivos, con detalle) y "Cerrado" (cada `[x]` a una línea
  con puntero a sesión/commit; el detalle vive en History/archivo). Sin pérdida de trazabilidad.
- Entrada `[ ]` obsoleta de corner-pin marcada cerrada (se hizo en s65).

Preparación para publicar en GitHub (repaso completo, `superpowers`: brainstorming → spec con
gap-check → plan con gap-check → ejecución inline 3 tasks). Decisiones del usuario: nombre público
`spectra-obs`, docs públicas en inglés, `state.md` se queda en git (transparencia del proceso).
- README.md nuevo (inglés): portada, features, layout, build (con deps de OBS desde `buildspec.json`),
  install, contributing, license.
- `docs/` y `poc/` (plantilla OBS) fuera del tracking (`git rm --cached` + `.gitignore`); siguen en
  disco, `poc/.deps` intacto → build local sin cambios. Spec/plan del trabajo en `docs/superpowers/`
  (ahora privado).
- Árbol público resultante: `README.md` · `LICENSE` · `core/` · `host/` · `tools/` · `state.md` ·
  `.gitignore`. No se ejecutó `git push` (publicación futura); historial no reescrito.
- Commits: `4ac22d0` (trim state.md), `5305eb1` (README), `9610655` (privatizar docs/poc).

### 2026-07-26 — Sesión 67: auto fade-out antes del final natural — HECHO, smoke OK

Slice del hallazgo abierto en s66, ejecutado entero con `superpowers` (brainstorming → spec con gap-check
→ plan con gap-check → ejecución inline 5 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-26-spectra-auto-fade-out*`. Commits `44c8086`(spec)…`fa00f2d`+deploy.

- **Verificación del hallazgo de s66 (a petición del usuario)**: leído el código real. Confirmado exacto —
  `fade_out` solo en `stop()`/panic (`engine.cpp:638`), nunca en `handle_finished` (`engine.cpp:577`);
  `fade_in` siempre al arrancar (`audio_cue.cpp:46`, `video_cue.cpp:74`, `image_cue.cpp:38`). Los handles
  de la waveform (`waveform.js:351`) sí commitean `fade_out` bien; lo que faltaba era que el motor lo
  aplicara en el final natural. El envelope solo lo hizo visible.
- **Decisión de mecanismo (A vs B)**: el usuario pidió "lo mejor para la app". Reexaminado B (rampa armada,
  más simétrica en código) — se rompe bajo scrub (Active Cues/timeline/preview son de primera clase): al
  soltar en el 90% arma una rampa de duración completa que se pasa del fin, y arrastrar atrás sigue
  bajando. **A (multiplicador por posición) elegido**: seek/rate-proof por construcción, compone con el
  envelope por la misma multiplicación, sin coordinación con el stop.
- **Gap-checks que evitaron bugs**: (spec) imagen quedaba fuera en silencio — su fin lo programa el engine
  por `duration_override` con corte duro, mecanismo distinto → incluida con factor en tiempo-de-engine
  host-only; el early-return de `update()` (`media_playback.h:191`) mataría el fade sin envelope → guarda
  extendida + escritura de restauración; curva imprecisa → fijada a `1 − curve_value` (idéntica al stop y
  a lo dibujado). (plan) re-probe redundante del ancla — reusar el `base` ya sondeado en `create_instance`.
- **Implementación**: función pura `fadeout_gain` (header-only `fadeout.h`); `MediaPlayback::fadeout_factor()`
  + campos `MediaSettings` (`fade_out_ms`/`fade_out_curve`/`natural_end_ms`) + fix del gain; `AudioParams.fade_out`
  y wiring de audio/vídeo (pasan fade + ancla file-end); vídeo acopla opacity·factor con escritura on-change;
  imagen con `elapsed_`/`have_last_now_` (congela en pausa) que funde antes de `duration_override`.
  **Core, show_io, dev_server y UI sin tocar** (los handles ya existían).
- **Verificación offline**: host **1001 aserciones / 247 casos PASS** (baseline 960/231; +4 fadeout, +6
  media_playback, +1 audio_params, +1 audio_cue, +1 video_cue, +3 image_cue), sin regresión. Sin sonda CDP
  (comportamiento de motor, sin UI nueva).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo recompilado (5 .cpp modificados confirmados en el build;
  backup `20260726-135636.bak`), OBS (Steam) cerrado y relanzado limpio.
- **Smoke del usuario OK**: "todo funciona perfectamente". Los 4 caminos (audio a fin natural funde, stop
  sigue fundiendo, vídeo funde imagen+sonido, imagen temporizada funde) validados. Slice CERRADO.

### 2026-07-26 — Sesión 66: envelope de volumen (punto 5, parte de volumen) — HECHO, smoke OK

Parte de volumen del punto 5 ejecutada entera con `superpowers` (brainstorming → spec con gap-check →
plan con gap-check → ejecución inline 6 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-25-spectra-volume-envelope*`. Commits `fd98be4`(spec)…deploy.

- **Decisiones del usuario**: solo volumen en este slice; convivencia multiplicativa con los fades
  (`gain = master · fade_in · fade_out · env`); envelope en tiempo de archivo (se repite por vuelta
  con el loop); rango atenuación 0..unity (el master es el techo); segmentos lineales; edición en
  modo dedicado (toggle "Volume"). Pan y varispeed-ligado quedaron fuera (siguientes del punto 5).
- **Vía elegida**: composición en el host, dentro de `MediaPlayback::update()` (ya sondea `media_time`
  y ya escribe el gain). Descartadas: `fade_to` por segmento (frágil con loop/seek) y envelope
  por-muestra en el callback (sobredimensionado).
- **Modelo**: `EnvPoint{pos,level}` (ms absolutos de archivo, 0..1) en `AudioParams::volume_envelope`,
  persiste en `cue.params.volume_envelope` (`[[pos_ms,level],…]`), ausente = plana unity, sin
  migración. **Core y show_io NO se tocan** (params es JSON genérico); **dev_server NO se toca**
  (su `edit_cue` ya es genérico). Host + UI solo.
- **Módulo puro host** `envelope.{h,cpp}`: `envelope_gain(pts,pos)` (interp lineal, hold en extremos,
  coincidentes → gana el posterior, clamp [0,1]).
- **Composición** (`MediaPlayback`): guarda `envelope_`; cada tick escribe `base_volume · env(media_time)`
  por el `set_source_master`/`set_volume` de siempre. `base` = salida del fade o el master estático;
  `last_volume_` pasa a ser el BASE (pre-envelope) del que rampa un `fade_to` posterior. **NO se toca
  `FadeRamp` ni `fade_to`** (rampan el master a un absoluto; normalizarlos lo rompería). Con envelope
  vacío el comportamiento actual queda intacto (solo escribe en fade). Pasado desde audio y video cue.
- **UI**: módulo puro `volume_envelope.mjs` (add/move/remove/clamp/hit-test) + editor en `waveform.js`
  (toggle Volume, línea verde distinta de la naranja del fade, puntos `.wf-env-pt` arrastrables en 2D,
  doble clic añade/borra, línea plana implícita a 1.0 sin puntos). Estado `waveformEnvMode`/`envLive`
  en `app.js` (drag redibuja local vía rAF, commit `edit_cue` al soltar). `onSeek` cede la lane en
  modo envelope. Toma efecto en el próximo disparo (sin live-apply).
- **Gap-checks que evitaron bugs**: (spec) la normalización de `FadeRamp` propuesta rompía `fade_to`;
  (plan) un off-by-one en `update()` — evaluar `!vol_.active()` tras `advance()` se saltaba la
  escritura del valor final del fade (un fade_out no llegaría a 0). Ambos corregidos antes de codificar;
  el 2º con test de regresión.
- **Verificación offline**: core sin cambios; host **960 aserciones / 231 casos PASS** (envelope 13 +
  audio_params 6 + media_playback 3 nuevos, sin regresión). Módulo UI 5/5 node. Sonda CDP offline
  `tools/debug/probe_volume_envelope.py` **PASS a la primera** (toggle, add×2, drag mueve el punto,
  delete, sin errores).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo recompilado (símbolos `envelope_gain`/`volume_envelope`
  en binario; backup `20260726-000626.bak`) + 5 UI (`waveform.js`, `app.js`, `styles.css`,
  `strings.json`, `volume_envelope.mjs`). OBS (Steam) estaba cerrado; relanzado limpio.
- **Smoke del usuario OK**: "funciona todo perfectamente". Parte de volumen del punto 5 CERRADA.
- **Known-minor anotado** (sin arreglar): una cue cuyo envelope abre por debajo de 1.0 suena a master
  pleno un tick del engine antes de caer (`start()` escribe el master crudo; el envelope se compone en
  el 1er `update()`). El usuario no reportó clic. Follow-up posible: componer la escritura inicial.
- **Tras el smoke, el usuario reportó** que con keyframes + fade in/out, el fade-in multiplica bien con
  el envelope pero el fade-out no aparece al final. Debugging sistemático → **NO es el envelope**: causa
  raíz verificada = el `fade_out` solo se aplica al parar (`stop()`/panic), nunca en el final natural
  (`handle_finished` no lo toca); el `fade_in` sí en `start()`. Pre-existente, el envelope lo hizo
  visible. Verificado offline que al parar el fade-out sí multiplica con el envelope (test faithful
  1.0→0.5→0.0). Decisión del usuario: auto-aplicar el fade-out antes del final (nuevo slice, ver TODO
  "Auto fade-out antes del final natural"). Se hará en sesión nueva.

### 2026-07-25 — Sesión 65: corner-pin / keystone (punto 4 del plan) — HECHO, smoke OK

Punto 4 del plan ejecutado entero con `superpowers` (brainstorming → spec con 2 gap-checks → plan
con 2 gap-checks → ejecución inline 11 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-24-spectra-corner-pin*`. Commits `4afe4fb`…(deploy s65).

- **Diseño (decisiones del usuario)**: warp proyectivo de 4 esquinas por cue de vídeo/imagen (1 cue =
  1 warp). Flujo de ajuste en vivo arrastrando + botón "Preview on output"; shader propio dentro del
  plugin (nada de StreamFX/shaderfilter externo).
- **Modelo**: `CornerPin` (4 esquinas normalizadas 0..1, orden tl,tr,br,bl) dentro de `GeometryParams`;
  persiste en `cue.params.corners` (`[[x,y]×4]`), ausente = identidad, sin migración. El warp pasa
  SIEMPRE por el seam `set_corner_pin`, no por `set_geometry`.
- **Homografía**: función pura host (`corner_pin.cpp`, Heckbert cuadrado→quad + inversa) → matriz de
  muestreo 3x3 que consume el shader. Clamp de esquinas a [0,1] en v1 (keystone hacia dentro).
- **Frontera core/host**: virtual `CueInstance::set_corner_pin(array<double,8>)` (tipos de core),
  impl vídeo/imagen traduce a `CornerPin` y llama al backend. `Engine::set_corner_pin(cue_id, corners)`
  aplica al preview y a `live_of(cue_id)`.
- **Preview aislado**: slot `preview_` del engine FUERA de `live_` (no snapshot, no Active Cues, no
  choke/auto-follow), instancia congelada en in-point (start+pause), audio silenciado por el pause.
  Teardown en toggle off / cambio de selección / carga de show. Gated a tipos visuales en el bridge.
- **Shader real**: filtro `spectra_cornerpin` (`obs_source_info` de vídeo) + `.effect` HLSL
  (`data/shaders/corner_pin.effect`, muestreo perspectiva-correcto, transparente fuera de [0,1]); los
  9 valores de la matriz viajan por settings `m0..m8`, `video_render` los pasa como `cp_row0/1/2`.
  Corre en el hilo del engine como `set_geometry`.
- **UI**: pestaña Warp del panel inferior (`resolveBottomTab` + `canWarp`), módulo puro
  `corner_pin_editor.mjs` (hit-test/drag/clamp) + `warp.js` (canvas con quad y diagonales, 4 handles,
  Reset, toggle Preview; live `set_corner_pin_live` throttled por rAF, commit `edit_cue` al soltar).
- **Comandos bridge**: `preview_corner_pin{cue_id,on}` (gated visual) y
  `set_corner_pin_live{cue_id,corners}` (clave `cue_id`, no `cue`; corren en el hilo del engine).
- **Verificación**: core 221 casos / host 216 casos, todos PASS (los nuevos rojos antes del fix).
  Sonda CDP offline `tools/debug/probe_corner_pin.py` PASS (pestaña Warp, 4 handles, arrastrar →
  `set_corner_pin_live`, soltar → `edit_cue` con `corners`, toggle → `preview_corner_pin`, sin errores).
  Plugin `spectra-obs.dll` recompilado limpio (verificado símbolos `spectra_cornerpin`/`shaders/corner_pin.effect`).
- **Deploy**: dll (backup con fecha 20260725) + `data/shaders/corner_pin.effect` + UI
  (`warp.js`, `corner_pin_editor.mjs`, `layout.mjs`, `app.js`, `strings.json`). OBS (Steam) relanzado.
- **Smoke del usuario OK**: "el warp funciona perfectamente" (deformación en vivo en el program,
  preview, persistencia). Punto 4 CERRADO.
- **Bug de posición preexistente (resuelto en el mismo smoke, commit posterior)**: al probar, el
  usuario notó que una cue de vídeo con posición 0,0 aparecía en la esquina superior izquierda, no
  centrada. Causa raíz (systematic-debugging): `set_geometry` (`real_obs_backend.cpp`) pasaba x/y como
  coordenadas absolutas de escena con origen arriba-izquierda y alignment center, así que (0,0) ponía
  el CENTRO del vídeo en la esquina del canvas. Contradecía el diseño (`2026-07-05...:71` default
  "posición centrada") y el propio comentario de `GeometryParams` ("x/y offset from the anchor"). Fix
  (confirmado con el usuario, cambia dónde caen las cues con x/y no-cero previas): función pura nueva
  `resolve_position(anchor, x, y, canvas_w, canvas_h)` (host, 3 tests) que mapea el anchor a su punto
  de referencia en el canvas (center→centro, top_left→(0,0), bottom_right→(w,h)…) y suma el offset;
  `set_geometry` la usa. Ahora anchor center + (0,0) = centrado; x/y son offset desde el anchor. Host
  219 casos PASS. dll redesplegado (backup 20260725), OBS relanzado. **Smoke del usuario OK** ("va
  perfecto").
- **Mejora del preview: transporte + scrub (petición del usuario, brainstorming corto)**. El usuario
  pidió play/pause y un indicador pinchable de posición para ajustar sobre el vídeo en marcha (loop
  descartado por él para simplificar). Backend: `Engine::preview_play/pause/seek/preview_state`
  (delegan en la instancia `preview_`, sin ticking; loop no), comandos bridge
  `preview_play/pause/seek` + `preview_state` (devuelve `data`; sin ruta GET nueva). UI: fila de
  transporte en `warp.js` (▶/⏸ + barra de scrub con cabeza amarilla), el panel **sondea**
  `preview_state` cada 120 ms mientras el preview está on (`setWarpPreview` gestiona el intervalo;
  se autolimpia cuando el server reporta `active:false`). Core 11 casos corner_pin + host dispatch
  PASS; sonda extendida con round-trip del poll (fila aparece, ▶→⏸, scrub 50%). **Smoke OK**.
- **Fixes de UI del panel Warp (reportados en el smoke, systematic-debugging)**:
  1. El panel no tenía CSS → recuadro no encajaba y empujaba los controles fuera. Añadido CSS flex
     (`.warp` columna, `.warp-lane` crece, transporte fijo abajo).
  2. Recuadro pequeño + handles desalineados: el `<canvas>` es elemento reemplazado; con
     `position:absolute` y tamaño auto mantenía su 300×150 intrínseco. Fix: `width/height:100%`
     explícitos (verificado midiendo canvas vs lane en la sonda: `canvas_fills_lane`).
  3. Proporción: el recuadro se estiraba. Fix: `.warp-stage` centra un `.warp-lane` con
     `aspect-ratio:16/9` + `height:100%` (deriva el ancho; el panel siempre es ancho-corto).
     Letterbox/pillarbox que mantiene 16:9 (canvas OBS por defecto; si el canvas fuera otra
     proporción no coincidiría — pendiente si surge). Sonda: `lane_is_16_9`.
  4. Al pinchar una esquina el preview se destruía: `onCorner` posteaba `select` y `Engine::select`
     hacía `preview_stop()` incondicional. Fix: `select` solo tira el preview si cambias a **otra**
     cue; el arrastre ya no postea `select`. Core: tests "otra cue lo tira" / "misma cue lo mantiene".
  **Smoke del usuario OK final** ("todo perfecto"). Todos los fixes desplegados, OBS relanzado.

### 2026-07-24 — Sesión 64: 3 fixes de loop en vivo (cierre del bug abierto de s63)

Retomada la s63 desde su bug abierto. El usuario reportó tres síntomas en OBS real; los tres
resueltos con `superpowers:systematic-debugging`. Dos causas raíz distintas. Commits `17b7a48`
(contador) y `97b01ff` (playhead + doble conteo).

- **Síntoma A — contador de Active Cues invisible en vivo** (el bug abierto de s63). Causa
  confirmada en código: `loops_done/loops_total` solo viajaban en el snapshot completo
  (`applySnapshot`); las entradas `live` que nacen de los eventos SSE (`cue_started`/`cue_progress`)
  durante la reproducción no los llevaban → etiqueta vacía. La sonda offline pasaba porque
  `_set_live` inyecta por el camino del snapshot (patrón "offline pasa, real falla"). **Fix**
  (`17b7a48`): `Event` gana `loops_done/loops_total`, rellenados desde la instancia media en el
  callback `on_progress`; bridge los serializa en el frame SSE; `store.js` los aplica en
  `cue_progress`. Comando `_sse_live` nuevo en dev_server (crea la entrada solo por eventos, sin
  refetch) + escenario de regresión en `probe_active_loops`.
- **Síntoma B — playhead de la onda no recorre el loop; con fade "se para y no hace el loop"**
  (mismos síntomas 1 y 3 del usuario = una causa). El playhead estaba atado a `live.position`, que
  es monótona (acumula las vueltas cerradas para que la barra no retroceda). Al llegar a la duración
  se satura y el playhead se queda clavado al final —encima del fade— sin volver. **Fix** (`97b01ff`):
  `cue_progress` lleva ahora un `media_pos` aparte (posición real relativa al in-point, que sí salta
  atrás); `CueInstance::media_position()` nuevo (default nullopt → fallback a la monótona), audio/vídeo
  lo devuelven, `store.js` guarda `mediaPos`, la onda lo usa para el playhead.
- **Síntoma C — puso loop_count=3, hizo 2 y saltó**. OBS aplica los seeks en el hilo de media, así
  que tras el salto atrás `media_time` sigue devolviendo una posición pasada `loop_end` durante varios
  ticks; esos sondeos rancios contaban vueltas de más → auto-devamp prematuro (y con `loop_end == out`
  disparaban el fin por out-point antes de tiempo). **Fix** (`97b01ff`): detector de cruce armado
  (`region_armed_`), que solo cuenta un cruce estando armado y se re-arma con un sondeo desde dentro
  de la región (`rearm_if_landed`). `FakeObsBackend` gana `seek_latency` para reproducir el seek
  asíncrono; 2 tests de regresión (doble conteo y caso `loop_end == out`).
- **Verificación offline**: core 215 casos / host 205 casos, todos PASS (los tests nuevos rojos antes
  del fix). Sondas `probe_active_loops` (con escenario SSE), `probe_active_cues`, `probe_loop_count` PASS.
- **Deploy**: dll RelWithDebInfo recompilado (17:29, verificado fresco y con símbolos `media_pos`/
  `loops_total` en binario; backup con fecha 20260724) + `store.js`/`waveform.js`. OBS relanzado
  **pero quedó en el diálogo "Se ha detectado un error"** por un cierre con `Stop-Process -Force`
  (lección: cerrar OBS con gracia, no matar el proceso). El usuario debe elegir **Ejecutar
  normalmente** (no Modo Seguro, que desactiva el plugin) antes del smoke.
- **Smoke del usuario OK** (tras Ejecutar normalmente): "va perfectamente... hace las vueltas, lo
  marca con el playhead y además hace el devamp". Punto 3 del plan CERRADO.

### 2026-07-24 — Sesión 63: cuenta finita de loop (punto 3 reducido) — BUG ABIERTO en real

Punto 3 del plan ("slices de audio") **reducido por decisión del usuario** a lo único con valor para
directo: repetir la región de loop N veces y salir sola (auto-devamp), más un contador de vueltas en
Active Cues. Brainstorming → spec (2 gap-checks) → plan (2 gap-checks) → ejecución inline (7 tasks).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-23-spectra-loop-count*`. **Aparcados** N tramos,
skip (0) y múltiples regiones.

- **Diseño**: campo `loop_count` por cue (0/ausente = infinito; N≥1 = N vueltas y auto-devamp).
  Opción A elegida: duración finita para barra real + auto-follow. Contador Active Cues formato "2/3"
  (vuelta actual/total; ∞ = infinito; 1 = nada).
- **Ejecutado (commits `f34fc06`…`8931021`)**: `loop_count` en AudioParams+MediaSettings, conteo y
  auto-devamp por posición (`MediaPlayback`), conteo en camino EOF, helper `finite_loop_duration`,
  progreso monótono (`region_consumed`), campo "Loop count" en el inspector (`show_when loop:true`).
- **FIX de alcance (commit `5ae845b`)**: el primer smoke falló (loop infinito con y sin región). Causa:
  el conteo exigía handles de región explícitos en params. Ampliado: clip entero sin región + loop_count
  se pliega a `play_count=N` en `audio_params` (reusa la maquinaria de play_count); región explícita o
  derivada del out mantiene play_count 0. `finite_loop_` ya no exige handles.
- **Contador Active Cues (commit `8931021`)**: `loops_done`/`loops_total` de `CueInstance`→`LiveInfo`→
  snapshot→store→`sidebar.js` (`loopsLabel`). Getters en `MediaPlayback`.
- **Verificación offline**: core 213, host 202 (todos los nuevos + regresiones), sondas
  `probe_loop_count` y `probe_active_loops` PASS.
- **BUG ABIERTO (sin resolver al cierre)**: en OBS real el contador de Active Cues **no se ve** y la
  finitud del loop no se pudo verificar en vivo.
  - **Causa confirmada del 1er fallo**: el dll desplegado a media sesión era VIEJO — el deploy
    (15:22:59) corrió antes de que terminara el build del plugin (15:23:41) y copió el binario de
    anoche (sin `loops_total`, sin remap). Redesplegado el dll correcto (verificado en binario:
    contiene `loops_total`, +8KB). Tras redeploy el usuario seguía sin ver el contador.
  - **Diagnóstico live-CEF (read-only, :9222)**: el campo del inspector SÍ commitea `loop_count` y el
    bridge SÍ lo persiste (verificado con `edit_cue` directo, status 200); el descriptor del dll trae
    `loop_count`. El `live` del snapshot con el dll viejo NO traía `loops_done/loops_total`.
  - **Hipótesis principal para la próxima**: los campos `loops_*` viajan solo en el snapshot completo
    (`bridge_snapshot.cpp`), no en los eventos SSE incrementales (`cue_started`/`cue_progress`) que
    crean/actualizan las entradas `live` del store durante la reproducción → el contador queda vacío
    hasta un snapshot completo. Revisar `store.js` (handlers de eventos live) y si el engine emite
    snapshot en transiciones de vuelta. Verificar también en vivo la finitud del loop (no se pudo:
    OBS entró en diálogo de crash/safe-mode por cierres forzados repetidos, bloqueando el CDP).
  - Scripts de diagnóstico en scratchpad (`diag_loops.py`, `diag_field2.py`, `diag_bridge.py`,
    `diag_run.py`), no commiteados.
- **Estado del deploy**: dll correcto en `%ProgramData%\...\spectra-obs\bin\64bit\` (backups de la
  sesión con fecha 20260724). UI (`sidebar.js`/`store.js`/`styles.css`) desplegada. La cue 1 del show
  real quedó con `loop_count=2` de las pruebas.

### 2026-07-23 — Sesión 62 (cont.2): choke groups (punto 2 del plan)

Punto 2 del plan ejecutado. Brainstorming → spec (2 rondas de gap-check) → plan (2 rondas de
gap-check) → ejecución inline (5 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-23-spectra-choke-groups*`. Commits `b0b8156`…`f806c04`.

- **Modelo (decisión del usuario)**: campo `int choke_group{0}` por cue, estilo mute-group de sampler.
  Descartados en brainstorming group mode nuevo (sobrecarga un eje que va de secuenciar hijas, y no
  cubre cues detached de botón) y flag de button set (atado a esa superficie); el número por cue
  subsume ambos. Fade o corte: **lo elige el usuario con el `fade_out` que cada cue ya tiene**, sin
  campo nuevo (verificado que `Engine::stop` ya lo honra).
- **Engine**: `Engine::choke(const Cue&)` en `trigger_cue` (paso común de GO/directo/auto-follow),
  antes de `start_instance`. Escanea `live_`, recoge ids distintos de otras cues con el mismo
  `choke_group` (cualquier estado no `done`), y `stop()` cada uno. No se dispara en secuenciación
  interna de grupos ni en seek (esos llaman a `start_instance` directamente). Nunca se choka a sí
  misma (el retrigger ya lo gestiona).
- **Serialización**: un solo cambio en `cue_to_json`/`cue_from_json` cubre archivo + snapshot del UI
  (`show_to_json`) + commit del inspector (`edit_cue` usa `cue_from_json`). Sin tocar bridge.
- **UI**: campo numérico "Choke group" en `BasicsTab` para todos los tipos (junto a Armed), clamp a
  entero ≥ 0.
- **Casos límite documentados**: víctima que es grupo = corte seco del subárbol (comportamiento
  existente de `stop_now`, sin fade); chokar una hija secuenciada por un grupo vivo notifica al padre
  como hija terminada (aceptado; el uso de pads crea instancias independientes con `parent_serial=0`).
- **Gap-checks**: 2 rondas en spec (recogida de víctimas, asimetría de grupo, hija secuenciada,
  serialización única, validación del campo) y 2 en plan (bug real: el test de grupo referenciaba
  hijas por número cuando `live_count` toma el id → habría sido test falso; ids concretos del fixture
  en el probe; `<algorithm>` ya incluido; añadidos tests de pre-wait y de secuenciación interna que
  faltaban). En ejecución: el probe localiza el campo por texto de la label (el `id` de `Field` es la
  `key` de Preact, no un atributo HTML).
- **Verificación**: core 213 casos / 781 assertions PASS (+22 vs s62 cont.), 7 tests de choke, sonda
  `probe_choke_group` PASS (campo en hoja y grupo, `edit_cue` con `choke_group`). Plugin recompilado
  limpio.
- **Deploy**: dll (backup `spectra-obs.dll.20260723-212344.bak`) + `inspector.js` + `strings.json`,
  OBS (Steam) relanzado. **Smoke del usuario: "funciona todo perfectamente"**.

### 2026-07-23 — Sesión 62 (cont.): OBS cue ejecutada (punto 1 del plan)

Punto 1 del plan (originalmente Camera/Text/Mic) **replanteado y ejecutado como una sola cue-type
`obs`** que controla objetos de OBS, tras un brainstorming que descartó recrear sources. Brainstorming
→ spec (2 rondas de gap-check) → plan (2 rondas de gap-check) → ejecución inline (10 tasks TDD).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-23-spectra-obs-cue*`.

- **Replanteo (decisión del usuario)**: Camera/Text descartados (OBS los hace nativos y mejor;
  recrear el source = duplicar OBS = slop); Mic aparcado (su único valor era enrutar entrada viva a
  los buses de spectra). Línea: **OBS posee la composición; spectra la secuencia y dispara.** Como
  plugin nativo, llama a la frontend API de libobs directamente (sin obs-websocket).
- **Diseño**: cue-type `obs`, instantánea, con `CueInstance` real (NO interceptada por el engine como
  la control cue). Acciones v1: set escena, mostrar/ocultar source, mute/unmute, activar/desactivar
  filtro, transición (modo estudio), grabación/streaming start-stop, disparar hotkey (escotilla).
  Verbos explícitos. Target compuesto en params (`action`+`scene`/`source`/`filter`/`hotkey`),
  `cue.target` sin usar. Validate estructural por acción; existencia del objeto = blanda (edición +
  disparo), no rompe la carga.
- **Infraestructura nueva**: seam `ObsBackend` gana `enumerate_environment()` + 8 setters; bridge
  sirve `GET /api/obs_environment` (patrón del snapshot; `BridgeServer` gana un `ObsBackend&`);
  inspector con kinds dinámicos+dependientes `obs_scene`/`obs_source`(dep. scene)/`obs_filter`(dep.
  source)/`obs_hotkey` poblados desde la query, con `dropdown.js` (no select nativo). Icono `obs` +
  variantes por acción en la paleta. Columna Target vía `obsTargetLabel`.
- **Hilos**: queries any-thread (ref-counted); setters marshallados al hilo de UI con
  `obs_queue_task(OBS_TASK_UI)` (primer uso en el código); la tarea captura strings resueltos, nunca
  la instancia (que ya se destruyó). Errores al log, no por `on_error`.
- **Backend real**: enumeración excluye los wrappers privados (libobs no los enumera) y los buses
  `spectra_bus` (públicos); scene item por primera coincidencia recursiva en grupos; grabación/
  streaming idempotentes; transición no-op sin modo estudio; hotkey por nombre de registro estable.
- **Gap-checks**: 2 rondas en spec (camino de ejecución vs control cue, campos dinámicos/dependientes,
  modelo de datos, hilos, vida de la tarea, hotkey id estable, exclusión de buses…) y 2 en plan
  (CMake con dos listas, BridgeServer sin `ObsBackend&`, estilo `node:test`, store inmutable) — todos
  corregidos antes de ejecutar. En ejecución: include de Catch2 (`catch_amalgamated.hpp`), y la sonda
  usa IIFE async para leer `/api/lastpost`.
- **Verificación**: core 759, host 772 (+ tests de obs), node 13, sonda `probe_obs_cue` PASS (paleta,
  sección, show_when, dependencia scene→source, post de edit_cue, label de Target);
  `probe_cue_add_palette` actualizada al 6º icono. Plugin recompilado limpio.
- **Deploy**: dll (backup `spectra-obs.dll.20260723-154318.bak`) + 7 archivos UI, OBS (Steam)
  relanzado. **Smoke del usuario: "funciona todo perfectamente"** (incluida la escotilla del hotkey).

### 2026-07-22 — Sesión 62: plan de trabajo del backlog (orden acordado)

Continuación de la 61. Sin código. El usuario decide ejecutar todo el backlog abierto menos la
familia action/integration restante (§E/F) y pide orden de arranque. Orden acordado por valor/coste
creciente (registrado en la sección "Plan de trabajo" arriba): (1) cue-types Camera/Text/Mic,
(2) choke groups, (3) slices de audio, (4) corner-pin, (5) keypoints de automatización + varispeed,
(6) ejes de extensibilidad, (7) MIDI/OSC. Fuera: multi-surface (parado), multi-device (descartado),
§E/F restante (el excluido). El usuario pidió barrer la investigación 3 por si había más cue-types
afines: dentro de la categoría source solo hay 3 (Camera/Text/Mic, confirmado en §F). Los dos únicos
huecos extra de la tabla §E eran de transporte/control (Reset, Load) — se evaluaron y **se
descartaron** (decisión del usuario): stop+retrigger ya reinicia el estado (Reset redundante), no hay
latencia de carga que justifique Load, y el standby visual de vídeo se resuelve encadenando mostrar
vídeo + pausar (no hace falta un cue-type nuevo). Razonamiento del arranque: los cue-types afines son
casi triviales sobre el motor de sources, alto valor, y dan material empírico para el análisis
posterior de ejes de extensibilidad. Próximo: brainstorming para acotar Camera/Text/Mic antes de
tocar código.
