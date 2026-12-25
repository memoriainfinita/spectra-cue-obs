---
created: 2026-07-01
last_updated: 2026-08-21 (sesión 123)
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

- [ ] **La suite debería abrir un show propio, no el de ejemplo** (propuesta del usuario en s123,
  aceptada). Hoy cada escenario construye sus cues por el bridge sobre `01-tour.spectra` y le aparta
  el autosave: se mide de paso el editor, y un defecto en `add_cue`/`edit_cues` sale como criterio
  "no medido". Un show propio declararía también **los buses**, que es lo que habría evitado el
  choque `FX`/`fx` de esta sesión. No commiteado: las cues llevan rutas absolutas, así que lo genera
  el banco en `%TEMP%` al empezar la tanda. Se hace **después** de tener umbrales, para validarlo
  contra los que tiene que reproducir
- [ ] **El desfase entre el audio de una cue de vídeo y el de una de audio sigue sin medirse**
  (hueco declarado en s123, `scenarios/video_sync.py`). Colocar los dos en el tiempo exige los dos
  materiales como archivos que el analizador pueda restar, y el clip lleva AAC a 44100 que OBS
  remuestrea al entrar; una extracción propia sería un segundo remuestreador. Lo cerraría **un clip
  cuyo audio sea el material marcado del banco**, muxeado a la tasa de mezcla
- [ ] **Dos buses cuyos nombres solo difieren en mayúsculas comparten derivación en Windows**
  (medido en s123). `derivation_file_name` sanea el nombre pero no lo desambigua, los dos taps abren
  la misma ruta con `"wb"` y lo que queda no es de ninguno. El corredor lo detecta y da esos
  criterios por no medidos (`run_suite.colliding_paths`); el nombrado del tap no lo evita
- [ ] **Mantenimiento pendiente de este archivo y del árbol** (propuesto en s123, sin hacer).
  `state.md` va por 945 líneas, muy por encima de las ~600 que piden archivar: mover el History de
  las sesiones 108-119 a `.archive/state-history-2026-08b.md`, por concatenación y comprobado con
  diff. Y hay **siete autosaves de `01-tour` apartados y sin trackear** —tres de s121, cuatro de las
  tandas de s123—: el arnés genera uno por tanda. Mover a `.archive/`, que git ya ignora. El show
  propio de la suite elimina la causa
- [ ] **Nuestros buses hacen crecer el búfer global de OBS unos 150 ms al arrancar** (medido en s121:
  21 ms en `Spectra Bus: Monitor` y 128 ms en `Spectra Bus: FX`, los dos antes de disparar ninguna
  cue, y ninguno después). Ese búfer es monótono para toda la sesión. La vía sin comprobar es
  adelantar un bloque la marca de tiempo del reloj, y no se toca sin medir antes el sincronismo con
  el vídeo, porque desplaza el audio contra él
- [ ] **E5 sin medir: coste de CPU de una frontera contra otra** (recorte decidido en s117 para
  acortar la tanda de 18 tomas a 13). Son cinco tomas —`idle` más `e5-{F1,F2}-{2,4}`, ~12,5 min—
  con las ventanas de CPU puestas. Solo hace falta si la CPU llega a importar: la decisión de F2
  se sostiene sin ella
- [ ] **Sacar de `poc/` lo que queda de la suite** (petición del usuario en s113: que sirva como
  herramienta de desarrollo de la app, no del banco). **Los cinco analizadores de Python ya salieron
  en s114** a `tools/audio_bench/`, con sus tests, porque el arnés del producto los consume. Queda
  dentro lo de C++ —`WasapiOutput`, `LoopbackProbe`, `producer.h`, `transport.h`— y el runner
  `run_tests.ps1`, que hoy orquesta las ocho suites de C++ del banco. **No moverlo a mitad de una
  tanda de medición**: rompe la comparabilidad
- [ ] **Una escritura serie congela el bridge entero** (s102, remedido en s103). `caps_.dispatch`
  corre inline en el hilo de Qt (`bridge_server.cpp:294`), sin el `engine_.post` que sí usan los
  comandos (`:338`). Medido: una petición lanzada dentro de una escritura de 2011 ms tardó
  1810 ms. La cota de escritura es de diseño (`kWriteConstMs` 2000 + 1 ms/byte); lo que no es de
  diseño es que se la coma el bridge
- [ ] **Revisar qué alcanza el puerto de depuración y si está bien documentado** (petición s104).
  Dos preguntas: si por CDP (`--remote-debugging-port=9222`, target por título "Spectra") se llega
  a todo lo que hace falta para conducir y sondear, y si lo que hay escrito basta para no
  re-derivarlo cada sesión. Punto de partida verificado en s104: **hubo que salir del puerto de
  depuración** para crear una fuente de medios en OBS, porque la capacidad `obs` solo expone
  `enumerate`, `set_scene`, `set_source_visible`, `set_muted`, `set_filter_enabled`,
  `trigger_transition`, `set_recording` y `set_streaming` (`obs_capability.cpp:44-87`) — no crea ni
  destruye fuentes. Se resolvió con obs-websocket, que es una dependencia externa y **estaba sin
  autenticación**. Decidir si eso es un hueco a cubrir o una frontera deliberada, y dejarlo escrito
  donde toque (`docs/build-notes.md` documenta hoy el flag y las trampas de CDP, no el alcance)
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

### Abierto — aparcado

- [ ] **Salir de OBS — APARCADO hasta el final del proyecto** (decisión del usuario en s114). El
  proyecto se termina dentro de OBS, **por el vídeo**: OBS es la capa de salida desde s62
  (multi-device descartado), y una salida propia solo de audio deja el producto con dos relojes y
  una frontera nueva que mantener, sin ser independiente. Los números de s113 no lo contradicen:
  clicks empatados, latencia 10 ms peor, y lo único claro a favor es la dispersión de disparo
  (6,09 contra 18,50 ms). El argumento fuerte —el búfer global monótono— **se encoge con C1**: hoy
  el bucle mete un `Restarting source audio` por vuelta y clava el búfer en el tope de 960 ms,
  mientras que A1 midió **un** evento en 649 s por el camino del PoC.
  **Qué lo reabriría**: que el búfer monótono siga mordiendo con C1 ya en el producto, o que
  aparezca necesidad de interfaz profesional.
  **Aparcado con él**: la licencia del SDK de Steinberg (ASIO nativo) contra la GPL-3.0 de este
  proyecto, que sigue **sin verificar**. ASIO4ALL ya descartado en s113 (envoltorio de WDM/KS)
- [ ] Diferidos del editor de audio, grupo C: **(4) thumbnails de vídeo** y **(6) precomputar peaks
  al importar**. Verificado en s100 que ninguno existe. Los otros cinco se cerraron entre s56 y s70
- [ ] **Colores en hex fijo fuera del sistema de variables** (visto en s81). **Auditado entero en
  s100**, que es lo que las cuentas parciales de s81 y s82 pedían: `styles.css` son 571 líneas,
  `:root` define **13 variables**, y fuera de `:root` quedan **80 apariciones de 36 colores
  distintos repartidas en 53 líneas**. No se miden contra `--panel`/`--row` ni siguen al tema.
  Cosmético mientras el tema sea único; bloquearía cualquier trabajo de tematización
- [ ] **Multi-edit por intersección en selecciones de tipos mixtos** (s95, petición del usuario). Hoy
  la decisión 7 del spec deja la sección de tipo **solo con tipos homogéneos**, y el host rechaza un
  `params_patch` sobre tipos heterogéneos. Pero audio y vídeo comparten `volume`, `rate`, `loop`,
  `sends` y `media_in_ms`, y "bajar el volumen a estas cinco cues" es operación normal.
  Propuesta: ofrecer la intersección por clave **y** por tipo de campo, y levantar el rechazo del host
  solo para claves presentes en el descriptor de todos los tipos seleccionados. Toca C++ y UI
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

### Regla de esta sección (sesión 100)

- Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya
  queda contado en History.
- Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla.

## History

