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
  (TODO futuro); drag&drop en la lista (3c, con el timeline); autoría de cues de fade
  desde la UI (3c) — "fade" no es un cue-type del registry (caso especial del engine) y
  no tiene descriptor: no aparece en el menú Add ni en `/api/descriptors`; una cue fade
  existente muestra solo las pestañas básicas en el inspector.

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
- Jerarquía de niveles: volumen de cue (app, fades incluidos, dentro de la mezcla del
  bus) → máster del bus (fader nativo de OBS, espejado en spectra) → tracks/monitoring
  de OBS por bus.

### Mecanismo OBS (verificado en PoC, sesión 13)

El bus es una **source de audio propia** (`spectra_bus`, registrada por el plugin vía
`obs_register_source`, `OBS_SOURCE_AUDIO`), pública, una por bus del show, en un canal
del pool. Al ser una source de audio normal es **una entrada real del mixer de OBS**:
fader, mute, tracks 1-6 y monitoring los aplica OBS nativamente, sin código nuestro.

- **Miembros:** las sources de las cues se crean privadas (invisibles en el mixer), no
  ocupan canal de salida, y se cuelgan del bus como active children
  (`obs_source_add_active_child`, necesario para que la media decodifique). Su audio
  llega al bus por `obs_source_add_audio_capture_callback` y se re-emite mezclado con
  `obs_source_output_audio`; su salida directa se silencia (`audio_mixers 0` +
  monitoring none). El volumen por cue (con sus fades) se aplica dentro de la mezcla:
  spectra multiplica el volumen de la source miembro al mezclar.
- **Vídeo cue:** conserva su escena/canal propio solo para la imagen (z-order, diseño
  §2); su audio entra al bus por la misma captura que el audio normal (se captura de su
  media source y se silencia la vía directa). Un único mecanismo para todos los
  cue-types con audio: el "bus lógico" queda descartado.
- **Mezcla:** la implementa `RealObsBackend` (buffer por miembro, un miembro como reloj
  o bomba propia; detalle en el plan). La PoC validó el pipeline completo
  captura→mezcla→output con 2 miembros (música mp3 + tono).

**Mecanismo descartado:** escena privada como bus. La PoC demostró que el volumen de una
escena NO escala la mezcla de sus hijos (check 2 fallido) y que la escena no aparece en
el mixer — audio "fantasma" inoperable desde OBS, rechazado por el usuario.

Resultados de la verificación (PoC `/busx`, OBS 32.1.1): entrada única visible en el
mixer por bus con miembros invisibles; mezcla de dos audios; alta de miembro en
caliente sin corte; volumen por miembro en la mezcla interna sin mover el fader; fader
y mute nativos operan sobre la mezcla entera; monitoring nativo; teardown limpio (la
entrada desaparece).

### Costura y componentes host

- **`ObsBackend` gana la costura de bus:** `create_bus` / `destroy_bus` (source-bus en
  canal) / `attach_to_bus` / `detach_from_bus` (miembro: active child + captura +
  silencio de la vía directa) / `set_member_gain` (volumen del miembro dentro de la
  mezcla) / volumen-mute nativos del bus (get/set, para espejo y restauración) /
  `set_source_name` (renombrar un bus renombra su entrada del mixer: el nombre de la
  source se fija al crearla y hay que re-aplicarlo en la reconciliación cuando cambia).
  Hoy no existe nada de esto en la costura (`obs_backend.h:53-84`). El `FakeObsBackend`
  graba membresías, ganancias y estado nativo por bus.
- **`MediaPlayback` gana modo bus** junto al modo canal actual: attach a bus sin
  `pool_.acquire()` (hoy `create` adquiere canal incondicionalmente,
  `media_playback.cpp:16-20`). Los fades pasan a rampear la ganancia del miembro en la
  mezcla (`set_member_gain`) en vez del volumen de source (`media_playback.h:41-56`).
  Vídeo/imagen conservan el modo canal para lo visual; el audio del vídeo se adjunta al
  bus con la misma costura.
- **`BusManager` (host, hilo del engine):** reconcilia show ↔ OBS. Se suscribe al
  `EventBus` (los listeners corren en el hilo del engine, `events.h:61-64`) y en
  `show_loaded`/`show_edited` **diffea** la lista de buses del show contra las
  source-bus vivas (N pequeño) — necesario porque los comandos solo tocan `Show&`
  (`commands.h:17-18`) y no pueden tocar el backend. Crea/destruye source-buses,
  adquiere/libera sus canales y aplica el estado persistido (volumen, mute, tracks,
  monitoring) al crearlas; cubre también undo/redo de comandos de bus.
- **Pool agotado al crear un bus** (show con más buses que canales libres): el bus queda
  sin source, warning en el log, y las cues que arranquen por él fallan a `broken`
  por la vía existente de exhaustión (plan 2). El show sigue (diseño §5).
