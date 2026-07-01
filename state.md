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
