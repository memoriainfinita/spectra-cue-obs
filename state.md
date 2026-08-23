---
created: 2026-07-01
last_updated: 2026-08-23 (sesión 132)
---

# plugin spectra v0 — State

## Goal

- Clon de QLab para OBS, open source
- Motor de cues genérico: audio, vídeo, imagen, control
- Extensible: posibilidad de añadirle plugins que hagan cosas extras
- Enfoque: **plugin nativo de OBS** (idea inicial), no HTMLs con obs-websocket

## Origin

- Proyecto anterior: `DOCS/CODING GIT/plugin OBS/` — Jamming Sessions + panel de audio sobre obs-websocket/BroadcastCustomEvent. Funciona, queda como referencia (no tocar)
- Decisión previa (plugin OBS, sesión 58): reescritura limpia copiando el diseño; jamming se dejó sin bugs
- Lecciones destiladas del proyecto anterior: `plugin OBS/docs/auditoria-jamming.md`
- Patrones validados (waveform, CEF, message bus): `plugin OBS/state.md` → Architecture

## System

- OBS Studio 32.2.2 (leído del log del 2026-08-20 07:00:24, línea `OBS 32.2.2 (64-bit, windows)`;
  aquí figuraba 32.2.1 y Steam había vuelto a actualizar sin que el proyecto se enterara. Desde la
  32.1.1 trae FFmpeg 8, y eso obliga a la release de obs-deps con la que se compilan los plugins —
  ver `docs/build-notes.md`)
- Windows 10 Pro

## Build

Compilación, tests, generación de shows, sondas CDP, plugin OBS e instalación:
**`docs/build-notes.md`**.

## TODO

### Abierto — frentes activos

- [ ] **Batida por todos los comentarios del código** (petición s98, tras retirar el vocabulario
  inventado). Criterio, el mismo que se aplica a los `.md` del proyecto: cada comentario tiene que
  ser **cierto**, tener **origen** (algo medido, decidido o leído, no plausible), y **aportar** algo
  que el código no diga ya. Fuera: relleno, paráfrasis de la línea siguiente, y afirmaciones sobre
  quién usará esto o cómo. Alcance: `core/src`, `core/include`, `core/tests`, `host/src`,
  `host/include`, `host/data/ui`, `host/tests`, `tools/debug`, `examples/` — **sin `third_party/`**
  (`core/tests` faltaba en la lista original, y es donde vivía uno de los hallazgos de s99). No es un
  grep: el slop de este proyecto no deja huella léxica (lección de s97), hay que leer. Riesgo
  conocido: un comentario que explica *por qué* algo es contraintuitivo vale más que el código, y una
  batida con prisa los borra; ante la duda, se queda.
  **Volumen medido en s99** (aproximación de grep, no recuento de sitios): ~3.550 líneas de
  comentario en ~360 archivos — `core` 348/23, `host/src`+`host/include` 1.508/129, `host/data/ui`
  1.041/93, `host/tests` 393/60, `tools/debug` 219/52, `examples` 48/3.
  **`core` HECHO s99**: 23 archivos leídos, 10 cortes en 4 familias. **La calidad era alta y no hubo
  relleno que cortar**: lo que apareció fueron referencias que ya no resuelven.
  **De `host` solo se ha hecho el corte de la familia `spec 3b`/`3c` (14 sitios), NO la lectura
  archivo por archivo**: los 129 + 93 archivos siguen sin leer y ahí es donde estaría el slop real.
  Verificado de paso que en `host` las 17 referencias `spec 2026-MM-DD` **resuelven todas** (8 fechas
  distintas) y que "cart" está a cero en todo el árbol. Queda leer `host/src`, `host/include`,
  `host/data/ui`, `host/tests`, `tools/debug` y `examples`

