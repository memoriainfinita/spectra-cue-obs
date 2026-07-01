---
created: 2026-07-01
status: completado
responde-a: plan-investigacion.md
---

# Investigación — hallazgos

## 1. Vías para crear el plugin

### (b) Nativo C++ + docks web (browser-panel API) — candidato confirmado

- En producción por plugins de terceros (verificado por búsqueda de código en GitHub): Aitum Stream Suite (activo jun 2026, GPL-2), StreamElements, PixelMatchSwitcher, 17Live
- Patrón de integración:
  - El plugin vendorea el header `browser-panel.hpp` de obs-browser
  - `obs_browser_init_panel()` carga el módulo obs-browser en runtime (`os_dlsym` sobre `obs_browser_create_qcef`) y devuelve una factory `QCef`
  - `QCef::create_widget(parent, url, cookie_manager)` → `QCefWidget`
  - Métodos de `QCefWidget`: `setURL`, `setStartupScript`, `executeJavaScript`, `reloadPage`, `closeBrowser`, `zoomPage`
- No se linka contra obs-browser; si el módulo falta, `obs_browser_init_panel()` devuelve nullptr → degradación controlada
- obs-browser viene incluido en OBS oficial en las 3 plataformas (excepto Linux Wayland)
- **Gap:** la panel API solo cubre C++ → JS (`executeJavaScript`, `setStartupScript`). No hay canal JS → C++ integrado. Opciones observadas en el ecosistema:
  - La página llama al vendor API vía obs-websocket (loopback)
  - Servidor WS/HTTP local embebido en el plugin (StreamElements construyó IPC propio: `PluginJsHandler`)
- Fuentes: https://github.com/obsproject/obs-browser/blob/master/panel/browser-panel.hpp, https://github.com/Aitum/obs-aitum-stream-suite

### (a) Nativo C++ con UI Qt — fallback

- Misma base (obs-plugintemplate, obs-frontend-api); la UI se construye en Qt Widgets
- obs-soundboard y Advanced Scene Switcher funcionan así
- Fallback si el canal JS → C++ de la vía (b) resulta frágil

### (c) Scripting Lua/Python — cerrado

- Pre-descartado (sesión 1): no puede crear docks reales, la UI flota fuera de OBS

## 2. Toolchain Windows

- obs-plugintemplate: Visual Studio 17 2022 + CMake presets (`cmake --preset windows-x64`)
- El Windows SDK debe coincidir con el `buildspec.json` de OBS — mismatch puede causar crashes
- Build de test → `build_x64\rundir\Debug` del checkout del plugin
- Debug (variante recomendada del wiki): en VS, Command → `obs64.exe` de un rundir de OBS, Working Directory → ese rundir, env vars `OBS_PLUGINS_PATH` y `OBS_PLUGINS_DATA_PATH` → rundir Debug del plugin; lanzar con "Local Windows Debugger"
- Reconfigurar CMake regenera la solución VS y puede pisar la config de debug — reconfigurar solo cuando haga falta
- CI GitHub Actions incluida en el template (artefactos descargables)
- Fuentes: https://github.com/obsproject/obs-plugintemplate/wiki/Getting-started, https://github.com/obsproject/obs-plugintemplate/wiki/How-To-Debug-Your-Plugin

## 3. UI / docks

- `obs_frontend_add_dock_by_id(id, title, widget)` — confirmado en uso por obs-soundboard (`"SoundboardDock"`), registrado en post-load
- Ids únicos; varios docks por plugin es viable (Aitum Stream Suite mantiene `src/docks/` con múltiples docks)

## 4. Motor de media (hallazgo central)

Mecanismo de obs-soundboard (leído en `src/Soundboard.cpp`):

- Crea un `ffmpeg_source` oculto: `obs_source_create("ffmpeg_source", ...)` + `obs_source_set_hidden(source, true)`
- Lo asigna a un canal de salida: `obs_set_output_source(63, source)` → **el audio suena sin estar en ninguna escena y aparece en el mixer**
- Reproducir = `obs_data_set_string(settings, "local_file", path)` + `obs_source_update()`; repetir = `obs_source_media_restart()`
- Hotkeys vía sistema de OBS (`obs_hotkey_load` + señal de pulsación)

