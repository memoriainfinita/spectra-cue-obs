---
created: 2026-07-01
last_updated: 2026-08-23 (sesión 131)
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

Plan de trabajo de la sesión 62, las 24 entradas terminadas y la lista de hitos:
`.archive/state-todo-closed-2026-08.md`. El detalle de cada una está en History.

Triaje de s112: clicks de monitoring, búfer global monótono y búsqueda por escritura del
Dropdown, cerrados; texto literal en `.archive/state-todo-archive-2026-08-16-s112.md`.

Quinta ronda del PoC, cerrada en s113: preguntas 1 y 2 medidas, resultados en
`docs/archive/poc-resultados.md`. La 3 sigue viva dentro del TODO de C1-al-producto.

Sexta tanda, s114: producto contra C1 con el mismo instrumento y el mismo día. Cierra la duda de si
los números de s107 eran comparables con los del PoC. No lo eran, y el diagnóstico cambió.

Undécima tanda, s123: la suite de audio ejecutada entera. Cierra el plan de la suite, la tarea 20 de
C1 (el camino viejo fuera), el pan de vídeo, y el bucle del producto, que era lo que C1 venía a
arreglar: periodo 2000,0 ms, exactitud contra la concatenación y cero reinicios, medidos por la
suite y no por una toma suelta. Cierra también la decisión sobre los dos grifos: `SPECTRA_DERIVE` se
queda como instrumentación de la suite y `SPECTRA_LOOP_DEBUG` como instrumento del bucle de vídeo.

Séptima tanda, s117: la frontera del bus medida bajo las dos lecturas. F2 gana en todos los
criterios que discriminan y C1 se diseña sobre ella. Cierra también el TODO del anillo de s107,
con número.

El lector que se secaba tras un seek, s126: era una carrera entre el hilo del motor y el del
prefetch sobre el mismo lector, no la lógica del anillo. Detalle en History.

Lote de TODOs baratos, s125: el arranque tras matar OBS, la escritura serie que congelaba el bridge,
la colisión de nombres de bus por mayúsculas, el traslado de `poc/` y E5. Cinco frentes fuera de la
lista en una sesión, sin ninguno nuevo abierto.

La capacidad `obs` crea y destruye fuentes, s127: siete verbos nuevos y obs-websocket fuera del
árbol. Detalle en History. Sigue sin contestar la otra mitad de la pregunta de s104: si lo escrito
basta para no re-derivar el CDP cada sesión.

El desfase entre el audio de una cue de vídeo y el de una de audio, s128: **0 muestras**, deriva 0,
y el audio de una cue de vídeo vuelve a nivel unidad. Hueco declarado en s123, cerrado con
instrumento propio y con criterio en la suite. Números en `docs/archive/poc-resultados.md`, decimotercera
tanda.

La ventaja de un bloque en el ancla, s128: **descartada con número**, no aparcada. El coste que la
bloqueaba desde s121 está medido y es mayor que el beneficio. Sigue viva la pregunta de qué otra
cosa quita el búfer, ahora con la atribución arreglada.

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
decisión y sus números ya están en History s114 y en `docs/archive/poc-resultados.md`, y no necesita un TODO.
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
y 20 arranques de OBS. Números en `docs/archive/poc-resultados.md`, decimoquinta tanda.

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
`docs/archive/poc-resultados.md`, decimocuarta tanda.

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

### 2026-08-22 — Sesión 128: el audio contra la imagen, y una recomendación que se dio la vuelta

Petición: leer state y entrar por los frentes 1 y 2 (desfase audio/vídeo y búfer global). Cinco
commits. Banco de Python de 245 a 302 tests; las otras cuatro suites sin tocar (core 261, host 646,
UI 290, shot-log 6). Sin compilar C++: **la sesión termina sin tocar el producto**, y eso es el
resultado, no una tarea pendiente. Números en `docs/archive/poc-resultados.md`, decimotercera tanda.

- **El frente 1 se cierra con 0 muestras.** Las dos cues, hijas de un grupo timeline, arrancan en la
  misma muestra de salida, y los cuatro ataques vuelven exactamente a 48000 unos de otros: deriva 0
  sobre dos segundos, no 0 redondeado. De regalo, un desconocido que el propio módulo declaraba: el
  audio de una cue de vídeo **vuelve a nivel unidad**.
- **El instrumento no podía ser `locate_mix`**, que coloca miembros restándoles su material, o sea
  creyendo el nivel al que vuelven — justo lo que no se sabía. Se lee por ataques sobre silencio,
  con las ráfagas de las dos cues sin solapar nunca.
- **Un defecto del generador, cazado por su propio test**: la ráfaga rampaba desde cero y un miembro
  a un quinto de nivel cruzaba el suelo **6 muestras tarde**. El instrumento sí dependía del nivel,
  que es lo que yo había afirmado que no. Arreglado en el material (coseno, plena amplitud desde la
  primera muestra), no en la afirmación.
