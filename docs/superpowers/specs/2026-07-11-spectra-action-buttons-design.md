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
- `Show::find_cue` debe **también** resolver las cues propias de `button_layout` (hoy busca solo en
  `lists`; declaración en `show.h:65-67`). Sin esto, `play_cue`/`edit_cue`/`preview` no ven la cue
  propia. [A verificar en el plan: si `play_cue` y `edit_cue` resuelven vía `find_cue` o recorren
  listas aparte — `bridge_commands.cpp` play_cue:100, edit_cue:146.]
- Ids: la cue propia lleva id único como cualquier cue, para que `find_cue`/`play_cue` la
  encuentren.

## 2. Serialización

- `show_io.cpp` (hoy serializa `cart_layout` por lista, `show_io.cpp:224-227` / `248-250`):
  mover a `Show`. Emitir `button_layout` como array de slots y `button_rows/cols/pages`.
- Slot JSON: `{ page, row, col, key, cue_ref }` **o** `{ page, row, col, key, cue }` (la cue propia
  serializada con el mismo `cue_to_json` que las cues de lista). Exactamente una de `cue_ref`/`cue`.
- Cambia claves del JSON del show. Aceptado por el usuario (proyecto temprano, casi sin shows en
  circulación). Los `.spectra` de test (`host/data/test-show.spectra:85`) y la fixture del
  `dev_server` se actualizan.

## 3. Comandos (undoables)

Toda edición del show es un comando reversible en el core (patrón command, `diseno.md:92`). Nuevos:

- `set_button_grid` — filas/cols/páginas del show.
- `set_button` — muta un slot; el bridge lo expone con un discriminador de acción:
  - `assign_ref` — coloca en (page,row,col) un botón que referencia `cue_id`.
  - `create` — crea en (page,row,col) un botón con cue propia nueva de cue-type `type` (params por
    defecto del descriptor).
  - `move` — mueve un botón de una celda a otra; celda destino ocupada = **swap**.
  - `remove` — quita el botón de la rejilla; si es propio, borra su cue (sin huérfanos) tras parar
    sus instancias vivas (como `remove_cue`).
  - `set_key` — asigna/limpia la tecla del slot; resolución de conflicto: si la tecla ya está en
    otro slot del show, se libera del anterior.
- Editar la cue propia de un botón reutiliza **`edit_cue`** (es una cue findable). [A verificar en el
  plan: `edit_cue` localiza/reemplaza la cue; debe cubrir también cues de `button_layout`, no solo
  las de listas.]
- `preview_cue` sobre una cue propia funciona igual si `find_cue` la resuelve.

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

## 8. Teclas locales del panel

- Decisión del usuario: teclas **locales del panel**, no hotkeys globales de OBS.
- Asignación en el inspector (sección "Action Button"): campo de captura; se pulsa una tecla y se
  asigna al slot. Guardada en `ButtonSlot::key` (show file).
- Activas solo cuando el panel Action Buttons tiene el foco (clic en el panel), para no chocar con
  Space=GO / Escape=Panic / flechas de la lista (`app.js:492-518`).
- Space y Escape reservados globalmente (no reasignables como tecla de botón).
- Conflicto dentro del show: la nueva asignación libera la anterior (`set_key`).

## 9. Inspector

- Al seleccionar un botón en Edit: sección "Action Button" encima del inspector normal:
  - cue asignada (nombre); si es referencia, indicación de a qué lista apunta.
  - captura de tecla.
  - "Remove" (quita de la rejilla).
- Si el botón es **propio**: debajo, el inspector normal de esa cue (identidad, tiempos, params por
  descriptor) — es una cue editable.
- Si el botón es **referencia**: editar sus params se hace sobre la cue en su lista (el botón solo
  apunta).

## Arquitectura / archivos

Core (C++):
- `show.h`: `ButtonSlot` (rename + `key` + payload `cue_ref`/`cue`), `Show::button_layout` +
  `button_rows/cols/pages`, `find_cue` amplía a botones.
- `show_io.cpp`: serialización nueva (a nivel de show).
- Comandos: `SetButtonCommand`, `SetButtonGridCommand` (patrón command existente); reutilizar
  `edit_cue`/`remove_cue`/`play_cue`/`preview_cue` para las cues propias.

Host:
- `bridge_commands.cpp`: comandos `set_button` (con discriminador de acción) y `set_button_grid`.
- Snapshot: arrastra `button_layout` + dims (la serialización del show ya los lleva). Verificar que
  el snapshot del host emite la nueva forma.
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
  propia).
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

## Deviación de diseno.md (a actualizar al cierre)

- §4 (`diseno.md:139`): el cart ya no es "misma cue list, distinta presentación". Es superficie de
  show con acciones propias (referencia o cue detached).
- §3 (`diseno.md:121`): el layout de botones pasa de "por cue list" a nivel de show.
- Propuesta de actualizar `diseno.md` con estas dos deviaciones al cerrar el slice (no en este spec).

## Dependencias / futuro

- Cue-type MIDI/OSC (§7, Plan 4): habilita botones propios de comando MIDI/OSC sin cambios en el
  modelo de botones.
- Hotkeys globales de OBS (§7, Plan 4): complementarían las teclas locales.
