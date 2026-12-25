---
created: 2026-07-12
source: código real leído en sesión 37 (no los planes)
---

# Backend de spectra — referencia

Mapa del backend del host para consulta rápida. Cada afirmación se rastrea a un
archivo del repo. Verificado contra el código, no contra los planes.

> Referencia interna de arquitectura (capas, hilos, wiring). La **API pública de
> control** del bridge (rutas completas, todos los comandos de `/api/cmd`, eventos
> SSE, ejemplos) vive en `../documentation/control-api.md` — usar esa como fuente
> para la superficie de control.

## Capas

| Capa | Dónde | Qué hace |
|------|-------|----------|
| Core (motor) | `core/` (`spectra::`) | Modelo de show, engine de cues, comandos/undo, serialización. Sin OBS ni Qt. |
| Host | `host/` (`spectra::host::`) | Cue-types reales, bridge HTTP, buses de audio, seam a libobs. |
| Seam a OBS | `ObsBackend` (interfaz) | Frontera pura: el core y los tests nunca ven libobs. |
| UI | `host/data/ui/` | Panel web (Preact/htm) servido por el bridge, corre en el dock CEF. |

El seam `ObsBackend` tiene dos implementaciones: `RealObsBackend` (libobs, solo
plugin) y `FakeObsBackend` (`host/tests/fake_obs_backend.h`, graba llamadas y
simula tiempo/fin de media para los tests).

## Lo que depende del sistema

Cada pieza tiene una interfaz común y un archivo por sistema, elegido en `host/CMakeLists.txt`:

| Pieza | Windows | macOS |
|-------|---------|-------|
| Puerto serie (`serial_device.h`) | `serial_device_win.cpp` | `serial_device_posix.cpp`, `serial_ports_mac.cpp` |
| Procesos hijos si OBS se cae (`child_guard.h`) | `child_guard_win.cpp` | `child_guard_posix.cpp` |

`RealSerialPort` (hilos, cola y avisos) es común. MIDI lo resuelve RtMidi con una definición por sistema.
Lo de macOS no se ha compilado todavía en un Mac.

## Hilos

- **Engine thread**: `EngineThread` corre su propio loop y tiquea cada ~5 ms
  (`plugin_main.cpp:129`). Todo lo que toca el engine se encola con `post()`.
  Los comandos del bridge, los listeners del `EventBus` y el `BusManager` corren
  aquí.
- **Qt/OBS main thread**: dueño del `BridgeServer` (transporte), timer de
  autosave, dock CEF, hotkeys. Solo mueve bytes y salta de hilo.
- El `EventBus` es thread-safe (`events.h:69-99`): el engine emite, el bridge se
  suscribe desde su hilo; `emit` copia los listeners bajo lock y los llama fuera.

## ObsBackend (el seam)

`host/include/spectra_host/obs_backend.h`. Todo lo que los cue-types necesitan de
OBS, sin exponer libobs. Grupos de operaciones:

- **Media**: `create_media_source` (con callback `on_ended`), `release_source`,
  `set_output_channel` (null limpia), `media_restart`, `seek_media` (solo seguro
  con la fuente en pausa: el seek con media sonando dispara el detector de EOF),
  `set_volume`, `set_audio_mixers`, `set_monitoring`, `pause_backing`/
  `resume_backing`, `media_time`, `probe_duration` (sin reproducir).
- **Visual** (vídeo/imagen): `create_image_source`, `set_geometry`,
  `set_opacity`. El backend envuelve la fuente en escena privada + item +
  `color_filter_v2`; el handle sigue siendo la fuente interna. Orden:
  `set_geometry` ANTES de `set_output_channel`.
- **Buses**: `create_bus` (callback `on_level`), `destroy_bus`, `attach_to_bus`/
  `detach_from_bus`, `set_member_gain` (volumen por-cue dentro del mix; los fades
  rampean esto, nunca el fader del bus), `bus_volume`/`set_bus_volume`,
  `bus_mute`/`set_bus_mute`, `bus_balance`/`set_bus_balance` (-1..+1, aplicado
  dentro del mix del bus), `audio_mixers`/`monitoring` (read-back al guardar),
  `set_source_name` (renombrar el bus renombra su entrada de mixer).

`SourceHandle` = puntero opaco (`void*`); null = sin fuente.

### RealObsBackend