- [ ] **Multi-edit por intersección en selecciones de tipos mixtos** (s95, petición del usuario;
  sube a frente activo en s131). Hoy `homogeneousType()` (`host/data/ui/multi_edit.mjs:29`) devuelve
  `null` en cuanto hay mezcla y la sección de tipo desaparece entera, y el host corta con
  `"params patch across mixed cue types"` (`host/src/bridge_commands.cpp:379`). La regla es
  conservadora porque `params` es un bloque opaco por tipo. Pero **audio y vídeo comparten ocho
  claves** con el mismo widget y las mismas restricciones, contadas en s131 sobre los dos
  descriptores (`audio_cue.cpp:138`, `video_cue.cpp:175`): `file`, `sends`, `volume`, `loop`,
  `play_count`, `loop_count`, `rate`, `media_in_ms` — state.md decía cinco. Vídeo añade las ocho de
  geometría. Con una sola cue de vídeo en la selección desaparece el fader de volumen de todas.
  Propuesta: intersección de los descriptores de los tipos seleccionados, mostrando solo las claves
  comunes y con el mismo tipo de campo, y levantar el rechazo del host **solo** para esas claves.
  Toca C++ y UI

### Abierto — aparcado

- [ ] Diferido del editor de audio, grupo C: **(4) thumbnails de vídeo**. Verificado en s131 que
  sigue sin existir — los únicos `thumb` del árbol son el pulgar del scroll del waveform. Feature,
  no deuda. Los otros cinco del grupo se cerraron entre s56 y s70
- [ ] **Familia action/integration restante de QLab** (`investigacion-hallazgos-3.md` §E/F, solapa
  §7/Plan 4): Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo. Paraguas, sin priorizar
- [ ] **Multi-surface — IDEA PARADA** (`investigacion-hallazgos-3.md` §D): mismo vídeo en N geometrías
  independientes. Viable pero rompe "1 cue = 1 geometría" y es de nicho. Retomar solo ante necesidad
  real (decisión s62). **Multi-device DESCARTADO** (OBS ya es la capa de salida)

### Cerrado

Los cerrados hasta s128 —plan de s62, triaje de s112, tandas del PoC (s113, s114, s117, s123), lote
de TODOs baratos de s125, el lector que se secaba de s126, la capacidad `obs` de s127 y los dos de
s128— en `.archive/state-todo-archive-2026-08-23-s132.md`, texto literal.

El empalme de silencio del camino ajeno, s129: mecanismo real, **probado offline** (724 muestras en
3 huecos con entregas de media exactamente un bloque) y **no disparado por el decodificador de OBS**
(0 en todas las tomas donde se midió). Queda como test invertido, no como frente.

La ventaja de un bloque en el ancla, s129: **sigue descartada, y ahora por otro motivo**. No por lo
que costaría —el cálculo de s128 llevaba dentro el sesgo del instrumento— sino porque **no llega**:
21,3 ms no cubren una deriva de 100.

El reloj de audio, s130: **no perdía tiempo, lo empezaba a deber**. El bucle tiene rejilla absoluta
y recupera cualquier despertar tarde; lo que no recuperaba era el hueco entre el ancla y el arranque
del hilo, que se quedaba en cada bloque de la sesión. Arreglado: el hilo se ancla a sí mismo. En
régimen la ventaja es ~0 y los picos que quedan son de la apertura y del cierre.

El desfase audio/imagen de una cue de vídeo, s130: **cerrado sin trabajo**, por lo que ya midió s129.
No es perceptible —el usuario lo miró con destello y tono, que es el peor caso—, va 10-20 ms por
delante de una fuente normal de OBS, y esa fuente sale con su audio +33 ms detrás de su propia imagen,
o sea que el nivel absoluto era del instrumento. No hay defecto que arreglar.

La ventaja de un bloque en el ancla, s130: **descartada por tercera vez y por el motivo bueno**. No
por lo que cuesta (s128) ni porque no llegue a cubrir una deriva de 100 (s129): esa deriva no existía,
y en régimen no hay deuda que cubrir.

