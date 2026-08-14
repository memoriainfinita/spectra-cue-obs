# Slice de UX — diseño

Fecha: 2026-08-01 (sesión 78)

## Origen

Auditoría de UI pedida por el usuario sobre el código de `host/data/ui`, más dos TODO abiertos en
`state.md` en la misma sesión. Todo el contenido de este documento procede de esa auditoría o de
decisiones tomadas por el usuario en la conversación de brainstorming.

Hallazgos que cubre: A1-A3, B1-B5, C1-C3.

## Estado de ejecución

Actualizado en s81. **Los bloques "Defecto:" de cada sección describen el código de s78** y se conservan
como el diagnóstico que motivó cada decisión: no son una descripción del código actual.

| Sección | Plan | Sesión |
|---|---|---|
| 1 Modal y teclado | `2026-08-01-spectra-ux-keyboard-modals.md` | s78 |
| 2 Diálogo de configuración | `2026-08-01-spectra-ux-settings-dialog.md` | s78 |
| 3 Inspector agrupado | `2026-08-01-spectra-ux-inspector-groups.md` | s78 |
| 4 Color y estados | `2026-08-01-spectra-ux-cue-color.md` | s79 |
| 5 Errores y Log | `2026-08-02-spectra-ux-errors-log.md` | s80 |
| 7 Foco, 8 desplegables, 9 cadenas | `2026-08-02-spectra-ux-focus-dropdown.md` | s81 |
| 6 acciones, 10 iconos, 11 contraste, 12 edición | `2026-08-02-spectra-ux-consistency.md` | pendiente |

Las secciones 9 (cadenas) y 4 (comando de color) no tuvieron plan propio: la 9 se plegó en el plan de
la 7 porque son las etiquetas de los mismos arrays de opciones que la migración reescribe, y el comando
de color se ejecutó dentro del plan de la 4, que es lo único del slice que toca C++.

## Regla de superficies

Decisión del usuario. Cada superficie responde a una pregunta y solo a esa:

| Superficie | Contiene |
|---|---|
| Sidebar | Qué está pasando y dónde estoy: Lists, Active Cues, Log |
| Panel inferior | La cue seleccionada: inspector, timeline, waveform, warp |
| Modal de configuración | Ajustes que persisten: bloque Show y bloque Application |

Consecuencia directa: las 6 pestañas globales que hoy resuelve `resolveBottomTab`
(`layout.mjs:63-68`: buses, osc, http, midi, feedback, control) salen del panel inferior.

## 1. Modal compartido y teclado (A1)

Defecto: `app.js:825-868` es un `keydown` en `document` que solo se inhibe si el foco está en
`input/textarea/select` (`app.js:827`). Con un modal abierto y el foco en un botón o en el body,
Espacio dispara `go` y Escape dispara `panic`. Ningún modal atrapa el foco ni cierra con Escape;
`NetworkModal` cierra por clic en el backdrop (`app.js:438`), `ConfirmModal` y `RenumberModal` no.

Componente `Modal` compartido del que cuelgan `ConfirmModal`, `RenumberModal`, `NetworkModal` y el
nuevo diálogo de configuración. Aporta:

- Escape cierra el diálogo superior.
- El foco entra al abrir y se restituye al elemento de origen al cerrar.
- Tab cicla dentro del diálogo.
- Mientras haya un modal abierto, el `keydown` global sale antes de ejecutar ninguna acción.

Va primero: el diálogo de configuración se apoya en él.

Dos defectos más del mismo teclado global, verificados en el código y no cubiertos por lo anterior:

- **Cerrar un desplegable con Escape dispara `panic`.** `dropdown.js:19-21` escucha Escape en fase de
  captura y cierra la lista, pero no detiene la propagación; el manejador global (`app.js:858`) lo
  recibe después y, como el foco está en un `<button>` y no en un campo, ejecuta `panic`. Ocurre hoy,
  con el show en marcha. El manejador del `Dropdown` debe consumir la tecla cuando hay una lista
  abierta.
