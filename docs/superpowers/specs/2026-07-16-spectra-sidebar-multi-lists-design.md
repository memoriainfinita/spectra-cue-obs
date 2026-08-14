# Spectra — Sidebar + listas múltiples (slice 2 de 3)

Fecha: 2026-07-16
Estado: diseño aprobado (pendiente ejecución)

## Contexto

Slice 2 del trabajo hacia un sidebar tipo QLab (orden 1 → 2 → 3, cada uno su ciclo spec → plan → ejecución):

1. **Reorg de layout** (slice 1, cerrado sesión 47): inspector movido al panel inferior; lateral derecho liberado.
2. **Sidebar + listas múltiples** (este spec): sidebar derecho con pestañas Lists & Carts / Active Cues; implementar la gestión de cue-lists.
3. **Active Cues** (slice 3): la pestaña de cues en vivo.

Investigado en QLab v5 antes de diseñar: el sidebar está a la **derecha** (toggle ⌘L), con dos pestañas **Lists & Carts** y **Active Cues**; lists y carts conviven en la misma pestaña; un cart es una cue list mostrada como rejilla y ocupa el área principal al activarse ([workspace](https://qlab.app/docs/v5/fundamentals/workspace/), [cue lists](https://qlab.app/docs/v5/fundamentals/cue-lists/), [cue carts](https://qlab.app/docs/v5/fundamentals/cue-carts/)).

Desviación deliberada de QLab, decidida con el usuario: nuestros Action Buttons se conservan como **panel siempre visible** junto a la cuelist (QLab muestra solo uno en el área principal). Ver el eje de carts abajo.

## Objetivo

Gestión de varias cue-lists desde un sidebar derecho: crear, renombrar, reordenar, borrar y cambiar la lista activa. Cubre el gap-check nº3 (varias cue lists sin superficie). El core del modelo (`Show.lists`, `active_list_id`, playheads por lista, `set_active_list`) ya existe; falta el core de comandos con undo, el bridge y la UI.

## Estado actual (verificado en código)

Modelo (`core/include/spectra/show.h`):
- `CueList{id, name, std::vector<Cue> cues, playhead_cue_id}` (líneas 53-58).
- `Show.lists` (`std::vector<CueList>`), `active_list_id` (líneas 65-66).
- `find_list(id)`, `active_list()`, `list_of(cue_id)` (líneas 79-81).

Engine (`core/src/engine.cpp`):
- `set_active_list(list_id)`: fija `active_list_id` si la lista existe, no-op si no (líneas 118-120).
- `go`/`select`/`select_step` operan sobre `active_list()` (líneas 59-116).
- Al cargar show, si `active_list_id` no resuelve cae a `lists.front()` (líneas 791-792).

Snapshot (`host/src/bridge_snapshot.cpp`): expone `playheads` (map list_id→cue_id) y `active_list_id` (líneas 53-55). Los nombres de lista viajan en `show.lists` vía `show_to_json`.

Persistencia (`core/src/show_io.cpp`): serializa y relee `active_list_id` y `lists[]` completo (líneas 256-297). N listas ya hacen round-trip.

Bridge (`host/src/bridge_commands.cpp`): **ningún** comando de lista. `set_active_list` no está expuesto.

Comandos de bus como plantilla (`core/include/spectra/commands.h`):
- `AddBusCommand` (169-182), `EditBusCommand` (184-198), `RemoveBusCommand` (203-219).
- `RemoveBusCommand` captura los cue-ids afectados y los devuelve por `cues_removed_on_apply()` (210) para que el engine pare sus instancias antes de aplicar.
- El bridge de `add_bus` genera id con `spectra::new_id()` y devuelve `bus_id` (`bridge_commands.cpp:211-219`); `remove_bus` captura afectados y rechaza el bus por defecto (234-249).

UI (`host/data/ui/`):
- `store.js`: `activeListId`, `playheads` (map), refrescados desde el snapshot (líneas 8-10, 54).
- `app.js` → `CueList` renderiza solo la lista activa `st.show.lists.find(l => l.id === st.activeListId)` (línea 456).
- Layout: `App` → `main-row` = `CueList` + `buttons-col` (Action Buttons); `BottomPanel` debajo (líneas 530-546).
- `layout.mjs`: `LAYOUT_DEFAULTS` con `bottomHeight/bottomHidden/buttonsWidth/buttonsHidden`, clamps y `parse/serializeLayout` (todo el archivo).
- `Transport` tiene un `view-group` con toggles `buttonsHidden`/`bottomHidden` vía `setLayout(..., true)` que persiste en `localStorage` (`app.js:256-263`).
- `EditCell`: patrón doble-clic-para-editar con commit en Enter/blur (`app.js:280-308`), reutilizable para renombrar.

## Diseño

### Layout resultante

Tres columnas en `main-row`, el sidebar como tira estrecha en el borde derecho:

```
[ ==CUELIST activa== ] [ ==ACTION BUTTONS== ] [ SIDEBAR ]
[ 1 Intro            ] [  B   B   B   B     ] [ Lists|Act]
[ 2 Escena (activa)  ] [  B   B   B   B     ] [ >Lst1    ]
[ 3 Final            ] [  B   B   B   B     ] [  Lst2    ]
[                    ] [                    ] [ +New List]
```

- Cuelist (izq, siempre la lista activa) | Action Buttons (medio, sin cambios, ya ocultable) | **sidebar** (nuevo, extrema derecha).
- Sidebar redimensionable + ocultable con un toggle nuevo en el `view-group` del Transport, mismo patrón que `buttonsHidden`/`bottomHidden`.
- Visible por defecto.

### Layout persistido (`layout.mjs`)

Añadir a `LAYOUT_DEFAULTS`: `sidebarWidth` (default 240), `sidebarHidden` (default false). `clampSidebarWidth` con mínimo/máximo absolutos (p.ej. 180 / 480), igual criterio que `clampButtonsWidth` (sin reservar ancho de cuelist). Extender `parseLayout`/`serializeLayout`. La variable CSS `--sidebar-w` alimenta el ancho de la columna.

La pestaña activa del sidebar (`Lists & Carts` vs `Active Cues`) es estado de UI transitorio (`uiState`), no se persiste; arranca en `Lists & Carts`.

### Sidebar: estructura

Barra de pestañas: **Lists & Carts | Active Cues**.

- **Lists & Carts** (funcional en parte): dos secciones.
  - **Cue Lists** (funcional): una fila por lista, la activa resaltada. Clic en una fila → esa lista pasa a activa. Doble clic en el nombre → renombrar (patrón `EditCell`). Filas arrastrables para reordenar. Botón **New List** al pie.
  - **Carts** (stub en este slice): sección presente con placeholder; botón **New Cart** deshabilitado. Se rellena en slice 2b (multi button-grids). Ver eje de carts.
- **Active Cues** (stub): placeholder. Se rellena en slice 3.

### Core: comandos nuevos (con undo)

Espejan los de bus. En `core/include/spectra/commands.h` + `core/src/commands.cpp`, con tests.

- **`AddListCommand`**: crea `CueList` vacía con id (`new_id()`, `core/include/spectra/cue.h:45`) y nombre auto. `apply`: push a `show.lists`, fija `active_list_id` a la nueva. `revert`: elimina la lista por id y restaura el `active_list_id` previo (guardado en `apply`).
  - **Auto-nombre único** (gap-check): "Cue List N" con N el menor entero que no colisione con ningún `name` de lista existente (el usuario pudo renombrar). No basta `lists.size()+1`. El nombre se calcula en el bridge (que ve el `Show`) y se pasa al comando ya resuelto.
- **`RenameListCommand`**: `list_id` + before/after del nombre. `apply`/`revert` intercambian `find_list(id)->name`.
- **`ReorderListCommand`**: `list_id` + índice destino. `apply`: mueve la lista al índice; guarda el índice origen. `revert`: la devuelve a su índice origen. No toca `active_list_id`.
- **`RemoveListCommand`**: `list_id`.
  - Guarda (rechazo) de "última lista" en el bridge, no en el comando (ver bridge).
  - `cues_removed_on_apply()` devuelve todos los cue-ids de la lista (recursivo por grupos), como `RemoveBusCommand`, para que el engine pare sus instancias antes de aplicar.
  - `apply`: guarda la lista completa y su índice; si `list_id == active_list_id`, reactiva la **vecina** (la anterior por índice; si se borra la primera, la nueva primera) y guarda el `active_list_id` previo; elimina la lista.
  - `revert`: reinserta la lista en su índice y restaura `active_list_id`.
  - Integración con el engine verificada: `Engine::execute_command` (engine.cpp:824-836) ya recorre `cues_removed_on_apply()` haciendo `stop(id)` + arreglo de playhead antes de aplicar, y `undo`/`redo` usan `cues_removed_on_revert()`/`_on_apply()` (engine.cpp:838-870). El comando solo debe declarar esos ids; no hay que tocar el engine.

**Referencias colgantes al borrar (gap-check).** Borrar una lista deja `cue_ref` de Action Buttons (show.h:44-51) y targets de control cues apuntando a ids inexistentes. **No es regresión**: borrar una cue suelta hoy ya deja el mismo ref colgante (`remove_cue`, engine.cpp:810-822, no poda botones), y `find_cue` devuelve null → disparo no-op / broken. Comportamiento consistente y aceptado; no se añade poda en este slice.

Cambiar la lista activa **no** es un comando (es navegación, como `select`): usa `Engine::set_active_list` (engine.cpp:118-120). **Gap-check**: hoy ese método **no emite ningún evento**, así que la UI no se enteraría (la app solo resyncea con `show_edited`/`show_loaded`, app.js:639; `activeListId` en el store solo se fija en `applySnapshot`, store.js:54). Debe **emitir un evento nuevo** `active_list_changed {list_id}` que el store maneje directo (fija `activeListId`, notify — patrón de `playhead_moved`, store.js:98-101), sin refetch de snapshot. Decisión del usuario: navegación pura, **no marca el show como modificado** (`active_list_id` se persiste igual, pero solo se guarda si ya hay otras ediciones pendientes).

### Bridge: comandos nuevos (`host/src/bridge_commands.cpp`)

- **`add_list`**: ejecuta `AddListCommand`; devuelve `{list_id}` (patrón `add_bus`).
- **`rename_list {list_id, name}`**: valida lista existente; ejecuta `RenameListCommand`.
- **`reorder_list {list_id, index}`**: valida; ejecuta `ReorderListCommand`.
- **`remove_list {list_id}`**: rechaza si `show.lists.size() <= 1` ("a show keeps at least one list"); valida lista existente; recolecta los cue-ids de la lista (recursivo) para el engine; ejecuta `RemoveListCommand`.
- **`set_active_list {list_id}`**: llama `engine.set_active_list(list_id)` directo (sin undo). El refresco de la UI viene del evento `active_list_changed` que emite el engine (ver Core), no de un resync de snapshot.

### Eventos y snapshot

Snapshot sin cambios: `active_list_id`, `playheads` y `show.lists` (con nombres y orden) ya se exponen; la UI ya lee `st.show.lists` y `st.activeListId`.

Evento **nuevo** `active_list_changed`:
- Core: `EventType::active_list_changed` con `list_id`, emitido por `Engine::set_active_list` (y por `go`/`select` **no** — esos ya emiten `playhead_moved` y no cambian de lista).
- Bridge: mapear el evento nuevo en `host/src/bridge_events.cpp` (patrón de los eventos existentes) para que llegue por SSE.
- UI: `store.js applyEvent` gana un `case "active_list_changed"` que fija `activeListId` y notifica (espejo de `playhead_moved`, store.js:98-101).

### UI: sidebar (`host/data/ui/`)

- Nuevo componente `Sidebar` con barra de pestañas y las secciones descritas. Nuevo archivo `sidebar.js` (mantener los componentes acotados, como `buses.js`/`timeline.js`).
- `App` añade la tercera columna en `main-row`: divisor de ancho (`onSidebarResizeDown`, patrón `onButtonsResizeDown`) + `<div class="sidebar-col">` con `<Sidebar>`, gated por `!sidebarHidden`.
- `Transport`: tercer toggle en el `view-group` (`toggle_sidebar`), string nuevo en `strings.json`.
- Filas de lista: clic → `postCmd("set_active_list", {list_id})`; doble clic nombre → `postCmd("rename_list", {list_id, name})`; New List → `postCmd("add_list")`; borrar → confirmación (patrón `guarded`/`ConfirmModal`) → `postCmd("remove_list", {list_id})`; drag para reordenar → `postCmd("reorder_list", {list_id, index})`.
- El botón de borrar de la lista se deshabilita cuando solo queda una (espejo del rechazo del bridge).
- **Fallback de nombre (gap-check)**: una lista con `name` vacío (shows viejos o lista por defecto sin nombrar) muestra un label de reserva ("Cue List") en vez de fila en blanco.
- CSS: `.sidebar-col` (ancho `--sidebar-w`), pestañas (reusar estilo de `bottom-tabs`), secciones y filas.

## Eje de carts (contexto, fuera de este slice)

Idea aprobada del usuario, ejecutada en **slice 2b**: permitir **varias button-grids (carts)**, como QLab permite varios carts, mostrando la seleccionada. Con nuestra ventaja: cuelist y cart activas visibles a la vez (columnas distintas), no una reemplazando a la otra.

Forma prevista (no se implementa aquí): `button_layout` + `button_rows/cols/pages` (hoy planos en `Show`) pasan a `std::vector<ButtonGrid>{id,name,rows,cols,pages,layout}` + `active_cart_id`, con migración de la cart única actual; comandos Add/Rename/Remove/Reorder que espejan los de lista; `set_button`/`set_button_grid` ganan `cart_id`. El sidebar del slice 2 ya reserva la sección **Carts** para esto.

**Dos punteros de activo independientes**: cue-list activa (columna izquierda) y cart activa (columna media), ambos seleccionables desde el sidebar.

## Fuera de alcance

- Contenido de la pestaña **Active Cues** → slice 3.
- **Carts múltiples** (sección Carts funcional, modelo `ButtonGrid`) → slice 2b.
- UI para elegir target de cue **en otra lista** (referencias cross-list): el modelo ya resuelve por id (`find_cue`); solo falta la UI para elegir y mostrar la lista del target. Esfuerzo futuro, no aquí.
- Botones de transporte global en la cabecera del sidebar (Reset/Pause/Resume/Panic de QLab): ya los tenemos en el Transport superior; no se duplican.

## Testing

- Tests de core (Catch2) para cada comando nuevo: Add (nueva lista activa, undo restaura activa previa), Rename (round-trip), Reorder (mueve y undo devuelve al origen), Remove (borra lista + cues, undo restaura árbol e `active_list_id`, guarda de última lista, reactivación de vecina). Incluir el caso de borrar la lista activa.
- Tests de bridge para los cinco comandos, incluido el rechazo de `remove_list` con una sola lista, el auto-nombre único, y el `set_active_list` sin undo que emite `active_list_changed`.
- Tests node de `layout.mjs`: `sidebarWidth`/`sidebarHidden` en `parse/serialize` y `clampSidebarWidth`.
- Sonda CDP offline contra `dev_server`: **hay que extender `dev_server`** a `add_list`/`rename_list`/`reorder_list`/`remove_list`/`set_active_list` y al evento `active_list_changed` (obligatorio, no opcional: sin ello no hay sonda). Casos: crear lista → aparece y pasa a activa; renombrar; reordenar; cambiar activa → la cuelist izquierda cambia; borrar; toggle y resize del sidebar.
- Smoke del usuario en OBS.

## Riesgo

[BAJO] — Core aditivo (comandos nuevos, sin tocar los existentes), bridge aditivo, UI nueva. Sin cambios en persistencia de show (el formato ya soporta N listas). Rollback: revertir el commit del slice.
