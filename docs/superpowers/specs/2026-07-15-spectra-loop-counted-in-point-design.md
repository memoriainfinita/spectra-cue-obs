---
created: 2026-07-15
status: draft
origen: docs/diseno.md §1b, state.md TODO (loop desde in-point, play_count finito),
  spike tools/debug/spike_loop_seam.lua (sesión 44)
---

# spectra — Loop contado / loop desde el in-point

## Objetivo

Dos capacidades que hoy el TODO atribuye a límites de `ffmpeg_source`:

- **Loop desde el in-point**: cada vuelta reentra en el in-point, no al principio del archivo.
- **`play_count` finito (N>1)**: reproducir una cue N veces exactas, luego terminar.

Ambas se resuelven con el mismo mecanismo. N infinito es el loop; N finito es el loop contado.

## Hallazgos del spike (verificados en OBS 32.1.1 vivo)

Script `tools/debug/spike_loop_seam.lua` sobre un Media Source normal, sin spectra:

- **Ninguna es límite real de `ffmpeg_source`** salvo el pitch (fuera de este slice). El source solo
  expone un bool `looping` y no notifica por vuelta; pero la señal `media_ended` (con `looping=false`)
  sí permite dirigir el loop desde el host.
- **Loop desde in-point vía restart+seek funciona**: al recibir `media_ended` →
  `obs_source_media_restart` + `media_set_time(in_point)` reentra exactamente en el in-point
  (medido: in-point 2000 → reentró en t≈2037; in-point 3000 → t≈3030).
- **Costura ~40-50 ms** (media ~44 ms), la latencia real del restart+seek. **Inapreciable al oído**
  (juicio del usuario en el smoke del spike). No hace falta una vía gapless de doble fuente.
- **Loop nativo no da hook por vuelta**: ~34 s corriendo sobre un archivo de ~16 s dieron ~2 vueltas
  nativas y **cero** `media_ended`. Confirma que los comentarios de código que decían "media_ended se
  dispararía cada loop" están equivocados.
- **Loop nativo ignora el in-point**: volvió al principio del archivo (confirmado de oído por el usuario).
- **seek+resume sin restart (modo B) no re-arma**: tras el fin, un seek suelto no reanuda; descartado.

## Modelo de comportamiento

| Caso | `looping` (nativo) | Mecanismo |
|------|--------------------|-----------|
| Infinito, sin in-point (`play_count==0`, `media_in==0`) | true | Loop **nativo** (gapless, como hoy). Sin `on_ended`, sin fin natural |
| Infinito, con in-point (`play_count==0`, `media_in>0`) | false | Host-driven: restart+seek(in-point) sin fin. Sin `on_finished` |
| N finito (`play_count>1`) | false | Host-driven: restart+seek(in-point si hay) hasta la pasada N, luego `on_finished` |
| Una vez (`play_count==1`) | false | Como hoy: una reproducción, `on_finished` al fin |

Decisión (bifurcación validada con el usuario): conservar el loop nativo para el caso
infinito-sin-in-point (gapless real, cero riesgo; 44 ms podrían sonar en un tono sostenido). Solo se
paga la costura cuando el in-point o el conteo obligan a dirigir el loop nosotros.

El loop-desde-in-point **no** tiene toggle propio: si hay in-point, las vueltas siempre reentran ahí
(comportamiento QLab; la región util es [in-point, fin]).

## Motor de loop en `MediaPlayback`

`MediaPlayback` ya posee `start_ms_` (in-point), el `handle_` y `apply_in_point()`. Se le añade el
conteo, y pasa a **envolver** el callback de fin en vez de reenviarlo crudo al backend.

- Estado nuevo: `int play_count_` (de `MediaSettings::play_count`), `int plays_done_{0}`,
  `std::function<void()> on_finished_` (el callback marshalizado del cue-type).
- `create()`/`create_for_bus()`:
  - Caso nativo (`settings.looping == true`): instala `on_ended` vacío en el backend (sin conteo, sin
    fin), como hoy.
  - Resto: guarda `on_finished_ = on_ended` e instala su propio handler `on_media_end` como el
    `on_ended` del backend.
- `on_media_end()` (corre en el hilo de OBS, spike-validado como seguro):
  ```
  plays_done_++;
  bool more = (play_count_ == 0) || (plays_done_ < play_count_);
  if (more) { obs_.media_restart(handle_); seek_to_in_point(); return; }
  if (on_finished_) on_finished_();
  ```
- `seek_to_in_point()`: tras `media_restart`, `obs_.seek_media(handle_, start_ms_)` (spike-validado:
  seek directo post-restart reanuda limpio; no requiere el gate pause/resume del `apply_in_point`
  porque el restart deja la media corriendo). No-op si `start_ms_ == 0`.