- **Espacio no puede activar el botón enfocado.** `app.js:857` hace `preventDefault()` y lanza `go`
  ante cualquier Espacio fuera de un campo, así que un botón alcanzado con Tab no se activa con la
  tecla que todo el mundo espera. Hoy no molesta porque sin anillo de foco nadie navega con Tab; en
  cuanto la sección 7 lo haga visible, será el primer tropiezo. Espacio conserva `go` como acción
  global, salvo cuando el foco está en un elemento activable, donde lo activa.

## 2. Diálogo de configuración (TODO de UX, punto b)

Modal con navegación lateral izquierda, ocupando casi todo el viewport. Navegación partida en dos
bloques rotulados, porque la persistencia difiere y mezclarlos sin decirlo produce la sorpresa de
"he guardado el show, por qué no se guardó el puerto":

- **Show** (se guarda en el `.spectra`): buses, destinos OSC, destinos HTTP, destinos MIDI, feedback,
  control (triggers).
- **Application** (`AppSettings`, de la instalación): red, incluido el puerto del bridge que hoy vive
  en `NetworkModal` (`app.js:433`).

Criterio de corte entre diálogo e inspector = **alcance, no tema**: al diálogo va la *definición* de
los objetos globales; en el inspector se queda la *asignación* por cue (a qué buses manda con sus
crosspoints, qué destino usa la cue de integración). Aplica igual a cualquier opción futura con esa
doble faceta.

Los paneles se reutilizan tal cual (`buses.js`, `osc_destinations.js`, `http_destinations.js`,
`midi_destinations.js`, `feedback.js`, `triggers.js`); cambia dónde se montan, no su contenido.

**El diálogo desarma el teclado mientras está abierto**, por la regla de la sección 1. Es aceptable
aquí y no lo era para el Log: la configuración se edita entre funciones, no mientras algo suena. Queda
escrito para que la asimetría sea deliberada y no un descuido.

**El bloque Application puede quedar vacío.** El botón de red solo existe si hay direcciones LAN
(`app.js:424`, `LAN_URLS.length`) y el campo de puerto solo si la página se sirve en loopback
(`app.js:448`, `IS_LOCAL`). Abierto desde un cliente remoto, ese bloque no tendría contenido. El
bloque se muestra siempre, con el motivo escrito en lugar de los controles ausentes: un bloque que
desaparece sin explicación se lee como un fallo.

## 3. Inspector agrupado (C3, C2)

Hoy son dos secciones: `BasicsTab` con ~15 campos en una rejilla plana (`inspector.js:64-147`,
`styles.css:120`) y la sección del tipo (`inspector.js:460`).

Pasa a cinco grupos, en este orden:

| Grupo | Contiene | Por defecto |
|---|---|---|
| Identity | número, nombre, notas, color | abierto |
| ‹tipo› | campos del descriptor + Media out | abierto |
| Timing | pre-wait, duración, post-wait, fade in/out y curvas | abierto |
| Behavior | next action, retrigger, armed, choke group, group mode, repeat/shuffle | plegado |
| Buttons | lo que ya aparece al seleccionar una celda de botón (`inspector.js:444`) | abierto |

Dos cambios de fondo además del reparto:

- **La sección del tipo sube al segundo puesto.** Hoy está debajo de los ~15 campos de Basics y es lo
  que más se toca (archivo, volumen, bus, escena de OBS).
- **El estado abierto/plegado de cada grupo se recuerda** en `localStorage`, junto al layout
  (`LAYOUT_KEY`). Sin esto, plegar Behavior no sirve: vuelve a abrirse en cada repintado.
  `parseLayout` y `serializeLayout` (`layout.mjs:20-55`) enumeran sus campos uno a uno y
  `layout.test.mjs` los cubre: el campo nuevo obliga a tocar los tres.

