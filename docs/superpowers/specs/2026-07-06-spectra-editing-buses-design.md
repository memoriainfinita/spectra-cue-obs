---
created: 2026-07-06
plan: 3b
supersedes: diseno.md §1b (matriz de niveles por cue → buses de audio)
---

# Plan 3b — Edición + buses de audio (diseño)

Extiende `docs/diseno.md` §1 (edición), §3 (persistencia), §4 (inspector) y el spec de 3a
(`2026-07-06-spectra-bridge-ui-design.md`). Decisiones del brainstorming de sesión 13.

## Alcance

- Buses de audio persistentes (decisión del usuario: dentro de 3b, no slice aparte).
- Inspector por descriptores, alta/baja/orden de cues, undo/redo en UI.
- Open/save/save-as/new con indicador de modificado, autosave y recovery.
- AppSettings cargados desde el config dir de OBS.
- Fuera de alcance: timeline, cart, relink (3c); control externo (plan 4); UI de settings
  (TODO futuro); drag&drop en la lista (3c, con el timeline).

## A. Buses de audio persistentes

Motivación (usuario): hoy cada sonido adquiere un canal OBS efímero del pool; 20 sonidos
simultáneos = 20 entradas fugaces, inoperable. Un bus es un canal de audio persistente al
que se asignan varias cues; el operador lo mutea/rutea como una unidad, y la app mantiene
sus propios volúmenes por cue aparte de los controles de OBS.

### Modelo

- El show define una lista de buses. **Dónde vive:** en el `Show` del core (los comandos
  de bus son undoables y `Command::apply/revert` solo ve `Show&`), pero con el routing
  opaco: el core conoce id, nombre, volumen y mute; tracks/monitoring van en un campo
  `routing` JSON que el core no interpreta (mismo trato que `params` de cue, `cue.h:79` —
  el core sigue sin saber qué es OBS).
- Se persisten en el show file (contenido artístico, no settings de app).
- Todo show tiene al menos un bus por defecto (id fijo `main`, nombre editable "Main");
  un show nuevo nace con él. **El bus por defecto no se puede borrar** (el protocolo
  rechaza `remove_bus` sobre él): es el destino de las reasignaciones y del fallback.
- Toda cue con audio (audio y vídeo) lleva campo `bus`. Bus inexistente al cargar → cae
  al bus por defecto con warning en el log; nunca `broken` por esto (diseño §5).
- **El routing por cue desaparece del todo:** `monitoring` y la máscara de tracks dejan
  de ser parámetros de cue (hoy en los descriptores de audio y vídeo,
  `audio_cue.cpp:91`, `video_cue.cpp:112`); son propiedad del bus. Al migrar, el
  `monitoring` legacy de la cue se ignora; el bus Main nace con el
  `default_monitoring` de AppSettings y tracks 1-6 activados.
- Jerarquía de niveles: volumen de cue (app, fades incluidos) → bus (control en spectra)
  → tracks/monitoring de OBS.

### Mecanismo OBS

- **Audio cue:** el bus es una escena privada persistente en un canal fijo (adquirido del
  pool al cargar el show, liberado al cerrarlo). Las sources de las cues se añaden como
  items de esa escena en vez de ocupar canal propio: N sonidos = 1 canal. Volumen/mute del
  bus = volumen de la escena; tracks/monitoring se fijan en la escena. El volumen por cue
  (con sus fades) sigue en la source miembro (verificado: `MediaPlayback` conserva
  `handle_` tras el attach, `media_playback.h:34-41`; OBS aplica volumen por source).
- **Vídeo cue (bus lógico):** conserva su escena/canal propio (z-order, diseño §2).
  Spectra le aplica el estado del bus: volumen efectivo = volumen de cue × ganancia del
  bus (×0 si mute); tracks/monitoring copiados del bus a su escena. Mismo comportamiento
  para el operador, mecanismo distinto por debajo.

### Costura y componentes host (hallazgos del revisor)

- **`ObsBackend` gana la costura de bus:** `create_bus_scene` / `destroy_bus_scene` /
  `add_to_bus` / `remove_from_bus` + volumen/tracks/monitoring sobre el handle de bus.
  Hoy no existe API de escena en la costura (`obs_backend.h:53-84`). El `FakeObsBackend`
  graba items, volumen de escena y orden de operaciones.
- **`MediaPlayback` gana modo bus** junto al modo canal actual: attach a escena-bus sin
  `pool_.acquire()` (hoy `create` adquiere canal incondicionalmente,
  `media_playback.cpp:16-20`). Vídeo/imagen conservan el modo canal.
