---
created: 2026-07-01
last_updated: 2026-07-05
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

## TODO

- [x] Plan de investigación: métodos para crear el plugin — `docs/plan-investigacion.md`
- [x] Ejecutar la investigación → hallazgos en `docs/investigacion-hallazgos.md`
- [x] Investigación 2 (QLab, vídeo, mercado) — hallazgos en `docs/investigacion-hallazgos-2.md`; C–F del plan quedan para la PoC y código de referencia
- [x] PoC: dock con HTML + botón que dispara un sonido — superada, resultados en `docs/poc-resultados.md`, código en `poc/`
- [x] Diseñar el plugin y sus capacidades (brainstorming) — `docs/diseno.md`
- [x] Plan de implementación a partir del diseño — plan 1 (spectra-core) en `docs/superpowers/plans/2026-07-04-spectra-core.md`
- [x] Ejecutar plan 1 inline con superpowers:executing-plans — completado, 18 commits, 386 asserts en verde
- [ ] Plan 2: host OBS + cue-types de media (tras completar plan 1)
- [ ] Plan 3: bridge + UI web
- [ ] Plan 4: control externo (triggers, cues de integración)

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