**Choke group (C2)** deja de ser un entero desnudo (`inspector.js:130`, `number` con `min: 0` donde 0
significa "ninguno"). Pasa a desplegable con "None" + los grupos ya usados en el show + "New group…".
El modelo no cambia: 0 sigue siendo "ninguno" en el core.

## 4. Color de cue y estados

### Paleta (TODO de color)

Seis colores fijos más "None" (el `color = 0`, que hoy el picker no permite elegir) y "Custom…", que
abre el `<input type="color">` actual (`inspector.js:72`). El modelo no cambia: enteros en `cue.color`.

| | Hex |
|---|---|
| Rojo | `#d1495b` |
| Naranja | `#e07a3f` |
| Amarillo | `#d9c04a` |
| Verde | `#4aa96c` |
| Azul | `#4a8fd1` |
| Violeta | `#8a6ad1` |

Dato consultado en la documentación de QLab 5: allí son 20 colores (8 básicos + 12 extendidos) y la
razón declarada de ampliarlos fue soportar la deficiencia de visión del color. Decisión del usuario:
quedarse en 6, porque "Custom" ya permite al usuario elegir el color que necesite.

### Fondo de fila

El color pinta la fila entera, no un velo. Petición del usuario, con Reaper como referencia: que un
bloque de cues se lea como bloque.

- Fondo de fila = color de cue mezclado fuerte con `--row` (~70%). Sustituye al `${color}40`
  concatenado de hoy (`app.js:548`), que es un 25% sobre fondo oscuro y es la causa del síntoma
  reportado "el color elegido no es el que se muestra, se ven oscuros".
- **El color de texto se calcula por luminancia del fondo resultante**: claro sobre fondos oscuros,
  casi negro sobre los claros. No es opcional: con "Custom" el usuario puede elegir blanco.
- **La banda lateral izquierda desaparece** (`app.js:583`). Existía para mostrar el color verdadero
  cuando el fondo era un lavado tenue; con el fondo pintado entero, una cue con color ya lo muestra en
  toda la fila y una cue sin color no tiene nada que mostrar. El borde izquierdo queda libre para el
  puntero del playhead de la columna de estado.

### Colorear un grupo

Colorear varias cues a la vez se hace aplicando el color de una cue de grupo a sus hijos.

**Requiere un comando propio en core/host, no es trabajo de UI.** `edit_cue` edita una cue
(`inspector.js:35`): hacerlo desde el cliente serían N comandos y por tanto **N entradas de deshacer**,
de modo que quitar el color a un grupo de 12 cues exigiría 12 pasos de undo. El comando nuevo aplica el
color a la cue de grupo y a su descendencia, y se deshace en un solo paso.

### Estados fuera del fondo

Verificado en la documentación de QLab 5: el estado no vive en el fondo de la fila. El playhead es un
triángulo en el borde izquierdo; el estado de reproducción lo lleva la barra de progreso (verde
sonando, amarillo en pausa); los problemas van en una columna de estado con iconos (X roja para rota,
triángulo amarillo para aviso).

Se adopta esa separación. Hoy los estados de spectra están repartidos en tres mecanismos que compiten
con una fila coloreada: fondo azul (`styles.css:36`, `tr.cue.playhead`), texto verde en negrita
(`styles.css:37`, `tr.cue.running td:nth-child(2)`) y badges de fondo rojo junto al nombre
(`app.js:601-602`). Los badges rojos sobre una fila roja de usuario son el caso peor.

- **Columna de estado nueva**, estrecha, a la izquierda: puntero del playhead, punto de sonando o
  pausado, icono de rota o desarmada.
- **El fondo de fila queda para el usuario**, siempre.
- **La barra de progreso se queda como está**: ya es verde y vive pegada al borde inferior
  (`styles.css:42-43`), sin ocupar fondo.