- **Composición de volumen:** `MediaPlayback` guarda `cue_volume` (lo que rampan los
  fades) y lo escribe multiplicado por la ganancia del bus. Hoy los fades escriben
  volumen absoluto (`media_playback.h:41-56`); pasa a `set_volume(cue_volume)` →
  `escribe(cue_volume × bus_gain × !mute)`.
- **`BusManager` (host, hilo del engine):** posee un `BusState` compartido por bus
  (volumen, mute, tracks, monitoring). Las instancias vivas reciben un
  `shared_ptr<const BusState>` al crearse y **leen la ganancia en cada `update()`**
  (pull en el tick, sin push a instancias): un cambio de fader muta el `BusState` y el
  siguiente tick lo aplica, tanto a items de escena-bus (audio: además el volumen de la
  escena) como a buses lógicos (vídeo). `BusManager` reconcilia show ↔ OBS: se suscribe
  al `EventBus` (los listeners corren en el hilo del engine, `events.h:61-64`) y en
  `show_loaded`/`show_edited` **diffea** la lista de buses del show contra sus escenas
  vivas (N pequeño) — necesario porque los comandos solo tocan `Show&`
  (`commands.h:17-18`) y no pueden tocar el backend. Crea/destruye escenas,
  adquiere/libera canales y re-aplica niveles; cubre también undo/redo de comandos de bus.
- **Pool agotado al crear un bus** (show con más buses que canales libres): el bus queda
  sin escena, warning en el log, y las audio cues que arranquen por él fallan a `broken`
  por la vía existente de exhaustión (plan 2). El show sigue (diseño §5). Los buses
  lógicos (vídeo) no consumen canal de bus y no se ven afectados.
- **Borrar un bus (o su redo) con cues sonando por él: para esas instancias primero**,
  regla existente "borrar una cue detiene sus instancias primero" (diseño §1). El undo
  restaura el bus, no la reproducción (el transporte no se deshace).

### Control

- Fader, mute y routing por bus en la UI de spectra (panel de buses). Decisión del
  usuario: control desde spectra; visibilidad en el mixer nativo de OBS pendiente de lo
  que muestre la verificación técnica.
- Cambios de fader en vivo: comandos del bridge, aplican al momento también sobre lo que
  suena (a diferencia de los parámetros de cue, que aplican al próximo start, diseño §1).
- Ediciones estructurales de bus (crear, renombrar, borrar, routing) = comandos
  undoables. El movimiento de fader no entra en el historial de undo (como el
  transporte), pero sí se guarda con el show y marca dirty.

### Verificación técnica previa (gate del plan, estilo PoC ronda 3)

Escena privada persistente en canal con 2+ media sources dentro. Comprobar:

1. Mezcla audible de varias sources simultáneas.
2. Volumen de la escena escala la mezcla.
3. Volumen por source miembro sigue operativo (fades).
4. Tracks/monitoring fijados en la escena aplican a la mezcla.
5. Alta/baja de items con otras sources sonando no interrumpe.
6. Qué ve el mixer de OBS con este montaje (informa la decisión de visibilidad).

Si algo falla, se rediseña el mecanismo antes de escribir el plan.

### Consecuencias sobre lo existente

- El routing deja de vivir en la cue: los params de audio/vídeo pierden la matriz de
  niveles y ganan `bus` + `volume` (maestro por cue). El kind `matrix` desaparece de los
  descriptores (`audio_cue.cpp:87`, `video_cue.cpp:111`, comentario en `cue_type.h:23`).
- Cierra el pendiente del TODO "cue sin matriz queda con track_mask 0": el routing lo da
  el bus; una cue migrada sin matriz queda con `volume` 1.0 + bus Main.
- **Migración v1→v2 sin hook en el core** (el core nunca interpreta `params`,
  `cue.h:79`): la migración estructural del core (`show_io.cpp:125-134`, encadenable)
  solo bumpea versión y añade la sección `buses` con el bus Main si falta. Los `params`
  viejos los migran los parsers de cada cue-type: `parse_audio_params` acepta el formato
  legacy `levels` (deriva volumen maestro como hoy, `audio_params.cpp:29-43`) y asigna
  bus Main; al primer `edit_cue` se reescriben en formato nuevo.
- `ChannelPool` sin cambios de API: los buses adquieren canales persistentes del mismo
  pool (vía `BusManager`); vídeo/imagen siguen con canal efímero por cue.

## B. Flag de modificado y protocolo de edición

### Flag de modificado (core)

- `UndoStack` gana marcador de guardado posicional (`mark_saved()`) + flag pegajoso
  `set_external_dirty()` para mutaciones fuera del historial (fader de bus).
  `is_dirty()` = posicional OR flag; `mark_saved()` limpia ambos. Asimetría asumida:
  tras mover un fader, deshacer hasta el punto de guardado NO vuelve a "sin modificar"
  (el nivel de bus no está en el historial).