- **Mi encadenamiento del frente 2 era falso, y lo dijo la medida.** Dije que este desfase diría
  hacia qué lado compensar la ventaja del ancla. No lo dice: las dos cues salen por el mismo sello,
  así que la ventaja las mueve juntas y el número se queda en 0. Lo que la ventaja mueve es el audio
  contra la **imagen**, que no está en la derivación.
- **Así que hubo que construir el otro instrumento**: un clip negro con un destello a plena pantalla
  en cada ataque de su propia pista de audio, alineados en el archivo por construcción. La imagen
  sale por un canal de OBS y el audio por nuestro bus, y se reencuentran en una grabación del
  programa. Diez eventos con las fases repartidas dentro de un fotograma, y medio fotograma de
  sesgo restado de la media.
- **Audio contra imagen: mediana +15,0 ms, recorrido de −8,2 a +55,1** en nueve tomas. Una décima la
  descartó la propia sonda por haber buffereado. La dispersión dentro de cada toma fue 27,3 ms en
  las diez, que es el fotograma del lienzo: cuantización del instrumento, no del producto.
- **Refutada una hipótesis mía con las tomas**: que el desfase fuese medio bloque del anillo de
  `foreigns` (10,7 ms). Habría dado un recorrido de 0 a 21,3 y salió de 63.
- **El criterio del búfer atribuía a los buses lo de cualquiera.** `C5` sumaba todas las líneas
  `adding N milliseconds` sin mirar la fuente, y el único evento de seis vueltas seguidas venía de
  `spectra-poc-loopback`, una captura WASAPI vieja de la colección de escenas, cargada antes de que
  el plugin creara un bus. Ese número estaba a punto de dimensionar un cambio en el reloj de audio.
  Ahora hay dos criterios y el nuestro tiene cota 0.
- **Y la recomendación se dio la vuelta.** Empecé la sesión recomendando meter la ventaja
  «incondicionalmente», sobre tres cifras que la medida corrigió: no son 150 ms sino 85, no es cada
  arranque sino ~1 de 8, y no se va el búfer entero sino un bloque. Con el coste medido —mediana a
  +36 y cola a +76, fuera de la EBU R37— el intercambio es malo. **Descartada con número.**
- **La suite llevaba rota desde s127 y nadie lo sabía**: al reunir las conexiones de las dos sondas,
  `Panel` perdió `snap()`, que `run_suite` llama en la primera línea de cada tanda. No se puso rojo
  nada porque el único llamante necesita OBS vivo. Arreglado con guardián en los dos sentidos y
  comprobado rojo contra el módulo de s127.
- **Queda en la máquina**: OBS cerrado; dll del 2026-08-22 12:07, **sin tocar**; once grabaciones
  nuevas en Videos (las diez de la sonda más la de la tanda); material nuevo en `poc/tools/`
  (`attacks-*`, `flash.*`), que git ignora.
- **`spectra-poc-loopback`, fuera**: el usuario la quitó de su colección de escenas **antes de las
  tomas de la sonda**, así que las diez corrieron sin ella. Eso deja los 42 ms de la toma 5
  inequívocamente atribuidos a nuestros buses, y no a la captura vieja.
- **Sin hacer, y es lo que abre la próxima sesión**: la causa del recorrido de 63 ms en el desfase
  audio/imagen.

### 2026-08-22 — Sesión 127: la capacidad `obs` crea fuentes, y obs-websocket sale del árbol

Petición: leer state y entrar por el TODO de crear/destruir fuentes. Un frente, dos commits. Suite
host de 635 a 646 casos; las otras cuatro sin cambio (core 261, UI 290, shot-log 6, banco 245). Un
arranque de OBS.

- **Siete verbos nuevos**: `create_source`, `remove_source`, `set_source_settings`,
  `set_source_monitoring`, `restart_media`, `source_kinds` y `last_recording`, más `program_scene`
  dentro de `enumerate`.
- **Los dos últimos no estaban en el diseño y aparecieron al preparar el smoke**: los scripts piden
  la escena de programa y la ruta de la grabación (`GetCurrentProgramScene`, el `outputPath` de
  `StopRecord`), y sin ellos la dependencia de obs-websocket no muere.
- **Estos verbos contestan a quien llama en vez de reportar contra una fila**, así que devuelven
  resultado y no llevan cue id, y corren inline en el hilo del llamante. Los nueve anteriores se
  encolan a la UI thread porque no tienen nada que contestar.
- **`settings` cruza el seam como texto JSON**: `obs_backend.h` no incluye nlohmann a propósito y
  libobs lo toma con `obs_data_create_from_json`. Un objeto que no lo sea se rechaza en vez de
  serializarse, que habría creado la fuente sin ajustes.
