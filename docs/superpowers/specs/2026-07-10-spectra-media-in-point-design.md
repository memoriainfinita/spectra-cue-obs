---
created: 2026-07-10
status: approved
slice: 3c-3b (media in-point)
---

# Spectra — Media in-point (spec)

## Alcance

- Punto de entrada (in-point) por cue de media: el audio/vídeo empieza desde un punto interior del archivo, no siempre desde el principio.
- Lo conduce el **handle izquierdo** del bloque en el editor timeline (`host/data/ui/timeline.js`), que hoy recorta la ventana pero no el contenido.
- Aplica a audio y vídeo (misma maquinaria `MediaPlayback`/`MediaSettings`). Imagen no tiene media: sin in-point.
- No incluido: conciencia de `rate` (v1 asume velocidad 1), campo de in-point en el inspector, editor de onda (TODO propio, estilo Reaper).

## Estado previo (verificado en código)

- No existe in-point. Params de audio: `file/bus/volume/loop/rate` (`audio_cue.cpp:87-91`). Modelo `Cue`: `pre_wait` (retardo en la línea de tiempo), `duration_override` (recorta el final), `post_wait` (`cue.h:69-71`). Ninguno arranca el archivo desde un punto interior.
- `pre_wait` = silencio antes de disparar; `duration_override` = cuánto suena (out-point). El in-point es lo que falta.

## 1. Modelo y params

- Param nuevo `media_in_ms` (int, default 0), en `cue.params`. Serializa solo (params es blob JSON en `show_io`, `show_io.cpp:182,206`), sin migración ni cambio de `show_io`.
- `AudioParams` gana `Ms media_in{0}` (`audio_params.h:18-26`); `audio_params_from_cue` lo lee con `p.media_in = Ms{j.value("media_in_ms", 0)}` (`audio_params.cpp:9-31`). Vídeo reusa `audio_params_from_cue` (`video_cue.cpp:152`).
- `MediaSettings` gana `Ms start_ms{0}` (`obs_backend.h:23-29`); los `start()` que arman `MediaSettings` lo fijan con `s.start_ms = params_.media_in`: `AudioCueInstance::start` (`audio_cue.cpp:24-29`) y `VideoCueInstance::start` (`video_cue.cpp:26-31`).
- No entra en el descriptor ni en `default_params`: no se edita por inspector, solo por el handle del timeline. Ausente = 0.

## 2. Duración

- Longitud útil del archivo = `(probe - media_in) / rate`. `effective_media_duration` gana un parámetro `media_in`; si `probe - media_in <= 0` (in-point en/pasado el final) devuelve `nullopt`, igual que para loop (in-point sin ventana útil → duración indefinida, no cero). En caso normal devuelve `(probe - media_in) / rate` (`media_playback.cpp:8-11`). La UI impide llegar al caso degenerado (`maxOff = end - 100`), así que el `nullopt` es defensivo.
- `effective_media_duration` tiene **4 callsites**, todos pasan `media_in`: `duration_of` (`audio_cue.cpp:107-109`, `video_cue.cpp:147`) y `create_instance` (`audio_cue.cpp:115`, `video_cue.cpp:154`). Este último fija el `duration_` de la instancia viva que alimenta el `on_progress` (barra de progreso, `audio_cue.cpp:62-66`); sin actualizarlo el % ignoraría el in-point.
- Efecto en cascada, sin más cambios: `cue_duration` (override, si no `duration_of`) y `cue_natural_duration` (override borrado → `duration_of`) ya reflejan `(probe - media_in)/rate`; el tope del handle derecho (out-point) y `natural_durations` del snapshot (`bridge_snapshot.cpp:34` `collect_naturals`) se ajustan solos.
- v1 sin conciencia de `rate` en el arrastre: la duración sigue dividiendo por `rate` como hoy; el in-point se resta antes en ms de archivo. Con `rate != 1` el mapeo del arrastre es aproximado (documentado).

## 3. Backend seek (gated por PoC)

