---
created: 2026-07-05
plan: 2b
supersedes: none
---

# Plan 2b — Video e image cue-types (diseño)

Extiende `docs/diseno.md` §1b (video/image cue) y §2 (host OBS). Decisiones tomadas
en el brainstorming de sesión 9 (cuatro respuestas del usuario + diseño aprobado).

## Alcance

- `VideoCueType` / `ImageCueType` en el host, con la misma API de registro que `AudioCueType`.
- Geometría (pos, escala, rotación, anchor, opacidad, fill modes fit/fill/stretch) para ambos.
- Refactor del audio cue para compartir maquinaria con el video, sin regresión.
- Fuera de alcance: bridge/UI (plan 3), control externo (plan 4), animación de geometría
  distinta de la opacidad (solo opacidad fundida en 2b).

## Descomposición en unidades

Todas testeables sin OBS contra `FakeObsBackend`, salvo la impl real (smoke-test).

- `FadeRamp` (valor puro): interpola from→to sobre una curva y duración según el reloj
  inyectado. Extraído de la rampa que hoy vive inline en `AudioCueInstance`. Lo comparten
  volumen (audio, video) y opacidad (video, image).
- `MediaPlayback` (host): canal, ciclo de vida del source, volumen + mixers + monitoring,
  pausa/resume con reseat, progreso vía `media_time`, supresión de `on_ended` en loop,
  rampa de volumen por `update`. Lo usan audio y video. Extraído de `AudioCueInstance`.
  Fase de arranque partida en dos: `create/configure` (crear source, mixers, monitoring,
  volumen) y `attach_to_channel` (asignar el canal). Entre ambas, el video inyecta
  `set_geometry` — el `set_output_channel` monolítico del audio actual violaría el contrato
  de orden geometría→canal (ver Costura).
- `GeometryParams` (struct puro) definido junto a `obs_backend.h`, como `MediaSettings`, para
  que la costura no arrastre `spectra/cue.h`. El parser `geometry_params_from_cue(cue)` va
  aparte en `geometry_params.{h,cpp}` (ese sí incluye `cue.h`). Parseo testeable.
- `VideoCueType` / `VideoCueInstance`: `MediaPlayback` + geometría.
- `ImageCueType` / `ImageCueInstance`: sin media; solo render + rampa de opacidad por
  `update`. La duración NO la lleva la instancia: se apoya en `duration_override` del cue y
  el engine conduce el fin (ver Semánticas).
- `AudioCueType` refactorizado a `FadeRamp` + `MediaPlayback`. Sus tests siguen verdes.

## Costura de geometría en `ObsBackend`

Handle uniforme = el source interno. La composición escena/item/filtro es detalle privado
del backend, no se filtra por la API.

- `create_image_source(name, file)` — source `image_source` interno (validado en PoC, canal 61).
- `set_geometry(SourceHandle, const GeometryParams&)` — el backend envuelve el source en
  escena privada + scene item + filtro `color_filter_v2`, y guarda el mapeo internamente.
- `set_opacity(SourceHandle, double)` — actualiza el filtro de opacidad en vivo (fades).
- `set_output_channel(channel, SourceHandle)` — ya existe; si el source tiene wrapper de
  geometría, asigna la escena al canal; si no, el source directo. Un solo método de canal.
- `release_source(SourceHandle)` — desmonta también el wrapper si lo hay.

Contrato de orden: `set_geometry` se llama **antes** que `set_output_channel` — el wrapper
debe existir cuando se decide escena-vs-source al asignar el canal. El `FakeObsBackend`
verifica este orden (canal antes de geometría = aserción fallida).

El video reutiliza `create_media_source` (source interno `ffmpeg_source`) + `set_geometry`.
El `FakeObsBackend` registra geometría y opacidad por handle para las aserciones.

## Transform y fill modes: delegados a OBS

El `RealObsBackend` mapea fill mode a los `bounds_type` nativos de OBS (inner = fit,
outer = fill, stretch) y aplica pos/rot/escala/alignment. No se reimplementa la math de
fit/fill/stretch a mano (arriesga desajuste con el render de OBS). Lo testeable sin OBS
queda en el parseo de `GeometryParams`; el transform en píxeles se valida en smoke-test.

`GeometryParams` — defaults cuando el cue no trae sección de geometría: opacidad 1.0,
escala 1.0, rotación 0, posición centrada, fill mode = **fit** (decisión del usuario:
letterbox, imagen entera visible). Anchor = alignment de **9 puntos** de OBS
(esquinas/centros), no continuo (decisión del usuario); mapea directo a `obs_sceneitem`
alignment sin math extra.

## Semánticas decididas

- Video fade/panic: `default_fade_param = "opacity"`; la instancia acopla el volumen a la
  misma rampa (opacidad y audio se van juntos). Decisión del usuario. El `fade_in` inicial
  también acopla ambos: rampa opacidad y volumen desde 0 al arrancar.