Capacidad de la API para los requisitos de spectra:

| Requisito | Cobertura |
|-----------|-----------|
| Multi-voz | `MAX_CHANNELS = 64` (`libobs/obs-defs.h`); el frontend reserva los primeros (~0–6) → ~50+ canales libres. N voces = N sources en N canales. obs-soundboard usa 1 solo source (1 voz): hay que generalizar |
| Seek / progreso / duración | `obs_source_media_set_time / get_time / get_duration / get_state` |
| Play/pause/stop | `obs_source_media_restart / play_pause / stop` |
| Volumen | `obs_source_set_volume()` |
| Fades | No existe en la API — implementar en el plugin (rampa de volumen con timer) |
| Choke groups | No existe en la API — implementar en el plugin |
| Latencia de disparo | Sin datos — validar en prototipo |

- Fuentes: https://github.com/cg2121/obs-soundboard, https://docs.obsproject.com/reference-sources

## 5. Extensibilidad (plugins del plugin)

- Vendor API de obs-websocket: header único `obs-websocket-api.h`, funciona por proc handlers de libobs — sin linkear contra obs-websocket, degradación controlada si falta
- Funciones: `obs_websocket_register_vendor` (en `obs_module_post_load`), `obs_websocket_vendor_register_request`, `obs_websocket_vendor_emit_event`
- Ejemplo oficial: https://github.com/obsproject/obs-websocket/blob/master/lib/example/simplest-plugin.c
- Ventaja: compatibilidad inmediata con Stream Deck, Bitfocus Companion, Touch Portal
- Modelo alternativo interno: Advanced Scene Switcher expone API para añadir condiciones/acciones en runtime

## 6. Proyectos de referencia

| Proyecto | Estado | Qué aporta |
|----------|--------|-----------|
| obs-soundboard | v2.0.0 (jun 2025), GPL-2, 98 stars | Patrón audio sin escena + dock + hotkeys. El más cercano |
| Advanced Scene Switcher | Min OBS 31.1.1, compatible 32 | Plugin grande mantenido años; API de extensión runtime; backups automáticos de settings |
| Aitum Stream Suite | Activo (jun 2026), GPL-2 | Referencia viva de browser panels en plugin de terceros |
| Linux Show Player | Activo (may 2026), Python, GPL-3, 294 stars | Modelo de dominio de cues: media cues + action cues, fades, OSC |
| SQA | Archivado, sin actividad desde 2017 | Descartado como referencia |

## 7. Distribución

- Portal: obsproject.com/forum/resources — requiere 2FA en la cuenta, screenshots y documentación de uso
- **Política del foro: no se permiten recursos escritos total o mayormente por IA; el uso parcial de herramientas IA exige disclaimer en la descripción.** Afecta a publicar en el portal oficial; GitHub releases no tiene esa restricción
- ABI: OBS compara major.minor de `obs_module_ver()` contra `LIBOBS_API_VER`; plugins compilados contra libobs más nuevo se rechazan. El proyecto preserva compatibilidad deliberadamente entre releases; recompilar en cambios de major
- Formato Windows: zip manual o instalador .exe
- Fuente: https://obsproject.com/forum/threads/forum-resource-and-ip-policy.178569/

## 8. Decisión: vía recomendada

**Vía (b) híbrida: motor nativo C++ + UI en browser panel.**

Contra los criterios del plan:

- Esfuerzo hasta primer dock: obs-plugintemplate + `obs_browser_init_panel` + `obs_frontend_add_dock_by_id` — patrón documentado y en producción
- Capacidad de media: cubierta por sources en canales de salida (punto 4); fades y choke se implementan en el motor nativo
- Reutilización: la UI HTML ya dominada (jamming/panel de audio) corre dentro del dock CEF
- Mantenibilidad: APIs usadas (frontend-api, panel API, media API) estables y usadas por plugins mantenidos años
- Extensibilidad: vendor API de obs-websocket (punto 5)

Riesgo principal: el canal JS → C++ hay que construirlo (vendor API loopback o WS local embebido). Fallback definido: UI Qt nativa (vía a) reutilizando el mismo motor.