Los colores fuera del sistema de variables, s131: el recuento del TODO estaba corto y por el sitio
que no se miraba — 88 valores en el CSS y no 80, más 13 que vivían en JS y que el TODO no cubría. Lo
que había no eran duplicados sueltos sino escalas que nadie llegó a nombrar. `:root` pasa de 13 a 50
tokens y no queda un color fuera, salvo dos `color-mix` que se dejan a propósito. Detalle en History.

Triaje de los aparcados, s131 (decisiones del usuario): **salir de OBS fuera de la lista** — la
decisión y sus números ya están en History s114 y en `docs/poc-resultados.md`, y no necesita un TODO.
**Familia action/integration de QLab y multi-surface se quedan.** Thumbnails de vídeo se queda: es
feature, no deuda. **Precomputar peaks al importar, fuera**: optimización sin síntoma medido —
ninguna sesión ha registrado lentitud ahí, y hoy se calculan bajo demanda (`peaks_service.h`), con
caché solo de metadatos en la UI. Multi-edit por intersección sube a frente activo.

### Regla de esta sección (sesión 100)

- Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya
  queda contado en History.
- Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla.

## History

Sesiones 1-77 (2026-07-01 a 2026-07-31) archivadas en `.archive/state-history-2026-07.md`.
Sesiones 78-107 (2026-08-01 a 2026-08-15) archivadas en `.archive/state-history-2026-08.md`.
Sesiones 108-119 (2026-08-16 a 2026-08-19) archivadas en `.archive/state-history-2026-08b.md`.
Sesiones 120-128 (2026-08-20 a 2026-08-22) archivadas en `.archive/state-history-2026-08c.md`.

### 2026-08-23 — Sesión 132: mantenimiento de state.md, y por primera vez por debajo de 300

Petición: leer state, mantener y dejarlo lo más limpio posible. Sin código, sin tomas y sin suites:
no se arrancó OBS ni se compiló nada.

- **Una sola regla de corte, aplicada a las dos secciones que crecían**: state.md conserva las tres
  últimas sesiones (129, 130, 131) y lo anterior va al archivo. Vale igual para History y para
  TODO > Cerrado.
- **History de las sesiones 120-128 archivado** en `.archive/state-history-2026-08c.md`: 387 líneas
  por concatenación, sin reescribir una. Verificado dos veces: el bloque da el mismo md5 en origen y
  en destino, y `state.md` truncado + el bloque reconstruyen `git show HEAD:state.md` **byte a byte**
  (`cmp`).
- **TODO > Cerrado hasta s128 archivado** en `.archive/state-todo-archive-2026-08-23-s132.md`: 41
  líneas de prosa sobre cosas ya terminadas, sustituidas por 3 de puntero. Verificado con tres md5:
  el bloque movido, y las 85 líneas de cabeza y las 180 de cola intactas alrededor del puntero.
- **No había ningún TODO `[x]` que borrar.** El único `[x]` del fichero es la cita dentro de la regla
  de s100 que prohíbe marcarlos, o sea que la regla se venía cumpliendo sola.
- **695 a 295 líneas**, entrada de esta sesión incluida, y el TODO de 133 a 95. s124 dejó 359 y
  dijo que seguía por encima de ~300 porque el TODO eran 134 de ellas.
- **Los frentes abiertos no se tocaron**: 2 activos (batida de comentarios, multi-edit por
  intersección) y 3 aparcados.
- **Copia previa de `state.md`** en `.archive/state-2026-08-23-s132-pre-mantenimiento.md`, antes de
  truncarlo.
- **Sin hacer, y es lo que abre la próxima sesión**: los dos frentes activos, ninguno tocado hoy.

### 2026-08-23 — Sesión 131: los colores no eran duplicados, eran escalas sin nombrar

Petición: leer state, triar los TODOs aparcados y hacer el de los colores. Seis commits, tres de
ellos de documentación. Suite UI 290/290, sin cambio de recuento. Las otras cuatro **no se corrieron**: la sesión no toca C++ ni el
banco. Un arranque de OBS y un despliegue de UI.

