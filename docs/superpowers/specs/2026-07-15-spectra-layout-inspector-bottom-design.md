# Spectra — Reorg de layout: inspector al panel inferior (slice 1 de 3)

Fecha: 2026-07-15
Estado: diseño aprobado (pendiente ejecución)

## Contexto

Slice 1 de un trabajo mayor de 3 piezas hacia un sidebar tipo QLab:

1. **Reorg de layout** (este spec): mover el inspector al panel inferior como pestaña, liberando el lateral derecho.
2. **Sidebar + listas múltiples**: sidebar derecho con pestañas Lists / Active Cues; implementar Lists (core commands add/rename/remove/reorder + bridge + UI, cambio de lista activa).
3. **Active Cues**: la otra pestaña del sidebar.

Orden decidido con el usuario: 1 → 2 → 3, cada uno su propio ciclo spec → plan → ejecución.

QLab soporta varias cue lists por workspace ([docs](https://qlab.app/docs/v5/fundamentals/cue-lists/)) y su inspector es un panel inferior cuyas pestañas cambian según la cue seleccionada ([docs](https://qlab.app/docs/v5/fundamentals/inspector/)). El objetivo a medio plazo se acerca a ese modelo; este slice solo prepara el hueco físico.

## Objetivo

Liberar el lateral derecho moviendo el inspector al panel inferior. Sin cambios en core, bridge, persistencia de show ni lógica de datos: solo estructura de UI.

## Estado actual (verificado en código)

Layout en `app.js` → `App` (`main-row` + panel inferior):

```
[ Cuelist | Action Buttons | Inspector ]   (main-row, izq→der)
[ Bottom panel: pestañas Buses / Timeline ] (BottomPanel)
```

- `Inspector` (columna derecha, `app.js:553-556`): panel único con scroll, ya por-selección (refleja la cue/grupo seleccionado, se reordena por tipo, incluye editor de sends y fades). Ancho redimensionable vía `onInspectorResizeDown` + `--inspector-w`; ocultable vía `inspectorHidden`.
- `BottomPanel` (`app.js:495-511`): pestañas `buses` / `timeline` (`uiState.bottomTab`, default efectivo `buses`). `timeline` solo disponible con grupo timeline seleccionado (`timelineAvailable`). Alto redimensionable (`bottomHeight`), ocultable (`bottomHidden`).
- `layout.mjs`: constantes y clamps. `inspectorWidth` (default 320, INSP_MIN 220 / MAX 600, reserva CUELIST_MIN), `inspectorHidden`; persistido en `localStorage` (`LAYOUT_KEY`).

Naturaleza de cada pestaña de destino:
- **Inspector**: por-selección.
- **Timeline**: por-selección (del grupo seleccionado).
- **Buses**: **global** (mixer master por bus; no depende de la selección). Excepción reconocida: QLab no tiene equivalente — los buses con nombre son concepto propio de spectra; su nivel global no vive en el inspector de QLab sino en Workspace Settings. Decisión del usuario: mantenerlo como pestaña global en el panel inferior.

## Diseño

### Layout resultante

```
[ Cuelist (más ancha) | Action Buttons ]   (main-row)
[ Bottom panel: Inspector | Timeline | Buses ]
```

- `Inspector` sale de `main-row` y pasa a ser la primera pestaña del `BottomPanel`.
- `Timeline` y `Buses` se conservan tal cual (contenido sin cambios).
- La cuelist ocupa el ancho liberado.

### Pestañas del panel inferior

Orden: **Inspector | Timeline | Buses**.

- **Inspector**: siempre disponible.
- **Timeline**: disponible solo con grupo timeline seleccionado (`timelineAvailable`), igual que hoy.
- **Buses**: siempre disponible.

Pestaña por defecto al cargar: **Inspector** (`uiState.bottomTab` inicial `"inspector"`; no se persiste, arranca ahí cada carga).

Resolución de la pestaña activa (sustituye la lógica actual de `BottomPanel`, `app.js:497`, que cae a `buses`): honrar `uiState.bottomTab` ∈ {`inspector`, `timeline`, `buses`}; si vale `"timeline"` pero `!timelineAvailable`, caer a **`inspector`** (no a `buses`).

### Modelo de selección (verificado en código)

No hay estado de "selección" separado: la cue que refleja el inspector es el **playhead de la lista activa**, `st.playheads[st.activeListId]` (`inspector.js:300-301`). En modo edición de Action Buttons con un botón seleccionado (`uiState.abSelected`), el inspector muestra la cue de ese botón en su lugar (`inspector.js:294-298`, prop `abSelected` en `app.js:556`).

El playhead cambia por dos vías, ambas emiten `playhead_moved`:
- **Selección manual**: click de fila → `postCmd("select", …)` (`app.js:400`); flechas ↑/↓ → `postCmd("select", …)` (`app.js:631`).
- **Avance por transporte**: GO → `postCmd("go")` (`app.js:622`) fija y avanza el playhead.

Como ambas producen el mismo evento, el auto-focus **no puede** engancharse a `playhead_moved` ni a un watcher del estado `playheads`: se dispararía en cada GO durante el show y sacaría al usuario de Buses/Timeline. Debe engancharse en los **sitios de origen** de la selección manual.

### Comportamiento al cambiar de selección

- Las pestañas por-selección (Inspector, Timeline) reflejan la cue/grupo seleccionado (el inspector ya lo hace por dato; no requiere lógica nueva).
- **Auto-focus a Inspector** solo en **selección iniciada por el usuario**:
  - los dos sitios que emiten `select` (click de fila `app.js:400`, navegación con flechas `app.js:631`);
  - seleccionar un Action Button en modo edición (cambio de `uiState.abSelected` por click del usuario).
- **Nunca** por `playhead_moved` derivado de GO / transporte (el avance del playhead en reproducción jamás cambia de pestaña).
- **Guarda**: el cambio a Inspector solo ocurre si la pestaña activa es una por-selección (Inspector o Timeline). Si la activa es Buses (global), la selección manual no cambia de pestaña. Preserva el mixer global mientras el usuario trabaja en él.

### Cambios de estructura

Retirar del lateral derecho:
- Columna `Inspector` de `main-row` (`app.js:553-556`).
- Divisor de ancho del inspector: `onInspectorResizeDown` (`app.js:513-524`), variable CSS `--inspector-w`, uso de `effInspW` (`app.js:543-544`).
- `clampInspectorWidth`, `inspectorWidth`, `inspectorHidden` de `layout.mjs` (constantes INSP_MIN/MAX, campos de `LAYOUT_DEFAULTS`/`parseLayout`/`serializeLayout`).
- **Botón toggle del inspector**: el view-toggle `toggle_inspector` del Transport (`app.js:260-262`) y su string `S.toggle_inspector` (`strings.json`). Ya no aplica ocultar "solo el inspector": es una pestaña. Conservar `toggle_buttons` y `toggle_bottom` (este último oculta todo el panel inferior). El ocultado del inspector queda subsumido en cambiar de pestaña o en `bottomHidden`.

Añadir en `BottomPanel`:
- Tercera pestaña `inspector`, renderizando `<Inspector>` con la misma prop `abSelected` que hoy calcula `App` (`app.js:556`): `(uiState.abEdit && !L.buttonsHidden) ? uiState.abSelected : null`. Esa lógica se traslada al render de la pestaña Inspector dentro de `BottomPanel`.
- Botón de pestaña Inspector como primero en `bottom-tabs`; `uiState.bottomTab` admite `"inspector"`.

### Interacción con el modo edición de Action Buttons

Con `uiState.abEdit` activo y un botón seleccionado, el inspector muestra la cue del botón. Al vivir el inspector en una pestaña, seleccionar un botón debe **enfocar la pestaña Inspector** (misma regla de auto-focus por acción del usuario), o el usuario no vería la superficie que está editando. Sin esto, editar un botón desde Buses/Timeline no mostraría nada.

### Reflow del inspector (CSS)

El inspector pasa de columna alta-estrecha (`.inspector { width: var(--inspector-w); overflow-y:auto }`, `styles.css:92`) a franja ancha-baja dentro de `.bottom-panel` (ancho completo, alto `bottomHeight` ~220px). Cambios de CSS:
- Variante de `.inspector` para el panel inferior: `width:auto; flex:1` en lugar del ancho fijo.
- Reflow horizontal de `.insp-fields` (hoy cada label es `grid-template-columns: 110px 1fr` apilado, `styles.css:102`): disponerlos en varias columnas para aprovechar el ancho y evitar scroll vertical excesivo.

Sin cambios de lógica ni en los componentes de campo.

### Migración de layout persistido

`localStorage` puede traer `inspectorWidth`/`inspectorHidden` de sesiones previas. `parseLayout` los ignora al dejar de leerlos (tolerante a claves extra, ya lo es). Sin migración explícita necesaria.

## Fuera de alcance

- Re-arquitectura del inspector en sub-pestañas Basics/Triggers/tipo (modelo QLab): slice propio futuro, no aquí.
- Sidebar, listas múltiples, Active Cues: slices 2 y 3.
- Cualquier cambio en core, bridge, persistencia de show o comandos.

## Testing

- Tests node existentes de `layout.mjs` (clamps/parse/serialize): actualizar a la forma sin `inspectorWidth`/`inspectorHidden`; deben seguir verdes.
- Sonda CDP offline contra `dev_server`, casos clave:
  - Selección manual de cue (click) estando en Inspector o Timeline → pestaña Inspector con los campos de la cue.
  - Estando en **Buses**, click en otra cue → **sigue en Buses** (guarda; no auto-focus).
  - **GO** avanzando el playhead → la pestaña activa **no cambia** (regresión crítica del auto-focus; el evento `playhead_moved` de GO no debe conmutar pestaña).
  - Pestaña `timeline` con selección no-timeline → cae a **Inspector** (no a Buses).
  - Modo edición de Action Buttons: seleccionar un botón enfoca Inspector y muestra la cue del botón.
- Smoke del usuario en OBS.

## Riesgo

[BAJO] — UI only. Sin core/bridge/persistencia de show. Rollback: revertir el commit del slice.
