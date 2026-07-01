---
created: 2026-07-01
last_updated: 2026-07-01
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
- [ ] Diseñar el plugin y sus capacidades (brainstorming)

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
