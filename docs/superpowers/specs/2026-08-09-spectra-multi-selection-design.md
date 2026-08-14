# Selección múltiple en la lista de cues — diseño

Sesión 92 (2026-08-09). TODO abierto desde s78, sin plan ni código previos.

Versión 3: incorpora el segundo gap-hunt (8 huecos, 5 nuevos y 3 correcciones de afirmaciones falsas
de la v2). Versiones anteriores en `.backups/`:
`2026-08-09-spectra-multi-selection-design.v1.md` (aprobada antes del primer gap-hunt) y
`.v2.md` (aprobada antes del segundo).

## Estado de partida (verificado contra el código en esta sesión)

### Selección y eventos

- La selección **es** el playhead y es una sola cue: `CueList::playhead_cue_id`, escrito en
  `Engine::select` (`core/src/engine.cpp:89`).
- El panel no la posee: la refleja por el evento `playhead_moved` (`host/data/ui/store.js:142`) y la
  pide con el comando `select` desde el click de fila (`host/data/ui/app.js:642`).
- No se persiste: `core/src/show_io.cpp:409` — *"playhead_cue_id intentionally not serialized"*.
- **`Engine::fire` avanza el playhead** a la siguiente cue y emite `playhead_moved`
  (`engine.cpp:67-73`); `Engine::select` emite el mismo evento (`engine.cpp:92`).
- **`Event` no lleva causa ni origen**: `type`, `cue_id`, `list_id`, `set_id`, `progress`, `position`,
  `loops_*`, `media_pos`, `message`, `bus_id`, `volume` (`core/include/spectra/events.h:63-75`). Un
  panel no puede distinguir un avance por GO de un click del otro panel.
- Consumidores del playhead: inspector (`inspector.js:509`), waveform (`waveform.js:40,137`), warp
  (`warp.js:17,59`), timeline (`timeline.js:12,53,162`), toolbar (`app.js:369`), tecla Delete
  (`app.js:924`), flechas (`app.js:951`), `addCueOfType` (`app.js:281`).

### Comandos y motor

- Los comandos que editan cues son singulares: `RemoveCueCommand(cue_id)`,
  `MoveCueCommand(cue_id, to)`, `ColorCuesCommand(cue_id, color)`
  (`core/include/spectra/commands.h:41,78,118`).
- `ColorCuesCommand` ya colorea la descendencia de un grupo en un solo undo y ya guarda
  `old_colors_` como vector: el patrón "un comando, N cues, un undo" existe.
- `Engine::execute_command` arregla el playhead **antes** de aplicar, recorriendo
  `cues_removed_on_apply()` y llamando a `next_in_sequence` por cada id (`engine.cpp:948-953`). El
  mismo bucle está duplicado en `undo` (`:962`) y `redo` (`:979`).
- `next_in_sequence` devuelve el **siguiente hermano** (subiendo de nivel si hace falta), no desciende
  a los hijos (`core/src/sequence.cpp:35`).
- `RemoveCueCommand::cues_removed_on_apply()` devuelve **solo la raíz** (`commands.h:52`) y
  `AddCueCommand::cues_removed_on_revert()` también (`commands.h:34`), mientras `Show::take_cue` se
  lleva el subárbol entero (`core/src/show.cpp:159`).
- `execute_command` emite `show_edited` con id **vacío** (`engine.cpp:955`); el panel responde con
  **resync completo** (`app.js:997`). No hay delta de qué cambió.
- `Engine::mark_broken(cue_id, reason)` (`engine.cpp:993`) y `revalidate_cue`, que limpia el roto al
  relinkar (`bridge_commands.cpp:287`). Hay conjunto `broken` en el snapshot e icono de estado
  `badge_broken` en la UI.

### Bridge

- `edit_cue` valida tres cosas (`host/src/bridge_commands.cpp:269-288`): tipo inmutable, número
  duplicado (vía `for_each_cue` sobre todo el show), y llama a `revalidate_cue` después.
- `add_cue` numera con `next_auto_number(show)`, hace `select` de la cue nueva y **devuelve el id en
  `r.data`** (`bridge_commands.cpp:247,256,258-260`).
- **`next_auto_number` no conoce el lote**: recorre el show, se queda con la parte entera máxima y
  suma 1 (`bridge_commands.cpp:31-41`). Llamarlo N veces sin insertar devuelve N veces lo mismo.
