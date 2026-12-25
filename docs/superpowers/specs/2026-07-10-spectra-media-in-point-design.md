---
created: 2026-07-10
status: approved
slice: 3c-3b (media in-point)
---

# Spectra — Media in-point (spec)

## Alcance

- Punto de entrada (in-point) por cue de media: el audio/vídeo empieza desde un punto interior del archivo, no siempre desde el principio.
- Dos superficies de edición: el **handle izquierdo** del bloque en el editor timeline (`host/data/ui/timeline.js`), y **campos Media in / Media out en el inspector** (ampliación sesión 25, petición del usuario: elegir la porción del archivo es feature básica y prerequisito de los loops futuros).
- Aplica a audio y vídeo (misma maquinaria `MediaPlayback`/`MediaSettings`). Imagen no tiene media: sin in-point.
- No incluido: conciencia de `rate` (v1 asume velocidad 1), editor de onda (TODO propio, estilo Reaper).

## Estado previo (verificado en código)

- No existe in-point. Params de audio: `file/bus/volume/loop/rate` (`audio_cue.cpp:87-91`). Modelo `Cue`: `pre_wait` (retardo en la línea de tiempo), `duration_override` (recorta el final), `post_wait` (`cue.h:69-71`). Ninguno arranca el archivo desde un punto interior.
- `pre_wait` = silencio antes de disparar; `duration_override` = cuánto suena (out-point). El in-point es lo que falta.

## 1. Modelo y params

- Param nuevo `media_in_ms` (int, default 0), en `cue.params`. Serializa solo (params es blob JSON en `show_io`, `show_io.cpp:182,206`), sin migración ni cambio de `show_io`.
- `AudioParams` gana `Ms media_in{0}` (`audio_params.h:18-26`); `audio_params_from_cue` lo lee con `p.media_in = Ms{j.value("media_in_ms", 0)}` (`audio_params.cpp:9-31`). Vídeo reusa `audio_params_from_cue` (`video_cue.cpp:152`).
- `MediaSettings` gana `Ms start_ms{0}` (`obs_backend.h:23-29`); los `start()` que arman `MediaSettings` lo fijan con `s.start_ms = params_.media_in`: `AudioCueInstance::start` (`audio_cue.cpp:24-29`) y `VideoCueInstance::start` (`video_cue.cpp:26-31`).
- Entra en el descriptor de audio y vídeo como `{"media_in_ms", "Media in (ms)", "number", {{"min", 0}}}` → campo editable en el inspector (la UI es 100% dirigida por descriptor). No entra en `default_params`: ausente = 0.

## 2. Duración

- Longitud útil del archivo = `(probe - media_in) / rate`. `effective_media_duration` gana un parámetro `media_in`; si `probe - media_in <= 0` (in-point en/pasado el final) devuelve `nullopt`, igual que para loop (in-point sin ventana útil → duración indefinida, no cero). En caso normal devuelve `(probe - media_in) / rate` (`media_playback.cpp:8-11`). La UI impide llegar al caso degenerado (`maxOff = end - 100`), así que el `nullopt` es defensivo.
- `effective_media_duration` tiene **4 callsites**, todos pasan `media_in`: `duration_of` (`audio_cue.cpp:107-109`, `video_cue.cpp:147`) y `create_instance` (`audio_cue.cpp:115`, `video_cue.cpp:154`). Este último fija el `duration_` de la instancia viva que alimenta el `on_progress` (barra de progreso, `audio_cue.cpp:62-66`); sin actualizarlo el % ignoraría el in-point.
- Efecto en cascada, sin más cambios: `cue_duration` (override, si no `duration_of`) y `cue_natural_duration` (override borrado → `duration_of`) ya reflejan `(probe - media_in)/rate`; el tope del handle derecho (out-point) y `natural_durations` del snapshot (`bridge_snapshot.cpp:34` `collect_naturals`) se ajustan solos.
- v1 sin conciencia de `rate` en el arrastre: la duración sigue dividiendo por `rate` como hoy; el in-point se resta antes en ms de archivo. Con `rate != 1` el mapeo del arrastre es aproximado (documentado).

