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
conteo, y pasa a **envolver** el fin: el tercer parámetro de `create()`/`create_for_bus()` cambia de
semántica de "on_ended crudo" a **`on_finished`** (fin verdadero de la cue). `MediaPlayback` instala su
propio handler de `media_ended` en el backend y decide cuándo reiniciar o terminar.

**Threading (clave del diseño):** la señal `media_ended` llega en el hilo de OBS, pero
`stop()`/`seek()`/`update()` y todo el control de la source corren en el hilo del engine (una sola cola
de comandos, spec §5). Hacer el `media_restart` desde el hilo de OBS sería una carrera sobre `handle_`
(use-after-release si `stop()` libera a la vez). Por eso el handler de la señal **solo incrementa un
atómico**; el trabajo real se hace en `MediaPlayback::update()`, que el engine llama en cada tick
(`engine.cpp:26-28`, cada ≤5 ms — `engine_thread.cpp:41`) mientras la cue está viva y no pausada. Coste:
≤5 ms de latencia añadida a la costura (~44 ms → ~49 ms, sigue inapreciable; el smoke real lo reconfirma).

- Estado nuevo: `int play_count_` (de `MediaSettings::play_count`), `int plays_done_{0}`,
  `bool done_{false}`, `std::atomic<int> pending_ends_{0}`, `std::function<void()> on_finished_`.
- `create()`/`create_for_bus()`:
  - Caso nativo (`settings.looping == true`, que el cue-type pone solo en infinito-sin-in-point):
    instala `on_ended` vacío en el backend (sin señal conectada); `on_finished_` nunca se llama.
  - Resto: guarda `on_finished_` e instala como `on_ended` del backend un lambda que **solo** hace
    `pending_ends_.fetch_add(1)` (hilo de OBS, sin tocar nada más).
- `MediaPlayback::update(engine_now)` (hilo del engine), **antes** del early-return del fade, procesa las
  pasadas terminadas desde el último tick:
  ```
  for (int n = pending_ends_.exchange(0); n > 0 && handle_ && !done_; --n) {
      ++plays_done_;
      if (play_count_ != 0 && plays_done_ >= play_count_) {   // fin verdadero (N finito alcanzado)
          done_ = true;
          if (on_finished_) on_finished_();
      } else {
          obs_.media_restart(handle_);   // otra vuelta (N infinito, o quedan pasadas)
          apply_in_point();              // reposición al in-point
      }
  }
  ```
- Reposición al in-point tras `media_restart`: **reusa `apply_in_point()`** (pausa-seek-resume), que
  respeta el contrato de `seek_media` (`obs_backend.h:67-70`: solo seguro en una source pausada, evita
  que el detector de EOF reape la cue). No-op si `start_ms_ == 0`. El spike usó `set_time` directo y
  también reanudaba, pero el gate es el patrón robusto del código; el smoke real reconfirma la costura.
- Accesor `int plays_done() const` para el cálculo de progreso (ver abajo).

`media_restart` no re-aplica volumen, sends ni geometría: son propiedades de la source/escena privada,
intactas al reproducir de nuevo el stream. Por eso el `fade_in` (armado una vez en `start()`) **no** se
repite por vuelta: tras la primera pasada el master queda donde lo dejó el fade (comportamiento QLab).

El cue-type deja de ramificar su `on_ended` por `s.looping`: siempre pasa `cb.on_finished`, y fija
`s.looping = (play_count == 0 && media_in == 0)` (hoy `s.looping = play_count == 0`). `MediaPlayback`
decide el resto. `on_finished_` sigue siendo el wrapper marshalizado del engine (`engine.cpp:189-195`);
llamarlo desde `update()` (hilo del engine) solo re-encola `handle_finished`, sin reentrada.

## Progreso con N finito

`AudioCueInstance::update` y `VideoCueInstance::update` calculan hoy
`prog = (media_time − media_in) / duration_`. Con el loop, `media_time` vuelve al in-point cada vuelta y
`duration_ = N×ventana`, así que ese cálculo daría diente de sierra (0→1/N repetido) en vez de avanzar a
1 sobre las N pasadas. El progreso pasa a ser **acumulativo**:

- `prog = (plays_done + fracción_de_la_pasada_actual) / play_count` para N finito (`play_count > 1`),
  donde `fracción_de_la_pasada_actual` es el cálculo por pasada de hoy (acotado a [0,1]) y `plays_done`
  viene del accesor nuevo de `MediaPlayback`.
- `position` reportado acumula igual: `plays_done × ventana_por_pasada + (media_time − media_in)`.
- `play_count == 1`: idéntico a hoy. `play_count == 0` (infinito): `duration_` es `nullopt`, `prog`
  queda en 0 como hoy (barra indeterminada).

La ventana por pasada en las unidades correctas la deriva el plan (la duración ya entrelaza `rate`); el
requisito de la spec es progreso acumulativo monótono y el accesor `plays_done()`.

