---
created: 2026-07-13
status: approved
---

# Spectra Multi-Bus Sends — Design

## Purpose

Una cue de audio (y una de vídeo con audio) puede enviarse a **varios buses a la vez**, cada envío
con su propio nivel. Cierra dos TODOs que son la misma feature:

- "Cues a más de un bus" (petición del usuario, sesión 34): hoy una cue referencia un solo bus
  (`params.bus`).
- Gap-check nº6 "matriz de niveles por canal (crosspoints)": un envío cue→bus con su nivel *es*
  una fila de una matriz de crosspoints (cue × bus → nivel). La versión que encaja con la
  arquitectura de buses actual es por-bus, no por-canal-de-salida.

Decisión del usuario en el brainstorming: nivel por envío (funde el nº6), audio y vídeo.

## Scope

V1:
- `sends`: lista de `{ bus, level }` por cue de audio y de vídeo, con nivel lineal por envío.
- `volume` de la cue se conserva como **master** (multiplica todos los sends).
- Migración de shows actuales (`bus` único → un send) sin intervención del usuario.
- UI: lista de sends editable en el inspector.

Fuera de scope en v1:
- Mute o balance por envío (para quitar un envío se borra la fila; decisión del usuario).
- Matriz global cue × bus como superficie propia (descartada: la lista en el inspector es
  incremental y el crosspoint queda donde se edita la cue).
- Envíos por canal de salida individual (la matriz v1 legacy sigue solo derivando el master).
- Sends en cue-types que no sean audio/vídeo.

## Backend feasibility (spike, sesión de este spec)

Verificado leyendo el libobs 31.1.1 exacto contra el que se linka (`poc/.deps/obs-studio-31.1.1/
libobs/obs-source.c`), no el arnés propio:

- **Varias callbacks de captura por source**: `obs_source_add_audio_capture_callback` hace
  `da_push_back` sin deduplicar (`obs-source.c:5424-5433`); `source_signal_audio_data` itera todas y
  dispara cada una con su `param` (`obs-source.c:1377-1387`). El remove empareja por `{callback,
  param}` completo (`obs-source.c:5436-5445`): quitar un envío no toca los otros.
- **Mismo source como hijo activo de varios buses**: `obs_source_add_active_child` solo rechaza
  ciclos vía `check_descendant` (`obs-source.c:4587-4612`), no envíos a buses distintos; la
  activación va por `activate_refs` atómico (`activate_tree`/`deactivate_tree`,
  `obs-source.c:1091-1105`). Meter el source en el bus A y el B lo activa dos veces; sacarlo de uno
  decrementa y sigue decodificando para el otro. Un decode, N sends, sin fugas.

Conclusión: el modelo "un decode, N sends" es viable a nivel de API. La corrección de integración
(reindexado del `capture_ctx_`, clock por bus, lock-order en el hilo de audio) se verifica con el
smoke en OBS real al construir el slice.

## Data model

Params de la cue (JSON opaco para el core; interpretado en el host):

- `sends`: array de objetos `{ "bus": <id>, "level": <lineal> }`. `level` 1.0 = 0 dB / unity,
  coherente con `Bus.volume` y el member gain, que ya son lineales (`show.h:23`).
- `volume`: master de la cue (lo que hoy ya es "Volume"). Se conserva.
- `bus` (string único): se retira del uso nuevo; se sigue leyendo al cargar solo para migrar.

Sin master separado en el modelo: `level` por send es el trim del crosspoint; el master es
`volume`. Nada per-send más que el nivel en v1.

## Migration

En `audio_params_from_cue` (`host/src/audio_params.cpp`) y su equivalente de vídeo, donde ya vive
la compat legacy (`bus`, `levels`):

1. Si hay `sends` → se usa tal cual.
2. Si no hay `sends` pero hay `bus` (shows actuales) → `sends = [{ bus: <ese bus>, level: 1.0 }]`,
   `volume` intacto como master. Comportamiento idéntico al de hoy (`master × 1.0` a un solo bus).
3. Si no hay ni `sends` ni `bus` → `sends = [{ bus: "main", level: 1.0 }]`.
4. La `levels` legacy (matriz v1) sigue como está: solo deriva el master (`master_volume_from_levels`),
   no genera sends.

Lista de sends vacía: la cue no suena en ningún bus (silencio válido, no rota). El `default_params`
de una cue nueva trae un send a `main` a unity.

Sin migración de archivo a disco: shows viejos cargan y, al guardarse, persisten `sends`.

## Bus removal (core + host)

Hoy el borrado de bus se apoya en el campo `bus` único, en dos sitios que hay que mover a `sends`:

- **Core — `RemoveBusCommand`** (`core/src/commands.cpp:9-13,31-32`): hoy reescribe
  `c.params["bus"] = main` para las cues del bus borrado y guarda las reasignaciones para el undo.
  Pasa a: por cada cue, **quitar del array `sends` la entrada cuyo `bus` es el borrado** (drop,
  decisión del usuario). El comando registra para el undo `{cue_id, entrada_send, índice}` de cada
  fila quitada y `revert()` las reinserta en su posición.
- **Host — detección de afectadas** (`bridge_commands.cpp:234-236`): hoy junta las cues con
  `params["bus"] == id` para parar sus instancias vivas. Pasa a: cue afectada si **algún** send
  apunta al bus borrado.

Regla de drop (decisión del usuario, "lo mejor para la app"): se quita solo el send del bus borrado;
los demás sends de la cue quedan intactos con su nivel. Si era el único send, la cue queda sin envío
(silenciosa) hasta que se le añada otro — veraz y recuperable. No se reasigna a main: reasignar
movería audio a la PA en silencio (peligroso en vivo) y forzaría fusión/dedup con un main existente.
El master de la cue no se toca.

Esto invalida el "Core: ninguno" de una versión previa de este spec: `RemoveBusCommand` es core y
cambia. Es el único cambio de core (el modelo de `Cue`/`params` sigue siendo JSON opaco).

## Backend (seam + real + fake)

El trim pasa de "una ganancia por source" a "una ganancia por (bus, member)".

**Seam (`obs_backend.h`):**
- `set_member_gain(member, gain)` → `set_send_gain(bus, member, gain)`: el trim ahora es por
  (bus, member).
- `set_source_master(member, gain)` nuevo (en el real = `obs_source_set_volume(member)`): separa
  semánticamente el master del trim de send. Es lo que rampan los fades.

**Real (`real_obs_backend.cpp`):**
- `capture_ctx_` pasa de `map<obs_source*, ctx>` a indexado por (bus, member) — clave `pair` o
  `map<member, vector<ctx>>`. Cada attach a un bus crea su `CaptureCtx` propio.
- `CaptureCtx` gana `float gain`. En `on_member_audio`
  (`real_obs_backend.cpp:427`): `final = obs_source_get_volume(source) [master] × ctx->gain
  [send trim]`, en vez de leer solo el volumen del source.
- `attach_to_bus`/`detach_from_bus` ya reciben `(bus, member)`; cambia el indexado del mapa.
  `add_active_child` y la callback de captura se llaman una vez **por bus** (refcount de libobs
  lo soporta, spike confirmado).
- `destroy_bus` quita solo los ctx de ese bus.
- La elección de clock ya es por-`Member` (uno por attach, `real_obs_backend.cpp:312-325`): un source
  clock en un bus y no-clock en otro funciona sin cambios.

**Fake (`fake_obs_backend.h`):** registra sends por (bus, member) con su gain, para que los tests del
host verifiquen "esta cue mandó a A a 1.0 y a B a 0.5" sin OBS.

## Host — cue instances

`audio_cue.cpp` y `video_cue.cpp`:

- `AudioParams`/`aparams` gana `sends: vector<{ std::string bus; float level; }>` y conserva
  `volume` como master. El campo `bus` único desaparece del struct.
- `start()`: por cada send, `resolve(bus)` + `attach_to_bus(bus, member)` +
  `set_send_gain(bus, member, level)`. El master se aplica una vez con
  `set_source_master(member, master)` (0.0 si hay fade-in; el fade rampa el master y todos los
  sends suben proporcionalmente).
- `stop()`: detach de todos los buses del cue.
- `MediaPlayback` (`media_playback.h`) hoy guarda un solo `bus_` y su fade rampa el gain
  por-miembro (`set_member_gain`). Cambia a: guardar la **lista** de buses adjuntos (para detachar
  todos en `stop`), aplicar el master una vez con `set_source_master`, y que el fade
  (`FadeRamp`/`update`/`arm_volume_fade`) rampe el **master**, no un send. Los trims por-bus se fijan
  una vez en el attach y no los toca el fade.
- Send a bus inexistente: `resolve` cae a main con warning (contrato actual, `bus_manager.h:38-40`),
  nunca rompe la cue.
- **Dedup por bus resuelto antes de adjuntar**: si dos sends resuelven al mismo bus (envíos manuales
  al mismo destino, o dos buses inexistentes que caen ambos a main por el fallback), se adjunta uno
  solo — se queda el último. Sin dedup, adjuntar el mismo `(bus, member)` dos veces en el real
  registra dos callbacks de captura y activa el hijo dos veces → el audio del source se suma dos
  veces en ese bus, y la clave `(bus, member)` del `capture_ctx_` colisiona. La UI ya evita añadir
  duplicados (`+` deshabilitado si el bus ya está), pero el fallback a main puede colarlos igual, así
  que la dedup vive en el host, no solo en la UI.

