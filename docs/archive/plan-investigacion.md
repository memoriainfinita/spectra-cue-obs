---
created: 2026-07-01
status: ejecutado — hallazgos en investigacion-hallazgos.md
---

# Plan de investigación — métodos para crear el plugin

Objetivo: elegir el método de construcción del plugin (clon de QLab para OBS, open source, extensible) con datos verificados, no suposiciones.

## 1. Vías para crear el plugin

Comparar tres vías:

| Vía | Qué investigar |
|-----|----------------|
| (a) Nativo C++ con UI Qt | API libobs + obs-frontend-api; coste de aprender/mantener Qt |
| (b) Nativo C++ + docks web (browser-panel API) | `QCefWidget` de obs-browser para plugins de terceros; cómo se linka; estabilidad de esa API; comunicación JS ↔ C++ | 
| (c) Scripting Lua/Python | Pre-descartado: no puede crear docks reales (UI flota fuera de OBS). Documentar límites y cerrar |

- (b) es candidato fuerte: permitiría reutilizar la UI HTML ya dominada (jamming/panel de audio) dentro de un plugin real
- Preguntas: ¿(b) funciona sin que el usuario tenga obs-browser? (viene incluido en OBS oficial); ¿qué plugins de terceros lo usan en producción?

## 2. Toolchain Windows

- obs-plugintemplate como base: requiere Visual Studio 17 2022 + CMake
- Presets: `cmake --preset windows-x64`
- CI GitHub Actions incluida en el template (artefactos de build descargables)
- Preguntas: ciclo de desarrollo local (compilar → instalar en OBS 32.x → probar → iterar); dónde se instala el .dll; debugging (attach a OBS)
- Fuentes: wiki del template, https://github.com/obsproject/obs-plugintemplate

## 3. UI dentro de OBS

- `obs_frontend_add_dock_by_id(id, title, QWidget*)` — OBS 30+, toggle en menú Docks
- Evento de cierre de dock: QEvent `User + Close` (liberar recursos); QShowEvent al mostrar
- Comparar: dock Qt nativo vs dock QCefWidget (vía 1b)
- Preguntas: varios docks desde un plugin; ventanas independientes; persistencia de layout

## 4. Motor de media

Tres enfoques a comparar para reproducir audio/vídeo/imagen como cues:

1. Sources propias: `obs_register_source()` en `obs_module_load()`; header `libobs/obs-source.h`
2. Controlar media sources FFmpeg existentes (lo que hace OBS al reproducir); control con `obs_source_set_volume()` etc.
3. Motor de audio propio embebido en el plugin (independiente del pipeline de OBS)

- Requisitos a cubrir (del panel de audio actual): multi-voz simultánea, fades, choke groups, seek fiable, progreso/duración
- Preguntas: latencia de disparo; ¿el audio de un source suena aunque su escena no esté en programa?; routing al mixer de OBS
- Fuentes: https://docs.obsproject.com/plugins, https://docs.obsproject.com/reference-sources, código de obs-soundboard

## 5. Extensibilidad (plugins del plugin)

- Vendor API de obs-websocket: `RegisterVendor` / `CallVendorRequest` / eventos vendor — requests y eventos propios expuestos por terceros
- Ventaja: compatibilidad gratis con Stream Deck, Bitfocus Companion, Touch Portal
- Preguntas: cómo registran vendor otros plugins (código de ejemplo); alternativas: scripting embebido propio, API C del plugin
- Fuentes: https://github.com/obsproject/obs-websocket/blob/master/docs/generated/protocol.md

## 6. Proyectos a estudiar

| Proyecto | Por qué | URL |
|----------|---------|-----|
| obs-soundboard (cg2121) | Prioritario: dock + playback audio + hotkeys, el caso más cercano | https://github.com/cg2121/obs-soundboard |
| Advanced Scene Switcher | Motor de macros, docks registrables, plugin grande mantenido años | https://obsproject.com/forum/resources/advanced-scene-switcher.395/ |
| obs-browser | Browser panels API (vía 1b) | https://github.com/obsproject/obs-browser |
| Linux Show Player | Clon de QLab open source: modelo de dominio de cues | — |
| SQA | Clon de QLab en Rust: modelo de dominio | https://github.com/eeeeeta/sqa |

- Qué extraer: estructura de proyecto, cómo registran docks, cómo manejan audio, licencias (GPL en OBS ecosystem), cómo sobreviven a updates de OBS

## 7. Distribución

- Portal de plugins de OBS (forums/resources): proceso de publicación
- Instalador Windows vs zip manual
- Compatibilidad entre versiones de OBS: cuándo hay que recompilar, ABI

## 8. Criterios de decisión

La investigación debe responder, por vía:

- Esfuerzo hasta primer dock funcional (hello world)
- Capacidad de media: ¿cubre multi-voz + fades + choke + seek?
- Reutilización de lo ya construido (UI HTML, patrones validados)
- Mantenibilidad frente a updates de OBS
- Extensibilidad para terceros

## Método

- Búsqueda web profunda + docs.obsproject.com + lectura de código en GitHub
- Síntesis por punto en documento de hallazgos (`docs/archive/investigacion-hallazgos.md`)
- Cierre: recomendación de vía razonada contra los criterios del punto 8