- El Engine detecta las transiciones (compara `is_dirty()` antes/después en cada vía:
  comando, undo/redo, fader, load, new, save) y emite `show_modified_changed`. Load,
  new y save resetean dirty y emiten el evento. Campo `modified` en el snapshot.

### Comandos nuevos — `POST /api/cmd` (mismo envelope que 3a)

Todos construyen el comando en el hilo del engine, como en 3a.

| Comando | Args | Efecto |
|---------|------|--------|
| `add_cue` | type, location | cue con defaults del cue-type, número auto, queda seleccionada |
| `remove_cue` | cue_id | para instancias y borra (undoable, `RemoveCueCommand`) |
| `edit_cue` | cue JSON completa | `EditCueCommand` before/after; aplica al próximo start |
| `move_cue` | cue_id, location | reordenar / meter-sacar de groups (`CueLocation` anidada) |
| `renumber` | list_id, start, step | `RenumberCommand` |
| `undo` / `redo` | — | responde los labels siguientes de undo/redo para tooltip |
| `add_bus` / `edit_bus` / `remove_bus` | bus | estructurales, undoables |
| `set_bus_level` | bus_id, volume, mute | en vivo, no undoable |
| `pick_file` | filters | diálogo nativo de archivo en el hilo Qt; responde la ruta en `data` (o cancelled). Lo usa el kind `file` del inspector |
| `save_show` | path opcional | sin path y show sin ruta → diálogo nativo Save As (patrón open_show de 3a) |
| `new_show` | force opcional | show vacío (1 lista + bus Main); rechazado con cambios sin guardar salvo `force` (la UI confirma antes) |

- **Flujo de `set_bus_level`** (no es un `Command`): el handler, en el hilo del engine,
  muta el bus en `show()`, muta el `BusState` del `BusManager`, marca
  `set_external_dirty()` y emite `bus_level`. Así el nivel queda listo para el save y
  aplicado en vivo en el mismo paso.
- **Defaults y numeración de `add_cue`:** `CueType` gana `virtual nlohmann::json
  default_params()` (hoy no existe mecanismo, `cue_type.h:63-74`, y `Cue::make` deja
  `params` vacío). Número auto = mayor número de la lista (a cualquier nivel de
  anidamiento; el número es único por show) + 1. Una cue nueva sin target queda `broken`
  hasta que el usuario le asigne archivo: correcto, el inspector es el paso siguiente
  natural.
- **Validación de `edit_cue`:** número duplicado → `{"ok": false}` (detección con
  `Show::duplicate_numbers`, `show.h:53`); el tipo de la cue es inmutable por `edit_cue`
  (cambiar de tipo = borrar y crear).
- **`remove_bus` undoable de verdad:** el comando captura en `apply` el mapa
  cue_id→bus de las cues reasignadas al default y lo restaura en `revert` (patrón
  `RemoveCueCommand`, `commands.h:42-47`).
- **`open_show` gana el mismo guard que `new_show`** (`force` + check de dirty en el
  engine): el flujo 3a carga incondicionalmente y resetea el undo stack
  (`engine.cpp:561`); confiar solo en la confirmación de la UI deja el comando sin red.
- **Respuestas con payload:** `CommandResult` (hoy `{ok, error}`,
  `bridge_commands.h:12-15`) gana campo opcional `data` mergeado en `result_json`. Los
  comandos corren en el hilo del engine antes de responder (`bridge_server.cpp:141-151`),
  así que undo/redo pueden responder sus labels; se actualiza la prosa del contrato de 3a
  ("ok = aceptado") para reflejar que algunos comandos responden resultado.

### Descriptores

`GET /api/descriptors` (con token): descriptors de todos los cue-types registrados, con
su `schema_version` (diseño §2). Se piden una vez por conexión; no van en el snapshot.
Requiere: iteración en `CueTypeRegistry` (hoy solo `find()`, `cue_type.h:77-91`),
serialización `PropertyDescriptor`→JSON y ruta nueva en `route_request`
(`bridge_routes.cpp:19-33`).

### Eventos

- Mutaciones del show → **se reutiliza `show_edited`**, que ya existe y ya se emite en
  update_cue/remove_cue/execute_command/undo/redo (`events.h:27`,
  `engine.cpp:570-618`); la UI re-pide el snapshot al recibirlo. Sin deltas
  incrementales en 3b: el show serializado es pequeño y el patrón resync existe desde 3a.
- Niveles de bus en vivo → evento nuevo `bus_level`, con throttle como `cue_progress`
  (extender `ProgressThrottle`, hoy solo trata `cue_progress`, `bridge_events.cpp:21-27`,
  a clave por bus). `Event` es cue-céntrico (`events.h:51-59`): gana campos para
  bus_id/volume/mute (añadir `EventType` es seguro: `event_type_name` exhaustivo,
  `sse_frame` genérico).