- **Decisiones del usuario**: el alcance es el que deja al script sin obs-websocket, y lo creado
  **persiste** en la colección hasta que alguien lo borre — sin registro de propiedad en el host.
- **state.md decía que obs-websocket sólo sobrevivía en `obs_audio_loopback.py`, y eran dos**:
  `probe_cue_clicks.py` abría la misma conexión a 4455. Los dos van ahora por el panel;
  `tools/debug/spectra_bridge.py` reúne la conexión (`Panel`, que estaba en `probe_cue_clicks` y de
  donde la toma `run_suite`) y el llamador de la capacidad (`ObsCap`).
- **Verificado en un OBS vivo, no sólo contra el fake**: el rig se monta con dos fuentes en la
  escena de programa, graba, dispara el tono y el `cleanup` borra exactamente las dos suyas dejando
  la que ya estaba; `source_kinds` da 26 kinds; y las cuatro negativas contestan por su nombre
  —`busy` sobre un nombre tomado, `bad_args` con un kind inexistente, `not_found` con escena y con
  fuente—. La toma de clicks salió en 4 con suelo plano (mediana 13, p95 14), del orden de los 5-9
  de s104, aunque el smoke no medía eso.
- **`probe_cue_clicks.py` corrido también**, que es el otro guion reescrito: monta su rig, dispara
  la cue, resuelve la grabación nueva y deja puesto lo que tocó (cue borrada, routing del bus
  restaurado, loopback borrado). Toma válida —pico 3677, suelo 13/14— con **0 clicks**.
- **Queda en la máquina**: OBS cerrado; dll desplegado a las 12:07 con un `.bak` al lado
  (`.2026-08-22-s127.bak`); dos grabaciones en Videos, `2026-08-22 12-31-49.mp4` (smoke) y
  `2026-08-22 12-44-01.mp4` (sonda).

### 2026-08-22 — Sesión 126: el lector que se secaba tras un seek, y no era del lector

Petición: leer state y entrar con el lector que se seca. Un frente. Suite host de 634 a 635 casos;
las otras cuatro sin cambio (core 261, UI 290, shot-log 6, banco 245). Tres tandas dentro de OBS.

- **La causa no estaba en el anillo: `AudioPlayback::seek` reposiciona un lector que el hilo del
  prefetch puede estar usando.** `voice_->suspend()` valla al hilo del reloj y a nadie más.
  `set_position()` deja el lector sin primar una línea antes de que el motor lo prime, y `pick()`
  devuelve de inmediato cualquier lector sin primar (`prefetch_pool.cpp:27-29`): los dos hilos
  entran a `prime()` sobre el mismo `AVFormatContext`.
- **Medido en los artefactos de la tanda roja de s124**: tras el resume el corte da 20.480 muestras
  y se seca, contra 196.799 (4,1 s, hasta el final) en las tandas verdes de s123, y el material cae
  4.032 muestras —84,0 ms exactos— tarde. El log del plugin confirma la cue viva hasta el `panic`
  sin `cue_finished`, y OBS registra `prefetch slack 0.0 ms at its worst (0 frames, read 137)`.
- **Dos premisas del TODO eran falsas.** "El seek no cae mal": cae 84,0 ms tarde, y es justo el
  criterio que se pone rojo. "Un lector se seca": cierto en el efecto, pero la lógica del anillo
  está bien.
- **La carrera se reprodujo offline antes de tocar producto**: fuente falsa que cuenta entradas
  concurrentes, hilo real del pool, 60 seeks, **20 colisiones**. Con el arreglo, 0.
- **El arreglo es la valla que faltaba**: el pool sostiene un cerrojo de E/S durante toda su vuelta
  —el pick y la lectura que sale de él— y `seek()` lo toma antes de suspender la voz. `remove()` lo
  toma también, y eso cierra el otro agujero de la misma familia: desregistraba un lector sin
  esperar a que el hilo saliera de él, y el llamante lo destruye a continuación.
- **Tres tandas seguidas, 19/19 cada una**, con el seek en 1 ms, que es la resolución del
  instrumento. Una sola no habría distinguido arreglado de afortunado: el fallo salía una de cada
  tres.
- **Encontrado de paso, no tocado**: `VoiceCommand::Kind::seek` no lo publica nadie; el único
  consumidor es `cue_voice.cpp:60`.
- **Queda en la máquina**: OBS cerrado; dll desplegado a la 01:08 con un `.bak` al lado
  (`.2026-08-22-s126.bak`); artefactos de las tres tandas en `%TEMP%` (`audio-suite-20260822-*`).

### 2026-08-21 — Sesión 125: cinco TODOs fuera de la lista, y dos que no decían la verdad

