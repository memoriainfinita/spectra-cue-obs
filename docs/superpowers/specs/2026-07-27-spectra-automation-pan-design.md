---
created: 2026-07-27
status: diseño
responde-a: plan de trabajo sesión 62, punto 5 (keypoints de automatización) — cierre con pan + abstracción de lanes
origen: decisiones del usuario en la sesión 70 + spec del envelope de volumen (2026-07-25) + exploración del código (audio_params, media_playback, obs_backend, real_obs_backend, inspector.js)
---

# Automation lanes + lane de pan — diseño

## Objetivo

Generalizar el envelope de volumen (s66) a un sistema de "automation lanes" por cue, con el
volumen migrado a él y una segunda lane nueva de **pan** (balance estéreo). La abstracción
anticipa targets futuros (sends, visuales) sin construirlos. Cierra la parte pendiente del
punto 5 del plan; el varispeed-en-envelope queda descartado (ver Contexto).

## Contexto: varispeed descartado (decisión del usuario, sesión 70)

El otro pendiente del punto 5 (varispeed/rate ligado a envelope) se **descarta**, no se aparca.
Razón técnica verificada en código: `speed_percent` del `ffmpeg_source` se hornea al crear el
source (`real_obs_backend.cpp:59-62`); cambiarlo en vivo exige `obs_source_update`, que reinicia
la media (rompe el seek armado, dispara `media_ended`; documentado en `real_obs_backend.cpp:63-65`).
No hay API de OBS para variar la velocidad continua sin glitch; automatizarlo saldría a procesar
samples fuera de OBS ("DAW territory", ya descartado s60/s62). El `rate` fijo por cue ya existe
(campo "Speed", `audio_cue.cpp:147`) y cubre la necesidad real.

## Alcance

Dentro:
- Modelo genérico `automation` (lista de lanes) por cue, con registro de targets.
- Lane `volume` migrada desde el `volume_envelope` existente (retrocompat).
- Lane `pan` nueva: balance estéreo del source de la cue, -1..+1 (0 = centro).
- Aplica a cue de audio y de vídeo con audio (comparten `AudioParams` y el editor de onda).
- Editor sobre la onda con **selector de lane activa** (Volume / Pan), una a la vez.
- Seam nuevo `set_source_balance` en `ObsBackend` (fake + real).

Fuera (ampliaciones limpias que la abstracción abarata, no se implementan):
- Lanes de sends automatizados.
- Targets visuales (opacity / position / scale / warp) — además necesitan superficie de edición
  propia (no hay onda).
- Constant-power pan; pan por-send; lanes apiladas estilo Reaper.
- Live-apply a instancia en reproducción (hereda del volumen: efecto en el próximo disparo).

## Decisiones del usuario (sesión 70)

- Descartar varispeed-en-envelope; hacer el pan y de paso diseñar la abstracción genérica.
- Modelo unificado `automation`; el volumen se **migra** a lane `volume` con retrocompat de lectura
  (host y UI leen el `volume_envelope` viejo; la UI emite `automation` en cada commit). Ver
  "Modelo y persistencia" para el matiz de que no hay reescritura masiva al abrir.
- Pan aplicado **al source de la cue** (una posición por cue), no por-send.
- Balance **nativo de OBS** (en vivo, sin reprocesar samples), no constant-power pan.
- Editor con **una lane activa seleccionable** (no lanes apiladas).
- El pan funciona **igual que el volumen**: efecto en el próximo disparo (sin live audio),
  y aplica también a cues de vídeo con audio.

## Modelo y persistencia

- Reutiliza `EnvPoint{ spectra::Ms pos; double value; }` (hoy `level`; el nombre pasa a `value`
  por ser genérico — ajuste local, no cambia el layout de datos).
- `struct AutomationLane { std::string target; std::vector<EnvPoint> points; }`.
- Campo `std::vector<AutomationLane> automation` en `AudioParams` (sustituye a `volume_envelope`).
- **Registro de targets** (tabla estática host): por target `{ id, min, max, default }`.
  - `volume`: 0..1, default 1.0.
  - `pan`: -1..+1, default 0.0.
  - Declarados como comentario/entrada futura pero **sin cablear**: `opacity`, `position_x/y`,
    `scale`. No aparecen en el editor ni en la composición de este slice.
- Persiste en `cue.params.automation` como `[{"target": "volume", "points": [[pos_ms, value], …]}, …]`.
- **Retrocompat de lectura, sin migración de escritura** (importante): no hay reescritura host-side.
  `show_io`/snapshot pasan `params` **opaco** (verificado: el snapshot no serializa `volume_envelope`),
  así que la conversión vive solo en el lado de lectura:
  - Host (`audio_params.cpp`): si `automation` está ausente y existe `cue.params.volume_envelope`,
    se parsea como lane `volume`. Este es el camino de reproducción; el host lee ambos formatos
    siempre (no hay versión que deje de entender el legado).
  - UI (`volume_envelope.mjs`/`automation.mjs`): el editor lee de `params.automation` y, si falta,
    del `volume_envelope` legado, para mostrarlo. El commit (`edit_cue`) emite **siempre**
    `params.automation` (nunca vuelve a escribir `volume_envelope`).
  - Consecuencia: un show viejo guardado y no editado conserva `volume_envelope` en `params` hasta
    que se edite esa cue; el host y la UI lo siguen entendiendo. No hay migración masiva al abrir.
  - Sin `automation` ni `volume_envelope` = sin lanes = todos los targets en su default.