Sesiones 1-77 (2026-07-01 a 2026-07-31) archivadas en `.archive/state-history-2026-07.md`.
Sesiones 78-107 (2026-08-01 a 2026-08-15) archivadas en `.archive/state-history-2026-08.md`.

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
- **La suite mide 19 criterios en siete escenarios, en un solo proceso salvo el del búfer**, y la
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

### 2026-08-19 — Sesión 119: C1 ejecutado, 18 tareas de 20, y sonando dentro de OBS

Petición: leer state y continuar. Se ejecutaron las tareas 1 a 18 del plan de C1, inline y por lotes
con puntos de control, sin subagentes. Suite host de **529 casos a 615**; UI de 295 a 300 tests. El
plugin compila y enlaza en cada paso, verificado con el build completo contra OBS y Qt.

- **C1 suena dentro del producto.** Primera vez. Bucle de región de 2000 ms con **periodo 2000,0 ms
  y sin deriva en 8 vueltas**, y **cero `Restarting source audio`** en toda la sesión, que es el
  defecto de cabecera que el camino viejo metía una vez por vuelta.
- **Un defecto encontrado ejecutando, que ningún test offline veía**: un lector no residente que da
  la vuelta movía la cabeza atrás sin invalidar el anillo, y el anillo solo se rellena hacia
  delante. Quedaba **mudo desde la primera vuelta**. Arreglado con test de regresión, y el pool de
  prefetch pasa a recebar lectores sin cebar.
- **Ocho huecos del plan, todos reales.** El peor: `spectra::host::Send` ya existía en
  `audio_params.h` con `std::string bus` (40 bytes) y el plan mandaba definir otro de 16 en el mismo
  namespace. Violación de ODR que **compila limpio y corrompe el montón**; se manifestó como
  segfault en el primer `push_back`. Ahora es `RoutedSend`. Los otros: la cola de comandos por
  bloque no existía; el seek no puede pasar por ella porque recebar es E/S; `FadeRamp` no sirve
  porque avanza en ms de motor y no puede moverse dentro del bloque; el contrato son 18 miembros y
  no 15; el test de "no reserva memoria" medía el grabador y podía pasar midiendo nada; las tareas
  15 y 16 se contradecían sobre si vaciar `on_member_audio`; y el test de la tarea 18 estaba escrito
  contra una API que no existe.
- **Una regresión funcional de la cadena nueva, encontrada auditando al cerrar y arreglada**:
  `MediaSettings::rate` lo aplica el camino viejo (`speed_percent`) y `AudioPlayback` lo ignoraba,
  así que con el grifo abierto una cue a 0,5x o 2x sonaba a velocidad normal, sin avisar. `set_rate`
  pasa a la interfaz `AudioSource` con implementación vacía por defecto, que es lo que mantiene el
  header de FFmpeg fuera de un archivo que la suite offline compila sin FFmpeg.
- **Un defecto de C1 encontrado por un test que escribí de más**: `length()` pasaba la duración por
  milisegundos y truncaba, así que un fichero de 10007 muestras se declaraba de 9984. Ese número es
  el punto de salida por defecto del lector: toda cue sin out point explícito paraba hasta 48
  muestras **pronto**, que es el mismo defecto que C1 existe para quitar.
- **La línea base de s98 era falsa**: el plan citaba 518 casos de host, la realidad eran 529.
- **`peaks` y `channelPeaks` de la UI se calculaban y nadie los leía.** Se fueron con el decodificado.
- **El endpoint de peaks creció con rango** (`from`, `to`, `ch`) porque el zoom de `waveform.js` sí
  usaba las muestras crudas, y el plan dice explícitamente que eso se arregla en el endpoint y no
  con un parche en la UI. Decodifica en un worker, nunca en el hilo de Qt.
- **Dos errores míos de conducción en el smoke**, que costaron dos tomas: la clave `loop` manda
  sobre `play_count`, y las claves de región son `loop_start_ms`/`loop_end_ms`/`media_in_ms`. Con
  los nombres cortos el show las guarda y **el parser las ignora en silencio**.
- **Un análisis propio descartado por malo**: comparar vueltas del wav del grifo muestra a muestra
  alineando por el primer sample no nulo. El grifo graba el bus entero, ese sample cae en ruido de
  fondo y las ventanas quedan desalineadas. Escrito en `poc-resultados.md` para que nadie
  reconstruya esos números creyéndolos válidos.
- **Queda en la máquina**: OBS **cerrado limpio**; dll desplegado a las **14:44, al día con el
  último C++ de la sesión** (incluye el arreglo del varispeed), con tres `.bak` al lado
  (`.2026-08-19-s119{,-b,-c}.bak`); `waveform.js` y `waveform_data.js` desplegados con `.bak`; dos
  wav del grifo en `%TEMP%` (`c1-smoke-*`, `c1-b-*`); cues de prueba en el show autoguardado.
- **Sin hacer**: las tareas 19 y 20. La 19 abre la próxima sesión y **necesita el material sintético
  del banco**, no un mp3.

### 2026-08-19 — Sesión 118: C1 merece la pena, y ya tiene spec y plan

Petición: leer state, y antes de diseñar, decidir si C1 merece la pena tras diez sesiones de PoC.
Cero código y cero tomas. Commits: `ea5ff64` (spec), `cb15b55` (huecos del spec), `a9b67e2` (plan).

- **C1 se lleva al producto.** La razón no es que sea mejor: es que **no hay alternativa**. El techo
  del camino actual es de diseño —API de posición en milisegundos, 48 muestras de grano, y lectura
  desde `next_pts`—, y las vías A y B ya se descartaron en s108 por eso. La decisión real era C1 o
  aceptar para siempre 38 ms de región equivocada y tres clicks por vuelta.
- **Prior art verificado leyendo el código de los dos plugins**, no la web. `cg2121/obs-soundboard`
  solo reproduce archivos enteros, con cero referencias a seek, trim o in/out point.
  `CodeYan01/media-playlist-source` hace bucle **a nivel de lista** y su `obs_source_media_set_time`
  delega sin comprobar límites. **Ninguno hace bucle de región**: el defecto está en un camino que no
  pisan. Y `obs_source_output_audio` da 89 plugins de terceros, así que C1 sale por la puerta
  estándar; lo único sin prior art es decodificar nosotros.
- **Corrección a lo que yo mismo había dado por hecho: el producto ya es multicanal.**
  `mix_channels_` sale de los speakers de OBS (`real_obs_backend.cpp:369`), el mezclador itera todos
  los canales (`:578`) y el pan por miembro ya existe (`:571`). Lo que corrió en mono fue **el banco
  del PoC**, no la app.
- **Radio de impacto medido, y es pequeño**: `create_media_source` tiene **dos** llamadas en todo
  `host/` y `core/` (`media_playback.cpp:52`, `:71`), y `MediaPlayback` tiene **dos** usuarios
  (`audio_cue.cpp:126`, `video_cue.cpp:158`). Todo C1 entra por ese cuello.
- **El hueco que cambió el diseño del reloj**: una cue envía a **varios buses a la vez**
  (`media_playback.h:265`). Con tirón, dos relojes de bus tirando del mismo lector se comen las
  muestras dos veces. De ahí el reloj global, que es el modelo de una mesa: la fuente se renderiza
  una vez y se enruta.
- **El hueco que añadió una pieza**: la onda se decodifica en el navegador y el audio en C++. Nada
  ata las dos numeraciones, así que un punto colocado mirando la onda puede caer donde no suena. Los
  peaks pasan al host, con el mismo lector.
- **Un error mío, corregido midiendo contra el código**: atribuí el cálculo de peaks a
  `media_import.cpp`, que no los calcula. Está en `host/data/ui/waveform_data.js`. La solución que
  había propuesto —compartir la ruta de decodificación— **no era implementable**: una corre en CEF y
  la otra en C++.
- **23 huecos en el spec**, en dos batidas: cebado contra underrun falso en cada GO, invalidación del
  anillo al seekear, la región residente como modo declarado (una versión anterior decía que salía
  gratis de la geometría, y no), posicionamiento exacto en contenedores comprimidos, ciclo de vida de
  la voz, `SourceHandle` sin tipo, la ganancia de miembro que hoy se lee del objeto de OBS, dos
  derivaciones de la duración, y el hilo del reloj, que en el código de hoy **asigna memoria y toma
  `bus_mx_` en cada bloque**.