Petición: leer state, y luego cerrar los TODOs cerrables y los baratos, porque cada sesión cerraba uno
y abría dos. Sin tandas de medición. Suites: host de 630 a 634 casos, core 261, UI 290, banco de
Python de 239 a 245. Un commit por frente.

- **Dos de los cinco se apoyaban en un dato falso, y el arreglo real era otro.**
  - *Tras matar OBS*: el TODO decía que OBS acepta `--disable-shutdown-check`. No existe — la lista
    completa de flags está en `obs-main.cpp:963-1060`. Lo que abre el diálogo es un centinela
    sobrante: `hasUncleanShutdown()` es cierto cuando en `%APPDATA%/obs-studio/.sentinel/` hay un
    `run_<uuid>` que no es el de este arranque (`CrashHandler.cpp:135-137, 203-224`). El arreglo es
    del banco, no de OBS: borrar los `run_*` antes de lanzar, seguro porque `launch()` ya ha probado
    que no hay OBS vivo.
  - *La escritura serie*: el TODO proponía `engine_.post`. Habría sido peor — ese hilo corre las
    pasadas y el tick, así que una espera de hasta 67 s ahí para todas las cues. El sitio correcto ya
    estaba documentado en `async_runner.h` y la regla en `fs_capability.h`: lo no acotado contesta en
    el `ref`. Tampoco el pool global (hueco 13 del spec): el puerto gana un **hilo escritor propio**
    con cola, porque el orden entregado tiene que ser el orden en el cable.
- **La colisión de mayúsculas se cierra con una etiqueta, no con un detector.** El nombre exacto se
  pliega en cuatro hex (FNV-1a) que el archivo lleva, escrito en los dos lados —`derivation_tap.h` y
  `derivation_slice.py`— con los mismos literales fijados en sus tests, para que separarse cueste un
  rojo. `colliding_paths` se queda aunque ya no cace este caso.
- **El traslado de `poc/` era la mitad equivocada de la respuesta.** Nada fuera de `poc/` usa
  `WasapiOutput`, `LoopbackProbe`, `producer.h` ni `transport.h`: son el aparato de medida del PoC,
  aparcado con él. Lo mal colocado era el corredor, que alcanzaba `tools/audio_bench`, de modo que
  correr las suites de la app pasaba por el árbol aparcado. La app estrena el suyo
  (`tools/run_tests.ps1`, cinco suites en tres lenguajes) y el del PoC se queda en `poc/`.
- **Verificado por los dos caminos**, no sólo por el verde: el corredor con una suite forzada a rojo
  reporta, sigue con las demás y sale con 1.
- **Dos decisiones del usuario**: E5 se cierra sin medir (la decisión de F2 se sostiene sin ella), y
  la capacidad `obs` sin crear fuentes **es un hueco**, no una frontera. Lo segundo deja trabajo de
  C++ acotado en el TODO, que es el único frente nuevo de la sesión y viene de una pregunta vieja.
- **El centinela, probado en vivo.** Con uno huérfano plantado a mano, el arranque lo borra
  (`cleared a stale crash sentinel: run_deadbeef-...`), OBS levanta bridge y panel, y sólo queda el
  de la sesión nueva. Confirmado también por el otro lado: un cierre limpio deja el directorio vacío.
  De paso, dos cosas que el TODO no decía bien: **el banco nunca mata OBS** (`close` es WM_CLOSE con
  esperas escaladas), así que el de s124 se mató a mano; y matarlo tiene una consecuencia peor que el
  diálogo — arranca en modo seguro y deshabilita el plugin. Corregido en `build-notes.md` y en un
  comentario de `members_sounding.py` que repetía lo mismo.
- **Queda en la máquina**: OBS **cerrado**; dll desplegado a las 21:57 con un `.bak` al lado
  (`.2026-08-21-s125.bak`).
- **Sin probar en vivo**: la escritura serie. Ver la congelación pide un aparato que baje el control
  de flujo; los tests cubren el reparto y el orden, no el cable.
- **Sin hacer, y es lo que abre la próxima sesión**: el lector que se seca tras el seek.

### 2026-08-21 — Sesión 124: la suite sobre su propio show, y un lector que se seca tras un seek

Petición: leer state, archivar y mantener, y luego continuar. Se ejecutaron las nueve tareas del plan
del show propio, inline y con un commit por tarea. Banco de Python de **193 a 239 tests**. Tres
tandas enteras dentro de OBS y dos pasadas de un solo escenario. Números en `docs/archive/poc-resultados.md`,
duodécima tanda.

- **La suite abre un show que genera ella**, con los tres buses y las 19 cues declarados. `build()`,
  `teardown()` y `material()` salen del contrato de `Scenario`; entran `cues()` y `fires()`. En todo
  `tools/audio_bench/` no queda un solo `add_cue`, `edit_cues`, `remove_cue` ni `add_bus`.
