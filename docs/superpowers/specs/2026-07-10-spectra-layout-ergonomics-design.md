# Spectra — Ergonomía de layout (diseño)

Fecha: 2026-07-10 · Sesión 27

## Objetivo

Mejorar la ergonomía de la superficie de la lista de cues sin tocar el motor: paneles
redimensionables y ocultables, drag & drop para reordenar y (des)anidar cues, y target
legible por ambos extremos. Todo UI-only (`app.js` + `styles.css` + módulos puros), sin
rebuild de la dll.

## Alcance

Dentro:
1. Persistencia de layout en localStorage.
2. Panel inspector (lateral) y panel inferior redimensionables.
3. Ambos paneles ocultables.
4. Fix de la columna target: truncado en medio (principio + final) y más estrecha por defecto.
5. Drag & drop de cues (reordenar y meter/sacar de grupos).

Fuera:
- Columnas redimensionables individualmente (autoajustan bien; target se resuelve con el fix nº 4).
- Reordenado con anidado por posición X del ratón (modelo A, VS Code). Se elige modelo B.
- Cualquier cambio en C++/motor (`move_cue` ya soporta lo necesario).

## 1. Persistencia (localStorage)

- Clave única `spectra.layout`, valor JSON:
  `{ inspectorWidth, bottomHeight, inspectorHidden, bottomHidden }`.
- Se carga al boot dentro de `uiState`. Si no hay valor guardado o es inválido, defaults:
  `inspectorWidth 320`, `bottomHeight 220`, `inspectorHidden false`, `bottomHidden false`
  (los tamaños actuales de `styles.css`).
- Se guarda en cada cambio: al soltar un divisor (no en cada frame del arrastre) y al togglear
  visibilidad.
- Razón del medio: es preferencia de UI local, no config de show (no va al `.spectra`) ni de
  motor (no va a `app_settings`, que es host-side y exigiría rebuild).

## 2. Paneles redimensionables

- **Inspector**: divisor vertical arrastrable en su borde izquierdo, dentro de `.main-row`.
  Arrastrar cambia `inspectorWidth`. Clamp 220–600px. La cuelist ocupa el resto (`flex:1`).
  El inspector ya tiene `width:320px; flex:none` propio (`styles.css:76`): el mapeo es directo,
  solo se sustituye el valor fijo por `inspectorWidth`.
- **Panel inferior**: divisor horizontal arrastrable en su borde superior. Arrastrar cambia
  `bottomHeight`. Clamp 120–500px.
  - **Hoy el panel inferior no tiene altura propia**: no existe regla `.bottom-panel` en
    `styles.css`; la altura la fijan `max-height:220px` en `.bus-panel` (`styles.css:105`) y
    `.tl-scroll` (`styles.css:133`). Reestructurar: `.bottom-panel` recibe `height:bottomHeight`
    + `display:flex; flex-direction:column; overflow:hidden`, el interior (bus/timeline) rellena
    (`flex:1`) y hace su propio scroll; se retiran/neutralizan esos `max-height:220px` interiores.
- Interacción pointer-based (pointerdown en el divisor → pointermove actualiza tamaño en vivo →
  pointerup commitea a localStorage). Mismo patrón que los handles de resize del timeline.
- Sin persistir durante el arrastre; solo al soltar.
- **Clamp contra el tamaño de ventana**: además del clamp absoluto, el inspector no puede dejar la
  cuelist por debajo de un mínimo (p.ej. 320px); en ventana estrecha el ancho efectivo del inspector
  se recorta. Lo cubre `layout.mjs` (recibe ancho de ventana disponible).

## 3. Paneles ocultables

- Dos toggles en la barra **Transport** (grupo "vista"), siempre visibles aunque el panel esté
  oculto, para poder traerlo de vuelta: "Inspector" y "Panel inferior".
- Oculto = el panel no se renderiza y su divisor desaparece; la cuelist ocupa el espacio liberado.
- Estado (`inspectorHidden` / `bottomHidden`) va a localStorage.

## 4. Fix de target

- Truncado en medio con dos spans: principio con `overflow:hidden; text-overflow:ellipsis`
  (flex-shrink), final anclado (flex none). Resultado: `C:\Users\…\audio\beep.wav`.
