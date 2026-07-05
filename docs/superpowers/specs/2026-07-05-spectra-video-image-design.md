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
- `geometry_params.{h,cpp}`: `GeometryParams` (pos, escala, rotación, anchor, opacidad,
  fill mode) + `geometry_params_from_cue(cue)`. Parseo testeable.
- `VideoCueType` / `VideoCueInstance`: `MediaPlayback` + geometría.
- `ImageCueType` / `ImageCueInstance`: sin media; timer de duración propia + opacidad.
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
- Image: `duration()` = duración propia (parámetro del cue). Al agotarse, `update` dispara
  `on_finished` una vez (auto-fin + next action); duración 0/infinita = queda hasta
  parar/panic. Fade de opacidad por rampa. Decisión del usuario.
- Z-order: por número de canal (canal más bajo = más al fondo); el pool asigna el canal
  libre más bajo, así el orden de disparo determina el z-order **hasta que hay
  liberaciones** (un visual que para libera su canal y uno nuevo lo reusa por debajo de
  otro más viejo en canal alto). Control de z-order por el usuario queda para un plan
  posterior. Verificado en smoke-test.

## Parámetros por cue-type (referencia diseño §1b)

- Video: file, geometría completa, opacidad, audio embebido (misma matriz de niveles que
  audio: levels, monitoring, volumen maestro), play_count, rate, preserve_pitch, fade_in.
- Image: file, geometría completa, opacidad, duración propia, fade_in.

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
  pausa/fade acoplado/progreso/auto-fin/geometría y opacidad pasadas al backend, orden
  geometría-antes-de-canal), no regresión del audio cue.
- Manual (smoke-test, libobs), en orden: (1) video con sonido + geometría + opacidad —
  audio a tracks/monitor a través de la escena (asunción de arriba); (2) fade acoplado
  (opacidad+audio) y fade_in; (3) pausa que congela el video, panic; (4) image con opacidad
  < 100% (valida `color_filter_v2` sobre `image_source`) y duración que se auto-retira y
  dispara next action; (5) dos visuales concurrentes con z-order por canal. Se amplía la
  fixture del show (`test-show.spectra`) con un video cue y un image cue; su media va en
  subdirectorios (`video/`, `image/`) porque los nombres pelados no son path-like y
  `is_path_like` los rechaza (lección sesión 7). El arnés del dock ya existe.