- **`video` mide el pan con dos cues** en vez de editar una a mitad del tramo, que era el único sitio
  donde el editor estaba dentro de lo medido.
- **La primera tanda: 19 de 19 en verde, 299,1 s** contra los 298,4 de s123, y catorce criterios con
  el mismo margen **al bit**. La suite resultó ser mucho más determinista de lo que suponía.
- **El bus de monitorización se declara aunque ningún criterio lea su derivación**, y el log lo
  confirma: 21 ms de búfer atribuidos a `Spectra Bus: Monitor`. Sin él, C5 habría medido dos tercios
  de lo que mide sin llegar a ponerse rojo. Salió de la primera batida de huecos del spec.
- **Un hallazgo del producto, y es lo que queda abierto**: tras un pause + seek + resume dentro de
  una tanda, un lector entrega 418 ms y se seca. Ya en el TODO con su evidencia.
- **Tres batidas de huecos antes de ejecutar: 22 en total.** Dos cambiaron el diseño (el bus de
  monitorización; `verify_show` no puede cazar una clave de param mal escrita, porque `show_io`
  guarda `params` verbatim y `audio_params` aplica defaults en silencio) y una corrigió algo que yo
  mismo había añadido una ronda antes (la ruta del show en `_HEADER_KEYS` habría hecho saltar el
  aviso de comparación en toda tanda). La tercera batida predijo el `TypeError` de `load.cues`
  tapando el método `cues()`, que luego apareció literalmente al correr el test.
- **Tres cifras falsas corregidas en el registro**: `state.md` decía 19 criterios en siete
  escenarios y son ocho; `build-notes.md` decía que seis escenarios comparten la segunda sesión y
  son siete; y el History de s123 contaba cinco autosaves donde había siete.
- **Mantenimiento**: History de s108-119 archivado por concatenación y verificado con diff
  (`state.md` de 957 a 359 líneas), y los siete autosaves apartados fuera del árbol.
- **Queda en la máquina**: OBS **cerrado**; dll del 2026-08-21 01:13, sin tocar C++ en toda la
  sesión; artefactos de las tandas en `%TEMP%` (`audio-suite-2026*`), con los de la tanda roja
  conservados a propósito.
- **Sin hacer**: la causa del lector que se seca. Es lo que abre la próxima sesión.

### 2026-08-21 — Sesión 124 (apertura): mantenimiento de state.md y del árbol

Petición: leer state, y archivar y mantener. Sin código y sin tomas.

- **History de las sesiones 108-119 archivado** en `.archive/state-history-2026-08b.md`, por
  concatenación y sin reescribir una línea. Verificado dos veces: las 612 líneas movidas dan el mismo
  md5 que el original, y la partición (`state.md` truncado + el archivo) reconstruye byte a byte el
  `state.md` de HEAD. `state.md` pasa de **957 a 359 líneas**, entrada de esta sesión incluida.
- **Sigue por encima del objetivo de ~300**: la sección TODO son 134 de esas 359 líneas, y ninguno de
  sus frentes se cerró hoy. Lo que queda de History son las sesiones 120-123.
- **Los siete autosaves apartados de `01-tour` salieron del árbol** a `.archive/autosave-asides/`,
  donde ya había nueve de sesiones anteriores; ahora son dieciséis. `examples/shows/` queda sin
  archivos sin trackear.
- **El recuento de s123 estaba corto**: su History decía cinco autosaves nuevos y en el árbol había
  siete —tres de s121 (`20260820-*`) y cuatro de s123 (`20260821-*`)—, que es lo que ya decía el
  TODO. Los cuatro de s123 confirman que el arnés genera uno por tanda.
- **Copia previa de `state.md`** en `.archive/state-2026-08-21-s124-pre-mantenimiento.md`, antes de
  truncarlo.
- **Sin hacer**: el show propio de la suite, que sigue siendo lo que abre la próxima sesión.

### 2026-08-21 — Sesión 123: la suite de audio, ejecutada entera y en verde

Petición: leer state y continuar; luego, arreglar y ver antes de cerrar. Se ejecutó el plan de la
suite completo, **las 20 tareas, inline**, con un commit por tarea. Suites: host de 626 a 630 casos,
UI de 300 a 290 tests, banco de Python de **83 a 193**. Cinco tandas reales dentro de OBS. Números en
`docs/archive/poc-resultados.md`, undécima tanda.

- **El pan de una cue de vídeo ya suena en la cadena nueva, y hay un criterio que lo vigila.** La
  aritmética salió a `member_channel_gain` (`host/src/member_gain.h`), probada sin libobs. Medido en
  el producto: **0,00058 de distancia** al pan pedido, contra el 0,8 que daría un pan que no llega a
  nada.