- **El recuento del TODO estaba corto, y por el sitio que no se miraba.** Los 80 hex eran ciertos,
  pero faltaban **8 `rgba()`**, y tres de ellos eran un color que ya existía escrito de otra forma:
  `rgba(216,165,49,0.12)` es `--accent` al 12%, y los otros dos son el azul y el amarillo que el
  canvas pinta desde JS. 88 valores en 61 líneas.
- **Y había 13 más fuera del CSS**, que el alcance del TODO no cubría. El peor, `cue_color.mjs:9`:
  `ROW_BASE = "#23272f"` con un comentario diciendo que era `--row` copiado del stylesheet. Un cambio
  en `--row` habría dejado toda fila coloreada mezclando contra una base que ya no existía.
- **Lo que apareció al medir no eran casi-duplicados sueltos sino escalas que nadie nombró**: tres
  superficies por encima de `--bg`, tres niveles de borde, cuatro de texto, escritos en momentos
  distintos. 36 colores donde el sistema real tiene 20. Lo dijo el usuario antes que la medida: el
  diseño se hizo sobre la marcha, sin reglas.
- **La verificación fue aritmética, no visual**: resolver las variables en los dos ficheros y comparar
  484 líneas de código. **26 cambios de valor en 20 líneas**, todos fusiones aprobadas (distancia
  máxima 26,6 sobre 441), y ninguna línea cambia de estructura.
- **Dos colores no se fusionaron por medida, no por gusto**: `#aaa` (distancia 45 de `--dim`, y es el
  que protege la nota de contraste de `.ac-remain`) y `#262626` (sus dos usos son bordes, y `--panel`
  habría sido un nombre que miente).
- **Un error mío en un comentario que yo mismo acababa de escribir**: dije que `--dim` estaba bajo el
  suelo de 4,5:1 y no lo está. El comentario final lleva los cuatro contrastes medidos sobre
  `--panel`: 9,81 / 6,78 / 4,85 / 3,52.
- **La fusión de `--cue-fg` en `--on-color` obligó a un arreglo que no se veía**: `--on-color` era
  `#fff`, y la mezcla de `cue_color.mjs` lee los canales por posición, así que tres dígitos daban
  `NaN` en el `dim`. Lo cazó la aritmética antes de desplegar, no el ojo.
- **`theme.mjs` (nuevo, 13 líneas)**: el canvas no acepta `var()`, así que lee los tokens con
  `getComputedStyle`, una vez por repintado y no por trazo. Los estilos inline construidos en JS usan
  `var()` directo y no leen nada.
- **`--wf-marker` y `--wf-fade` derivan con `color-mix`** de `--wave` y `--wf-playhead` en vez de
  repetir los seis dígitos. Comprobado que resuelven al mismo rgba que tenían.
- **El test de `cue_color` parsea `:root` de `styles.css`** para los tres tokens que alimenta: no
  queda copia de esos valores en ningún sitio, y el test es el guardián de que siguen existiendo y
  siendo hex. **Probado rojo** renombrando `--cue-fg`; restaurado, 6/6.
- **Verificado en vivo contra el CEF de OBS** (`probe_theme_tokens.py`, nuevo): tras recarga
  ignorando caché, los 12 tokens que leen los painters resuelven a los dígitos declarados — un token
  inexistente contesta `""`, que es justo lo que un painter pintaría en silencio —, `theme.mjs`
  importa desde la raíz servida, y `cue_color.mjs` cae en el mismo `#bdbec1` que fija la suite de
  Node. Nada lanzó al cargar.
- **Y a mano, con una cue de audio temporal porque el show abierto estaba vacío**: el canvas del
  waveform pinta **44.810 píxeles de exactamente 127,176,255** — `--wave` leído por
  `getComputedStyle` — y la fila coloreada toma el texto claro. Cue borrada después.
- **Queda en la máquina**: OBS cerrado; UI desplegada con `.bak` de cada archivo pisado
  (`.2026-08-23-s131.bak`); dll del 22 a las 23:12 **sin tocar**, no hubo C++.