- **17 huecos en el plan**, en dos batidas: la tarea del anillo rompía las siete pruebas de la
  anterior, `prime()` se contradecía con su propio test, la rampa de los ficheros de prueba se sale
  del rango de int16 en la muestra 32768, `spectra/types.h` no existe, `loadPeaks` tampoco, el
  contrato incluía un método que solo vídeo usa, **ninguna tarea añadía las fuentes nuevas al target
  del plugin**, y FFmpeg obligatorio habría roto el build de tests en una máquina sin obs-deps.
- **Dos hallazgos de build**: `spectra-host-tests` enlaza **solo `spectra-core`**, y el proyecto
  enlaza **solo `avformat`** — ni `avcodec` ni `swresample`. Por eso el lector se parte en
  `AudioSource` (decodificar, sobre FFmpeg) y `AudioReader` (anillo, índices, región), y todo salvo
  la capa de FFmpeg se prueba sin OBS y sin FFmpeg.
- **Queda en la máquina**: nada. OBS no se lanzó, no se compiló, no se tomó ninguna medida.
- **Modo de ejecución decidido**: inline, por lotes con puntos de control. Sin subagentes.
- **Sin hacer**: ejecutar el plan. Abre la próxima sesión por la tarea 1.

### 2026-08-18 — Sesión 117: la frontera medida, y C1 tiene forma

Petición: leer state y ejecutar lo que abría la sesión. Se desplegó el dll de s116, se tomó la tanda
de la frontera del bus y se registró. Commit: `91833e2` (séptima tanda).

- **C1 se diseña sobre F2**, el bus por tirón. Gana en todos los criterios que discriminan y empata
  en el único que no. Números completos en `docs/archive/poc-resultados.md`, séptima tanda.
- **F2 es exacto muestra a muestra**: 0 discrepancias en 2.922.496 muestras con dos miembros y en
  2.918.400 con cuatro. **F1 discrepa en el 97,5 % y el 99,6 %** de las mismas.
- **El defecto de F1 no es deriva, es desalineación de arranque.** Los miembros 1 y 2 leen 16 y 32
  muestras de desplazamiento, constantes en las 300 ventanas de la toma de cinco minutos: pendiente
  0,0 muestras/min. Nacen separados y no se corrigen.
- **E1 separa a las dos por retardo, no por deriva**: ninguna deriva en diez minutos, pero F2 entrega
  con retardo mediano de 0,032 ms contra 0,418 de F1, y peor pico de 9,1 contra 41,1.
- **E6, la única condición que podía refutar F2, la pasa.** El miembro ajeno pierde su bloque 0 —1024
  muestras descartadas, no retrasadas— y desde ahí la mezcla es exacta hasta el final.
- **El TODO del anillo de s107 queda cerrado con número**: 1024 muestras por miembro que se va, más
  otras 1024 si el que se va es el reloj. Sale del TODO: ese código no sobrevive a F2, que no tiene
  anillo.
- **Los tres arreglos de s116 corrieron dentro de OBS por primera vez** antes de medir: traza,
  promoción a reloj y miembro ajeno, los tres en verde en cuatro smokes.
- **La tanda se recortó de 18 tomas a 13** (decisión del usuario): fuera E5, el coste de CPU, que es
  el criterio más débil y el segundo bloque más caro. Queda como TODO propio.
- **Dos defectos del banco encontrados midiendo, sin arreglar** para no romper la comparabilidad a
  mitad de tanda: OBS conserva diez logs y la tanda fueron catorce lanzamientos, así que se perdieron
  los logs de las cuatro primeras tomas y hubo que repetirlas; y un apagado incompleto de OBS deja el
  wav sin cerrar, con hasta 5,5 s escritos y no declarados. Los dos con TODO.
- **Un error mío de lectura, corregido midiendo**: `member_drift` devuelve fase más vueltas, así que
  un 120 con periodo 120 es cero. Leído en crudo lo tomé por desplazamiento y di el instrumento por
  mudo; reducido módulo periodo concuerda exactamente con `compare_mix` en las cuatro tomas.
- **Queda en la máquina**: OBS **cerrado**; dll del PoC desplegado (00:49) con `.2026-08-18-s116.bak`
  al lado; trece tomas con su traza, censo, derivación y log en `%TEMP%` (`poc-<label>-*`); cero
  grabaciones nuevas en Videos.
- **Sin hacer**: el brainstorming de C1 sobre F2, que es lo que abre la próxima sesión.

### 2026-08-18 — Sesión 116: el banco medido contra sí mismo, antes de medir nada

Petición: por qué la tanda corre en mono, qué más convendría probar, y arreglar todo lo que
apareciera. Cero tomas. La batida se hizo **contra el código ya escrito**, no contra el plan, y es por
eso que encontró lo que encontró: de ocho huecos, siete son defectos del banco que sus propias suites
daban por buenos.

- **Mono está bien decidido y queda como está**: el bus del PoC emite `SPEAKERS_MONO`
  (`plugin-main.cpp:830`), su decodificador toma el primer canal (`decode_to_ram.h:9`) y el grifo
  escribe un canal. Ensancharlo a mitad de tanda es el cambio de instrumento que rompe la
  comparabilidad con las rondas 4 y 5. Estéreo sigue siendo requisito de C1.
- **E1 no tenía instrumento.** La ronda 6 no escribía traza: la de las rondas 4 y 5 la escribe el
  productor de `poc_audio_source.cpp`, y el bus de la ronda 6 es un sumidero que no lo tiene. Las dos
  tomas de 10 minutos habrían dado censo y log, y nada que analizar.
- **F1 marcaba desde cero.** El ancla se tomaba dentro del hilo de F2 y en ningún sitio más, así que
  `emit` estampaba `stamp_for(0, ...)` en toda toma de F1: marcas horas por detrás del reloj del
  sistema.
- **Dos de las tres tomas de E4 no medían lo que dicen.** En F1, al irse el miembro reloj su hilo
  salía y nadie volvía a llamar a `emit` — el bus enmudecía, sin la promoción que el producto sí hace
  (`real_obs_backend.cpp:483-486`). En F2, retirar un miembro hacía que `nonzero` dejara de conocerlo
  y devolviera 0; el censo escribe una línea por segundo y **gana la última**, así que el guardia de
  validez habría descartado la toma por miembro mudo: fallando por el suceso que la toma existe para
  observar.
- **Las tomas de 60 s duraban 130.** Las ventanas de CPU corrían siempre. El control de E3 tiene 90 s
  de material, o sea que sus últimos 40 s eran silencio, y sobre ese silencio se medía el suelo de
  ruido contra el que se juzgan las costuras. Ahora hay `-NoCpu` y las ventanas solo corren donde E5
  las necesita.
- **Quedarse sin material era invisible**: un lector agotado sigue entregando bloques de ceros y el
  censo mantiene el recuento que ya tenía. `LoopReader::past_end()` lo cuenta y la ronda 6 lo avisa
  por miembro.
- **E2 en F2 no tenía con qué compararse**: el plan mandaba comparar contra `expected_mix` muestra a
  muestra sin función que lo hiciera. Sale `compare_mix`, que además nombra aparte al miembro cuyo
  material no cubrió la toma.
- **E6, el miembro ajeno, entra como criterio.** El tirón alinea por construcción **solo entre
  miembros nativos**, y las cues de vídeo van a seguir entrando por callback con su anillo para
  siempre: una tanda de N miembros del mismo tipo mide el caso que no va a existir. `PullMixer` acepta
  un miembro empujado bajo la regla del producto, y es la única condición de la tanda que puede
  refutar la recomendación de F2.
- **Un error mío, corregido antes de escribirlo en firme**: E6 medido con `compare_mix` daría un
  suspenso falso contra F2, porque el desplazamiento del ajeno no se conoce a priori y la mezcla no es
  predecible. Se mide por fase de tono.