## 3. Backend seek (gated por PoC — rediseñado tras la sesión 24)

Hechos establecidos por el PoC de la sesión 24 (`docs/archive/poc-media-in-point.md`):
- `set_time` inmediato tras attach = no-op (la ffmpeg_source tarda ~70-250 ms en abrir el archivo).
- `media_started` con `restart_on_activate=yes` reapea el audio del bus (media_ended al hacer seek); con `restart_on_activate=false` el reap se arregla y la reproducción normal es correcta, pero **`media_started` no dispara nunca**.
- Reintento de `set_time` por tick sin cota = tormenta de media-ops, implicada en un BSOD de driver. **Prohibido.**

Mecanismo v3 (pausa-seek-resume, **verificado en OBS en sesión 25** — el v2 "seek armado con gate PLAYING" se probó y se descartó: dejaba ~100-200 ms sonando desde 0 y seguía reapeando mp3 con carátula embebida; detalle en `docs/archive/poc-media-in-point.md`):
- `create_media_source` fija `restart_on_activate=false`. Doble efecto verificado contra el código de OBS 31.1.1: (a) la activación ya no reinicia la media (el reinicio disparaba `media_ended` en miembros de bus → reap), y (b) `ffmpeg_source_update` arranca la reproducción **en la creación** (`(!restart_on_activate || active) && should_restart_media → ffmpeg_source_start`), así `mp_media` está activo y sus guards `m->active` aceptan pause/seek antes del attach.
- `MediaPlayback::apply_in_point()` (llamado donde iba el seek, tras el attach), síncrono en el `start()`: `pause_backing` → `seek_media(start_ms)` → `resume_backing`. Sin polling, sin deadline, sin estado pendiente; presupuesto de `set_time`: exactamente 1.
- Por qué en pausa: el hilo de media (`shared/media-playback/media.c`) procesa el seek en su propia rama y solo ejecuta el detector de EOF (`mp_media_eof`) en el bloque activo/no pausado; un seek con la media sonando flushea los decoders en vuelo y puede disparar ese detector (`stopping` → `media_ended` → reap a ~50 ms, reproducido). En pausa el seek se respeta y el refill ocurre antes del siguiente chequeo. Además nunca suena nada desde 0.
- Limitación de vídeo (medida): el seek cae al **keyframe anterior** (`AVSEEK_FLAG_BACKWARD` en `seek_to`); precisión = GOP del archivo. Audio aterriza casi exacto. Un vídeo con un solo keyframe no puede tener in-point (documentado en el PoC doc).
- `FakeObsBackend`: graba el orden `pause/seek/resume` en `media_ops` por fuente; los tests verifican coreografía completa con in-point, ninguna sin él, y que `update()` jamás re-seekea.

## 4. UI — handle izquierdo (modelo "pinchado")

- Reescribe `onLeftDown` en `timeline.js`: arrastrar el borde izquierdo mantiene fijo el borde derecho y pincha el contenido a la línea de tiempo. Con `Δ` = desplazamiento del borde (ms de timeline, v1 rate=1):
  - `newPreWait = preWait + Δ`
  - `newDuration = duration − Δ`
  - `newMediaIn = media_in + Δ`
- Límite: `newLeft ≥ max(0, preWait − media_in)` (el in-point no baja de 0) y `≤ end − 100ms` (ancho mínimo). Arrastrar a la izquierda restaura el in-point hacia 0.
- Commit único al soltar: un `edit_cue` con `pre_wait_ms`, `duration_ms` y `params.media_in_ms` fundidos (`{ ...cue, pre_wait_ms, duration_ms, params: { ...cue.params, media_in_ms } }`). `edit_cue` reconstruye por `cue_from_json` (`bridge_commands.cpp:149`). Un gesto = un undo.
- El handle derecho no cambia (sigue escribiendo `duration_ms`); su tope natural ya incluye el in-point por la §2.