- **El color de cue nunca pinta texto ni estados**, solo fondo de fila. Es lo que ya hace el código;
  queda escrito como regla para que un verde de usuario no se confunda con `--running`.

### Cómo se aplica el color

**Por propiedad personalizada en la fila, no por `background` en línea.** Hoy `app.js:548` escribe
`style="background:..."` directamente en el `<tr>`, y por eso el código tiene que descartar el color en
la fila del playhead: un estilo en línea gana a cualquier clase (comentario en `app.js:545-546`). Con
el color mandando en el fondo, ese conflicto se multiplica.

La fila declara `--cue-color` y la hoja de estilo compone a partir de ahí:

- `--cue-bg`: el fondo compuesto de la fila.
- `--cue-fg` y `--cue-fg-dim`: el texto calculado por luminancia, y su variante atenuada.

Con eso las clases de estado vuelven a poder ganar sin pelearse con el atributo `style`, y los
descendientes que hoy fijan color propio dejan de quedar fuera del cálculo: `td.target`
(`styles.css:61`, `--dim`), los botones de acción (`styles.css:67`, `--dim`), las badges de rota y
desarmada (`styles.css:53-54`, fondo rojo y gris) y el botón del desplegable de next action pasan a
derivar de `--cue-fg` / `--cue-fg-dim`. Sin esto, el contraste automático arreglaría el texto principal
y dejaría media fila ilegible.

**Los indicadores de arrastre siguen siendo legibles.** `.drop-before` / `.drop-after` pintan un
`box-shadow` de acento (`styles.css:39-40`) y sobreviven sobre cualquier fondo; `.drop-into` sí pinta
fondo (`styles.css:41`, acento al 22%) y sobre una fila de color fuerte se perdería, así que pasa a un
tratamiento de contorno como sus dos hermanos.

**La columna de estado cambia la tabla.** El `thead` declara 9 columnas fijas (`app.js:652-658`) y
`EditCell` congela el ancho de la celda al entrar en edición (`app.js:470`). La columna nueva obliga a
tocar cabecera, plantilla de fila y ese cálculo de ancho.

**La zebra desaparece para las cues con color.** `tr.cue:nth-child(odd)` (`styles.css:35`) alterna
fondo hoy. Sobre una fila pintada, alternar el color del usuario lo falsearía; se mantiene solo en las
cues sin color, donde sigue cumpliendo su función de separar filas.

**Los Action Buttons se rigen por la misma regla.** `action_buttons.js:103` compone `--ab-tint` a
color pleno y `styles.css:248` lo usa como `background`, con el texto fijo: misma patología de
contraste que las filas. El cálculo de texto por luminancia se aplica también ahí.

### Playhead

Un solo tratamiento, aplicado igual tenga la cue color o no:

- Contorno de acento de 2 px en los cuatro lados (`--accent` no lo usa ninguna fila para otra cosa).
- Puntero triangular en la columna de estado.
- Realce del fondo respecto a su propio color de base: sin color sube desde `--row`, con color sube
  desde el color del usuario.

Se descarta dar un tratamiento distinto según si la cue tiene color, aunque cubriría ambos casos: la
regla cambiaría según un dato de la cue.

~~**Pendiente de validar en vivo**~~ — **RESUELTO en el smoke de s79, decisión del usuario: el contorno
se queda, sin plan B.** Sobre fila sin color se lee muy claro; sobre fila de color es más sutil pero
visible, y el triángulo de la columna de estado refuerza. La cue seleccionada conserva su color, que
era justo lo que el plan B habría sacrificado.

## 5. Errores y Log (A3)

Defecto: `store.js:45-49`, `setNotice` es un único toast que se autodestruye a los 3 s, sin severidad
ni descarte manual. Desde s75 los `cue_error` (destino MIDI/HTTP inexistente, conexión rechazada)
entran por ese mismo canal que "archivo copiado".