- `collect_cue_ids(cues, out)` ya existe y recoge el subárbol recursivamente
  (`bridge_commands.cpp:43-48`).
- El bridge corta la petición en 1 MB; en s88 se midió que un cuerpo grande da 413 y desconexión, y
  que el panel debe medir el tamaño antes de enviar para dar un error con nombre.

### Modelo de datos

- `Cue::id` único; `Cue::number` **único por show** (`core/include/spectra/cue.h:62-63`).
- `Cue::target` es un id de cue cuando el tipo lo interpreta así — el caso vivo es `control`
  (`cue.h:67`, confirmado en `app.js:682`) — y una ruta o recurso en los demás tipos.
- `Cue::children` recursivo, `choke_group` es un `int`, `duration_override` es opcional (`cue.h`).
- **`Cue` no tiene campo `sends`**: los envíos a buses viven dentro de `params["sends"]`
  (`core/src/commands.cpp:11,42-44`; editor en `inspector.js:329-341`). Los destinos OSC/MIDI/HTTP
  también viven en `params`.
- La duración propia se limpia **quitando la clave** del objeto de cue: `delete patch.duration_ms`
  (`app.js:671-676`).
- `ButtonSlot::cue_ref` referencia una cue de lista por id (`show.h:134`).
- `TriggerAction::params` y `FeedbackState::params` son json opaco que puede contener ids de cue
  (`show.h:89,104`).
- El bus por defecto es el destino de reasignación y de respaldo: quitar un bus reasigna sus cues a él
  (`show.h:14`, `commands.h:224-230`).
- Serialización de cue disponible y ya usada por el show: `cue_to_json` / `cue_from_json`
  (`show_io.cpp:295,324`), la misma que graba listas y slots de botón (`:367,407`).

### Inspector

- `commit(cue, patch)` existe como embudo en `inspector.js:37`, pero **7 sitios lo saltan** y postean
  `edit_cue` con la cue entera: `inspector.js:124,138,143,153,158,317,495`. (De las 10 apariciones de
  `edit_cue` en el archivo, una es el propio `commit` y dos son comentarios.)
- El inspector prioriza la cue del Action Button sobre el playhead (`inspector.js:501-509`); un click
  de fila limpia `abSelected` (`app.js:642`).

### Otros

- `computeMove` resuelve el off-by-one de take-then-insert para una cue y guarda contra soltar una
  cue dentro de sí misma (`dnd_drop.mjs:60`, `isSelfOrDescendant`).
- `classifyKey` (`key_gate.mjs`) ignora teclas en campos de texto y con modal abierto.
- Dos paneles simultáneos es caso soportado y verificado en los smokes de s85, s86 y s88.
- **No existe copiar, pegar ni duplicar** en el proyecto: grep sin resultados en `host/data/ui/*.js`
  y en `commands.h`.

## Decisiones