- **La asimetría de E1 era del producto, no del banco.** El banco entrega por un `emit` compartido que
  marca con ancla más tramas en las dos fronteras, así que E1 es una sola cifra. Queda escrito lo que
  eso deja fuera.
- **Dos límites nuevos declarados, y uno incomoda**: el F1 del banco **no cruza libobs por miembro**
  —sus hilos empujan directos al `PushMixer`— así que la tanda **subestima el coste de F1**, que es
  justo lo que la recomendación de F2 le reprocha. Y todos los miembros arrancan a la vez, así que un
  miembro que se une a mitad de corrida sigue sin medirse.
- **17 tomas eran 16.** Recontadas y ahora son 18, con la larga de E2 en F1 (cinco minutos: un minuto
  no tiene palanca para ajustar una pendiente) y la de E6.
- **Queda en la máquina**: OBS **cerrado**, no se lanzó; el dll del PoC recompilado en `poc/build_x64`
  (0:49) y **sin desplegar**; cero grabaciones, cero tomas, cero trazas nuevas.
- **Sin hacer**: la tarea 10, otra vez. Es lo que abre la próxima sesión, y **empieza por desplegar el
  dll y repetir el smoke**: traza, promoción y miembro ajeno están en verde offline y **no han corrido
  nunca dentro de OBS**. El dll desplegado es de s115 y no lleva ninguno de los ocho arreglos.
  Smoke: `./run_take.ps1 -Round6 F2 -Members 2 -Seconds 30 -Label smoke -NoCpu`, que ahora tiene que
  dejar traza además del censo y la derivación, y decir `foreign -1` en su línea de arranque

### 2026-08-17 — Sesión 115: la frontera del bus, y un banco que la mide

Petición: abrir el brainstorming de C1 al producto. Salió que el requisito del sumidero de s114
admite dos lecturas incompatibles, el usuario decidió medir antes de diseñar, y la sesión construyó
el banco entero. Commits: `23653c2` (spec), `0ea8ac5` + `6d63bbd` (plan), `7beb5b5`, `f659002`,
`383d978`, `15233e6`, `197633a`, `467582f`, `add6373`, `3dc411d`, `b6f08c6` (tareas 1-9).

- **La pregunta que nadie había medido**: el mezclador de bus del producto con miembros gobernados
  por nuestro reloj. El bus de la ronda 4 **no mezcla** (`round4_member_audio` reemite), y el spec de
  la ronda 5 lo declaró fuera de alcance. Dos fronteras: **F1**, la cue como fuente de OBS; **F2**, la
  cue entregando directa al bus.
- **Recomendación F2, y la tanda mide las dos** para poder refutarla. F1 no es un empate: es la red,
  ya en verde desde S2.
- **El hueco que cambió el diseño de F2**, encontrado releyendo `on_member_audio` línea a línea: el
  mezclador consume `min(frames, ring.size())` (`real_obs_backend.cpp:607`), así que un anillo corto
  **desplaza al miembro para siempre** y uno largo salta al llegar al tope de ~1 s (`:592`). Hoy no se
  ve porque todos los miembros cabalgan el reloj de audio de OBS. Un F2 con anillos lo heredaba
  entero. F2 pasa a ser **por tirón**: el reloj del bus pide `frames` exactas a cada lector, sin hilo
  por cue y sin anillo. Efecto lateral: **con tirón no hace falta un hilo por cue**, que era la
  decisión que la pregunta 1 de la ronda 5 fue a proteger.
- **E2 pasa a ser asimétrico** por lo anterior: binario en F2, magnitud en F1. Y el resultado esperado
  de F1 deja de ser un suspenso para ser el argumento cuantificado a favor de F2.
- **E1 tampoco medía lo mismo en las dos**: en F1 el bus emite con `audio->timestamp` de OBS
  (`:635`), así que la tercera columna de la traza compara el reloj de OBS contra el del sistema, no
  deriva nuestra. Partido, con instrumento declarado por lado.
- **Quince huecos tapados en spec y plan antes de escribir código**, en dos batidas cada uno. Los que
  habrían dado resultado falso: sumar cuantizaciones en vez de cuantizar la suma (clase del
  32767/32768 de s108); dos miembros con la misma longitud de región, cuyas costuras coinciden, que
  es el caso fácil que el spec excluye; E5 compartiendo toma con la derivación puesta, que es lo que
  A4 prohíbe; y el censo contando **frames pedidos** en vez de muestras no nulas, que sube igual para
  un miembro que lee silencio.
- **Nueve tareas hechas y en verde**: material por miembro (4 tonos, sin marcas), `expected_mix`,
  `PushMixer` (copia de `on_member_audio`), `PullMixer`, censo, ronda 6 en el plugin, `member_drift`,
  `seam_transients` y el arnés. Ocho suites de C++ con 41 checks y 65 tests de pytest.
- **`PushMixer::remove_member` devuelve lo que el anillo tenía**, que es la cifra que el TODO
  aparcado del anillo lleva pidiendo desde s107 y que es ilegible un instante después.
- **Tres defectos encontrados ejecutando el plan**, no leyéndolo: `PASS push_mixer 0 checks`, porque
  el runner cuenta líneas `ok ` y mi plantilla solo imprimía un resumen —el estado exacto en que
  estuvo el banco en s108—; `plugin-support.h` tiene que ir **después** de los headers de OBS o las
  dos declaraciones de `blogva` discrepan en linkage; y el arnés esperaba `Loaded scenes:` para una
  toma de ronda 6, línea que se escribe antes de que la ronda arranque.
- **Dos errores míos en tests, corregidos midiendo**: la convención de fase de `member_drift` (a la
  bandeja de un seno le falta un cuarto de vuelta, verificado contra desplazamientos conocidos de 0,
  20, 40 y 60), y la primera costura de una región 1000-3000, que cae en la muestra **144000** y no en
  la 48000 — la 48000 es la entrada a la región, donde la señal es contigua.
- **Queda en la máquina**: OBS **cerrado**, no se lanzó en toda la sesión; el dll del PoC
  recompilado en `poc/build_x64` pero **sin desplegar**; ocho wav nuevos de material en `poc/tools/`
  (11,5 MB de miembros y 34 MB de controles); cero grabaciones, cero tomas.
- **Sin hacer**: la tarea 10, que son las 17 tomas y el registro. Es lo que abre la próxima sesión.

### 2026-08-16 — Sesión 114: el proyecto se termina en OBS, y el defecto del bucle era el contrario

Petición: repasar los frentes activos. Decidido terminar el proyecto dentro de OBS, y medido el
camino actual contra C1 con el mismo instrumento. Commits: `907a6b0` (analizadores fuera del PoC),
`81b744b` (grifo de derivación), `86d86a4` (arnés del producto). Números en `docs/archive/poc-resultados.md`,
sexta tanda.

- **Decisión del usuario: salir de OBS se aparca hasta el final del proyecto**, por el vídeo. Una
  salida propia solo de audio deja el producto con dos relojes y una frontera nueva sin ser
  independiente, y OBS es la capa de salida desde s62. El TODO pasa a aparcado con las condiciones
  que lo reabrirían escritas, y arrastra consigo la verificación de la licencia de ASIO.
- **Requisito nuevo para C1**: entregar a través de una interfaz de sumidero, con
  `obs_source_output_audio` como primera implementación y `WasapiOutput` como segunda. Mantiene
  barata la salida el día que se reabra, en vez de dejarla como decisión pendiente.
- **El defecto del bucle es salir pronto, no entrar tarde.** Medido sobre la derivación: las marcas
  de entrada están íntegras en todas las vueltas y las de salida cortadas 38 ms. La región que suena
  es **1000→2962**. El `1170→3048` de s107 salía de `media_time()`, que reporta el frame decodificado
  por adelantado; el spec de la cuarta ronda ya lo marcó como sospechoso y lo dejó sin medir.
- **Producto 1963,0 ms de periodo contra 2000,0 de C1**, con 8 reinicios de audio contra 0. Cuatro
  tomas alternadas el mismo día, misma versión de OBS, mismo material, mismo analizador. **Las dos
  tomas de cada camino salen idénticas hasta el último dígito**, así que el defecto es determinista.
