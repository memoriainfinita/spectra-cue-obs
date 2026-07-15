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

Pestaña por defecto al cargar: **Inspector**.

### Comportamiento al cambiar de selección

- Las pestañas por-selección (Inspector, Timeline) reflejan la cue/grupo seleccionado (el inspector ya lo hace por dato; no requiere lógica nueva).
- **Auto-focus a Inspector** al cambiar de selección **solo si** la pestaña activa es una por-selección (Inspector o Timeline). Si la activa es Buses (global), la selección no cambia de pestaña.
- Decisión: resuelve el caso de uso de editar rápido sin sacar al usuario del mixer global mientras trabaja en él.

### Cambios de estructura

Retirar del lateral derecho:
- Columna `Inspector` de `main-row` (`app.js:553-556`).
- Divisor de ancho del inspector: `onInspectorResizeDown` (`app.js:513-524`), variable CSS `--inspector-w`, uso de `effInspW`.
- `clampInspectorWidth`, `inspectorWidth`, `inspectorHidden` de `layout.mjs` (constantes INSP_MIN/MAX, campos de `LAYOUT_DEFAULTS`/`parseLayout`/`serializeLayout`). El ocultado del inspector queda subsumido en `bottomHidden` (es una pestaña del panel inferior).

Añadir en `BottomPanel`:
- Tercera pestaña `inspector`, renderizando `<Inspector>` (misma prop `abSelected` que hoy recibe para el modo edición de Action Buttons).
- `uiState.bottomTab` admite `"inspector"`; default inicial `"inspector"`.

### Reflow del inspector (CSS)

El inspector pasa de columna alta-estrecha (~320px de ancho, alto de ventana) a franja ancha-baja (ancho de ventana, `bottomHeight` ~220px). Sus campos deben reflowar horizontalmente (multi-columna) para aprovechar el ancho y no exigir scroll vertical excesivo. Trabajo de CSS; sin cambios de lógica ni de los componentes de campo.

### Migración de layout persistido

`localStorage` puede traer `inspectorWidth`/`inspectorHidden` de sesiones previas. `parseLayout` los ignora al dejar de leerlos (tolerante a claves extra, ya lo es). Sin migración explícita necesaria.

## Fuera de alcance

- Re-arquitectura del inspector en sub-pestañas Basics/Triggers/tipo (modelo QLab): slice propio futuro, no aquí.
- Sidebar, listas múltiples, Active Cues: slices 2 y 3.
- Cualquier cambio en core, bridge, persistencia de show o comandos.

## Testing

- Tests node existentes de `layout.mjs` (clamps/parse/serialize): actualizar a la forma sin `inspectorWidth`/`inspectorHidden`; deben seguir verdes.
- Sonda CDP offline contra `dev_server`: seleccionar una cue → la pestaña Inspector refleja sus campos; cambiar a Buses y seleccionar otra cue → sigue en Buses (no auto-focus); Timeline disponible solo con grupo timeline.
- Smoke del usuario en OBS.

## Riesgo

[BAJO] — UI only. Sin core/bridge/persistencia de show. Rollback: revertir el commit del slice.