- **Targets desconocidos y duplicados**: el parser aplica **una lane por target conocido** (`volume`,
  `pan`); si hay dos lanes con el mismo target, gana la primera. Los targets fuera del registro
  (p.ej. `opacity` de un show futuro) se **ignoran** al parsear; su preservación en round-trip se
  difiere a cuando esos targets se implementen (este slice no los genera; single-user, sin escritor).
- Dominio: `pos` ∈ [0, duración archivo]; `value` clamp al rango del target (el registro manda).
  El parser ordena por `pos` ascendente y clampa por target (robustez ante shows a mano).
- **Propagación a `MediaSettings`**: en vez de cruzar la estructura genérica por el seam,
  `MediaSettings` (`obs_backend.h`) lleva **vectores resueltos por target** que `MediaPlayback`
  consume directo: se mantiene `volume_envelope` y se añade `pan_envelope` (ambos `std::vector<EnvPoint>`).
  `audio_cue`/`video_cue` resuelven las lanes conocidas de `AudioParams::automation` a esos campos.
  Así el registro genérico no se filtra a `obs_backend.h`.
- **Core y dev_server intactos**: params es JSON opaco para core; el `edit_cue` de dev_server es
  genérico. Cambios solo en host + UI (igual que el envelope de volumen).
- **Propagación por cue-type**: `audio_cue.cpp` y `video_cue.cpp` resuelven `automation` → los dos
  vectores de `MediaSettings` (ambos ya propagan `volume_envelope` hoy: `audio_cue.cpp:38`,
  `video_cue.cpp:42`). `image_cue` queda fuera (sin audio; volumen y pan no aplican).

## Evaluación y composición (host)

- El motor de interpolación se **separa del clamp**: hoy `envelope_gain` clampa a [0,1]. Se extrae
  `double envelope_interp(const std::vector<EnvPoint>& pts, spectra::Ms pos)` (interp lineal pura:
  **requiere ≥1 punto** —el caller garantiza no-vacío por `!empty()`—; antes del primer punto →
  primer valor; después del último → último valor; coincidentes → gana el posterior). `envelope_gain`
  se **reimplementa en términos de** `envelope_interp` (vacío → 1.0; else `clamp(interp, 0, 1)`), para
  no duplicar motor y no romper sus tests. Pan usa `envelope_interp` + `clamp(-1, 1)`.
- La composición vive en el `update()` **inline de `media_playback.h`** (líneas ~186-208), donde ya
  se compone `base · env · fo` (el `fo` es el factor del auto fade-out, s67). El pan se añade ahí, con
  su propia condición de escritura (independiente del write-skip del volumen).
- Por tick, sobre `handle_` (el source de la media; el mismo al que se escribe el volumen):
  - **Volumen** (sin cambio de semántica, es **multiplicativo** sobre una base): `gain =
    base_volume_ · env_vol(media_time) · fo`, con `env_vol` = interp clampada [0,1] de `volume_envelope_`
    (1.0 si vacío). El write-skip actual (`media_playback.h:200`: sin fade, envelope vacío, sin
    fade-out, sin post-seek → no escribe) se mantiene tal cual.
  - **Pan** (nuevo, es **absoluto**, no hay base): si `pan_envelope_` no está vacío,
    `balance = clamp(envelope_interp(pan_envelope_, media_time), -1, 1)`, escrito con
    `set_source_balance(handle_, balance)` **on-change** (guard `last_balance_`, evita escrituras
    redundantes y cualquier zipper). Sin lane de pan no se toca el balance (simetría con el volumen:
    no pisar un ajuste manual). El pan no interviene en el write-skip del volumen.
- `media_time` es tiempo de archivo (igual que las `pos`): el salto del loop reposiciona `media_time`
  y ambas lanes se repiten por vuelta sin lógica extra; el `rate` no afecta (la posición real manda).
- Pausa: `update()` ya retorna antes de escribir mientras `paused_`; el último gain y el último
  balance quedan congelados.
- Recreación del source por play: el source nace con balance centrado (0.5 OBS); el primer tick con
  lane de pan lo corrige. Sin lane, queda centrado = pan 0 (correcto).
- Cadencia: el tick del engine (el mismo de los fades). Sin ruta por-muestra.

## Seam de balance (backend)