- **El grifo de derivación entra en el producto** (`real_obs_backend.cpp`, gateado por
  `SPECTRA_DERIVE`): el bus ya entrega su mezcla con `obs_source_output_audio` en código nuestro, que
  es el mismo punto donde deriva el PoC. Sin eso, la comparación seguía siendo log en milisegundos
  contra derivación en muestras.
- **Los cinco analizadores de Python salen de `poc/` a `tools/audio_bench/`**, con sus tests. Salen
  ahora, y no al final, porque el arnés del producto los consume. **El TODO no queda cerrado**: las
  piezas de C++ (`WasapiOutput`, `LoopbackProbe`, `producer.h`, `transport.h`) y el runner siguen
  dentro. Corrección al registro: esos archivos **sí estaban en git** desde s110; la razón para
  moverlos era la dependencia, no el riesgo de pérdida.
- **Ocho defectos encontrados construyendo el instrumento**, cinco del banco por tests, dos del arnés
  corriéndolo y uno de método. El de método habría invalidado la tanda entera: `-Instances 1` corre
  la **ronda 5**, no C1, y no deriva. Detalle en `docs/archive/poc-resultados.md`.
- **Vía D anotada, sin evaluar** (pregunta del usuario): preparar el material ya concatenado en vez
  de saltar. Para bucle finito, un temporal con las N repeticiones; para infinito, recortar la región
  y usar el bucle nativo, que el código ya usa cuando no hay in-point. Sin seek, no hay salto que
  fallar. Pegas conocidas: recodificar comprimidos reintroduce retardo y relleno, cambiar los puntos
  en vivo obliga a regenerar, y la cola posterior no está en el recorte. **Entra en el brainstorming
  de C1**, no antes.
- **Queda en la máquina**: OBS **cerrado**; dll del producto desplegado (19:34) con `.s114.bak` al
  lado; cuatro derivaciones y cuatro logs de toma en `%TEMP%`; autosaves de `01-tour` apartados por
  el arnés; **cero grabaciones nuevas en Videos**, porque la derivación no pasa por OBS.
- **Sin hacer**: el brainstorming de C1 al producto, que es lo que abre la próxima sesión.

### 2026-08-16 — Sesión 113: la salida propia mide, y no compra lo que se esperaba

Petición: ejecutar el plan de la ronda 5. Las ocho tareas hechas y la pregunta 2 respondida. Commits:
`504f8ce` (material), `691b006` (pendiente), `98fc353` (WASAPI), `91ed662` (sonda + sordera del
exclusivo), `7a176ac` (runner de tests), `7ee6168` (productor y transporte), `645964c` (resultados).
Números íntegros en `docs/archive/poc-resultados.md`.

- **B1: deriva de 0,0070 ms/min** en diez minutos con el dispositivo mandando —0,117 ppm contra
  cristales típicos de 20-100—, `bounded`, cero eventos de búfer, cero reinicios y la misma CPU que
  el hilo de reloj propio. La salida propia funciona y es estable.
- **B2: cero clicks por los dos caminos**, cuatro tomas alternadas con la cadena verificada en cada
  log. La regla escrita antes de mirar decía que si empatan, independizarse **no compra el residuo en
  este eje**. Empatan.
- **B3, latencia de GO a sonido, medida por primera vez**: 42,99 ms de mediana por nuestra salida
  compartida contra 33,15 ms por el monitoring de OBS —10 ms más lenta, que son los 22 ms de búfer
  encolado— pero **6,09 ms de dispersión contra 18,50**. Tres veces más consistente, y eso no estaba
  previsto.
- **B4 se queda como modelo**, y verificado por qué: la captura por loopback de un flujo exclusivo
  **no graba ni una trama**, con su control en compartido en la misma tanda
  (`poc/tools/verify_exclusive_deafness.md`). Midiendo salió algo que pesa más: un endpoint en
  exclusivo rechaza a todos los demás (`AUDCLNT_E_DEVICE_IN_USE`), así que **salida propia exclusiva
  implica que OBS no puede sonar por ese dispositivo**.
- **Qué acepta cada endpoint de esta máquina** (`poc/tools/wasapi_endpoints.md`): compartido float32
  con 22,00 ms de búfer y `GetStreamLatency` **0,00**; exclusivo **solo int16** —float32, int32 e
  int24 rechazados— con 3,33 ms. Igual en Synaptics y en el HDMI.
- **Dos correcciones al plan, las dos encontradas ejecutando.** La pendiente por mínimos cuadrados
  crudos daba **−3,06 ms/min** sobre trazas de s111 que no derivan, del tamaño de un cristal de
  50 ppm: se ajusta sobre medianas por ventana. Y el test que debía protegerlo ponía el pico en el
  centro exacto, el único punto sin palanca. La otra: reanclar al reanudar **contaría la pausa dos
  veces**, porque el silencio entregado ya cuenta; van dos contadores, tramas entregadas para la marca
  y cursor del lector para el archivo.
- **Tres defectos del arnés**, escritos junto a los resultados: la ventana de suelo solapándose con el
  tono (dos veces, y deja una toma con señal marcada como muda), el camino de silencio que no
  escribía traza (una toma empezaba en el bloque 1854 con un hueco de 83, igual que un hilo muerto) y
  el analizador multiplicando bloques por 1024 cuando el dispositivo pide 480 y 1056.
- **El dispositivo nunca pide 1024 tramas**: 480 y 1056 en la misma toma. El hueco que el plan había
  anticipado era real, y marcar por número de bloque habría dado deriva falsa.
- **Suite de tests como herramienta de desarrollo** (petición del usuario en esta sesión):
  `poc/tools/run_tests.ps1` compila, genera material si falta y corre las seis suites de C++ más
  pytest en un comando, con salida distinta de cero si algo falla. 60 comprobaciones de C++ y 27
  tests de Python. Registrado en ACTA (entrada 16). Ya se ganó el sueldo: la suite del productor se
  quedó fuera del runner y el verde salió parcial.
- **Confirmado de oído por el usuario** que la salida propia suena en compartido y en exclusivo.
- **Queda en la máquina**: OBS **cerrado**; dll desplegado (18:0x) con `.s113.bak` y `.s113b.bak` al
  lado; trazas de B1/B2/B3 y cuatro wav de B2 en `%TEMP%`; **cero grabaciones nuevas en Videos**,
  porque todo se grabó por captura directa sin OBS.

### 2026-08-16 — Sesión 112: supervisión contra el slop, triaje del TODO y saneo de memorias

Petición: revisar si las dos sesiones de plan para el audio habían caído en una trampa conceptual;
después, triar todos los TODOs y revisar las memorias. Cero código de producto tocado. Commits:
`c4d3029` (recorte de la ronda 5), `bab2155` (triaje), `cf46e55` (archivado de History).

- **Veredicto sobre spec y plan de la ronda 5: no son slop** — origen por afirmación, huecos con
  número de línea, regla de decisión de B2 escrita antes de mirar. **La trampa era de secuencia, no
  de vía**: "cómo se lleva C1 al producto" (cierre de la ronda 4) llevaba dos rondas aplazándose
  mientras el PoC crecía hacia preguntas de una decisión aparcada, y el producto sigue enviando el
  camino roto del bucle.
- **Ronda 5 recortada a las tareas 1-8** (pregunta 2, B1-B4). La pregunta 3 (streaming, tareas
  9-13) es derisking de C1, ortogonal a la decisión estratégica —leer de disco es igual de difícil
  dentro o fuera de OBS— y pasa al plan de C1-al-producto. Orden decidido: medir B → brainstorming
  de salir de OBS, con el **búfer monótono como argumento principal** (independiente de la máquina)
  y B2 como dato de este i5-6500 —el residuo de clicks es inanición de CPU y no puede cargar solo
  la decisión— → plan de C1 al producto con streaming y baratas dentro.