## Params (`audio_params.cpp`)

Hoy `audio_params_from_cue` colapsa N>1 → 1. Cambia a preservar N, **sin alterar la semántica de shows
legacy** (que guardaban `play_count` int donde ≠0 significaba una vez):

- Con clave `"loop"` presente (schema nuevo): `p.play_count = loop ? 0 : std::max(1, j.value("play_count", 1))`.
- Sin clave `"loop"` (legacy): `p.play_count = (j.value("play_count", 1) == 0) ? 0 : 1` — igual que hoy.
  Un `play_count` numérico legacy >1 sigue siendo una sola pasada; N>1 solo se honra desde el schema nuevo.
- `default_params`: `loop:false` (ya presente), `play_count` ausente → 1. La presencia de `loop:false` en
  los params es la que hace visible el campo `play_count` en el inspector (ver UI).

Compartido por audio y vídeo (`video_cue` usa `AudioParams` para su audio embebido; el mapeo es el
mismo). `effective_media_duration` hoy devuelve `(base−in-point)/rate` (una pasada) para cualquier
`play_count>0`; se cambia a `N×(base−in-point)/rate` para que la duración de una cue de N pasadas
finitas sea correcta. El caso `play_count==0` (infinito) sigue devolviendo `nullopt`.

## UI (inspector)

Descriptor de audio y de vídeo:

- Se mantiene el checkbox `{"loop", "Loop", "bool", {}}` como **infinito**.
- Se añade `{"play_count", "Play count", "number", {{"min", 1}, {"show_when", {{"loop", false}}}}}`,
  visible solo cuando `loop == false`. `propVisible` (inspector.js:136) compara por igualdad estricta
  (`cur === v`): con `loop` **ausente**, `undefined === false` es falso y el campo se ocultaría; funciona
  porque `default_params` escribe `loop:false` explícito. Las cues nuevas y las guardadas lo llevan.

Sin UI nueva para el loop-desde-in-point: es automático sobre el `media_in` existente.

## Guarda: in-point ≥ duración

Si `media_in >= duración base`, la ventana util es ≤0: `effective_media_duration` ya devuelve
`nullopt` (indistinguible del caso infinito). Para evitar un restart-storm (seek más allá del fin →
`media_ended` inmediato → loop apretado), la guarda se aplica en **`start()`** de cada cue-type: probar
`obs_.probe_duration(file)`; si la base es conocida y `media_in >= base`, `return false` → el engine
marca la cue **broken** y no arranca. El show sigue (spec §5). Una sola probe extra en el arranque
(ya se probea en `create_instance`/`duration_of`).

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
- **Cues de imagen**: usan `image_source`, no `ffmpeg_source`/`MediaPlayback`; no tienen loop de media
  ni in-point. Su duración propia es ajena a este slice.
- Vía de loop gapless de doble fuente (ping-pong): innecesaria, la costura no se oye.
- Crossfade de loop, loop start/release independientes del in-point: territorio del futuro editor de
  clip de audio estilo Reaper (TODO propio).

## Testing

- Core: sin cambios (el loop vive en el host).
- Host, con `fake_obs_backend` (`end_media(handle)` invoca el `on_ended` instalado, que solo incrementa
  el atómico; hace falta un `update()` posterior para procesarlo):
  - N finito: (`end_media` + `update`) × (N−1) → `media_restart` (fake pone time=0) + seek al in-point,
    sin `on_finished`; la pasada N → `on_finished` una vez. Tras la pasada N, un `end_media`+`update`
    extra no reincide (`done_`).
  - Infinito con in-point: (`end_media`+`update`) repetido → siempre restart+seek, nunca `on_finished`.
  - Infinito sin in-point: `looping==true`, sin handler instalado; `end_media` no cablea nada.
  - Una vez: `end_media`+`update` → `on_finished` a la primera.
  - `end_media` tras `stop()` (handle liberado) + `update` → no-op (sin crash).
  - Progreso acumulativo: con N=3 y `plays_done` avanzando, `prog` crece monótono hacia 1 (no diente
    de sierra); `position` acumula las pasadas.
  - Migración: `{"loop":false,"play_count":3}` → 3; legacy `{"play_count":5}` sin `loop` → 1;
    legacy `{"play_count":0}` → 0; `{"loop":true}` → 0.
  - Guarda: `media_in >= probe_duration` → `start()` devuelve false (cue broken, no arranca).
  - `effective_media_duration`: `play_count=3` → 3×(base−in)/rate; `play_count=0` → nullopt.
- Smoke en OBS real: cue de audio con in-point y loop infinito (reentra en el in-point); cue con
  play_count=3 (suena 3 veces y para); confirmar de oído que la costura sigue inapreciable en el flujo
  real de spectra (no solo en el spike).