- La partición principio/final se hace por el último separador de ruta (`lastIndexOf` de `\`/`/`):
  el span final = último segmento (nombre de archivo, `flex:none`), el span principio = el resto
  (`flex:0 1 auto`, encoge con ellipsis). Es un `split` de string, no medición de anchos.
- Si el target **no tiene separador de ruta** (`lastIndexOf` = -1; p.ej. cues de control): fallback
  a mostrar el string entero con ellipsis normal, sin span final vacío.
- `max-width` de `td.target` baja de 220 a ~150px por defecto.
- Sustituye el truco actual `direction:rtl; text-align:left` (que solo enseña el final).

## 5. Drag & drop de cues

Backend: `move_cue { cue_id, location:{ list_id, parent_id, index } }` ya existe y lo usan
indent/outdent y las flechas (`app.js:37`, `moveTo`). Solo falta la superficie.

- **Implementación pointer-based** (no HTML5 DnD): control total del indicador de profundidad,
  sin ghost image de CEF, y verificable por CDP como los slices previos.
- Se arrastra una fila (pointerdown sobre la fila + **umbral de movimiento** de ~4px antes de
  considerar que es un arrastre y no un click).
- **Exclusión de hijos interactivos**: el pointerdown que nace sobre un botón de acción
  (`.actions button` ▶/❚❚/■), el chevron de grupo (`.group-toggle`) o un input/select de edición
  de celda NO inicia arrastre (esos elementos gestionan su propio evento).
- Convivencia con las interacciones existentes: por debajo del umbral, el gesto sigue siendo el
  `onClick=select` de la fila; el `onDblClick` de edición de celda no se ve afectado (dos clicks
  rápidos sin cruzar el umbral). El arrastre se cancela si se supera un tiempo/salida sin drop válido.
- **Línea indicadora** horizontal entre filas marca dónde cae, a la profundidad correcta.
- Commit al soltar (pointerup) → un solo `move_cue`, un undo por gesto. Escape cancela el arrastre
  sin mover.

**Modelo de destino (B):**
- Soltar **entre dos filas** = mismo padre que la fila de debajo del punto de inserción; al final
  de toda la lista = nivel superior (`parent_id ""`).
- Soltar **encima de la cabecera de un grupo** (grupo expandido) = se resalta y la cue entra como
  última hija de ese grupo (meter dentro).
- Sacar de un grupo = soltar en una posición cuyo destino sea nivel superior (p.ej. tras el último
  hijo, donde la fila de debajo ya es una cue top-level).
- No se usa la posición X del ratón para elegir nivel (eso es el modelo A, descartado en v1).

**Cálculo del destino** (a formalizar en el plan, módulo puro `dnd_drop.mjs` con tests):
- A partir del puntero Y sobre las filas visibles (planas, respetando colapsados) se obtiene el
  índice de inserción y, de la fila vecina, `list_id` + `parent_id` + `index`.
- **Ajuste off-by-one (crítico)**: `MoveCueCommand::apply` **quita y luego inserta**
  (`commands.h:81-84`), así que el `index` se interpreta en la lista **ya sin la cue arrastrada**.
  El índice visual (calculado sobre el árbol que aún incluye la cue) debe convertirse: si el destino
  cae en el **mismo padre** que el origen y en una posición **posterior** al índice de origen, se
  resta 1. Distinto padre, o posición anterior: sin ajuste. Confirmado contra el `down()` actual
  (`app.js:66`), que mueve a `index+1` para bajar una fila. Este ajuste vive en `dnd_drop.mjs` y es
  el foco de sus tests node.
- No se permite soltar una cue dentro de sí misma ni de sus descendientes (guard en `dnd_drop.mjs`).

## Arquitectura / archivos

- `app.js`: `uiState` extendido (tamaños, ocultos, estado de arrastre); load/save de localStorage;
  divisores de resize; toggles en Transport; handlers de drag & drop en `CueRow`/`CueList`;
  render de la línea indicadora.
- `styles.css`: divisores, línea indicadora de drop, resaltado de grupo, target middle-ellipsis,
  clases de panel oculto.
- Módulo(s) puro(s) nuevos con tests node, candidatos:
  - `layout.mjs`: clamps de tamaño (parse/clamp de width/height, defaults, serialización localStorage).
  - `dnd_drop.mjs`: cálculo de destino (índice + parent) a partir de la geometría de filas, y guard
    de descendiente. Tests puros con fixtures de árbol de cues.

## Verificación

- Tests node de los módulos puros (`layout.mjs`, `dnd_drop.mjs`).
- Sonda CDP offline contra `dev_server.py`:
  - Resize inspector/bottom (arrastre de divisor → tamaño esperado; persistencia leyendo localStorage).
  - Toggle ocultar/mostrar cada panel (presencia en el DOM + localStorage).
  - Target: markup de dos spans, principio+final visibles.
  - Drag & drop: reordenar en el mismo nivel, meter en grupo, sacar de grupo (comando `move_cue`
    emitido con `parent_id`/`index` esperados). Guard de auto-anidado.
  - **Límite del `dev_server`**: no reaplica `move_cue` ni reenvía snapshot (solo guarda `LAST_POST`
    y responde ok, `dev_server.py:150-165`). El CDP solo puede afirmar el **comando emitido**, no el
    re-render del árbol movido; la corrección del índice (incluido el off-by-one) se valida en los
    tests node de `dnd_drop.mjs`. La fixture ya trae un grupo con hijas (`g1`, `dev_server.py:28-40`).
- Smoke manual del usuario en OBS al final. Incluye lo no verificable offline: **persistencia real
  de localStorage en el panel CEF entre reinicios de OBS** (offline no reinicia el panel) y el
  resultado visual de los moves.

## Notas

- Nit heredado (no de este slice): las labels de descriptor aún dicen "Media in (ms)" aunque el
  campo acepta `m:ss`/`Ns`; se corrige en el próximo rebuild de dll, no aquí (UI-only).