- Image: la duración se guarda como `duration_override` del cue, no como param propio ni
  timer en la instancia. El engine ya agenda `stop()` + fin (auto-fin + next action) vía
  `timeline_.schedule_in(..., serial)` (`engine.cpp:168-176`), consciente de pausa global
  (reloj del timeline) y de pausa por-cue (`pause_live` → `timeline_.suspend(serial)`,
  `engine.cpp:293`). Así la instancia no lleva timer de duración y no puede fugar tiempo en
  pausa. Sin `duration_override` (0/infinita) = queda hasta parar/panic. Conducta observable
  = la aprobada (auto-fin + next action). El fade de opacidad sí va por rampa en la instancia.
- Video `fade_to`: `"opacity"` → acoplado (opacidad + volumen en la misma rampa);
  `"volume"` → solo audio. Se soportan ambos param; la maquinaria de volumen ya existe.
- Z-order: por número de canal (canal más bajo = más al fondo); el pool asigna el canal
  libre más bajo, así el orden de disparo determina el z-order **hasta que hay
  liberaciones** (un visual que para libera su canal y uno nuevo lo reusa por debajo de
  otro más viejo en canal alto). Control de z-order por el usuario queda para un plan
  posterior. Verificado en smoke-test.

## Parámetros por cue-type (referencia diseño §1b)

- Video: file, geometría completa, opacidad, audio embebido (misma matriz de niveles que
  audio: levels, monitoring, volumen maestro), play_count, rate, preserve_pitch, fade_in.
- Image: file, geometría completa, opacidad, duración (`duration_override`), fade_in.

Deuda heredada del audio (no es trabajo nuevo de 2b, a cerrar en un pase dedicado, no
aceptada como definitiva — el proyecto es universal y robusto, sin recortes): `preserve_pitch`
no se cablea en `RealObsBackend` (`real_obs_backend.cpp:20-27` solo pone `local_file`/
`looping`/`speed_percent`) y `play_count` finito >1 está diferido (`audio_cue.cpp:16-19`). El
video los parsea igual que el audio pero arrastra la misma limitación; documentado para no
confundirlo con conducta nueva.

## Wiring (registro y build)

- `obs_module_post_load` (`plugin_main.cpp:139-140`) registra también `VideoCueType` y
  `ImageCueType`. `VideoCueType` toma `default_monitoring` como el audio; `ImageCueType` no
  (la imagen no tiene audio, su ctor no lleva monitoring).
- Convenciones del proyecto en cada archivo nuevo: header `// SPDX-License-Identifier: GPL-3.0`
  (GPL-3.0 para todo, decisión sesión 3) y namespace `spectra::host`.
- `ObsBackend` gana 4 virtuales (`create_image_source`, `set_geometry`, `set_opacity`, y el
  ajuste de `set_output_channel`/`release_source`); `FakeObsBackend` las implementa,
  registra geometría y opacidad por handle, y afirma el orden geometría→canal.
- CMake (`host/CMakeLists.txt`): cada `.cpp` nuevo (`geometry_params`, `video_cue`,
  `image_cue`, y `media_playback`/`fade_ramp` si no son header-only) va en **las dos** listas
  de fuentes (target de tests y target `spectra-obs`); los tests nuevos, en
  `spectra-host-tests`. `SPECTRA_HOST_DATA_DIR` ya existe; la media nueva va bajo `host/data/`.

## Asunción a verificar antes de codificar el video instance

El audio embebido del video sale de un `ffmpeg_source` **anidado en escena privada** sobre
un canal de salida, con `set_audio_mixers` + `monitoring` en el source interno. La PoC
validó geometría (video en escena, sin audio ruteado) y ruteo de audio (source pelado, sin
escena) **por separado**, nunca combinados. Un video con sonido es el caso central del
cue-type. Comprobar en OBS que el audio llega a tracks/monitor con geometría aplicada —
primer ítem del smoke-test, antes de dar por buena la instancia.

## Testing

- Automático (sin OBS, contra `FakeObsBackend`): `FadeRamp`, `MediaPlayback`, parseo de
  `GeometryParams` (incluidos defaults), `VideoCueInstance` y `ImageCueInstance` (start/stop/
  pausa/fade acoplado/progreso/geometría y opacidad pasadas al backend, orden
  geometría-antes-de-canal), no regresión del audio cue. El auto-fin de la imagen se cubre
  en el core (el engine y su `duration_override`), no en la instancia.
- `test_bundled_show.cpp` (`test_bundled_show.cpp:23-27`) hoy afirma 1 cue tipo audio; al
  ampliar la fixture hay que actualizarlo a 3 cues y verificar que el video y la imagen
  resuelven su media.
- Manual (smoke-test, libobs), en orden: (1) video con sonido + geometría + opacidad —
  audio a tracks/monitor a través de la escena (asunción de arriba); (2) fade acoplado
  (opacidad+audio) y fade_in; (3) pausa que congela el video, panic; (4) image con opacidad
  < 100% (valida `color_filter_v2` sobre `image_source`) y duración que se auto-retira y
  dispara next action; (5) dos visuales concurrentes con z-order por canal. Se amplía la
  fixture del show (`test-show.spectra`) con un video cue y un image cue; su media va en
  subdirectorios (`video/`, `image/`) porque los nombres pelados no son path-like y
  `is_path_like` los rechaza (lección sesión 7). El arnés del dock ya existe.