## 4b. UI — inspector: Media in / Media out (ampliación sesión 25)

- **Media in (ms)**: campo directo del descriptor (§1), commit estándar a `params.media_in_ms`. Clamp `min 0` (el kind `number` ya clampea a `extra.min`/`max` desde sesión 17, `inspector.js`).
- **Media out (ms)**: campo **derivado**, no un param — en el modelo no hay dato nuevo (out y `duration_override` serían redundantes y podrían contradecirse; `duration_override` sigue siendo la verdad). El inspector lo renderiza junto a Media in cuando el descriptor del tipo trae `media_in_ms` (audio/vídeo; imagen no).
  - Mostrar: `out = media_in + dur_tl × rate`, donde `dur_tl = cue.duration_ms` (override) o `st.naturalDurations[cue.id]` (sin override; el snapshot ya lo trae para toda cue con duración natural computable, `bridge_snapshot.cpp` `collect_naturals`), y `rate = params.rate || 1`.
  - Commit: `duration_ms = max(100, round((out − media_in) / rate))` vía `edit_cue` con la cue completa (mismo idiom que el campo Duration de Basics, `inspector.js:56-63`).
  - Sin `naturalDurations[cue.id]` y sin override (p. ej. loop, duración indefinida): el campo muestra vacío y no comitea nada si no se introduce valor.
- Con `rate != 1` el mapeo es aproximado, misma limitación v1 que el arrastre (§5).
- Las tres superficies (handle izquierdo, Media in, Media out) escriben el mismo modelo (`params.media_in_ms` + `duration_ms`): coherentes por construcción.
- Motivación registrada (usuario, sesión 25): elegir la porción del archivo a reproducir es feature básica de la app y prerequisito del loop-desde-in-point futuro.

## 5. Loop e imágenes / limitaciones

- Imagen: sin media; el handle izquierdo sigue moviendo el offset (comportamiento actual), sin in-point.
- Loop + in-point: el in-point se honra al arrancar; en cada vuelta `ffmpeg_source` reinicia desde 0 del archivo, no desde el in-point (limitación aceptada en v1). Loop-desde-in-point queda como mejora futura (TODO), fuera de este slice.
- `rate != 1`: mapeo del arrastre aproximado en v1 (in-point en ms de archivo, arrastre en ms de timeline).

## 6. Testing

- Core (TDD): `duration_of`/`cue_natural_duration` con `media_in` (media, con y sin override; loop → nullopt).
- Host (TDD): `audio_params_from_cue` lee `media_in_ms`; `MediaSettings.start_ms` llega al backend (grabado en `FakeObsBackend`); `natural_durations` refleja `probe - media_in`. Actualizar los tests existentes de la firma vieja de 3 args (`host/tests/test_media_playback.cpp:11-14`) al añadir el parámetro `media_in`.
- Host (TDD, coreografía §3): con in-point el `start()` deja la fuente en el in-point y no pausada, con `media_ops == [pause, seek, resume]`; sin in-point, `media_ops` vacío; `update()` jamás re-seekea. Descriptores de audio y vídeo traen `media_in_ms`.
- UI: verificación offline por CDP contra `dev_server.py` — el left-drag emite un `edit_cue` con `pre_wait_ms`, `duration_ms` y `params.media_in_ms` coherentes; el clamp respeta `media_in ≥ 0`; el inspector muestra Media in/out para audio y el commit de Media out escribe el `duration_ms` derivado.
- PoC del seek (§3) + smoke en OBS: el audio empieza desde el in-point; acortar/restaurar por la izquierda; el out-point (handle derecho) topa en el final real; Media in/out del inspector operativos contra OBS vivo.