Threading: `on_finished_` y `on_progress` ya marshalizan al hilo del engine (`engine.cpp:189-195`), así
que llamarlos desde la señal es seguro; `media_restart`/`seek_media` desde el hilo de OBS los probó el
spike (restart+seek repetido sin bloqueo ni recursión).

## Params (`audio_params.cpp`)

Hoy `audio_params_from_cue` colapsa N>1 → 1. Cambia a preservar N:

- `bool loop = j.value("loop", false)` (o legacy `play_count==0`).
- `p.play_count = loop ? 0 : std::max(1, j.value("play_count", 1))`.
- `default_params`: `loop:false`, `play_count` ausente → 1 (sin cambio de default efectivo).

Compartido por audio y vídeo (`video_cue` usa `AudioParams` para su audio embebido; el mapeo es el
mismo). `effective_media_duration` hoy devuelve `(base−in-point)/rate` (una pasada) para cualquier
`play_count>0`; se cambia a `N×(base−in-point)/rate` para que la duración de una cue de N pasadas
finitas sea correcta. El caso `play_count==0` (infinito) sigue devolviendo `nullopt`.

## UI (inspector)

Descriptor de audio y de vídeo:

- Se mantiene el checkbox `{"loop", "Loop", "bool", {}}` como **infinito**.
- Se añade `{"play_count", "Play count", "number", {{"min", 1}}}`, visible solo cuando `loop == false`
  (vía `show_when`, mecanismo que el inspector ya honra, s35).

Sin UI nueva para el loop-desde-in-point: es automático sobre el `media_in` existente.

## Guarda: in-point ≥ duración

Si `media_in >= duración base`, la ventana util es ≤0: `effective_media_duration` ya devuelve
`nullopt`. Para evitar un restart-storm (seek más allá del fin → `media_ended` inmediato → loop
apretado), la cue con in-point fuera de rango se marca **broken** en el punto donde ya se computa la
ventana util (no arranca). El show sigue (spec §5).

## Correcciones de documentación (parte del slice)

Piezas equivocadas a corregir junto al código:

- `host/src/audio_cue.cpp:33-34` y `host/src/real_obs_backend.cpp:69-70`: el comentario "media_ended se
  dispararía cada loop" es falso (spike). La conclusión (no cablear `on_ended` en el infinito nativo)
  se mantiene, pero por la razón correcta: un loop infinito no tiene fin natural, `media_ended`
  simplemente nunca se dispara.
- `host/src/audio_params.cpp:13-15` y `host/include/spectra_host/media_playback.h:15-17`: los
  comentarios que llaman a play_count N>1 "diferido" / límite de `ffmpeg_source`; N>1 se implementa aquí.
- `state.md` TODO: las entradas "Loop desde el in-point" y "`play_count` finito (N>1)" pasan a hechas,
  reencuadradas como límites de implementación (no de ffmpeg), resueltas por este slice.

## Fuera de alcance

- **Pitch preservado al cambiar velocidad**: sí es límite real de `ffmpeg_source` (el `speed` reetiqueta
  el samplerate → el pitch se desplaza; sin ruta de time-stretch, y `ffmpeg_options` son opciones de
  demux, no filtros). Requeriría un filtro de audio de OBS con time-stretch o una ruta de reproducción
  distinta. Investigación propia aparte.
- Vía de loop gapless de doble fuente (ping-pong): innecesaria, la costura no se oye.
- Crossfade de loop, loop start/release independientes del in-point: territorio del futuro editor de
  clip de audio estilo Reaper (TODO propio).

## Testing

- Core: sin cambios (el loop vive en el host).
- Host, con `fake_obs_backend` (`end_media(handle)` invoca el `on_ended` instalado):
  - N finito: `end_media` × (N−1) → `media_restart` (fake pone time=0) + seek al in-point, sin
    `on_finished`; la pasada N → `on_finished` una vez.
  - Infinito con in-point: `end_media` repetido → siempre restart+seek, nunca `on_finished`.
  - Infinito sin in-point: `looping==true`, sin handler instalado; `end_media` no cablea nada.
  - Una vez: `end_media` → `on_finished` a la primera.
  - Guarda: in-point ≥ duración probada → cue broken (no arranca).
- Smoke en OBS real: cue de audio con in-point y loop infinito (reentra en el in-point); cue con
  play_count=3 (suena 3 veces y para); confirmar de oído que la costura sigue inapreciable en el flujo
  real de spectra (no solo en el spike).