- **El camino viejo se fue**: −424/+135 líneas. Cayeron `c1_tap.{h,cpp}`, la mitad mezcladora de
  `on_member_audio` con su anillo por miembro y su miembro-reloj, y `mixdown`/`computePeaks`/
  `computePeaksRange` de la UI. `SPECTRA_DERIVE` pasa a documentarse como instrumentación permanente.
  El instrumento del bucle (`SPECTRA_LOOP_DEBUG`) **se queda**, decidido con el usuario: el bucle de
  vídeo es el único consumidor que queda del camino de sondeo y seek, y la suite no lo cubre.
- **La suite mide 19 criterios en ocho escenarios, en un solo proceso salvo el del búfer**, y la
  tanda entera dura **298,4 s**. Todos verdes, con margen, y cada umbral con su origen escrito.
- **Cuatro defectos del plan, corregidos al ejecutarlo.** C2 se juzgaba solo por arriba y daba por
  bueno el 1963 del camino viejo; su tolerancia estaba **por debajo de la resolución del
  instrumento**, que avanza de 48 en 48 muestras; los tests de la guarda de ganancia nombraban el
  envío como `gain` cuando la clave del producto es `level`; y el criterio del pan se pedía con un
  lector estéreo que este proyecto no tiene.
- **Cuatro defectos del instrumento, todos encontrados usándolo**: la mezcla comparaba la cola
  posterior al fin de las cues (159.958 discrepancias falsas contra 0 en 480.000 recortado); un bus
  pedido como `fx` sobre un show que traía `FX` duplicó el bus y, por la insensibilidad a mayúsculas
  de Windows, dejó dos taps sobre un archivo; la ventana del escenario se cerraba antes de que la cue
  escribiera su holgura; y un umbral de búfer al que se le veía parpadear entre 0 y 64 ms.
- **La toma vieja salió del árbol** tras comprobar que la suite da todo lo suyo: el escenario
  `streaming` mide la región de 35 s que solo ella medía —**0 tramos secos, 492,0 ms de holgura**,
  contra los 484,0 de s121—. Archivada en `.archive/take_loop_region-2026-08-21.py` (no va a git,
  `.archive` está ignorado).
- **Un hueco que señalé y no apunté, encontrado al repasar la sesión antes de cerrarla**: los tests
  del host incluyen headers que viven en `src` —`member_gain.h`, y `c1_tap.h` antes que él desde
  s119—, pero `src` solo entraba en el include path **dentro de la guarda de FFmpeg**. Sin obs-deps
  el target no compilaba, que es justo lo contrario de lo que `host/CMakeLists.txt` promete en su
  cabecera. Arreglado y **comprobado configurando sin deps**, no dando la promesa por buena. La
  lección es de registro: un hueco que solo vive en la conversación se pierde al cerrar.
- **Queda en la máquina**: OBS **cerrado**; dll desplegado a la 01:13 con un `.bak` al lado
  (`.2026-08-21-s123.bak`); artefactos de las tandas en `%TEMP%` (`audio-suite-2026*`); **cinco**
  autosaves de `01-tour` apartados sin trackear, tres de s121 y dos nuevos.
- **Sin hacer**: el show propio de la suite, que es lo que abre la próxima sesión.

### 2026-08-20 — Sesión 122: una suite que mide el audio, y el pan que no sonaba

Petición: si el camino viejo hace falta para algo, y diseñar una suite de pruebas rápida que mida el
audio de la app y sirva de regresión al tocar el motor o añadir plugins. Sesión de diseño: no se
tocó código del producto. Salieron un spec (commiteado, `0201f41`) y un plan de 20 tareas.

- **El camino viejo no hace falta como motor, pero borrarlo no es solo borrar.** Leyendo el código:
  `on_member_audio` sobrevive a la tarea 20 como puerta del audio ajeno, y **el pan por fuente vive
  solo en la rama vieja**, así que hoy el pan de una cue de vídeo no suena con `SPECTRA_C1=1`. Ya
  en el TODO y como tarea 1 del plan.
- **Decisiones del usuario sobre la suite**: solo la interna de desarrollo —la del usuario, el
  informe de capacidad de máquina, se aplaza hasta terminar la app—; **un solo nivel real** dentro de
  OBS, descartado el nivel rápido offline; pasadas aisladas **más** una pasada final de carga;
  alcance, todo lo que se lee de la derivación, fuera las cues que no hacen ruido; **no** se hace
  como plugin, porque el instrumento no debe ser parte de lo que mide; y el plan lleva dentro la
  tarea 20 en vez de ir después de ella.
- **De dónde sale el tiempo**: un solo arranque de OBS para toda la tanda —la regla del proceso
  fresco protege **un** criterio, el búfer, que se lleva su propio proceso—, varios criterios por
  pasada, y material corto donde el criterio es local. Estimado en dos o tres minutos, `[PENDIENTE]`
  hasta la primera tanda.