- **TODO triado: de 15 entradas planas a 6 frentes activos y 6 aparcados.** Cerrados tres que no
  eran acciones: clicks de monitoring (investigación concluida; su resto accionable es B2), búfer
  monótono (la regla ya vive en el plan de la ronda 5 y en `run_take.ps1`; el argumento, en el
  orden de arriba) y la búsqueda por escritura del `Dropdown` (limitación aceptada en s81, cerrada
  por decisión). El TODO gigante del bucle —90 líneas que violaban la regla de s100— queda en 6
  líneas; su texto íntegro, con los otros tres, en
  `.archive/state-todo-archive-2026-08-16-s112.md`, extraído por script y verificado. El anillo del
  bus queda aparcado "tras C1" con el puntero corregido (`detach_from_bus` está en
  `real_obs_backend.cpp:455`, no 473-481).
- **Verificado vigente antes de triar**: `caps_.dispatch` sigue inline en el hilo de Qt mientras
  los comandos usan `engine_.post`; `detach_from_bus` sigue sin drenar; `SPECTRA_LOOP_DEBUG` sigue
  en `media_playback.h`.
- **Memorias revisadas (19): cuatro correcciones.** La grave: el índice `MEMORY.md` decía "puerto
  efímero" para el bridge cuando está fijo en 4470 desde s69. Además: cita podrida en
  `spectra-i-close-obs` (`poc-resultados.md:63` ya habla de FFmpeg; repuntada a `run_take.ps1`),
  consejo desfasado de lanzar con `&`, y el hook de `gap-hunt` sin la tercera pasada de s111.
  Verificado en verde: las dos listas de loopback de la receta coinciden literalmente con
  `bridge_routes.cpp:121-139`, y `obs-kill-guard.js` existe.
- **History 98-107 archivadas por concatenación** (575 líneas a `.archive/state-history-2026-08.md`,
  tres pruebas de reconstrucción en verde): 14 sesiones de History para 4 días desbordaban la
  política de archivado. Lección para adelante, de dos punteros podridos en un día: los números
  viven en `poc-resultados.md`/specs y History apunta; y símbolo antes que número de línea.
- **Sin hacer**: las tareas 1-8 del plan. La próxima sesión empieza por la tarea 1.

### 2026-08-16 — Sesión 111: ocho relojes conviven, y treinta huecos antes de escribir código

Petición: terminar lo que queda del PoC. Se cerró la pregunta 1 midiendo, y las 2 y 3 quedan con
spec y plan. Commits: `f02a07a` (pregunta 1), `6993b1b` + `be62441` (spec), `efeb1c6` + `1f8803a` +
`c2919c0` (plan).

- **Ocho hilos de reloj conviven en esta máquina de 4 hilos.** `SPECTRA_POC_INSTANCES=N` monta N
  fuentes privadas, una por canal desde el 40. Las ocho trazas `bounded`, medianas de 0,005 a 0,249
  ms, y **cero** `adding N milliseconds` y **cero** `Restarting source audio` en las cuatro tomas.
  "Un hilo por cue" sigue en pie. Detalle en `docs/archive/poc-resultados.md`.
- **Lo que sí escala con N es el retraso**: bloques que llegan más de un bloque tarde, del 1,1% con
  una instancia al 3,8% con ocho.
- **Los picos grandes no eran contención entre hilos**: caen en el **mismo número de bloque en todas
  las instancias** (2986/3080 con N=8), o sea que se para el proceso entero.
- **La cifra de A4 de la cuarta ronda no se reproduce y queda retirada.** Con el mismo reposo
  (22,1%, idéntico al de s109), una instancia cuesta **8 puntos**, no 0,9. Y la CPU **no escala por
  instancia**: cada instancia adicional son 0,6 puntos, dentro de la dispersión. El escalón de la
  primera no tiene explicación. **La hipótesis del temporizador se cayó leyendo**: libobs ya sube la
  resolución del proceso a 1 ms en su `DllMain` (`platform-windows.c:785`), así que nuestro
  `timeBeginPeriod(1)` es redundante — y el comentario que lo justificaba era falso, corregido.
- Leído de paso: **`os_sleepto_ns` gira en vacío** con `YieldProcessor` el último milisegundo de cada
  espera (`platform-windows.c:338`). Predice un coste proporcional a N que la medida no da, así que
  no explica el escalón.
- **Dos defectos del arnés, encontrados midiendo**: `run_take.ps1` enganchaba el log de la toma
  anterior —el marcador de la toma en reposo ya estaba en él— y reportaba recuentos ajenos como
  propios; y una sola ventana de CPU no era legible (26,6% para dos instancias contra 32,3% para
  una). Ahora son cinco ventanas y el log tiene que ser posterior al lanzamiento.
- **`run_take.ps1` es nuevo y persiste**: relanza OBS limpio por toma, con el entorno construido a
  mano, y espera al marcador del plugin en vez de dormir a ciegas.
- **Hueco estructural anotado, no medido**: el bus de la ronda 4 **no mezcla** —`round4_member_audio`
  reemite el miembro que dispare—, así que N cues propias mezclándose en un bus es una pregunta
  distinta y sigue sin medirse. Está declarado fuera de alcance en el spec.
- **Treinta huecos tapados en tres pasadas** sobre spec y plan, antes de escribir una línea de código
  de las preguntas 2 y 3. Los que habrían dado un resultado falso en vez de un fallo: el dispositivo
  **no pide 1024 tramas** y la marca se calculaba por número de bloque, lo que habría producido una
  separación creciente indistinguible de la deriva del cristal, que es la única cifra que B1
  produce; y `decode_to_ram` **decodifica silencio y lo declara correcto** si el formato de muestra
  no está en su `switch`, con lo que la matriz de formatos habría comparado silencio contra silencio
  y salido "exacta".
- **La tercera pasada salió casi entera de leer las fuentes de OBS**, no de releer el plan: el hilo
  de audio de OBS ya se registra en MMCSS como `"Audio"` (`media-io/audio-io.c:209`), así que un hilo
  nuestro en `"Pro Audio"` habría medido la clase de planificación y se la habría atribuido a la
  salida propia; y su monitoring pide un búfer de **1 segundo**, sin evento y en formato de mezcla
  (`audio-monitoring/win32/wasapi-output.c:197`), que es la referencia que le faltaba a B3.
- **La captura por loopback no puede oír el modo exclusivo** —toma la mezcla del motor compartido, y
  un flujo exclusivo se lo salta—, así que la sonda de B2 grabaría silencio y se leería como cero
  clicks. Dado por conocido y **no verificado**: verificarlo, con control en compartido, es la
  tarea 5 del plan.
- **Queda en la máquina**: OBS **cerrado**; dll del PoC desplegado (12:28:38) con `.2026-08-16-c.bak`
  al lado, **una edición de comentario por detrás del fuente** (sin efecto funcional; la próxima
  sesión recompila igual); 14 trazas de esta sesión en `%TEMP%`; **cero grabaciones nuevas**, porque
  la pregunta 1 se mide con la traza y el log.
- **Sin hacer**: las 14 tareas del plan. Decidido ejecutarlas **en línea**, no con subagentes.

### 2026-08-16 — Sesión 110: qué han hecho otros, y nadie ha hecho esto

Sesión de lectura y búsqueda. **Cero código tocado, cero mediciones nuevas.** Sale
`docs/prior-art-audio-obs.md`, con los orígenes de cada afirmación. Commit: `ee4586d`.

**Método que hay que repetir**: la búsqueda web devolvió listicles SEO y un producto inventado. Lo
que encontró el prior art real fue **buscar el símbolo en el código de GitHub**
(`gh api search/code -f q='obs_source_output_audio path:src'`) y leer las fuentes.

- **Nadie en el ecosistema de OBS decodifica su propio audio de archivo para reproducir cues.** De 89
  plugins de terceros que llaman `obs_source_output_audio` (848 resultados en total, el resto forks
  de libobs), los dos que hacen lo mismo que Spectra **envuelven `ffmpeg_source`**: `obs-soundboard`
  —de un contribuidor del core— lo pone en el **canal 63** con `obs_source_media_restart`, que es
  literalmente la primera ronda de nuestro PoC en el canal 62; y `media-playlist-source` lo crea
  privado y reemite su audio, **desde el tick de gráficos**.