Fades: el mecanismo no cambia. `fade_in` rampa el master 0→1 (cada send sube 0→su nivel
proporcionalmente); `fade_out` rampa el master→0. El control cue con acción fade sigue haciendo
`fade_to("volume", ...)` sobre el master, sin ambigüedad. `default_fade_param` sigue `"volume"` =
master.

## UI — inspector

- Nuevo tipo de propiedad (kind) en el descriptor: `"sends"` (declarativo, el inspector lo honra), en
  lugar del `"bus"` de hoy. En **los dos** cue-types: `audio_cue.cpp:92` y `video_cue.cpp:119`. El
  `default_params` de ambos (`audio_cue.cpp:103`, `video_cue.cpp:139`) cambia de `{"bus": main}` a
  `{"sends": [{"bus": "main", "level": 1.0}]}`. El comentario de kinds válidos en `cue_type.h:23`
  suma `"sends"`.
- Render en `inspector.js`: filas `bus (picker) + fader en dB`, botón `+` para añadir un send
  (default: primer bus no usado; deshabilitado si están todos usados), papelera para quitar la fila.
  "Volume" de arriba sigue siendo el master.
- El picker de bus de cada send usa el `Dropdown` propio (`dropdown.js`), **no `<select>` nativo**:
  el `<select>` nativo corrompe el commit de Preact en el CEF (regla sesión 33; hoy `case "bus"`
  todavía lo usa, `inspector.js:230`, y `case "cue"` ya migró por eso). Los pickers de send se crean
  y destruyen dinámicamente (filas que aparecen/desaparecen), el escenario de máximo riesgo de ese
  bug. Cierra de paso el TODO diferido de migrar los selects del inspector para este campo.
- El fader de cada send reusa el componente `fader` actual, que topa en unity (`inspector.js:165`):
  el trim solo **atenúa** (0 dB máx, nada de ganancia por encima de unity). Coherente con el resto de
  faders del proyecto.
- Trim en dB en la UI, lineal en el modelo (misma conversión que los faders de bus).
- Commit vía `edit_cue` como el resto de params (opacos). Los buses disponibles ya están en el
  snapshot.

## Bridge / snapshot

- Sin comando nuevo: los `sends` viajan dentro de `params` en `edit_cue` y en el snapshot de la cue.
- La lista de buses para los dropdowns ya está en el snapshot.
- La columna Target de la cuelist no cambia.

## Testing

- **Core** (`RemoveBusCommand`, único cambio de core): borrar un bus quita el send a ese bus de cada
  cue (audio, vídeo y cue embebida de botón), deja los demás sends intactos, y el undo los restaura en
  su posición. Reescribir los tests de reasignación que hoy afirman `params["bus"] == main`
  (`test_bus_commands`, `test_action_buttons`) a la semántica de `sends`.
- **Host**:
  - Migración en `audio_params_from_cue` y vídeo: `sends` explícito se respeta; `bus` viejo → un
    send a ese bus a 1.0; ni `sends` ni `bus` → un send a main.
  - Fake backend registra sends por (bus, member) con gain; `audio_cue`/`video_cue` atacan N buses
    con sus trims; `final = master × trim` en la mezcla verificado sobre el fake.
  - `stop()` detacha de todos los buses.
  - Dedup: dos sends al mismo bus (y dos buses inexistentes que caen a main) → un solo attach a ese
    bus con el nivel del último.
- **UI**: sonda CDP offline contra `dev_server` — añadir un send, quitar un send, editar un fader,
  y verificar el `edit_cue` resultante (params con la lista `sends` correcta). Requiere que
  `dev_server` refleje el nuevo tipo de propiedad.
- **Integración**: smoke en OBS real — cue con dos sends a dos buses a niveles distintos, verificar
  audio en ambos y que el master/fade afecta a los dos. Puerta de la parte de audio.

## Decisions closed with recommendation

- Trim en dB en la UI, lineal en el modelo (coherencia con `Bus.volume` y member gain).
- Sin mute/balance por send en v1 (quitar send = borrar fila; ampliable si se pide).
- `default_fade_param` sigue `"volume"` = master (no rompe el control cue ni los fades).
- Nuevo send por defecto = primer bus no usado; `+` deshabilitado si todos los buses están en la
  lista. La UI evita duplicados, pero la dedup autoritativa vive en el host (ver Host — cue instances).
- Picker de bus del send con `Dropdown` propio, no `<select>` nativo (regla CEF sesión 33).
- Fader de send topa en unity: el trim solo atenúa.
- Borrar un bus **quita** el send a ese bus (drop), no lo reasigna a main (evita reruteo silencioso a
  la PA en vivo y fusiones de nivel ambiguas). Decisión del usuario.