- **Cinco batidas de huecos, dos en el spec y tres en el plan.** Las que cambiaron mecánica: trocear
  la derivación **por longitud leída del archivo**, no por marca —`head_origin` devuelve la primera
  marca del archivo y `locate` solo escanea 90 s, así que del segundo escenario en adelante todos
  caerían sobre la marca del primero—; **hay una derivación por bus**, no una; los criterios que
  salen del log necesitan **ventana temporal**, apoyada en el `HH:MM:SS.mmm` de las líneas; **los
  buses son de la sesión**, porque el tap se crea con el bus y el archivo se abre con `"wb"`, de modo
  que recrear un bus truncaría lo medido antes; y la ruta de la derivación se nombra con el **nombre
  de la fuente** (`Spectra Bus: Main`), no con el id del bus (`main`), que habría dejado todos los
  criterios en "no medido" sin pista.
- **Errores míos corregidos en las batidas**: una cifra falsa (dije doce módulos del banco, son 15
  con 13 tests), un test cuya aritmética daba 150 donde son 50, tests que reventaban con `IndexError`
  contra un registro que su propia tarea deja vacío, y un `git add -A`.
- **OBS es 32.2.2**, no la 32.2.1 que figuraba en System: leído del log, no supuesto. Corregido
  arriba. Es el motivo por el que el informe de la suite lleva cabecera con versión, dll y máquina.
- **Queda en la máquina**: OBS cerrado, sin tomas hechas. Los tres autosaves apartados de s121 siguen
  sin trackear.
- **Sin hacer**: ejecutar el plan, **inline y en la próxima sesión** (decisión del usuario). Y
  expandir las tareas 12 a 18 a código completo, si se prefiere el plan cerrado hasta la última línea.

### 2026-08-20 — Sesión 121: lo que quedó abierto de las 19 tareas, y una medida que iba al revés

Petición: leer state y arreglar primero lo que surgió al hacer las 19 tareas de C1, antes de la 20.
Entraron los cinco puntos de esa lista. Suites: core de 260 casos a 261, host de 624 a 626, banco de
Python 83. Tres tomas con OBS. Números en `docs/archive/poc-resultados.md`, décima tanda.

- **El desfase de arranque entre hijos de un grupo timeline iba al revés, y era del instrumento.**
  `locate_mix` buscaba en la rejilla de bloques y validaba con comparación exacta, pero el material de
  cada miembro es un tono puro constante: cualquier desplazamiento en periodos enteros —120, 80 y 48
  muestras— encaja igual de exacto. Reproducido contra una respuesta conocida: sobre una toma
  sintética construida con [0, 2048, 3072] contestó **[0, -3072, -3072] con mismatch 0**, los mismos
  números que dio del producto en s120. `probe_mismatch == 0` no era certificado de nada.
- **El defecto del producto sí era real, y el otro.** Una voz se hacía audible al final de su propia
  preparación (abrir archivo y cebar hasta 2 s), y los hijos se lanzan en serie: 0, +2048, +3072.
  Ahora la voz se registra en espera y se publica en lote, con un `set_after_pass` nuevo en
  `EngineThread` y `release_pending()` en `AudioClock`. La garantía es más general que el grupo:
  **todo lo que arranca en la misma pasada del motor suena en el mismo bloque**. Medido en el
  producto: `[0, 0, 0]`.
- **Las regiones de más de 30 s ya no cuestan un bloque seco por vuelta.** El lector guarda aparte la
  cabecera de la región —un cuarto del anillo— y la vuelta se sirve de RAM mientras la ventana busca
  hacia atrás. Región de 35 s, tres vueltas: cero secos, cero búfer, cero reinicios.
- **La holgura de un bucle en streaming se medía contra el final de la región**, y daba 13,3 ms
  nombrando el último bloque antes de la costura. Es el mismo artefacto que el final del archivo, que
  ya estaba excluido. Arreglado: la misma toma da **484,0 ms**.
- **El `adding 21 milliseconds` de s119, reproducido con mp3 y explicado.** Los tres eventos de la
  toma caen antes de disparar la cue, y uno es de una fuente del usuario. No es de la reproducción ni
  del mp3. Lo que deja es una pregunta nueva con número, ya en el TODO.
- **Cuatro arreglos del banco**, tres de la lista y uno encontrado usándolo: cabecera del wav en cada
  bloque, comprobación de que la derivación cubre la toma, `close_obs` con esperas escaladas y salida
  2 en la toma que deja OBS vivo —el tercer intento salvó una toma el mismo día—, y `--material` en
  ruta absoluta, tras una toma que corrió con la cue rota y el bus a cero.