- **Severidad en el toast**: `info` se va sola; `error` se queda hasta que se descarta. Los tres puntos
  de llamada actuales quedan repartidos así: `cue_error` (`store.js:120`) y el fallo de importación
  (`inspector.js:239`) pasan a `error`; el aviso de copiado o enlazado (`inspector.js:236`) sigue
  siendo `info`.
- **Pestaña `Log` en el sidebar**, hermana de Active Cues, con búfer circular en memoria de los
  últimos ~200 sucesos. Cliente puro: los eventos ya llegan por SSE, no hace falta ruta nueva.

Tres puntos que el búfer tiene que resolver:

- **Filtrar el spam.** `cue_progress` y `bus_level` se excluyen, los mismos dos que ya filtra el event
  logger de s39 por esa razón. Sin el filtro, una sola cue sonando consume las 200 entradas en
  segundos.
- **Engancharse en `onEvent`, no en `store.applyEvent`.** `onEvent` (`app.js:889-893`) sale antes para
  `show_loaded` y `show_edited` (dispara `resync`) y encola en `pendingEvents` durante el resync:
  alimentarse de `applyEvent` significaría perder esos dos y ver reordenados los reencolados.
- **Sellar la hora en el cliente al recibir.** `Event` lleva `Ms time` y se serializa
  (`bridge_events.cpp:24`), pero es tiempo del reloj del motor, no hora de pared. El log se lee durante
  la función y necesita hora real.

Se descarta exponer en la UI el archivo del event logger de s39 (JSONL en
`obs_module_config_path("logs")`, sin superficie en la UI): obligaría a una ruta nueva en el bridge y
a paginar un archivo que crece, para un problema que el búfer en memoria cubre durante la función.

Se descartó, por decisión razonada tras propuesta del usuario, meter el Log en el modal de
configuración: el modal es bloqueante, tapa la lista de cues y el transporte, y con el arreglo A1
además inhibe los atajos globales — mirar el log desarmaría el teclado justo cuando algo acaba de
fallar en directo.

## 6. Acciones de fila (A2)

Defecto: `styles.css:67-69`, `td.actions button { visibility: hidden }`, visibles solo con
`tr.cue:hover` (`styles.css:69`). La acción más directa sobre una cue es invisible hasta apuntar, y en
táctil no existe hover.

Se ven siempre, atenuadas, y pasan a opacidad plena con hover o foco. Se rigen por la misma regla de
contraste automático que el texto: sobre una fila coloreada se recalculan, no se quedan en `--dim`.

## 7. Foco (B1)

Defecto: cero coincidencias de `:focus` en `styles.css` y cero atributos `aria-*`/`role` en los `.js`.

Regla global `:focus-visible` con anillo de acento para botones, campos, textareas y el `Dropdown`
propio (`dropdown.js`), que hoy no tiene ninguno. Una regla en la hoja, no un cambio por componente.

**El `Dropdown` gana operación por teclado**, y esto es requisito previo de la sección 8, no un extra.
Hoy `dropdown.js` no tiene manejo de teclas más allá de un Escape global (`dropdown.js:19-21`) ni
roles. Migrar los `<select>` nativos sin esto sustituiría controles que se operan con teclado por
otros que solo responden al ratón: el slice dejaría la aplicación peor de lo que está. Alcance:
flechas para recorrer opciones, Enter para elegir, Escape para cerrar, Home/End, y los roles ARIA
correspondientes.

Corregido en s81: **el botón ya era alcanzable con Tab**. La redacción original decía que `dropdown.js`
"no tiene `tabIndex`", que es cierto y a la vez irrelevante: `.dd-btn` es un elemento `<button>`, que
es enfocable de serie. No hacía falta añadir ninguno — salvo `tabIndex="-1"` en las *opciones*, para
que Tab salga del control en vez de recorrerlas una a una.