| # | Decisión | Razón |
|---|---|---|
| 1 | El conjunto seleccionado vive en el **panel**, no en el show | Dos paneles simultáneos; una selección compartida hace que cada click de un operador deseleccione al otro |
| 2 | El **playhead no cambia**: sigue siendo único, compartido y del motor | GO dispara la cue del playhead; con N marcadas no hay respuesta única |
| 3 | El playhead es **siempre miembro** del conjunto y es el **ancla** | Los consumidores del playhead siguen leyendo `st.playheads[...]` sin tocarse |
| 4 | Ocho verbos plurales: borrar, colorear, mover, editar campo común, copiar, cortar, pegar, duplicar | Decisión del usuario: sin recortes de alcance |
| 5 | Grupos: **implícito en la UI, normalizado en el comando** | Blinda el core contra listas incoherentes venidas del bridge, que es público |
| 6 | Campo con valores distintos → **estado mixto explícito** | Enseñar el valor de una cue y aplicarlo en silencio a las demás es el fallo peor |
| 7 | Sección de tipo del inspector **solo con tipos homogéneos** | `desc.properties` es por tipo (`inspector.js:534`) |
| 8 | **Número y nombre siempre editan el ancla** | El mismo número en N cues rompe la lista; `edit_cue` ya rechaza duplicados |
| 9 | Cada operación plural = **un solo undo** | N comandos singulares costarían N pulsaciones de undo |
| 10 | Los comandos singulares del bridge **se conservan** | Los usa la API de control documentada en `documentation/control-api.md` |
| 11 | **`Event` gana un campo `cause`**; solo `advance` colapsa el conjunto | Sin causa, el click del otro panel colapsaría la selección: la interferencia que la decisión 1 evita, por la puerta de atrás |
| 12 | La reconciliación es **intersección con el snapshot**, no aplicación de un delta | `show_edited` llega sin id y el panel hace resync completo |
| 13 | El **portapapeles vive en el panel** y sobrevive a `show_loaded` | Mismo motivo que la decisión 1; pegar en otra obra tiene que funcionar |
| 14 | Formato del portapapeles = **el del propio show** (`cue_to_json`), con `format_version` dentro | Un formato paralelo se desincroniza en la siguiente feature |
| 15 | La **re-acuñación opera sobre el conjunto**, no cue por cue | Una referencia interna al bloque debe apuntar a la copia; una externa, al original |
| 16 | `edit_cues` es **todo o nada** | Es una sola entrada de undo |
| 17 | El **bug preexistente del hueco 7 se arregla aparte y antes** | Mezclar un arreglo preexistente en una feature impide saber después qué rompió qué |
| 18 | El **portapapeles del sistema es camino secundario y a verificar** | El panel de LAN se sirve por HTTP plano y la API de portapapeles del navegador exige contexto seguro |
| 19 | **Numeración consciente del lote** en la re-acuñación | `next_auto_number` no conoce las cues aún no insertadas: N llamadas dan N veces el mismo número |
| 20 | Referencias al pegar: **id → nombre → roto** (una sola regla) | Unifica pegar en la misma obra y entre obras sin modo ni pregunta |
| 21 | El patch de `edit_cues` lleva **vocabulario explícito de borrado** | Una fusión nunca puede expresar "quita este campo", y la duración propia se limpia quitándolo |
| 22 | `add_cues` **devuelve los ids creados**, y la selección optimista se aplica **después** del resync | Fijarla antes la borraría la reconciliación, que intersecta contra el snapshot viejo |
| 23 | `AddCuesCommand::cues_removed_on_revert()` reporta **la descendencia** | Pegar añade grupos con hijos; deshacer dejaría hijos vivos sin parar |
| 24 | El panel **mide el pegado antes de enviarlo** | Precedente de s88: pasado el tope, el bridge corta la conexión y el error no llega a leerse |

## Arquitectura

### Estado del panel

`uiState.selection = { anchor, ids }` y `uiState.clipboard`. Viven en `uiState` y no en `store`,
porque `store` refleja al servidor y esto no viene del servidor. Mismo patrón que `uiState.drag`.

### Causa del movimiento de playhead (decisión 11)

`Event` gana un campo `cause`, puesto por el core en sus dos sitios de emisión:

| Origen | `cause` | Efecto en el panel |
|---|---|---|
| `Engine::select` (`engine.cpp:92`) | `select` | Mueve el marcador de standby. **El conjunto se conserva** |
| `Engine::fire` (`engine.cpp:73`) | `advance` | **Colapsa el conjunto** a esa cue |

