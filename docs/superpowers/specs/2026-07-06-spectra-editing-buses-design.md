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

- El show define una lista de buses: id, nombre, volumen, mute, tracks 1-6, monitoring.
  Se persisten en el show file (contenido artístico, no settings de app).
- Todo show tiene al menos un bus por defecto ("Main"); un show nuevo nace con él.
- Toda cue con audio (audio y vídeo) lleva campo `bus`. Bus inexistente al cargar → cae
  al bus por defecto con warning en el log; nunca `broken` por esto (diseño §5).
- Jerarquía de niveles: volumen de cue (app, fades incluidos) → bus (control en spectra)
  → tracks/monitoring de OBS.

### Mecanismo OBS

- **Audio cue:** el bus es una escena privada persistente en un canal fijo (adquirido del
  pool al cargar el show, liberado al cerrarlo). Las sources de las cues se añaden como
  items de esa escena en vez de ocupar canal propio: N sonidos = 1 canal. Volumen/mute del
  bus = volumen de la escena; tracks/monitoring se fijan en la escena. El volumen por cue
  (con sus fades) sigue en la source miembro.
- **Vídeo cue (bus lógico):** conserva su escena/canal propio (z-order, diseño §2).
  Spectra le aplica el estado del bus: volumen efectivo = volumen de cue × ganancia del
  bus (×0 si mute); tracks/monitoring copiados del bus a su escena. Mismo comportamiento
  para el operador, mecanismo distinto por debajo.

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
  descriptores.
- Cierra el pendiente del TODO "cue sin matriz queda con track_mask 0".
- Show file bumpea a `format_version` 2 con migración: matriz vieja → volumen maestro
  (derivado como hasta ahora) + bus Main.
- `ChannelPool` sin cambios de API: los buses adquieren canales persistentes del mismo
  pool; vídeo/imagen siguen con canal efímero por cue.

## B. Flag de modificado y protocolo de edición

### Flag de modificado (core)

- `UndoStack` gana marcador de guardado: `mark_saved()` / `is_dirty()`. Dirty = la
  posición actual del historial no es la marcada (undo hasta el punto de guardado vuelve
  a "sin modificar").
- Nuevo evento `show_modified_changed` en el `EventBus` + campo `modified` en el
  snapshot. Los cambios de fader de bus (fuera del undo) marcan dirty por vía aparte.

### Comandos nuevos — `POST /api/cmd` (mismo envelope que 3a)

Todos construyen el comando en el hilo del engine, como en 3a.

| Comando | Args | Efecto |
|---------|------|--------|
| `add_cue` | type, location | cue con defaults del cue-type, número auto (siguiente libre), queda seleccionada |
| `remove_cue` | cue_id | para instancias y borra (undoable, `RemoveCueCommand`) |
| `edit_cue` | cue JSON completa | `EditCueCommand` before/after; aplica al próximo start |
| `move_cue` | cue_id, location | reordenar / meter-sacar de groups (`CueLocation` anidada) |
| `renumber` | list_id, start, step | `RenumberCommand` |
| `undo` / `redo` | — | responde el label del siguiente undo/redo para tooltip |
| `add_bus` / `edit_bus` / `remove_bus` | bus | estructurales, undoables; borrar bus reasigna sus cues al default |
| `set_bus_level` | bus_id, volume, mute | en vivo, no undoable |
| `save_show` | path opcional | sin path y show sin ruta → diálogo nativo Save As (patrón open_show de 3a) |
| `new_show` | force opcional | show vacío (1 lista + bus Main); rechazado con cambios sin guardar salvo `force` (la UI confirma antes) |

### Descriptores

`GET /api/descriptors` (con token): descriptors de todos los cue-types registrados, con
su `schema_version` (diseño §2). Se piden una vez por conexión; no van en el snapshot.

### Eventos

- Mutaciones del show (add/remove/edit/move/renumber/buses) → evento `show_changed`; la
  UI re-pide el snapshot. Sin deltas incrementales en 3b: el show serializado es pequeño
  y el patrón resync existe desde 3a.
- Niveles de bus en vivo → evento propio `bus_level`, con throttle como `cue_progress`.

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
vuelve `show_changed`, no al postear (single source of truth = core, 3a).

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

### Autosave

QTimer en el host (hilo Qt) con el intervalo de AppSettings; cada tick postea al engine:
si dirty y hay ruta → `autosave_show`. Show sin ruta no autosalva; el indicador de
modificado cubre el riesgo.

### AppSettings

- Carga en `obs_module_load` desde el config dir del plugin (`obs_module_config_path`),
  JSON vía `app_settings_from_json` (ya implementado).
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