- Seek con `obs_source_media_set_time(src, start_ms)` (contraparte de `obs_source_media_get_time`, ya usado en `real_obs_backend.cpp:141`).
- **No en `create_media_source`** (`real_obs_backend.cpp:46-77`): ahí la `ffmpeg_source` es privada y **sin activar**, y no abre el archivo hasta activarse (documentado en `probe_duration`, `real_obs_backend.cpp:145-146`), así que `set_time` sería no-op; además con `restart_on_activate=true` (default) el propio activarse hace seek a 0. `ffmpeg_source` tampoco tiene start-offset por settings.
- La activación real ocurre después: audio al entrar en el bus (`MediaPlayback::attach_to_bus`, `media_playback.cpp:30-36`), vídeo al apuntarse su canal de salida. El seek se aplica **en ese seam post-activación**; `RealObsBackend` guarda `start_ms` asociado al handle y lo aplica al activar.
- **PoC previo al plan** (curl contra OBS vivo, patrón sesiones 3/13) que valida ese seam post-activación: audio que empieza limpio desde el in-point sin oírse un instante desde 0 (candidatos: `set_time` tras activar; `restart_on_activate=false` + `set_time`; seek en el signal de primer frame). El plan se escribe con el mecanismo confirmado.
- `FakeObsBackend`: ya guarda el `MediaSettings` completo por fuente (`fake_obs_backend.h:16`), así que `start_ms` queda grabado para los tests de host sin coste extra.

## 4. UI — handle izquierdo (modelo "pinchado")

- Reescribe `onLeftDown` en `timeline.js`: arrastrar el borde izquierdo mantiene fijo el borde derecho y pincha el contenido a la línea de tiempo. Con `Δ` = desplazamiento del borde (ms de timeline, v1 rate=1):
  - `newPreWait = preWait + Δ`
  - `newDuration = duration − Δ`
  - `newMediaIn = media_in + Δ`
- Límite: `newLeft ≥ max(0, preWait − media_in)` (el in-point no baja de 0) y `≤ end − 100ms` (ancho mínimo). Arrastrar a la izquierda restaura el in-point hacia 0.
- Commit único al soltar: un `edit_cue` con `pre_wait_ms`, `duration_ms` y `params.media_in_ms` fundidos (`{ ...cue, pre_wait_ms, duration_ms, params: { ...cue.params, media_in_ms } }`). `edit_cue` reconstruye por `cue_from_json` (`bridge_commands.cpp:149`). Un gesto = un undo.
- El handle derecho no cambia (sigue escribiendo `duration_ms`); su tope natural ya incluye el in-point por la §2.

## 5. Loop e imágenes / limitaciones

- Imagen: sin media; el handle izquierdo sigue moviendo el offset (comportamiento actual), sin in-point.
- Loop + in-point: el in-point se honra al arrancar; en cada vuelta `ffmpeg_source` reinicia desde 0 del archivo, no desde el in-point (limitación aceptada en v1). Loop-desde-in-point queda como mejora futura (TODO), fuera de este slice.
- `rate != 1`: mapeo del arrastre aproximado en v1 (in-point en ms de archivo, arrastre en ms de timeline).

## 6. Testing

- Core (TDD): `duration_of`/`cue_natural_duration` con `media_in` (media, con y sin override; loop → nullopt).
- Host (TDD): `audio_params_from_cue` lee `media_in_ms`; `MediaSettings.start_ms` llega al backend (grabado en `FakeObsBackend`); `natural_durations` refleja `probe - media_in`. Actualizar los tests existentes de la firma vieja de 3 args (`host/tests/test_media_playback.cpp:11-14`) al añadir el parámetro `media_in`.
- UI: verificación offline por CDP contra `dev_server.py` — el left-drag emite un `edit_cue` con `pre_wait_ms`, `duration_ms` y `params.media_in_ms` coherentes; el clamp respeta `media_in ≥ 0`.
- PoC del seek (§3) + smoke en OBS: el audio empieza desde el in-point; acortar/restaurar por la izquierda; el out-point (handle derecho) topa en el final real.