- **Dejado literal a propósito**: los dos `#ffffff` de los `color-mix` que levantan la fila
  seleccionada. Ahí el blanco es la **dirección** de la mezcla, no un color del tema; un tema claro
  tendría que aclarar hacia el otro lado, y eso es cambio de operación, no de valor.

### 2026-08-22 — Sesión 130: el reloj no perdía tiempo, lo empezaba a deber

Petición: leer state y entrar por el frente del reloj. Un frente, cerrado. Suite host de 648 a 652
casos; las otras cuatro sin cambio (core 261, UI 290, shot-log 6, banco 303). Dos despliegues del dll
y 20 arranques de OBS. Números en `docs/poc-resultados.md`, decimoquinta tanda.

- **El enunciado del TODO era falso, y lo dijo la lectura del código antes que ninguna toma.** El
  bucle de `AudioClock::start` usa rejilla absoluta (`next += period`), así que sí recupera un
  despertar tarde. Escrito entero, `lead_k = (A − T0) − jitter_k − render_k` no tiene ningún término
  que dependa de `k`: la ventaja no puede derivar, solo puede tener el origen desplazado.
- **El origen lo desplazaba el propio arranque.** `set_anchor(os_gettime_ns())` lo llamaba el motor y
  luego venían `prefetch_.start()` y la creación del hilo, que toma su referencia al otro lado. Ese
  hueco se quedaba en cada bloque hasta el final de la sesión. Ahora el hilo toma las dos referencias
  en líneas contiguas, en su propia primera vuelta.
- **Medido antes de tocar el producto**: 50 ms entre el ancla y el hilo dan −50,40 ms en el mejor
  bloque y −50,51 en la cola de la tanda. Con el ancla puesta por el hilo, el mismo caso da −0,07.
- **El hueco era grande e irregular**: crear el hilo costó entre 2 y 66 ms en esta máquina. Encaja con
  los máximos de −51,9 y −50,5 de las dos tomas malas de s129.
- **En vivo, diez arranques**: máxima entre −0,4 y −0,0 en los 30 buses, y `C5 buffering (buses)` 0 en
  los diez. Dicho con su límite: 2 de 44 es un 5%, y no verlo en diez arranques tiene un 60% de
  probabilidad aunque no se hubiera arreglado nada. Quien decide aquí es el mecanismo.
- **Diez arranques más con el bloque del mínimo anotado**, que es lo que contesta la pregunta que
  quedaba: los peores bloques caen en los primeros ~25 (el show abriéndose, 4 arranques) o en los
  últimos ~30 (OBS cerrándose, 6), y **ninguno entre el bloque 30 y el 427**. En régimen no hay
  jitter grande.
- **Arreglado de paso un defecto que nadie había visto**: `reconfigure` dejaba el ancla a 0 y volvía a
  arrancar sin re-anclar, con lo que un cambio de formato de mezcla con el show corriendo dejaba los
  sellos horas en el pasado. Con el ancla puesta por el hilo, ese 0 pasa a significar "vuelve a
  anclar".
- **Dos versiones del test tiradas antes de que una aguantara.** La primera comparaba dos tandas y el
  ruido del arranque del hilo (2 a 66 ms) tapaba los 50 inyectados; la segunda usaba medianas, que
  arrastran el jitter del scheduler. La que se queda afirma la permanencia dentro de una sola tanda y
  usa una cota unilateral. Ocho pasadas seguidas en verde antes de darla por buena.
- **Queda en la máquina**: OBS cerrado; dll desplegado a las 23:12 con dos `.bak` al lado
  (`.2026-08-22-s130{,-b}.bak`); artefactos de las 20 tandas en `%TEMP%udio-suite-*`.
- **Sin medir, y apuntado como límite**: el peor lead de régimen solo tiene cota, no número propio.

### 2026-08-22 — Sesión 129: cuatro hipótesis mías, y la que faltaba era una referencia