**El teclado del `Dropdown` obliga a tocar la trampa de foco del modal**, cosa que esta sección no
anticipó. `modal.js:12` declara su selector de elementos enfocables empezando por `button`, y un
`<button tabindex="-1">` casa con `button`: las opciones de una lista abierta dentro del diálogo de
configuración entrarían en el ciclo de Tab, y la trampa envolvería sobre una opción en vez de sobre el
último control del diálogo. `buses.js` y `triggers.js` ya pintan desplegables ahí dentro. El filtro
correcto es `tabIndex >= 0`, no el selector.

## 8. Desplegables (B2)

Defecto: conviven dos sistemas. El `Dropdown` propio para `cue`, `osc/http/midi_destination`, `obs_*`,
curvas y sends; `<select>` nativo para `next_action` (`inspector.js:119`), `retrigger`
(`inspector.js:124`), `group_mode` (`inspector.js:134`), `enum` (`inspector.js:213`) y `bus`
(`inspector.js:259`).

Los nativos pasan al `Dropdown` propio. Cierra el TODO abierto desde s33 sobre migrarlos y elimina el
riesgo de corrupción del commit de Preact en CEF antes de que dé síntomas.

**Corregido en s81: son nueve, no cinco.** Este inventario miró el inspector y se dejó los cuatro de
`feedback.js` (`:27` `state.kind`, `:41` el `op` de transporte, `:45` el destino, `:49` el tipo de
salida), que desde la sección 2 viven dentro del diálogo de configuración y corren exactamente el mismo
riesgo. La auditoría de origen recorrió la lista de cues y el inspector, no los seis paneles globales
— el mismo punto ciego que aparece en la sección 10.

**Bloqueado por el teclado del `Dropdown`** (sección 7): la migración no se ejecuta antes.

Dos diferencias de comportamiento frente al control nativo, detectadas al migrar y no previstas aquí:

- **Un `value` sin correspondencia se ve distinto.** Un `<select>` cuyo `value` no casa con ninguna
  `<option>` muestra la primera; el `Dropdown` muestra su `placeholder`, o sea, en blanco. Migrar sin
  más convertiría un campo que se ve relleno en uno que se ve vacío. Los afectados se defaultan
  explícitamente: `retrigger` al defecto del motor (`restart`, `core/include/spectra/cue.h:73`) y
  `enum` al primer valor de su descriptor.
- **Se pierde la búsqueda por escritura**: teclear "n" para saltar a la primera opción que empieza por
  n. Es la única capacidad del `<select>` nativo que la migración no replica. Aceptado como límite
  conocido; afecta sobre todo a las listas largas (cues, objetos de OBS). Anotado como TODO propio en
  `state.md`.

## 9. Cadenas (B3)

Defecto: `next_action` pasa por `S["na_" + v]` (`inspector.js:122`), pero `retrigger` pinta el valor
crudo (`inspector.js:126`) y `group_mode` solo sustituye guiones bajos (`inspector.js:137`).

`retrigger` y `group_mode` entran en `strings.json` con prefijo por familia, como `na_`.

## 10. Iconos (B4)

Defecto: glifos de texto donde el resto usa SVG — `▶ ❚❚ ■` en las acciones de fila
(`app.js:628-635`), `▸ ▾` en el toggle de grupo (`app.js:591`), `⏸ ⏹ ▶ ⤼` en Active Cues
(`sidebar.js:161-165`), `✕` en listas y sets (`sidebar.js:46`, `sidebar.js:84`). Tamaño y peso
dependen de la fuente del sistema.

Pasan a SVG en un módulo nuevo, hermano de `cue_icons.mjs` pero separado: uno es el icono del tipo de
cue, el otro son iconos de acción de interfaz; son dos catálogos con ciclos de vida distintos.

**Corregido en s81: el inventario de arriba cubre 4 sitios de 17.** Recontado sobre el código, la
acción "eliminar" sola se escribe de **tres maneras distintas**:

| Grafía | Sitios |
|---|---|
| `✕` | `app.js:537`, `app.js:679`, `buses.js:58`, `feedback.js:60`, `midi_destinations.js:28`, `osc_destinations.js:28`, `sidebar.js:48`, `sidebar.js:86`, `triggers.js:119` |
| `x` ASCII | `http_destinations.js:29`, `:37`, `inspector.js:355`, `:404`, `:428`, `:464` |
| `×` | `action_buttons.js:132`, `:151` |

Más el caret del desplegable (`dropdown.js:87`) y el play/pausa del preview del warp
(`warp.js:159`), que tampoco estaban. **Decisión del usuario (s81): entra el inventario completo.** El
objetivo declarado de esta sección es que el tamaño y el peso dejen de depender de la fuente del
sistema; migrar 4 de 17 dejaría conviviendo SVG con tres grafías, peor que el punto de partida.

**La columna de estado que crea la sección 4 también entra** (decisión del usuario, s81). La sección 4
se ejecutó antes que esta y sus marcadores se escribieron como glifos de texto, con un comentario que
lo justificaba: un estado no es un tipo de cue y no cabía en `cue_icons.mjs`. El argumento sigue siendo
válido y el catálogo nuevo es precisamente el hermano que faltaba, así que la contradicción se resuelve
a favor de esta sección.

**No entra el `●` de "sin guardar"** (`app.js:450`): es un indicador junto al nombre del show, no un
control. Escrito para que no se "arregle" de más.

## 11. Contraste (B5)

Defecto: atenuación por opacidad sobre texto ya tenue — `.transport .view-toggle.off { opacity: 0.45 }`
(`styles.css:20`) y `.ab-cell.empty { opacity: 0.5 }` (`styles.css:251`).

Pasan a colores explícitos, medidos contra los fondos reales, incluidos los nuevos fondos de color de
cue. ~~El valor final no se fija aquí: hay que calcularlo.~~

**Calculado en s81**, con la misma aritmética WCAG de `cue_color.mjs`:

| Regla | Efectivo hoy | Ratio | Veredicto |
|---|---|---|---|
| `.transport .view-toggle.off` (45% sobre `--panel`) | `#72757c` | **3.41:1** | bajo AA |
| `.ab-cell.empty` (50%, texto tenue sobre `--bg`) | `#50545b` | **2.33:1** | bajo AA |
| `--dim` `#8a8f99` sobre `--row` / `--bg` | — | **4.61:1** / **5.47:1** | pasa |

El mínimo AA para texto normal es 4.5:1. Los dos casos se resuelven con `--dim`, que ya existe: **no
hace falta variable nueva**. En `.ab-cell.empty` hay que fijar además el borde discontinuo aparte, que
la opacidad también atenuaba y es lo que comunica "vacío".

**Las opacidades de `:disabled` se quedan.** Esta sección nombra dos casos y son los dos que atenúan
texto *activo*; un control deshabilitado atenuado es convención universal y no está en el encargo.

## 12. Edición en línea (C1)

Defecto: `EditCell` (`app.js:463`) y `NextActionCell` (`openOn="dblclick"`, `app.js:501`) requieren
doble clic sin cursor, subrayado ni pista alguna.

Las celdas editables ganan cursor de texto y subrayado punteado al pasar por encima. El gesto no
cambia: sigue siendo doble clic.

## Orden de implementación

1. Modal compartido y teclado (A1) — base del diálogo de configuración.
2. Diálogo de configuración; el panel inferior queda solo con lo contextual a la cue.
3. Inspector agrupado + choke group (C3, C2).
4. Comando de color de grupo (core/host) — única parte del slice que no es UI.
5. Color de cue, contraste automático por luminancia (filas y Action Buttons), columna de estado,
   playhead, zebra.
6. Errores con severidad + pestaña Log.
7. Foco global **y teclado del `Dropdown`**; solo después, migración de los `<select>`.
8. Resto de la capa de consistencia: acciones de fila, cadenas, iconos, contraste, edición en línea.