- `ObsBackend` gana `virtual void set_source_balance(SourceHandle, float pan) = 0;` (pan -1..+1).
- `FakeObsBackend`: guarda el último balance por handle (para las aserciones).
- `RealObsBackend`: **el balance nativo solo no basta** — verificado que el bus es un mix por-muestra
  custom (`on_member_audio`) que consume el audio **crudo** del member (`audio->data`, pre-volumen: el
  master se aplica a mano con `obs_source_get_volume`). El pan debe aplicarse en esa misma etapa:
  `set_source_balance` guarda el valor con `obs_source_set_balance_value(src, (pan+1)/2)` (0.5 = centro)
  y `on_member_audio` lee `obs_source_get_balance_value(source)` y atenúa L/R por member antes de
  bufferizar (mismo `gl/gr` que ya usa el balance de bus en `real_obs_backend.cpp:600-601`, aplicado
  por member en vez de por bus). Se compone con el `set_bus_balance` del bus (member antes del bus).
- **Riesgo**: el `FakeObsBackend` no ejercita el mix por-muestra; la atenuación real solo la valida el
  smoke en OBS. El test host cubre la lógica de composición (interp + on-change + que se llame al seam),
  no el efecto audible.

## Editor (UI, sobre la onda)

- El toggle "Volume" se generaliza a un **selector de lane activa**: botones Volume / Pan en la
  cabecera de la onda. Solo en cues con onda (audio/vídeo con archivo); ausente en grupos, control,
  OBS cue.
- Lane activa define rango vertical, línea de referencia y color:
  - Volume: 0 (abajo) .. 1 (arriba), referencia implícita en 1.0, color verde (actual).
  - Pan: **abajo = -1 = izquierda, arriba = +1 = derecha**, referencia central en 0, color cian
    (distinto de verde volumen y naranja fade). El signo casa con la convención OBS del código
    (`obs_backend.h:154`: balance positivo atenúa el canal izquierdo → suena a la derecha).
- Interacción idéntica al volumen: doble clic en vacío añade punto; arrastrar mueve; doble clic
  sobre punto borra; sin puntos = línea plana implícita al default del target. Handles de
  in/out/loop/fade atenuados en modo edición; la lane inactiva se dibuja tenue de fondo.
- Módulo puro `volume_envelope.mjs` → se generaliza a `automation.mjs`: add/move/remove/clamp/
  hit-test **parametrizados por el rango del target** (min/max), proyección ms↔px reusando la del
  waveform. El lector (`parseEnvelope`) lee `params.automation[target]` y, si falta, el
  `params.volume_envelope` legado como lane `volume` (retrocompat de display). Estado de lane activa
  en `app.js` (junto a `waveformEnvMode`/`envLive`).
- Escritura: el `withEnv` de `waveform.js:160` (hoy escribe `params.volume_envelope`) pasa a
  construir `params.automation` (sustituyendo la lane del target editado, preservando las demás).
- El arrastre redibuja en local (rAF); commit por `edit_cue` al soltar con el `automation` completo.
- Toma efecto en el próximo disparo (sin live-apply).

## Bridge y dev_server

- Sin comando de bridge nuevo: las ediciones van por el `edit_cue` existente con el param
  `automation`.
- `dev_server` **sin cambios**: `/api/lastpost` refleja el POST tal cual (`LAST_POST`), así que la
  sonda lee `lastpost.cue.params.automation` sin tocar el server.

## Verificación

- Host (Catch2):
  - `envelope_interp`: un punto → constante; antes/después → extremos; interp exacta en el punto
    medio; coincidentes → gana el posterior. `envelope_gain` (reimplementado sobre `interp`): vacío
    → 1.0; clamp [0,1].
  - Registro/clamp por target: `pan` clampa a [-1,1], `volume` a [0,1].
  - Parseo `automation`: una lane por target; target duplicado → gana la primera; target desconocido
    → ignorado; orden por `pos`.
  - Retrocompat: `volume_envelope` viejo (sin `automation`) → lane `volume` equivalente;
    `automation` presente → ignora el `volume_envelope`; ninguno → sin lanes. **Los tests existentes
    de `test_audio_params.cpp:209-223` se actualizan** (rename `level`→`value`; siguen entrando por
    `volume_envelope` para ejercitar la retrocompat).
  - Composición en `MediaPlayback` con `FakeObsBackend`: gain de volumen = `base · vol(t) · fo`
    (casos con/sin fade, sin lane = intacto, respeta el write-skip); balance escrito = `pan(t)`
    cuando hay lane, on-change (no reescribe si no cambia), y **no** se escribe balance sin lane de
    pan.
  - Seam `set_source_balance` en el fake (último valor por handle) y mapeo -1..+1 → 0..1 en el real
    (test del mapeo si es función pura extraíble).
  - Tests de fade y del envelope de volumen existentes siguen verdes.
- UI (node de `automation.mjs`): add/move/delete, hit-test, clamp por rango de target
  (volume [0,1], pan [-1,1]), proyección ms↔px, y lectura retrocompat (`params.volume_envelope`
  legado → lane `volume`; `params.automation` tiene prioridad).
- Sonda CDP offline `tools/debug/probe_automation_pan.py` (extiende la de volumen): el selector de
  lane aparece; cambiar a Pan; doble clic añade punto → `edit_cue` con `automation` (lane pan);
  arrastre mueve; doble clic borra; sin excepciones.
- Smoke en OBS real: pan automatizado audible (posición estéreo recorre el clip), convive con el
  volumen, retrocompat de un show con envelope de volumen previo.