Petición: leer state y entrar por los frentes 1 y 2. 44 tomas de la sonda, tres despliegues del dll,
cinco suites en verde al cerrar (core 261, host 648, UI 290, shot-log 6, banco 303). Números en
`docs/poc-resultados.md`, decimocuarta tanda.

- **Empecé con una hipótesis buena que resultó no ser la causa.** El drenaje del anillo ajeno empalma
  silencio dentro del flujo cuando un periodo llega corto, y eso no se recupera nunca. Reproducido
  offline antes de tocar producto: **724 muestras en 3 huecos** con entregas de media exactamente un
  bloque. En el producto, **0 en todas las tomas**. El mecanismo existe; el decodificador de OBS no
  lo dispara.
- **La segunda hipótesis la mató un control.** Cambiar quién pone el sonido —miembro que libobs
  decodifica contra voz que lee la app— deja el recorrido idéntico: 35,7 contra 35,8 ms.
- **La tercera la mató la aritmética de las propias tomas.** Los diez eventos de cada toma se
  desplazan **rígidamente** (21 tomas con `min == max` dentro de 0,1 ms), así que lo que se mueve no
  es la rejilla de fotogramas de la imagen.
- **La cuarta la maté con repeticiones.** Dije que podía ser del muxer porque dos grabaciones de un
  arranque dieron +2,8 y +18,8. Con cinco arranques × dos grabaciones × dos disparos: entre disparos
  14,7 ms **y es artefacto** (idéntico en 7 de 10, o sea cuantización), entre grabaciones 0-6 ms,
  entre arranques **+0,7 a +78,1**. El desfase es una constante del arranque.
- **Lo que faltaba era una referencia fuera del camino**, y la pidió el usuario preguntando si no
  sería cómo mido. Una fuente normal de OBS tocando el mismo clip en la misma grabación cancela
  fichero, sesión, encoders y hasta el camino de imagen. Resultado: la referencia varía **4 ms** y
  nuestra cue **31**. El arnés está estable; el bamboleo es nuestro. Pero **el nivel no lo es**: esa
  fuente sale también con el audio +33 ms detrás de su imagen, así que los absolutos de s128
  llevaban ese sesgo dentro.
- **Y de ahí salió la causa del otro frente.** La ventaja del bus, medida por primera vez: nunca
  positiva, y en dos tomas la rejilla se quedó ~52 ms por detrás del reloj de pared **para el resto
  de la sesión**. Las sesiones que buffean son esas. La ventaja de un bloque que s128 descartó no
  habría servido: 21,3 no cubren 100.
- **Decisión del usuario**: el frente 1 no se persigue por la sincronía —no se ve, y lo dijo
  mirándolo—, sino porque no se puede afirmar el plazo. Y lo que abre la próxima sesión es **el
  reloj**.
- **Contestado de paso, que era lo que al usuario le importaba**: cues enlazadas, 0 muestras y
  deriva 0 (s128); disparo manual por la cadena de OBS, mediana 33,15 ms con dispersión 18,50 (s113,
  medido con el arnés del PoC).
- **Dos errores míos**: edité la expresión regular de la sonda **con una tanda corriendo** y perdí la
  deuda de seis tomas; y el instrumento `held_last` lo puse a leer donde no vale, al soltar el
  miembro, o sea con el anillo ya vacío.
- **Dos defectos del arnés**: la sonda leía el log **antes** de cerrar OBS, y el bus reporta al
  destruirse; y la regla que descarta tomas por búfer afirma un signo que los datos no sostienen (42
  ms de búfer dieron −28 y −35; 21 ms dieron +39,6).
- **Queda en la máquina**: OBS cerrado; dll desplegado a las 17:08 con tres `.bak` al lado
  (`.2026-08-22-s129{,-b,-c}.bak`); grabaciones nuevas en Videos de las 44 tomas.
- **Sin hacer, y es lo que abre la próxima sesión**: por qué el bucle del reloj no recupera el tiempo
  que pierde.
