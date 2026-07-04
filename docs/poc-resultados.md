---
created: 2026-07-02
status: completado
codigo: ../poc/
---

# PoC — resultados

Objetivo: validar los supuestos técnicos de la vía híbrida (motor nativo C++ + UI en browser panel) antes del diseño. Criterio de éxito: dock con HTML cuyo botón dispara un sonido.

## Entorno

- OBS Studio 32.1.1 (Steam: `C:\Program Files (x86)\Steam\steamapps\common\OBS Studio`)
- Toolchain instalado en esta PoC: VS 2022 Build Tools 17.14 + Windows SDK 10.0.22621 + CMake 4.3.3 (winget)
- Base: obs-plugintemplate (master, jul 2026), renombrado `spectra-poc`, `ENABLE_FRONTEND_API` + `ENABLE_QT` + Qt6 Network

## Resultados

| Supuesto | Resultado |
|----------|-----------|
| Toolchain Windows | Compila a la primera; plugin carga en OBS 32.1.1 |
| Browser panel desde plugin de terceros | Dock CEF funcionando; `obs_browser_init_panel()` devuelve QCef, panel API v3 |
| `window.obsstudio` en panels | Presente, v2.26.8 |
| Audio sin escena | `ffmpeg_source` oculto en canal 62: suena sin fuentes en escena, visible en el mixer, retrigger fiable en ráfaga (<300 ms entre disparos) |
| Imagen sobre programa | `image_source` en canal 61: aparece/desaparece sobre la salida de programa sin tocar escenas |
| Canal JS→C++ | Servidor HTTP local (QTcpServer, 127.0.0.1:42839) + `fetch()` desde el panel: round-trip 6.4 ms |

### Segunda ronda (2026-07-02)

| Supuesto | Resultado |
|----------|-----------|
| Multi-voz simultánea | 3 `ffmpeg_source` en canales 58-60 disparados a la vez: acorde completo audible, retrigger en ráfaga fiable |
| Fade por rampa de volumen | QTimer 20 ms + `obs_source_set_volume`, rampa de 2 s: progresivo, sin saltos audibles |
| Acceso a archivos locales | `QFileDialog::getOpenFileName` nativo abierto desde el bridge (endpoint `/video`): devuelve ruta real al plugin; patrón validado para cargar media desde la UI web |
| Vídeo con movimiento | mp4 del usuario en loop sobre el programa (canal 56): fluido, con su audio, toggle on/off inmediato |

### Tercera ronda (2026-07-04)

Validación de los dos supuestos técnicos marcados en `diseno.md`:

| Supuesto | Resultado |
|----------|-----------|
| Geometría de vídeo vía escena privada | `obs_scene_create_private` + `obs_scene_add` + transform de scene item (pos, escala 0.5, rot 15°) + filtro `color_filter_v2` (opacity 0.6), escena en canal 55: vídeo sobre programa transformado y semitransparente, toggle fiable |
| Ruteo de audio a tracks + monitoring | `obs_source_set_audio_mixers` (máscara de tracks) + `obs_source_set_monitoring_type` sobre source en canal 54: los tres estados (tracks sin monitor / monitor sin tracks / todo) observables en mixer y Advanced Audio Properties |

Bug encontrado y resuelto: el filtro de color creado con id `color_filter` (v1) interpreta
`opacity` como entero 0–100 — un double 0.6 se trunca a 0 y el vídeo queda invisible
(pero audible). OBS 32 registra la versión actual como `color_filter_v2`, con opacity
float 0.0–1.0. Diagnóstico por log: la escena se creaba y asignaba sin errores.

## Mecanismos verificados en código propio

- Dock: `obs_frontend_add_dock_by_id("spectra_poc_dock", ...)` en `obs_module_post_load`
- CEF: header `browser-panel.hpp` vendoreado; `cef->init_browser()` + `wait_for_browser_init()` antes de `create_widget()`; URL `file:///` vía `QUrl::fromLocalFile`
- Audio: `obs_source_create("ffmpeg_source")` + `obs_source_set_hidden` + `obs_set_output_source(62, ...)`; retrigger con `obs_source_media_restart`
- Imagen: ídem con `image_source` en canal 61; toggle asignando/quitando el source del canal
- JS→C++: HTTP con header `Access-Control-Allow-Origin: *` (necesario: la página es origen `file://`)

## Notas de iteración

- Plugin instalado en `%ProgramData%\obs-studio\plugins\spectra-poc\` (bin\64bit + data) — OBS de Steam lo carga sin tocar su carpeta
- El dll queda bloqueado mientras OBS corre: cerrar OBS antes de recopiar
- Matar el proceso obs64 provoca el diálogo "unclean shutdown" al arrancar (elegir "Iniciar normalmente"; Safe Mode desactiva plugins de terceros): cerrar OBS por vía normal
- Aviso benigno en log: "Failed to load 'en-US' text" (locale vacío)

## Pendiente (no probado)

- Drag & drop de archivos del explorador al panel CEF (mitigado: el diálogo nativo cubre la carga de archivos)