- **El reloj del PoC no es invención nuestra**: `obs-gstreamer` estampa `bloque × frames/rate` desde
  un ancla cuando no usa los PTS del pipeline. Ancla más número de bloque, la pieza 3 del spec.
- **La deriva de reloj tiene dos implementaciones independientes en el ecosistema** (`atkAudio` y el
  filtro de norihiro, este último existe solo para eso). No hace falta en C1 —nuestro reloj y el de
  OBS salen los dos del reloj del SO, y A1 lo midió— y es requisito en C2 por el cristal del
  dispositivo. Es un coste de C2 que el PoC no tocó.
- **Esperar arreglo aguas arriba no es plan.** El issue del mp3 en bucle con medio segundo muerto
  está abierto **sin respuesta de mantenedores**; el `.aac` directamente no puede hacer bucle. Y en
  el PR que hizo la mezcla robusta frente a fuentes retrasadas (2021), **jp9000 lamenta el diseño de
  búfer dinámico y dice que una latencia fija habría sido preferible**: el búfer monótono de s108 es
  deuda reconocida por su autor.
- **A5 queda explicado, no solo medido**: el mp3 no tiene forma estándar de declarar retardo de
  codificador y relleno, el AAC necesita `iTunSMPB` o `edts`, y FFmpeg lo transporta como
  `AV_PKT_DATA_SKIP_SAMPLES`. Retardos típicos de 1024 a 2112 muestras. Desplazamiento 0 en las 20
  vueltas significa que FFmpeg ya aplica el recorte y lo aplica igual siempre. C1 tiene que declarar
  la política.
- **La vía B tiene nombre fuera de aquí**: dos decodificadores alternándose en la costura es técnica
  documentada en literatura de patentes.
- **"OBS Cue Stack" no existe.** Salió en un listicle SEO y no está ni en el directorio de plugins de
  OBS ni en GitHub. Lo anoto porque parecía competencia directa. Lo que sí hay es una petición
  abierta en `ideas.obsproject.com` (octubre 2025) pidiendo una lista de cues tipo QLab, sin nada que
  la sirva.
- **El banco del PoC entra en git** (`5e43b93`), por petición del usuario: "la documentación ha de
  ser transparente". 116 archivos, 1,6 MB. `poc/.gitignore` ya excluía `build_x64/` y `.deps/` —tres
  árboles de OBS y los obs-deps— pero su lista blanca **no incluía `tests/` ni `tools/`**, que es
  justo el banco: añadidos. El material generado queda fuera porque `tools/make_material.py` lo
  reproduce. El repo no tiene remoto, así que "no publicado" no era una restricción real.
- **Sin hacer, y es lo que abre la próxima sesión**: las tres rondas nuevas del PoC y la pregunta de
  salir de OBS, las dos en TODO.

### 2026-08-16 — Sesión 109: el audio del PoC nunca salió de la fuente, y OBS se actualizó por debajo

Abierta para seguir el plan desde la tarea 10. Lo primero que había que arreglar según s108 —el
dispositivo de audio— resultó no ser el problema.

- **Steam actualizó OBS de 32.1.1 a 32.2.1 a la 1:00 de esta madrugada**, cinco minutos después de
  que arrancara la sesión de s108. La 32.2.1 trae FFmpeg 8 y los dos plugins importaban FFmpeg 7.1:
  `LoadLibrary failed ... (126)` en **los dos**, `spectra-poc` y `spectra-obs`. El plugin del
  producto llevaba toda la mañana sin cargar y nadie lo sabía. Resuelto con obs-deps **2026-07-15**,
  cuyas DLL coinciden una a una con las instaladas, recompilando y redesplegando los dos.
- **A0 reverificado contra 32.2.1: 7 de 7 en verde.** Ninguna de las siete afirmaciones que sostienen
  la vía C se movió. En `poc/tools/a0_verify.md`, con los números de línea de 32.2.1.
- **La causa de las tomas mudas era nuestra, y de s108**: `OBSBasic::ClearSceneData()` pone a
  `nullptr` los 64 canales de salida al cargar la colección de escenas, **después** de
  `obs_module_post_load`, que es donde la ronda 4 armaba los suyos. La fuente seguía viva y el hilo
  de reloj seguía entregando —por eso la derivación crecía— pero fuera de todo canal, y la mezcla
  solo acumula desde fuentes de canal (`obs-audio.c:681`). Igual en 32.1.1, así que **las tres tomas
  mudas de anoche tienen esta única causa**. Arreglado armando en `OBS_FRONTEND_EVENT_FINISHED_LOADING`.
- **El camino hasta ahí pasó por dos explicaciones mías que la medida tumbó**, y las dos se retiran:
  que el dispositivo por defecto explicaba las tomas mudas, y que el canvas principal siendo
  `AUX_VIEW` dejaba inactivas las fuentes de canal. Lo que decidió fue disparar la fuente pública de
  la ronda de julio (canal 57): grabó a pico 8146, o sea los canales funcionan. La diferencia no era
  pública contra privada sino **cuándo** se arma el canal.
- **Corrección a s108**: el log **no** daba el dispositivo de monitoring en blanco. Es una entrada de
  tres líneas (`name:` / `id:` debajo) y un grep de una línea se come las dos siguientes. Decía
  `Por defecto` / `default`.
- **La cuarta ronda queda medida entera**, en `docs/archive/poc-resultados.md`: A1, A2, A3a, A3b, A4 y A5.
  Lo que decide: **A2 da 1 transitorio en 44,69 s y está en t=0**, con 22 costuras limpias, contra los
  3 por vuelta que s107 midió en el camino actual. A3b da 21 intervalos de 2000,0 ms sin deriva,
  contra los 1963 ms del camino actual. Replicado en un segundo dispositivo.
- **Y A2 no se podía medir con el material de s108**: sus marcas de posición hacen que la costura
  cambie de 400 a 600 Hz, y el detector mide curvatura. Con material marcado da 23 transitorios, uno
  por costura, el mismo mecanismo que sin marcas da cero. Material sin marcas generado para esto.
- **El usuario lo confirmó de oído** escuchando el bucle por la tele: sin artefactos salvo al iniciar.
- **El plugin del producto funciona en 32.2.1**, medido y no supuesto: cue de audio disparada por el
  bridge y grabada en la mezcla a pico 32749.
- **Hallazgo de lectura sin medir**, anotado en `a0_verify.md`: en OBS 32, una fuente *Audio Output
  Capture* que comparte dispositivo con el monitoring pone a cero los búferes de mezcla de las
  fuentes en `MONITOR_AND_OUTPUT` (`obs-audio.c:510-553`). Trampa directa para cualquier toma de la
  mezcla con loopback montado.
- **El entorno se filtra entre invocaciones del arnés**: variables `SPECTRA_POC_*` de un lanzamiento
  aparecían en el siguiente, y una toma salió en S2 sin que nadie pidiera S2. Desde entonces OBS se
  lanza con `ProcessStartInfo` y el entorno construido a mano.
- **Configuración del usuario tocada**: `MonitoringDeviceId` en `basic.ini` pasó de `default` a un
  dispositivo explícito, y **queda en Synaptics** al cerrar. Backups `.2026-08-16.bak`, `-b.bak` y
  `-c.bak` en el mismo directorio. El motivo de fijarlo: el dispositivo por defecto cambió solo dos
  veces en nueve horas, y una toma no puede decir a qué endpoint escuchó.
- **Queda en la máquina**: OBS **cerrado**; dll de los dos plugins redesplegados con sus `.bak` al
  lado; obs-deps 2026-07-15 y fuentes de 32.2.1 en `poc/.deps`; **6 grabaciones** nuevas en
  `C:\Users\mykl\Videos`; los seis `01-tour.spectra.autosave.aside-*` movidos a
  `.archive/autosave-asides/`.