- **Borrar un bus (o su redo) con cues sonando por él: para esas instancias primero**,
  regla existente "borrar una cue detiene sus instancias primero" (diseño §1). El undo
  restaura el bus, no la reproducción (el transporte no se deshace).

### Control (decisión del usuario, sesión 13)

- **Máster del bus = fader nativo del mixer de OBS.** El operador lo maneja en OBS como
  cualquier entrada (y decide tracks/monitoring para rutear a distintas salidas). Las
  automatizaciones del show (fades, panic) nunca conducen el máster: trabajan por cue
  dentro de la mezcla.
- **El panel de buses de spectra espeja el máster** (señal de volumen/mute de la source
  → evento `bus_level`; mover el fader en spectra escribe el volumen nativo). Ambas
  superficies quedan sincronizadas las mueva quien las mueva.
- Ediciones estructurales de bus (crear, renombrar, borrar) = comandos undoables. El
  movimiento de fader no entra en el historial de undo (como el transporte), pero sí se
  persiste: **al guardar, el estado nativo de cada source-bus (volumen, mute, tracks,
  monitoring) se lee y se escribe en el show**; al cargar, se re-aplica. Un cambio
  nativo hecho en OBS marca dirty vía el espejo (`set_external_dirty`).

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
  pool (vía `BusManager`); vídeo/imagen siguen con canal efímero por cue para lo
  visual. **Las audio cues dejan de consumir canales del pool**: sus sources son
  miembros privados del bus, sin canal. La presión sobre el pool baja drásticamente
  (20 sonidos simultáneos = 0 canales extra).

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
| `add_cue` | type, location | cue con defaults del cue-type, número auto, queda seleccionada. Rechaza `"fade"` (sin cue-type registrado; autoría en 3c) |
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

- **Flujo de `set_bus_level`** (no es un `Command`): el handler escribe el volumen/mute
  **nativo** de la source-bus vía backend. La señal de volumen de OBS dispara el espejo
  (una sola vía para spectra y para el fader del mixer): emite `bus_level` y marca
  `set_external_dirty()`. El show no se muta en vivo: al guardar se lee el estado
  nativo de cada bus (sección A, Control).
- **Defaults y numeración de `add_cue`:** `CueType` gana `virtual nlohmann::json
  default_params()` (hoy no existe mecanismo, `cue_type.h:63-74`, y `Cue::make` deja
  `params` vacío). Número auto = mayor número del SHOW entero (a cualquier
  nivel de anidamiento y en todas las listas: el número es único por show, calcularlo
  por lista podría colisionar entre listas) + 1. Una cue nueva sin target queda `broken`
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
  hasta el primer comando), `show_path` (ruta de sesión; el transporte deriva de ella
  el nombre mostrado).
- `bus_levels`: niveles nativos ACTUALES (volumen/mute) por bus, leídos del backend al
  componer el snapshot. El `volume` persistido en `show.buses` es el del último
  load/save: si el operador movió el fader en OBS, una UI que (re)conecta pintaría el
  valor viejo hasta el siguiente `bus_level`. La UI arranca su espejo de `bus_levels`.

## C. UI de edición

### Inspector

Panel sobre la cue seleccionada, dos zonas:

- **Pestañas básicas** (fijas, toda cue): identidad (número, nombre, notas, color),
  tiempos (pre-wait, duration override, post-wait), next action, política de retrigger,
  armed; en cues grupo, además el selector de modo de grupo (mutable tras crear, vía
  `edit_cue` como cualquier campo).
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
añadir/borrar. El fader postea `set_bus_level` con throttle en el envío. **Mapping del
fader: cúbico, el mismo que usa el mixer de OBS** (posición = raíz cúbica del volumen
lineal): así la posición del fader coincide en ambas superficies, no solo el valor.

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
show del transporte (3a) pasa a derivarse de él. El campo `name` del show file queda
como dato derivado sin editor propio (se conserva al serializar; ninguna superficie lo
edita en 3b).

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
  extendido con buses (membresías attach/detach, ganancias por miembro, estado nativo
  por bus, orden de operaciones); audio de vídeo adjunto al bus.
- **UI:** validación en navegador contra `host/tools/dev_server.py` extendido con el
  protocolo nuevo.
- **Smoke-test OBS:** el pipeline de la source-bus ya quedó validado en PoC (sección A);
  el checklist cubre la impl real: bus visible en mixer con miembros invisibles, mezcla
  con fades por cue, espejo fader OBS ↔ panel spectra, edición end-to-end, save/reload
  (estado nativo del bus persiste), autosave, recovery, migración de un show v1 real
  (test-show.spectra).
- Limitación conocida: cambiar sample rate/canales en la config de audio de OBS con
  buses vivos deja obsoleta la tasa capturada por la mezcla; OBS pide reinicio para ese
  cambio en la práctica. Documentada, sin código en 3b.