### Snapshot (delta sobre 3a)

- `show` incluye la sección `buses` (via `show_to_json`, `show_io.cpp:190-210`).
- Campos nuevos: `modified`, labels iniciales de undo/redo (existen
  `next_undo()/next_redo()`, `commands.h:118-119`; sin esto los tooltips están vacíos
  hasta el primer comando).

## C. UI de edición

### Inspector

Panel sobre la cue seleccionada, dos zonas:

- **Pestañas básicas** (fijas, toda cue): identidad (número, nombre, notas, color),
  tiempos (pre-wait, duration override, post-wait), next action, política de retrigger,
  armed.
- **Pestañas del cue-type**, generadas del descriptor. Widget por `kind`: `number`
  (input con min/max del `extra`), `bool` (checkbox), `string`, `enum` (select), `file`
  (ruta + botón de diálogo nativo vía bridge, como open_show), `bus` (kind nuevo: select
  poblado con los buses del show). Kind desconocido (cue-type de terceros) → el campo se
  muestra como JSON de solo lectura; el inspector nunca rompe.

Commit por campo (blur/enter → `edit_cue` con la cue completa). La UI repinta cuando
vuelve `show_edited`, no al postear (single source of truth = core, 3a).

### Cue list

- Toolbar: Add (menú con los cue-types registrados + Group con selector de modo), Delete
  (confirmación si la cue suena), subir/bajar, mover dentro/fuera de groups.
- Renumber como acción de lista (diálogo start/step).
- Atajos: Ctrl+Z / Ctrl+Shift+Z, Delete. Labels de undo/redo en tooltips.

### Panel de buses

Lista de buses: fader (dB), mute, checkboxes tracks 1-6, monitoring, renombrar,
añadir/borrar. El fader postea `set_bus_level` con throttle en el envío.

## D. Ciclo de archivo, autosave y AppSettings

### Open/save/new

- Botones New / Open / Save / Save As en el transporte. Save con ruta conocida guarda
  directo; sin ruta → diálogo.
- Open y New con cambios sin guardar → la UI confirma: guardar y seguir / descartar /
  cancelar.
- Al abrir, si `has_newer_autosave` (show_io.h, ya implementado) → diálogo de recovery:
  restaurar autosave o abrir el guardado (diseño §3; mecanismo sin UI hasta ahora).
  **Un show restaurado del autosave nace dirty** (`set_external_dirty()`: difiere del
  archivo guardado; el indicador de modificado y el Save lo reflejan).

### Ruta del show abierto

Hoy no existe en ninguna capa: `Show` no tiene path (`show.h:35-40`), `Engine` tampoco,
y `open_show_on_engine` descarta la ruta tras cargar (`bridge_commands.cpp:47-54`).
Se introduce un **estado de sesión del host** (ruta actual, propiedad del hilo del
engine, mutado solo por posts de los handlers de open/save/save-as/new). El nombre de
show del transporte (3a) pasa a derivarse de él.

### Autosave

QTimer en el host (hilo Qt) con el intervalo de AppSettings; cada tick postea al engine:
si dirty y hay ruta en el estado de sesión → `autosave_show`. Show sin ruta no
autosalva; el indicador de modificado cubre el riesgo.

### AppSettings

- Carga en `obs_module_post_load` — ahí vive toda la inicialización (pool, cue-types,
  engine; `plugin_main.cpp:79-86`) — antes de crear el pool. `panic_fade` se aplica con
  un post al engine (`engine.h:62`). JSON del config dir del plugin
  (`obs_module_config_path`) vía `app_settings_from_json` (ya implementado).
- Archivo ausente → defaults actuales y se escribe el archivo con defaults
  (autodocumentado).
- Aplica: rango del pool, panic fade, intervalo de autosave, monitoring por defecto.
- Sin UI de settings en 3b; se editan en el JSON (TODO futuro).

## Testing (diseño §6)

- **Core:** dirty flag (marcador con undo/redo cruzando el punto de guardado), comandos
  de bus, migración format_version 1→2, con reloj falso.
- **Host sin OBS/Qt:** protocolo nuevo completo contra Engine real + `FakeObsBackend`
  extendido con buses (escena-bus grabada: items añadidos/quitados, volumen de escena,
  orden de operaciones); bus lógico de vídeo (volumen efectivo, copia de routing).
- **UI:** validación en navegador contra `host/tools/dev_server.py` extendido con el
  protocolo nuevo.
- **Smoke-test OBS:** checklist con la verificación técnica de la escena-bus (sección A)
  como primer ítem bloqueante; después edición end-to-end, save/reload, autosave,
  recovery, migración de un show v1 real (test-show.spectra).