- **Sondas del PoC tocadas**, todas en `poc/tools/` (ignorado): `record_poc.py` fija el dispositivo
  de loopback explícitamente y lo reescribe cada corrida (`SPECTRA_LOOPBACK_DEVICE` elige
  `synaptics` o `philips`), y se añadieron `material-48000-plain.wav` y su versión a -12 dBFS, sin
  marcas, que son las que permiten medir A2.

### 2026-08-16 — Sesión 108: decidir la vía leyendo, y un PoC que llega hasta donde el audio calla

Brainstorming pedido al cerrar s107. Commits: `e1b9be3` (spec), `e06dd2b` + `9272366` (plan).

- **Dos de los cuatro caminos de s107 se resolvieron leyendo, sin compilar nada.** El árbol de OBS
  estaba entero en `poc/.deps` y nadie lo había abierto para esto. El detalle está en el TODO del
  bucle; lo que importa del método es que la recomendación de s107 —empezar por el camino 1, que
  exigía tocar C++, recompilar y desplegar— se contestó con `grep`.
- **Y el camino 1 habría empeorado las cosas**, que es lo contrario de lo que se esperaba: quitar la
  pausa no quita la discontinuidad, la cambia de sitio.
- **Sale un hallazgo que no era de ningún supuesto y que afecta a mediciones pasadas y futuras**: el
  búfer de audio global de OBS nunca se reinicia. Está en su propio TODO.
- **La app de jamming no oía clicks porque su audio no pasaba por OBS**: reproducía con
  `new Audio(e.src).play()` (`jamming-display.html:1536`, `:1547`) dentro de una browser source. Vale
  como evidencia de que la cadena de audio de OBS es la que ensucia; **no** vale como evidencia sobre
  este defecto, porque `grep` de `loop` en ese archivo **no devuelve nada**: aquella app no hacía
  bucles de región.
- **Las dos pasadas de huecos al spec (15) y la del plan (9) encontraron cosas que no eran de estilo.**
  Tres criterios no podían decidir nada como estaban escritos: A3 pedía precisión de muestra medida a
  través de mezclador, monitoring, dispositivo y AAC; A2 pedía cero transitorios sobre un suelo que el
  propio documento reconocía; y nada comprobaba que las muestras entregadas fuesen correctas y no solo
  puntuales. De ahí sale la derivación —volcar a wav lo que se entrega, antes de que OBS lo toque—,
  que es la pieza que luego permitió afirmar A3a. Y una afirmación mía era **falsa** ("si el miembro
  deja de ser un `ffmpeg_source`, el reloj del bus desaparece"): no desaparece, pasa a ser el nuestro,
  y S2 lo confirmó en vivo.
- **A0 verde, 7/7**, contra fuentes 32.1.1 clonadas con submódulos (`shared/media-playback` es uno; sin
  `--recurse-submodules` habría venido vacío). **Los cuatro archivos difieren entre 31.1.1 y 32.1.1**,
  así que el `diff` que el plan proponía como primer paso da rojo en los cuatro y no dice nada: lo que
  decidió fue verificar afirmación por afirmación.
- **A1 pasa en las dos configuraciones.** S1 (canal directo): 30414 bloques / 648,8 s, acotado, retraso
  mediano **0,076 ms**, ventanas 0,073 → 0,076, **un** evento de búfer (384 ms) y **cero**
  `Restarting source audio`. S2 (miembro de bus): 30454 bloques / 649,7 s, acotado, mediana **0,132
  ms**, ventanas 1,673 → 1,233, un evento (213 ms, atribuido al bus) y cero reinicios. El salto por el
  bus cuesta 56 microsegundos de mediana y no introduce deriva. Contraste con el camino actual: un
  reinicio **por vuelta** y el búfer al tope de 960 ms.
- **La toma de S1 vale a pesar de estar sucia**: los minutos 2-3 los contaminé corriendo análisis en
  esta misma máquina de 4 hilos, y el criterio se cumple igual.
- **A3a exacto en S1 y en S2**: 20 vueltas con desplazamiento **0** y **cero** muestras distintas
  frente a la concatenación esperada. El defecto que motivó todo esto —pedir 1000→3000 y tocar
  1170→3048— no existe por este camino.
- **A2 quedó bloqueado por un problema que no es del PoC, y lo decidió el control.** Tres tomas mudas
  seguidas (mezcla en S2, loopback con monitor, loopback con control). Al añadir un `ffmpeg_source`
  estándar reproduciendo el mismo archivo en la misma corrida, **también salió mudo**: no es nuestra
  fuente. El log da `Audio monitoring device:` en blanco y el dispositivo por defecto de Windows es
  `Philips FTV (Sonido Intel para pantallas)`, la tele por HDMI. Dos endpoints de render activos
  (`state=1`): Synaptics HD Audio e Intel para pantallas.
- **Sin explicar, y hay que remedirlo**: la grabación de la **mezcla** en S2 también salió muda, y ahí
  el bus sí estaba en la mezcla y no en monitor. El dispositivo por defecto explica las dos tomas de
  loopback, no esa.
- **Tres defectos del PoC, corregidos en vivo, los tres reales**: la fuente tiene que ser **privada**
  (la pública dispara `Not all sources were cleared when clearing scene data` y OBS se cierra solo
  para evitar corrupción — lo vio el usuario en pantalla antes de que yo lo encontrara en el log); el
  hilo de reloj **no puede arrancar dentro de `create()`**, cuando libobs aún no ha terminado de
  construir la fuente (muertes no deterministas a 6, 15 y 40 s del mismo binario); y la derivación
  escalaba por 32767 mientras el decodificador divide por 32768, lo que desviaba el **98%** de las
  muestras un LSB, simétrico, y hacía parecer inexacto un bucle exacto.
- **El arnés de tests de C++ era vacío y lo estuve reportando en verde.** `RelWithDebInfo` define
  `NDEBUG`, así que `assert` se compila fuera: trece "ok" que no comprobaban nada, incluido un
  decodificador que devolvía cero muestras. Lo destapó un `printf` que imprimía el valor que la línea
  anterior acababa de declarar no vacío. Sustituido por `CHECK` en `poc/tests/check.h`. **Las suites
  del producto no se ven afectadas**: usan Catch2, que no depende de `assert`.
- **El comparador de derivación devolvía alias con toda confianza.** El material es periódico —la
  marca de cabecera son 80 muestras a 600 Hz— y una sonda de tono puro correlaciona igual en cualquier
  desplazamiento múltiplo del periodo: un desplazamiento real de 48 se leía como 32. Y por debajo
  había un error mío mayor: medía alineación en el índice de **salida** cuando A3 pregunta por la
  posición en el **archivo**. Son cosas distintas — una vuelta puede entrar en el momento correcto de
  la salida reproduciendo la parte equivocada del archivo, que es literalmente el defecto de s107.
- **El material no puede usar el mismo trío de tonos a las dos tasas**: 600 Hz son 73,5 muestras por
  ciclo a 44100, así que toda costura clickearía por construcción y se mediría el tono en vez del
  plugin. 480/600/400 a 48000 y 490/630/420 a 44100.
- **Banco construido, todo en `poc/` (ignorado)**: 19 tests de Python (material, concatenación
  esperada, comparador de derivación, localizador de marcas, analizador de traza) y 13 de C++ con 34
  comprobaciones (lector de bucle, decodificador y remuestreador). Cero archivos del producto tocados.
- **Queda en la máquina**: OBS corriendo con la ronda 4 en S1 más control y monitor; PoC instalado en
  `%ProgramData%\obs-studio\plugins\spectra-poc` (dll + `data`); **3 grabaciones** nuevas en
  `C:\Users\mykl\Videos` (00-45-14, 00-50-47, 00-55-23); fuentes de OBS 32.1.1 clonadas en
  `poc/.deps/obs-studio-32.1.1`.
- **Sin hacer**: A2, A3b, A4 y A5, y el registro de la cuarta ronda en `docs/archive/poc-resultados.md`.
  **PRÓXIMA SESIÓN**: arreglar la salida de audio (dispositivo por defecto) antes de nada, remedir la
  toma de mezcla de S2, y seguir el plan desde la tarea 10.