`host/src/real_obs_backend.{h,cpp}`. El único componente que toca libobs.
Mecanismos validados en la PoC (`docs/archive/poc-resultados.md`).

- **Mix de buses por callback de audio**: cada bus es una fuente `spectra_bus`
  (tipo registrado con `register_bus_source()`, `OBS_SOURCE_AUDIO`). Los miembros
  son fuentes privadas cuyo audio llega al bus por callbacks de captura; se
  silencia el camino directo (mixers 0, monitoring none). El **clock member**
  conduce el mix desde su callback de audio, sobre el reloj real de OBS
  (`ad->timestamp`/`ad->frames`), así no hace falta hilo de bombeo por wall-clock
  y OBS no ve drift de timestamp. `balance` es atomic, leído en el hilo de audio.
- **Probe cache**: `probe_cache_` (file → duración); el snapshot no puede
  re-probear (spec).

## ChannelPool

`host/include/spectra_host/channel_pool.h`. Pool dinámico sobre un rango
configurable de canales de salida. OBS comparte los 64 canales (0 = main); el
agotamiento es condición normal y sobrevivible. Rango de `AppSettings`
(`pool_lo`/`pool_hi`).

## BusManager

`host/include/spectra_host/bus_manager.h`. Reconcilia la lista de buses del show
contra los source-buses vivos. Como los comandos solo ven `Show&`, en
`show_loaded`/`show_edited` hace diff y crea/destruye buses, adquiere/libera sus
canales de pool y aplica el estado persistido. Corre en el engine thread.

- `resolve(bus_id)`: handle del bus para una cue que va a arrancar; id
  desconocido cae al main con warning (nunca rompe una cue).
- `set_level(bus_id, volume?, mute?, balance?)`: aplica al bus nativo.
- `sync_native_to_show(show)`: al guardar, lee volumen/mute/balance/tracks/
  monitoring nativos de vuelta al show (los faders viven en OBS, el show los
  aprende al guardar).
- `live_levels()`: niveles nativos actuales para el snapshot.

## Cue-types registrados

Registro en `plugin_main.cpp:124-128` (`obs_module_post_load`):

| id | Clase | Notas |
|----|-------|-------|
| `audio` | `AudioCueType` | Reproduce en un bus (`params.bus`). |
| `video` | `VideoCueType` | Media visual: canal del pool + geometría. |
| `image` | `ImageCueType` | Imagen fija sobre programa. |
| `control` | `ControlCueType` | Metadata-only, sin media propia. Acción sobre otra cue: fade/start/stop/pause/resume (`begin_control` en el engine). |

Cue-types propios y de terceros se registran por la misma API
(`CueTypeRegistry::register_type`, `cue_type.h:78-99`) — hoy es el único eje de
extensibilidad de terceros.

### Contrato CueType

`core/include/spectra/cue_type.h`. `CueType` (core → plugin):

- `id()`, `descriptor()` (campos del inspector, `PropertyDescriptor`),
  `validate(cue)` (falso marca la cue broken), `duration_of(cue)` (para display,
  sin cargar media; nullopt = indefinido), `default_params()` (params de una cue
  recién añadida), `create_instance(cue, callbacks)` (= "load").
- `CueInstance` (una reproducción viva): `start`/`stop`/`pause`/`resume`/
  `fade_to`/`update(engine_now)`/`duration()`. El engine puede tener varias por
  cue (retrigger "new instance").
- `CueTypeCallbacks` (plugin → core): `on_finished` (sin él, "trigger after end"
  no funciona), `on_progress(progress, position)`, `on_error(message)`.

`PropertySpec.kind` ∈ `number | bool | string | enum | file | bus`; `extra` lleva
lo específico del kind. El core nunca interpreta `key`.

## Bridge (transporte + protocolo)

Transporte: `BridgeServer` (`host/src/bridge_server.{h,cpp}`), QTcpServer en
`127.0.0.1`, puerto **efímero**. Solo mueve bytes y salta de hilo; todas las
decisiones de protocolo viven en módulos puros `bridge_*`.

### Rutas HTTP

`host/include/spectra_host/bridge_routes.h`, enum `Route`:

| Ruta | Método | Token | Qué |
|------|--------|-------|-----|
| `/…` (estático) | GET | no | UI desde `ui_root`, confinado (anti path-escape); `/` → index.html. |
| `/api/cmd` | POST | header `X-Spectra-Token` | Ejecuta un comando. |
| `/api/snapshot` | GET | header `X-Spectra-Token` | Documento de resync completo. |
| `/api/events` | GET | `?token=` | SSE (EventSource no pone headers). |
| `/api/descriptors` | GET | header `X-Spectra-Token` | Descriptores de todos los cue-types (1 vez por conexión). |

Seguridad: header `Host` debe ser `127.0.0.1[:port]` (anti DNS-rebinding). El
token se inyecta en el HTML (`__SPECTRA_TOKEN__` → `window.SPECTRA_TOKEN`); los
estáticos no lo necesitan (same-origin).

### Comandos

`apply_command` (`bridge_commands.cpp`), corre EN EL ENGINE THREAD. `ok=true` =
aceptado y ejecutado; los resultados viajan como eventos (la UI nunca asume
éxito). Ningún exception escapa la capa de protocolo.

Transporte (sin args): `go`, `panic`, `pause`, `resume`, `undo`, `redo`.

Cues: `select`, `stop_cue`, `play_cue`, `pause_cue`, `resume_cue`, `add_cue`,
`remove_cue`, `edit_cue`, `move_cue`, `renumber`.

Show (mitad de diálogo en el transporte): `new_show`, `save_show`, `open_show`,
`pick_file`, `import_media`.

Buses: `add_bus`, `edit_bus`, `remove_bus`, `set_bus_level`.

Action buttons: `set_button` (assign_ref/create/move/remove/set_key),
`set_button_grid` (filas/cols/páginas).

### Snapshot y descriptores

`bridge_snapshot.h`. `snapshot_json(engine, session?, buses?)`: documento de
resync completo, compuesto en el engine thread. Incluye el show, estado vivo,
duraciones/naturals de cues (incluidas owned cues de botones), `button_layout` y
niveles de bus. `descriptors_json(registry)`: descriptores de cada cue-type;
inmutable tras el arranque, se compone en cualquier hilo.

### Eventos (SSE)

`core/include/spectra/events.h`, `EventType`: `cue_started`, `cue_stopped`,
`cue_finished`, `cue_progress`, `cue_broken`, `cue_error`, `cue_paused`,
`cue_resumed`, `playhead_moved`, `transport_paused`, `transport_resumed`,
`panic`, `show_edited`, `show_loaded`, `show_modified_changed`, `bus_level`.

`show_edited` es el que dispara el resync de la UI (fetch de `/api/snapshot`).
`cue_progress` se reenvía con throttle (`ProgressThrottle`).

## Wiring y ciclo de vida

`plugin_main.cpp`:

- `obs_module_load`: `register_bus_source()` (antes de crear ningún bus) + log.
- `obs_module_post_load`: lee `settings.json` del config dir (ausente → escribe
  defaults autodocumentados) → crea `ChannelPool`, `BusManager`, registra los 4
  cue-types, arranca `EngineThread`, suscribe telemetría al `EventBus` (loguea
  eventos salvo `cue_progress`), arranca `BridgeServer`, registra 5 hotkeys
  frontend ("Spectra: GO/PANIC/PAUSE toggle/Select previous/next cue"), monta el
  dock CEF apuntado a la URL del bridge, arranca el timer de autosave.
- `obs_module_unload`: **orden crítico** (contrato de vida del BridgeServer) —
  `bridge->shutdown()` (sockets + suscripción abajo) → `engine.reset()` (join; un
  post en vuelo que capturó bridge/buses aún los encuentra vivos) → `delete
  bridge` → `buses.reset()` → `pool.reset()`.

Estado del proceso: singletons en `namespace {}` (`g_registry`, `g_bus`,
`g_backend`, `g_pool`, `g_buses`, `g_engine`, `g_settings`, `g_session`,
`g_bridge`, timer y hotkeys).

## Notas de precisión (verificadas)

- Endpoint de comandos: `/api/cmd` (no `/api/command`); header `X-Spectra-Token`
  (no `Authorization: Bearer`).
- El puerto del bridge es efímero: sacarlo de la URL del target CDP / del log de
  OBS, nunca asumir uno fijo.
- Ningún `<select>` nativo nuevo en el panel (el CEF de OBS corrompe el commit de
  Preact); usar `dropdown.js` (regla de proyecto, sesión 33).
