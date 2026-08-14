# Spectra — Action Buttons (diseño)

Fecha: 2026-07-11 · Sesión 29

## Objetivo

Superficie de botones disparadores del show (antes "cart" en jerga QLab; renombrado a
**Action Buttons** por decisión del usuario). Cada botón dispara una cue con `play_cue`.
Un botón puede **referenciar** una cue de una cue list o **poseer su propia cue** detached
(no presente en ninguna lista): audio/vídeo/imagen sueltos y, a futuro, comandos MIDI/OSC.

## Naturaleza (decisiones del usuario)

- No es plugin. Es una vista incorporada de la UI web respaldada por el show file. El eje de
  plugins de spectra hoy es solo cue-types (`diseno.md:110-116`); el cart no aporta cue-type ni
  verbo nuevo, así que no encaja en ese eje, y "plugin de superficie de UI" sería un rediseño
  mayor no necesario (YAGNI).
- No inventa ejecutor nuevo. El motor ya ejecuta cualquier cue vía su cue-type ("el core no sabe
  qué es audio ni vídeo; todo es cue", `diseno.md:13`). Un botón es siempre una cue disparada con
  `play_cue`.
- La cue del botón vive en dos formas:
  - **Referencia**: `cue_ref` = id de una cue de una lista. Dispara esa.
  - **Propia (detached)**: el botón posee una `Cue` con su cue-type y params, editable en el
    inspector normal, que no está en ninguna lista.
- Superficie **única de show** (no por cue list): un soundboard persistente, la misma sea cual sea
  la lista activa. Coherente con que los botones sean independientes de las cues.

## Alcance

Dentro:
1. Renombrado del modelo/schema QLab → Action Buttons (`CartSlot`→`ButtonSlot`,
   `cart_layout`→`Show.button_layout`).
2. Botón referencia (`cue_ref`) y botón propio (`cue` detached).
3. Rejilla configurable (filas×cols) con páginas, a nivel de show.
4. Modo Edit / Play con toggle.
5. Colocación por arrastre desde la cue list (referencia) y creación de acción propia (elegir
   cue-type).
6. Disparo por clic/tecla, parada por clic derecho; estado en vivo.
7. Teclas locales del panel (guardadas por botón en el show file).
8. Tercera columna redimensionable/ocultable `CueList | Action Buttons | Inspector`.
9. Sección "Action Button" en el inspector (cue, tecla, remove).

Fuera:
- Cue-type MIDI/OSC. El modelo del botón lo soporta en cuanto el cue-type se registre; crearlo es
  territorio §7 / Plan 4. En este slice los botones propios se limitan a los cue-types ya
  registrados (audio/vídeo/imagen).
- Hotkeys globales de OBS (disparar sin foco de OBS). Es el sistema de triggers §7 / Plan 4.
- Label personalizado por botón (el nombre de la cue es el label en v1).

## 1. Modelo (core)

- Renombrar `struct CartSlot` → `struct ButtonSlot` y el campo `CueList::cart_layout`. La superficie
  pasa a **`Show`**: `std::vector<ButtonSlot> Show::button_layout`.
- `ButtonSlot`:
  - `int page`, `int row`, `int col` — posición en la rejilla (ya existían en `CartSlot`).
  - `std::string key` — tecla local asignada (nuevo; vacío = sin tecla).
  - payload, exactamente uno:
    - `std::string cue_ref` — id de una cue de una lista, o
    - `std::optional<Cue> cue` — cue propia embebida (detached).
  - Una celda vacía no es un slot: `button_layout` solo contiene botones asignados.
- Dimensiones de rejilla, a nivel de show: `int button_rows{4}`, `int button_cols{6}`,
  `int button_pages{1}` (defaults; el 4×6 y las páginas son ajustables en Edit).
- `Show::find_cue` (hoy recorre solo `lists`, `show.cpp:45-49`) debe **también** resolver las cues
  propias de `button_layout`, devolviendo puntero a la cue embebida (`&*slot.cue`). Verificado que
  esto habilita, sin tocarlos, todos los verbos que resuelven por `find_cue`:
  `Engine::trigger` (`engine.cpp:85`), `preview` (`:102`), `cue_duration` (`:330`),
  `cue_natural_duration` (`:336`), `update_cue` (`:623`), `revalidate_cue` (`:732`), y
  `EditCueCommand::apply/revert` (`commands.h:64,67`). El `find_cue` const delega vía const_cast
  (`show.cpp:51-52`).
- Ids: la cue propia lleva id único como cualquier cue.

### Travesía unificada de cues (hueco central)

Hoy varias operaciones recorren **solo `show.lists`**. Si no incluyen las cues propias, estas
quedan sin numeración única, sin estado `broken`, sin duración/progreso y sin reasignación de bus.
Añadir un helper `Show::for_each_cue(fn)` (lista recursiva + cues propias de `button_layout`) y
enrutar por él estos sitios (todos verificados):

- `Show::find_cue` y `Show::duplicate_numbers` (`show.cpp:45,116-130`).
- `Engine::validate_all` (`engine.cpp:700-702`) — estado `broken` de las cues propias.
- `next_auto_number` y el chequeo de número duplicado de `edit_cue` (`bridge_commands.cpp:42,154-164`)
  — unicidad global de número (`diseno.md:21`).
- `remove_bus`: la recolección de cues afectadas (`bridge_commands.cpp:250-258`) y el reasignado de
  `params.bus` en `RemoveBusCommand::apply` — una cue de audio propia puede referenciar un bus.
- `collect_durations` / `collect_naturals` del snapshot (`bridge_snapshot.cpp:23-37,74-76`).

Operaciones que **siguen siendo solo de listas** (las cues propias solo se mutan vía `set_button`,
nunca por estos): `locate` / `take_cue` / `insert_cue` / `erase_cue` / `list_of` / `select` /
`remove_cue` / `move_cue` / `renumber`.

### Numeración de la cue propia

- Se crea con número único de show vía `next_auto_number` (una vez enrutado por la travesía
  unificada, no colisiona con las de lista).
- Excluida de `renumber` (que opera sobre el top-level de una lista; la cue propia no está en
  ninguna): sin cambio, cae fuera por no estar en la lista.
- El botón muestra número + nombre; en la cue propia el número es informativo (no secuenciado).

## 2. Serialización

- `show_io.cpp` (hoy serializa `cart_layout` por lista, `show_io.cpp:224-227` / `248-250`):
  mover a `Show`. Emitir `button_layout` como array de slots y `button_rows/cols/pages`.
- Slot JSON: `{ page, row, col, key, cue_ref }` **o** `{ page, row, col, key, cue }` (la cue propia
  serializada con el mismo `cue_to_json` que las cues de lista). Exactamente una de `cue_ref`/`cue`.
- Cambia claves del JSON del show. Aceptado por el usuario (proyecto temprano, casi sin shows en
  circulación). Los `.spectra` de test (`host/data/test-show.spectra:85`) y la fixture del
  `dev_server` se actualizan.
- El snapshot del host **reutiliza `show_to_json`** (`bridge_snapshot.cpp:62`): el mismo cambio de
  serialización propaga `button_layout`+dims a la persistencia y al snapshot. Nada de builder aparte.

## 3. Comandos (undoables)

Toda edición del show es un comando reversible en el core (patrón command, `diseno.md:92`). Nuevos:

- `set_button_grid` — filas/cols/páginas del show.
- `set_button` — muta un slot; el bridge lo expone con un discriminador de acción:
  - `assign_ref` — coloca en (page,row,col) un botón que referencia `cue_id`.
  - `create` — crea en (page,row,col) un botón con cue propia nueva de cue-type `type`. Reusa el
    mecanismo de `add_cue`: `registry().find(type)->default_params()` + número auto
    (`bridge_commands.cpp:124-134`), pero la guarda en el slot, no en una lista.
  - `move` — mueve un botón de una celda a otra; celda destino ocupada = **swap**.
  - `remove` — quita el botón de la rejilla; si es propio, borra su cue (sin huérfanos).
  - `set_key` — asigna/limpia la tecla del slot; resolución de conflicto: si la tecla ya está en
    otro slot del show, se libera del anterior.
- **Parada de instancias en apply/undo**: `SetButtonCommand` declara la cue propia en
  `cues_removed_on_apply()` (acción `remove`) y en `cues_removed_on_revert()` (acción `create`), para
  que `Engine::execute_command`/`undo` paren sus instancias vivas antes de borrarla
  (`engine.cpp:649-654,663-668`). Verificado que el mecanismo tolera cues no-de-lista (`list_of`
  nulo → salta el arreglo de playhead, `stop(id)` corre igual).
- Editar la cue propia reutiliza **`edit_cue`** sin cambios: `edit_cue` hace `find_cue(after.id)` y
  `EditCueCommand` reemplaza vía `find_cue` (`bridge_commands.cpp:150`, `commands.h:64`) — con el
  `find_cue` ampliado, alcanza la cue embebida. El chequeo de número duplicado de `edit_cue` se
  enruta por la travesía unificada (§1).
- `preview_cue` sobre una cue propia funciona igual (resuelve por `find_cue`, `engine.cpp:102`).

## 4. Layout en ventana

- Tercera columna en `.main-row`: `CueList | Action Buttons | Inspector`. Orden fijado por el
  usuario (inspector a la derecha del todo para configurar los botones).
- Redimensionable (divisor pointer-based) y ocultable (toggle en Transport), patrón del slice de
  ergonomía (sesión 28). Anchura y visibilidad en `localStorage` (`spectra.layout`), extendiendo
  `layout.mjs` con la nueva columna.

## 5. Rejilla y páginas

- Rejilla de `button_rows × button_cols`, por defecto 4×6, ajustable en Edit (control en el header
  del panel).
- Varias páginas: barra `[Pág 1][Pág 2][+]`. Cambiar de página = solo vista. Añadir página en Edit;
  borrar página en Edit (confirmación si tiene botones).
- Muestra los botones cuya `page` coincide con la página activa.
- Celda vacía: destino de arrastre / creación en Edit; inerte en Play.

## 6. Modo Edit / Play

Toggle en el header del panel. Por defecto **Play**. Estado transitorio (no persiste; no va al show
ni a localStorage).

- **Play**: clic izquierdo o tecla asignada → dispara (`play_cue`, respeta la política de retrigger
  de la cue: restart / nueva instancia / ignorar, `diseno.md:27`). Clic derecho → para esa cue
  (`stop_cue`). Panic sigue parando todo. Nada se mueve por accidente.
- **Edit**:
  - Celda vacía → arrastrar una fila de la cue list (crea botón `assign_ref`) o "crear acción"
    (elegir cue-type → botón `create`).
  - Arrastrar un botón a otra celda → `move` (swap si ocupada).
  - × en el botón → `remove`.
  - Seleccionar un botón → el inspector muestra su sección "Action Button".

## 7. Botón (contenido)

- Número + nombre de la cue (propia o referenciada).
- Tinte de fondo con el color de la cue.
- Badge de la tecla asignada.
- Estado en vivo: sonando + barra de progreso (keyed por id de cue, igual que la lista).
- Badges broken / disarmed.
- Sin label personalizado en v1.
- **Referencia colgante**: si se borra la cue referenciada, `cue_ref` queda sin resolver
  (`find_cue` → null; `play_cue` no-op). v1: el botón se pinta como no-resuelto/broken, no se
  autoborra. Las cues propias no tienen este caso (viven en el botón).

## 8. Teclas locales del panel

- Decisión del usuario: teclas **locales del panel**, no hotkeys globales de OBS.
- Asignación en el inspector (sección "Action Button"): campo de captura; se pulsa una tecla y se
  asigna al slot. Guardada en `ButtonSlot::key` (show file).
- Activas solo cuando el panel Action Buttons tiene el foco (clic en el panel), para no chocar con
  Space=GO / Escape=Panic / flechas de la lista (`app.js:492-518`).
- Space y Escape reservados globalmente (no reasignables como tecla de botón).
- Conflicto dentro del show: la nueva asignación libera la anterior (`set_key`).

## 9. Inspector

**Hueco grave verificado.** Hoy el `Inspector` toma la cue del **playhead dentro de `list.cues`**
(`inspector.js:195-196`). Una cue propia de botón (no está en ninguna lista, no tiene playhead)
**nunca** podría mostrarse así, y `engine.select` usa `list_of` (`engine.cpp:69`) → no-op para cues
propias, y para referencias movería el playhead de la lista al pulsar en Edit. Por eso:

- **Selección de botón = estado UI-local** (slot seleccionado: page/row/col), no `engine.select`.
- El `Inspector` resuelve su cue así: si hay botón seleccionado, la cue del botón (propia = la cue
  embebida de `st.show.button_layout`; referencia = `find` por id en todas las listas); si no,
  la del playhead (comportamiento actual). Hay que generalizar `inspector.js:195-196` para aceptar
  una cue de fuente distinta al playhead.
- Sección "Action Button" (visible con botón seleccionado): cue asignada (nombre; si es referencia,
  a qué lista apunta), captura de tecla, "Remove".
- Botón **propio**: debajo, el inspector normal de esa cue (editable; los `edit_cue` viajan y
  aterrizan vía `find_cue` ampliado).
- Botón **referencia**: editar params actúa sobre la cue en su lista (el botón solo apunta).

## Arquitectura / archivos

Core (C++):
- `show.h`/`show.cpp`: `ButtonSlot` (rename + `key` + payload `cue_ref`/`cue`), `Show::button_layout`
  + `button_rows/cols/pages`; helper `Show::for_each_cue`; `find_cue` y `duplicate_numbers` enrutados
  por él.
- `engine.cpp`: `validate_all` enrutado por `for_each_cue` (broken de cues propias).
- `show_io.cpp`: serialización nueva (a nivel de show).
- `commands.h`/comandos: `SetButtonCommand`, `SetButtonGridCommand` (patrón command existente), con
  `cues_removed_on_apply/revert` para la cue propia; `RemoveBusCommand::apply` enrutado por
  `for_each_cue`. `edit_cue`/`play_cue`/`preview_cue` sirven a las cues propias sin cambio (vía
  `find_cue`).

Host:
- `bridge_commands.cpp`: comandos `set_button` (con discriminador de acción) y `set_button_grid`;
  `next_auto_number`, el chequeo de número de `edit_cue` y la recolección de `remove_bus` enrutados
  por `for_each_cue`.
- `bridge_snapshot.cpp`: `collect_durations`/`collect_naturals` incluyen las cues propias (recorren
  solo `lists` hoy, `:74-76`). `show_to_json` ya arrastra `button_layout`+dims al snapshot (`:62`).
- `host/data/test-show.spectra` y `host/tools/dev_server.py`: fixtures actualizadas (botones de
  referencia y propios, dims, páginas).

UI:
- `action_buttons.js`: panel (rejilla, páginas, header con Edit/Play y dims), drag desde la lista,
  creación de acción, teclas, disparo/stop, estado vivo.
- `action_buttons.mjs` (módulo puro, tests node): colocar/mover/swap, lookup de slot por
  (page,row,col), resolución de conflicto de tecla, validación de una-sola-carga por slot.
- `inspector.js`: sección "Action Button".
- `app.js`: tercera columna + divisor + toggle; render del panel; teclas locales con scope de foco.
- `layout.mjs`: anchura/visibilidad de la columna Action Buttons.
- `styles.css`: rejilla, botones, estados, página bar, columna y divisor.
- `strings.json`: strings nuevos (panel, Edit/Play, crear acción, tecla, páginas, remove).

## Verificación

- Tests core (TDD): rename, `find_cue` con cue propia, comandos `set_button`/`set_button_grid`
  (colocar/mover/swap/remove/create/set_key) con undo, serialización round-trip (referencia y
  propia). Travesía unificada: número único global con cues propias, `validate_all` marca broken una
  cue propia, `remove_bus` reasigna una cue de audio propia, parada de instancias al remove/undo.
- Tests host (TDD): comandos de bridge, snapshot con la nueva forma.
- Tests node del módulo puro `action_buttons.mjs`.
- Sonda CDP offline contra `dev_server.py`: render de rejilla y páginas, Edit/Play, arrastre desde
  lista (comando `set_button` emitido), creación de acción, disparo (`play_cue`) y stop
  (`stop_cue`), captura de tecla. Límite conocido del `dev_server`: no reaplica comandos ni reenvía
  snapshot (solo guarda `LAST_POST`, ver slice de ergonomía); el CDP afirma el comando emitido, no
  el re-render.
- Smoke manual del usuario en OBS al final: disparo real (audio a oído, vídeo a vista), botón propio
  (crear una acción de audio suelta y dispararla), teclas con foco, persistencia del layout de
  botones en el show file (save/open) y de la columna en localStorage.

## Huecos cerrados (verificados contra el código)

Caza de huecos leyendo el código, no el doc. Cerrados:

1. **Travesía unificada (central).** `find_cue`, `duplicate_numbers`, `validate_all`,
   `next_auto_number`, el chequeo de número de `edit_cue`, `remove_bus` y `collect_durations/naturals`
   recorren solo `lists`. Sin incluir las cues propias, estas quedan sin broken, sin duración/progreso,
   sin unicidad de número y sin reasignación de bus. Fix: helper `Show::for_each_cue` (§1).
2. **Reuso por `find_cue`.** trigger/preview/duration/edit/revalidate resuelven por `find_cue`
   (`engine.cpp:85,102,330,336,623,732`): ampliarlo los habilita para cues propias sin tocarlos.
3. **Snapshot = `show_to_json`** (`bridge_snapshot.cpp:62`): un solo cambio de serialización sirve a
   persistencia y snapshot.
4. **Parada de instancias** al borrar/undo de cue propia vía `cues_removed_on_apply/revert`
   (`engine.cpp:649-668`), mecanismo verificado tolerante a cues no-de-lista.
5. **Inspector (grave).** Toma la cue del playhead en `list.cues` (`inspector.js:195-196`); no puede
   mostrar una cue propia. Fix: selección UI-local del botón + resolución de cue independiente del
   playhead (§9).
6. **`select` no vale para botones** (`engine.cpp:69`, `list_of`): la selección es UI-local.
7. **`create` reusa `add_cue`** (`default_params` + auto-número, `bridge_commands.cpp:124-134`).
8. **Referencia colgante** al borrar la cue referenciada: botón no-resuelto, no autoborrado (§7).
9. **`execute_command` emite `show_edited`** (`engine.cpp:656`): el resync repinta botones tras cada
   `set_button`.

## Deviación de diseno.md (a actualizar al cierre)

- §4 (`diseno.md:139`): el cart ya no es "misma cue list, distinta presentación". Es superficie de
  show con acciones propias (referencia o cue detached).
- §3 (`diseno.md:121`): el layout de botones pasa de "por cue list" a nivel de show.
- Propuesta de actualizar `diseno.md` con estas dos deviaciones al cerrar el slice (no en este spec).

## Dependencias / futuro

- Cue-type MIDI/OSC (§7, Plan 4): habilita botones propios de comando MIDI/OSC sin cambios en el
  modelo de botones.
- Hotkeys globales de OBS (§7, Plan 4): complementarían las teclas locales.