Descartado llevar el id del cliente originador: obligaría al core a saber que existen clientes de
bridge, que es justo lo que no debe saber. Descartada también la heurística en el panel ("si el
`select` lo mandé yo, lo ignoro"): el problema es el panel que **no** lo mandó.

El campo viaja al JSON del evento y a `dev_server`.

### Módulo puro nuevo: `host/data/ui/selection.mjs`

Sin Preact ni DOM, como `dnd_drop.mjs`:

- Los gestos (ver Interacción).
- **Normalización** (decisión 5): poda de descendientes de un ancestro seleccionado.
- **Reconciliación** (decisión 12): tras cada `applySnapshot`, el conjunto se intersecta con las cues
  que existen en el snapshot nuevo. Sin esto, un borrado desde el otro panel deja ids fantasma.
- **Colapso** por `playhead_moved` con `cause: advance` (decisión 11).

### Módulo puro nuevo: `host/data/ui/cue_clone.mjs`

Re-acuñación de un conjunto, pura y con tests:

1. Ids nuevos para todo el subárbol de cada cue del bloque.
2. **Numeración consciente del lote** (decisión 19): se parte del máximo del show y se incrementa
   dentro del lote, en el orden de inserción. La función recibe el máximo, no lo consulta: así es
   pura y el host la alimenta con `next_auto_number`.
3. **Remapeo de `target`**: solo cuando el tipo lo interpreta como id de cue y el destino está
   **dentro** del bloque. Si apunta fuera, se resuelve por la regla de referencias.

No viajan: triggers, feedback ni `ButtonSlot::cue_ref`. Se copia la cue, no su cableado externo.

### Resolución de referencias al pegar (decisión 20)

Una sola regla por referencia, sin modo y sin preguntar si es la misma obra:

1. **El id existe en la obra destino** → se conserva. Cubre el caso normal, pegar en la misma obra.
2. **No existe, pero hay un objeto del mismo tipo con el mismo nombre** → se remapea a ese id.
3. **Ninguna de las dos** → según qué sea:
   - **Buses** (`params["sends"]`) → al **bus por defecto**, que ya es el destino de reasignación del
     proyecto (`show.h:14`, `commands.h:224-230`). Sonar por el bus equivocado no rompe nada y se ve.
   - **Destinos OSC/MIDI/HTTP** (en `params`) → se conserva el id muerto y la cue se marca **rota**
     (`mark_broken`, con motivo al Log). Caer a un defecto mandaría comandos al aparato equivocado en
     un espectáculo, que es peor que no mandarlos.
   - **`target` de una cue `control` que apunta fuera del bloque** → se limpia y la cue se marca rota.

Se marca roto en vez de rechazar el pegado o arreglarlo en silencio porque es el patrón que el
proyecto ya tiene: conjunto `broken`, icono `badge_broken`, `mark_broken` con motivo y
`revalidate_cue` que lo limpia al relinkar — la misma conversación que cuando falta un archivo de
media. Además deja **estado observable** que afirmar en tests y sonda, en vez de "no revienta".

### Comandos del core

| Comando | Firma | Nota |
|---|---|---|
| `RemoveCuesCommand` | `(const Show&, std::vector<std::string> ids)` | Cada localización se anota **mientras se toma**, o sea contra un árbol que las tomas anteriores ya han encogido; por eso `revert` recorre las tomas **hacia atrás**. Ordenar por índice interleava: `[a,b,c,d,e]` menos `a` y `c` vuelve como `[a,c,b,d,e]`. `cues_removed_on_apply()` reporta **la descendencia completa** |
| `MoveCuesCommand` | `(std::vector<std::string> ids, CueLocation to)` | Toma las N en orden visible e inserta contiguo. `revert` hacia atrás, por el mismo motivo |
| `EditCuesCommand` | `(std::vector<std::pair<Cue,Cue>>)` | Un before/after por cue. El patch se expande en el host |
| `AddCuesCommand` | `(CueLocation, std::vector<Cue>)` | Lo usan pegar y duplicar. `cues_removed_on_revert()` reporta **la descendencia** (decisión 23) |
| `ColorCuesCommand` | de `std::string` a `std::vector<std::string>` | Ya recorre descendencia y ya guarda `old_colors_` como vector |

**Etiquetas de undo en plural** ("Remove 5 cues"): `undo_label` va en el snapshot y es visible en la
UI; sin esto, borrar doce cues muestra "Remove cue".

### Arreglo del playhead con N cues

Los tres bucles de `engine.cpp:948,962,979` mueven el playhead a `next_in_sequence` por cada id
borrado. Con varios ids el resultado **depende del orden**: con `[c6, c5]` y el playhead en `c5`,
acaba en `c6`, que también se borra — playhead colgando.

El arreglo salta a la primera cue **superviviente**: se calcula el conjunto completo de ids que
desaparecen y se avanza mientras el candidato esté dentro de él. Se aplica a los tres bucles.

### Comandos del bridge

- `remove_cues { cue_ids }`
- `move_cues { cue_ids, location }`
- `edit_cues { cue_ids, patch }`
- `add_cues { location, cues }` → devuelve `{ cue_ids: [...] }` en `r.data` (decisión 22)
- `color_cue` acepta `cue_ids` además de `cue_id`

Los singulares se conservan (decisión 10).

**Semántica del patch de `edit_cues`**: fusión **superficial** en el primer nivel del objeto de cue,
en el vocabulario JSON de `cue_to_json`. `params` se **sustituye entero**: es una sección opaca por
tipo y una fusión profunda dejaría mezclas que ningún tipo sabe interpretar. Los envíos a buses viven
**dentro** de `params["sends"]`, así que tocar un crosspoint en multi-edit reenvía el `params`
completo de cada cue; es el precio de tratar `params` como opaco y se acepta.

**Vocabulario de borrado** (decisión 21): el patch lleva una lista `unset: ["duration_ms", ...]` con
las claves a quitar. Sin ella, quitar la duración propia a N cues es inexpresable, porque una fusión
no borra y `null` es ambiguo.

**Validación**: se valida el conjunto **entero antes de ejecutar** (decisión 16), replicando las tres
comprobaciones de `edit_cue`: tipo inmutable, número duplicado y `revalidate_cue` por cue. Un patch
que toque `params` sobre tipos heterogéneos se **rechaza** — la UI ya no lo ofrece (decisión 7), pero
el bridge es público.

**Tope de tamaño** (decisión 24): el panel mide el cuerpo de `add_cues` antes de enviarlo y da un
error con nombre. Precedente de s88: pasado el tope, el bridge escribe 413 y cierra mientras el
cliente aún sube, y `fetch` reporta conexión rota sin llegar a leer el estado.

### `computeMultiMove(show, ids, overId, zone)`

Hermana pura de `computeMove` en `dnd_drop.mjs`:

1. Rechaza si el padre de destino es una de las seleccionadas o desciende de una (extiende
   `isSelfOrDescendant`).
2. Calcula el índice **sobre el árbol ya sin las seleccionadas**, no sobre el actual.
3. Rechaza el no-op: soltar el bloque donde ya estaba.
4. Con la selección repartida entre varios padres o niveles, todas aterrizan **juntas y contiguas** en
   el destino, en orden visible.

## Interacción

### Selección

| Gesto | Efecto |
|---|---|
| Click | Selecciona una y mueve el playhead. Comportamiento actual, sin cambios |
| Ctrl+click | Añade o quita del conjunto. El playhead va a la última tocada |
| Shift+click | Rango desde el ancla hasta la clicada, en el orden **visible** (`currentFlatCues`, `app.js:900`) |
| Shift+flechas | Extiende el rango, reusando la navegación de `app.js:947` |
| Ctrl+A | Todas las de la lista activa. Requiere `preventDefault` |

**Arrastre**: arrastrar una fila que está en el conjunto mueve el conjunto entero; arrastrar una que
no lo está reinicia la selección a esa fila y mueve solo esa.

**Botones de la toolbar** (borrar, subir, bajar, indentar, sacar) y la **tecla Delete** operan sobre
el conjunto. El confirm de cue viva (`deleteCue`, `app.js:359`) pasa a "si alguna está viva" y el
mensaje dice cuántas.

**Vaciado del conjunto**: en `active_list_changed` y en `show_loaded`.

### Portapapeles

| Verbo | Tecla | Qué hace | Undo |
|---|---|---|---|
| Copiar | Ctrl+C | Serializa el conjunto normalizado al portapapeles | No entra en el stack |
| Cortar | Ctrl+X | Copia + `RemoveCuesCommand` | Un undo (el borrado) |
| Pegar | Ctrl+V | Re-acuña + `AddCuesCommand` | Un undo |
| Duplicar | Ctrl+D | Re-acuña e inserta detrás del bloque origen. **No toca el portapapeles** | Un undo |

**Dónde cae lo pegado**: detrás de la última cue del conjunto, en su mismo nivel. Sin selección, al
final de la lista activa. Es la misma regla que `addCueOfType` (`app.js:281-286`), que pasa a usarla
también cuando hay varias seleccionadas.

**Lo pegado queda seleccionado**, con el ancla en la primera — aplicado **tras el resync** con los ids
que devuelve `add_cues` (decisión 22).

**Action Buttons**: Ctrl+click en una fila limpia `abSelected` igual que el click simple. Con un botón
seleccionado, el inspector sigue mostrando la cue del botón y el multi-edit no se ofrece.

## Pintado

Sin variables ni colores nuevos: hay una deuda abierta de hexes fuera del sistema de variables y este
trabajo no la engorda.

- **Selección** = realce de fondo (`color-mix` sobre `--cue-bg`, como ya hace `.playhead` en
  `styles.css:50`), sin contorno.
- **Playhead** = contorno `--accent` de los cuatro lados, ya existente (`styles.css:51-55`).

El contorno dice cuál dispara GO, el realce dice cuáles se van a editar. Ambos sobre `--cue-bg` y sin
`background` en línea, según la regla de s79: una cue con color conserva su color.

## Inspector

En este orden:

1. **Canalizar por `commit` los 7 sitios que lo saltan** (`inspector.js:124,138,143,153,158,317,495`).
   Refactor sin cambio de comportamiento, cubierto por los tests existentes.
2. `commit` pasa a mandar `edit_cues` con el conjunto normalizado.
3. Los campos aprenden el estado **mixto**: el valor si todas coinciden, el marcador de mixto si no.

Editables en bloque: pre-wait, post-wait, duración, next action, armado, choke group, fades, buses y
crosspoints, color. Fuera: número y nombre (decisión 8).

## Trabajo previo: el bug preexistente

**Borrar un grupo puede dejar vivos a sus hijos.** `RemoveCueCommand::cues_removed_on_apply()`
devuelve solo la raíz (`commands.h:52`) mientras `take_cue` se lleva el subárbol; `Engine::stop`
trabaja por id de cue, así que un hijo sonando no recibe el `stop`. Lo mismo en `Engine::remove_cue`
(`engine.cpp:931-937`).

**Detectado leyendo, no verificado en ejecución.** Primera task del plan: reproducirlo. Si se
confirma, se arregla en **su propio commit, antes** del trabajo plural (decisión 17), y
`RemoveCuesCommand` nace ya reportando la descendencia.

## Verificación

- **Node puro**: `selection.mjs` (gestos, normalización, reconciliación, colapso por `cause`),
  `cue_clone.mjs` (re-acuñación, numeración de lote, `target` dentro y fuera del bloque, resolución de
  referencias por id/nombre/roto) y `computeMultiMove`.
- **Catch2 en el core**: los cinco comandos plurales con ida y vuelta de undo/redo; borrar un grupo y
  un hijo suyo a la vez; deshacer un pegado que trajo un grupo con hijos vivos; y el arreglo del
  playhead con la lista de ids **en orden inverso**, que es lo que destapa el fallo de orden.
- **Sonda CDP offline** contra `dev_server`. **`host/tools/dev_server.py` tiene que aprender los cinco
  comandos plurales y el campo `cause`, o la sonda mide un decorado** — trampa de s86 (pasar midiendo
  el fixture) y de s85 (sonda sin servidor). Task explícita del plan.
- **Comprobación en negativo** con `tools/debug/negcheck.py` y **smoke en vivo** en OBS, con **dos
  paneles**: la comprobación central de la decisión 11 es que un click en un panel **no** colapsa la
  selección del otro, y que un GO **sí**.
- **A verificar en el plan, no asumido** (decisión 18): si la API de portapapeles del navegador está
  disponible en el panel de LAN, servido por HTTP plano.

## Fuera de alcance

- Rectángulo de selección arrastrando: choca con el arrastre para mover cues, que ya ocupa el
  pointer-down sobre fila (`onRowPointerDown`), y aporta poco sobre shift+click en una lista de una
  columna.
- Selección que cruce listas: el conjunto es de la lista activa.
- Multi-selección en Action Buttons.
- Renumerar la selección: ya existe Renumber sobre la lista.
- Persistir la selección entre recargas del panel. **Consecuencia asumida**: recargar el panel pierde
  la selección, como ya pierde el zoom, la pestaña y el estado de arrastre.

## Riesgos

1. **El inspector es el grueso del riesgo.** El estado mixto toca todos los tipos de campo (texto,
   tiempo, dropdown, fader, crosspoints).
2. **La re-acuñación y la resolución de referencias son la pieza con más casos raros**: subárboles,
   referencias internas y externas, numeración de lote, pegado entre obras. Es puro y testeable, que
   es la única razón por la que es abordable.
3. **`cause` toca el struct de eventos del core**, que atraviesa core, bridge, `dev_server` y panel.
   Es un campo, pero el fallo por omitirlo en un sitio es silencioso: el panel colapsa o no colapsa
   sin decir por qué.