Estos 8 puntos se ejecutaron en **7 planes** (ver Estado de ejecución): el 4 no tuvo plan propio
—el comando de color va dentro del plan del punto 5— y las cadenas del punto 8 se adelantaron al
plan del 7, porque son las etiquetas de los mismos arrays que la migración de `<select>` reescribe.

## Verificación

Bucle ya establecido en el proyecto:

- Tests Node para los módulos puros (contraste por luminancia, paleta, agrupación de campos del
  inspector, búfer del log).
- Sonda CDP offline contra `dev_server` para el panel.
- Smoke en OBS real al final, que es donde se decide el punto pendiente del playhead.

Trabajo de verificación que el slice arrastra y hay que contar como propio:

- **`layout.test.mjs` cambia de contrato.** Sus casos afirman hoy que `resolveBottomTab` resuelve
  `buses` y `http` (`layout.test.mjs:59`, `:73`, `:81`); al salir las seis pestañas globales del panel
  inferior, esas ramas desaparecen y los casos hay que reescribirlos, no borrarlos: la función sigue
  existiendo para las cuatro contextuales.
- **`dev_server.py` tiene que cubrir el comando de color de grupo**, o la sonda CDP no puede
  ejercitarlo. Es la misma extensión que hizo falta en s72-s75 para cada comando nuevo. Hecho en s79
  (`dev_server.py:442`).
- ~~El resto de suites Node tocadas por el slice: `action_buttons.test.mjs` (color y contraste de las
  celdas) y `cue_icons.test.mjs` (catálogo de iconos separado).~~ **Predicción errónea, comprobada en
  s81: ninguna de las dos se ha tocado ni hace falta.** El contraste de las celdas de botón acabó en
  `cue_color.mjs` con sus propios tests, no en `action_buttons.mjs`, que sigue siendo resolución de
  referencias; y separar el catálogo de iconos no toca `cue_icons.mjs` precisamente porque el catálogo
  nuevo es un archivo aparte.

Trabajo de verificación que el slice arrastra y **no** estaba previsto aquí:

- **Cada fase invalida sondas de fases anteriores, y hay que arreglarlas en la misma fase que las
  rompe.** La 5 rompió `probe_sidebar_lists.py` (afirma la lista exacta de pestañas); la 10 rompe
  `probe_active_cues.py:122` (afirma `textContent === '▶'`) y `probe_corner_pin.py:196-197` (los
  glifos del preview del warp). Una sonda roja que nadie corre hasta dos fases después se lee como una
  regresión del producto.
- **Una sonda no vale hasta habérsela visto fallar contra el código anterior**, y la comprobación no
  puede hacerse con `git stash`: llegado ese punto todo está commiteado, el stash no guarda nada y la
  sonda pasa, leyéndose como si detectara la regresión. Se usa `git checkout <sha> -- host/data/ui`.
- **Afirmar "existe X" no distingue el código nuevo del defecto del navegador.** En s81 la sonda del
  anillo de foco comprobaba `outlineWidth != 0` y pasaba también contra el código anterior, porque
  Chrome pinta su propio `:focus-visible`. Afirmar el valor exacto.

## Fuera de alcance

- **Selección múltiple en la lista de cues.** Hoy la selección *es* el playhead, una sola cue
  (`app.js:581`). Colorear varias cues juntas se resuelve aplicando el color de una cue de grupo a sus
  hijos (ver sección 4). La selección múltiple real (shift/ctrl-click) toca el modelo de selección
  entero y todo lo que lee el playhead; su valor va más allá del color y merece diseñarse por sí misma.
  Queda como TODO propio.
- Segundo color de cue al arrancar (existe en QLab 5): duplica el modelo de color por cue para un caso
  no pedido.
- Escala de UI configurable y elección de columnas de la lista: propuestas de la auditoría que el
  usuario no incluyó en el encargo.