- **Dos errores míos de método**: recorté la salida del build a la última línea y me tragué un error
  de compilación, midiendo un binario viejo durante tres vueltas; y un `Copy-Item` de restauración
  dejó marcas de tiempo que el build incremental no vio, lo que pedía `--clean-first`.
- **Queda en la máquina**: OBS **cerrado**; dll desplegado a las 06:46 con dos `.bak` al lado
  (`.2026-08-20-s121{,-b}.bak`); derivaciones de las tres tomas en `%TEMP%` (`derive-s121-*`).
- **Sin hacer**: la tarea 20 del plan de C1, retirar el camino viejo. Sigue siendo lo que abre la
  próxima sesión.

### 2026-08-20 — Sesión 120: los siete criterios de C1, en verde, y cuatro defectos que solo se veían midiendo

Petición: leer state y continuar. Se ejecutó la tarea 19 del plan de C1 entera. La tanda se tomó
**cuatro veces**: cada pasada destapó un defecto que invalidaba la lectura de algún criterio. Suite
host de 615 casos a 622. Números completos en `docs/archive/poc-resultados.md`, novena tanda.

- **Los siete criterios de aceptación pasan.** Marcas de entrada y de salida 20/20, periodo 2000,0 ms,
  costuras en la referencia exacta, cero `Restarting source audio`, exactitud contra la concatenación
  con offsets a cero en 20 vueltas, y **3 cues mezcladas en un bus con 0 discrepancias en 1.920.000
  muestras**. El camino viejo, medido el mismo día con el mismo instrumento: 1/20 marcas de salida,
  periodo 1963, 31 reinicios.
- **El instrumento se validó contra una respuesta conocida antes de creerle nada**: el camino viejo
  reproduce s114 —colas cortadas 38 ms, periodo 1963— con más vueltas.
- **Cuatro defectos del producto, ninguno visible offline hasta saber qué buscar.** Mono a −3 dB en
  C1 (remezclado por defecto de FFmpeg; reproducido fuera de nuestro código con `ffmpeg -ac 2`); la
  primera vuelta de toda cue en bucle seca, porque la residencia se decide al cebar y se ceba antes
  de la región; una región mayor que el anillo seca **en cada vuelta**; y un lector residente que no
  vuelve nunca al prefetch, seco **una vez por cue** al agotar sus vueltas. Los cuatro con test, y
  los dos del lector **verificados fallando sin el arreglo**.
- **Un defecto que me hice yo**: dimensionar el anillo a la región dejó al cebado sin sitio más allá
  del final, y convirtió el cuarto defecto de latente en visible. Lo destapó la toma siguiente.
- **Un control refutó mi hipótesis.** Los tres bloques secos apuntaban al grifo del banco, que hace
  `fseek` + cabecera + `fflush` por bloque y por bus en el hilo del reloj. La misma toma sin grifo dio
  los mismos tres bloques en los mismos sitios. No era el instrumento.
- **El criterio 3 no era legible como lo pedía el plan.** "Cero transitorios de costura" es
  inalcanzable: una concatenación correcta por construcción da pico 523 sobre fondo 118. Pasa a leerse
  contra esa referencia.
- **Los siete criterios se separan en dos clases, y solo una depende de la máquina.** Cinco se miden
  en la derivación, antes de mezclador y dispositivo, y preguntan qué muestras se entregaron: umbral
  cero en cualquier máquina. Dos preguntan por cumplir un plazo. Por eso la tanda pasa a medir **la
  holgura** —lo mínimo que el lector tuvo por delante mientras dependía del disco, 978,7 ms— y no solo
  el resultado: "no se secó" no transfiere a otra máquina, "no bajó de 978,7 ms" sí.
- **El nivel de bus se mide desde esta tanda**: pico 0,6104 con una cue, 0,4326 con tres, y **cero
  muestras por encima de fondo de escala** en todas. Mono queda a unidad, que es lo que el camino
  viejo entrega.
- **Cuatro defectos del banco**, todos encontrados usándolo: la derivación del producto no empieza
  donde empieza la cue (el grifo se crea con el bus), la holgura contaminada por el final del archivo,
  el margen del recorte inventando una costura, y el arranque por banda de tono declarando que dos
  miembros arrancan a la vez fuese cual fuese la verdad.
- **Queda en la máquina**: OBS **cerrado**; dll desplegado a las 03:03 con cuatro `.bak` al lado
  (`.2026-08-20-s120{,-b,-c,-d}.bak`); derivaciones y recortes en `%TEMP%` (`derive-{f,g,h}-*`);
  autosaves de `01-tour` apartados por el arnés; cero grabaciones nuevas en Videos.
- **Sin hacer**: la tarea 20, retirar el camino viejo. Es lo que abre la próxima sesión, y ya no está
  bloqueada.
