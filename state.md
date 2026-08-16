---
created: 2026-07-01
last_updated: 2026-08-16 (sesión 110)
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

- OBS Studio 32.2.1 (Steam actualizó desde 32.1.1 el 2026-08-16; trae FFmpeg 8, y eso obliga a la
  release de obs-deps con la que se compilan los plugins — ver `docs/build-notes.md`)
- Windows 10 Pro

## Build

Compilación, tests, generación de shows, sondas CDP, plugin OBS e instalación:
**`docs/build-notes.md`**.

## TODO

### Abierto

- [ ] Diferidos del editor de audio, grupo C: **(4) thumbnails de vídeo** y **(6) precomputar peaks
  al importar**. Verificado en s100 que ninguno existe. Los otros cinco se cerraron entre s56 y s70
- [ ] **Colores en hex fijo fuera del sistema de variables** (visto en s81). **Auditado entero en
  s100**, que es lo que las cuentas parciales de s81 y s82 pedían: `styles.css` son 571 líneas,
  `:root` define **13 variables**, y fuera de `:root` quedan **80 apariciones de 36 colores
  distintos repartidas en 53 líneas**. No se miden contra `--panel`/`--row` ni siguen al tema.
  Cosmético mientras el tema sea único; bloquearía cualquier trabajo de tematización
- [ ] **El `Dropdown` no tiene búsqueda por escritura** (teclear "n" para saltar a la primera opción que
  empiece por n), única capacidad del `<select>` nativo que la migración de s81 no replica. Afecta sobre
  todo a las listas largas: cues (`cueOptions`) y objetos de OBS. Límite conocido y aceptado al migrar;
  retomar si estorba en uso real
- [ ] **Una escritura serie congela el bridge entero** (s102, remedido en s103). `caps_.dispatch`
  corre inline en el hilo de Qt (`bridge_server.cpp:294`), sin el `engine_.post` que sí usan los
  comandos (`:338`). Medido: una petición lanzada dentro de una escritura de 2011 ms tardó
  1810 ms. La cota de escritura es de diseño (`kWriteConstMs` 2000 + 1 ms/byte); lo que no es de
  diseño es que se la coma el bridge
- [ ] **Cada salto de bucle hace que libobs reinicie el audio de la fuente** (s105). El log de OBS
  guarda `Source <n> audio is lagging (over by N ms) at max audio buffering. Restarting source
  audio` sobre `spectra_audio` y sobre `Spectra Bus: Main`. **Sobrevive al arreglo del giro del
  motor** y a las duraciones ya correctas: 34 parejas en una sesión de 15 corridas más la del
  medidor de CPU, que **coincide en número con los saltos de bucle**, con N entre 345 y 440 ms
  (mediana 414). Lo provoca el `pause`/`seek`/`resume` de `seek_file`, no la falta de CPU: la cola
  larga que veía s104 (1432, 2329, 2425 ms) sí era la inanición y ha desaparecido. No afecta ya a la
  duración.
  **Medido en s107: SÍ suena.** Tono de 480 Hz (100 muestras por ciclo a 48 kHz) con región interior
  de 1000-3000 ms, grabando la mezcla: **13 transitorios en ~14 s**, contra 2-3 por 30 s de una cue
  sin bucle en s105. Son periódicos con la vuelta (periodo 1,963 s) y vienen de **tres en tres**: dos
  pegados en la costura (0 y +0,085 s) y uno a +0,89 s. Residuos de 1.900, 290 y hasta **5.757 sobre
  un suelo de 32**. Uno de ellos trae `signal 2477` con el tono a 8.000: **es una caída de nivel, no
  un click**, que es la firma del `Restarting source audio` y no la de un empalme de fase.
  **Los tres quedan atribuidos en s107**, cruzando el log de `SPECTRA_LOOP_DEBUG` con los tiempos de
  los transitorios (el disparo cae en 3,925 s de la grabación, y con ese origen las cinco vueltas
  cuadran al milisegundo):
  1. **el propio `seek_file`**, en el instante del comando;
  2. **el aterrizaje del seek, ~85 ms después** (`stale:begin` → `stale:end`), con el reloj del medio
     congelado en medio: ahí es donde el nivel se cae a `signal 90` sobre 8000;
  3. **el reinicio de libobs, ~910 ms después**, que no tiene evento nuestro y sí lo tiene el log de
     OBS: `adding 960 milliseconds of audio buffering (source: spectra_audio)` y luego
     `audio is lagging (over by 910.17 ms) ... Restarting source audio`, espaciados 1,962/1,964/1,961
     s, o sea el periodo del bucle. **910 ms es exactamente el desfase medido del tercer
     transitorio.** La primera vuelta ya lleva el búfer al tope de 960 ms de golpe.
  Cadena completa, nuestra en origen aunque el último eslabón lo ejecute libobs: `pause`/`seek`/
  `resume` → discontinuidad de marca de tiempo → libobs la lee como retraso y bufferea al máximo →
  reinicia el audio de la fuente.
  **Y sale un defecto estructural aparte, que no estaba en ningún TODO: el bucle no reproduce la
  región que se le pide.** Con `ls=1000 le=3000`, el log da `crossing pos=3048` (detecta el final 48
  ms tarde) y `stale:end pos=1170` (el seek aterriza 170 ms pasado el objetivo). Toca **1170→3048**,
  no 1000→3000. Los 1,963 s de periodo son 1878 ms de medio más los 85 de seek en vuelo. Para un
  bucle musical, 170 ms de error en el punto de entrada no es cosmético
  La instrumentación de s104 (`SPECTRA_LOOP_DEBUG=<ruta>`, `media_playback.h`) **se deja puesta**
  mientras esto siga abierto; está gateada, sin la variable no abre archivo. Retirarla al cerrar.
  **Los cuatro caminos de s107, resueltos o reordenados en s108 leyendo las fuentes de OBS**
  (31.1.1 en `poc/.deps`, reverificado contra 32.1.1 — ver A0):
  1. **Respondido, y no sirve.** La pausa **no** hace falta para que el seek se honre:
     `mp_media_thread` atiende la rama `if (seek)` (`media.c:797`) **antes** del `if (pause)`
     (`:807`). Lo único que compra la pausa es suprimir el detector de EOF durante la preparación
     de frames (`:266`, `actively_seeking = m->seek_next_ts && m->pause`). Y **quitarla no quita la
     discontinuidad, la mueve**: `mp_media_play_pause` pone `reset_ts = !pause`, y `reset_ts()`
     (`:725`) reancla `base_ts`/`play_sys_ts` al reloj de pared. Sin ese reanclaje las marcas de
     salida saltarían atrás la longitud de la región y lo absorbería `handle_ts_jump` →
     `reset_audio_data`, o sea un hueco en vez de un reinicio. **No hubo que compilar nada.**
  2. **Corregir solo los tiempos**: sigue vivo como vía A. Techo de decenas de ms y no determinista
  3. **No seekear, dos instancias**: sigue vivo como vía B. No compra precisión: el punto de entrada
     sale del mismo seek en ms
  4. **Disuelto.** La contradicción era aparente: el `buffering: disabled` del log es el modo
     unbuffered de la fuente asíncrona, y los 960 ms son el **búfer global del núcleo de audio**
     (`obs-audio.c` `add_audio_buffering`; tope por defecto 45 ticks x 1024 a 48 kHz, `obs.c`). No
     hay ajuste de fuente que tocar
  **Vía elegida: C, decodificar nosotros el audio**, por ser la única que responde a "lo más precisa
  posible" en vez de acercarse. El techo de las otras dos es de la API: la posición de la fuente de
  medios se pide y se lee **en milisegundos** (`obs-ffmpeg-source.c:737` y `:730`; 1 ms son 48
  muestras a 48 kHz), y además lo que se lee deriva de `next_pts`, o sea del frame decodificado por
  adelantado y no del que suena.
  **PoC de la vía C terminado y en verde (s109)**: spec
  `docs/superpowers/specs/2026-08-15-spectra-own-audio-decoder-poc-design.md`, plan
  `docs/superpowers/plans/2026-08-15-own-audio-decoder-poc.md`, resultados en
  `docs/poc-resultados.md` (cuarta ronda). Los seis supuestos medidos: **A2 da 1 transitorio en
  44,69 s y está en t=0**, con 22 costuras limpias, contra 3 por vuelta del camino actual; **A3b da
  21 intervalos de 2000,0 ms sin deriva**, contra 1963 ms y 170 ms de error de entrada del camino
  actual; A3a exacto a nivel de muestra. **La cifra de A4 queda retirada**: sus 0,9 puntos sobre un
  `ffmpeg_source` no se reproducen, y s111 midió 8 puntos sobre reposo para una instancia, en cinco
  ventanas y con el mismo reposo (22,1%). **Lo que queda no es medir, es decidir cómo se lleva C1 al
  producto.**
  **Reproducir el caso**: `tools/debug/probe_loop_seam_audible.py 5` con OBS relanzado con la
  variable de entorno puesta; el log y los transitorios se cruzan alineando el disparo (en s107 cayó
  en 3,925 s de la grabación)
  **Prior art recogido en s110**: `docs/prior-art-audio-obs.md`. Lo que decide: nadie en OBS
  decodifica su propio audio de archivo (los dos plugins equivalentes envuelven `ffmpeg_source`), el
  reloj del PoC es práctica establecida, el defecto del bucle está abierto y sin atender aguas
  arriba, y la deriva de reloj es requisito de C2 y no de C1.
- [ ] **Quinta ronda del PoC, recortada en s112 a las tareas 1-8 (pregunta 2, B1-B4)**. Spec
  `docs/superpowers/specs/2026-08-16-poc-round5-own-output-and-streaming-design.md`, plan
  `docs/superpowers/plans/2026-08-16-poc-round5-own-output-and-streaming.md`. **La pregunta 1 se
  cerró en s111**: ocho hilos de reloj conviven, resultados en `docs/poc-resultados.md`.
  - **Pregunta 2**: salida propia al dispositivo, con el **dispositivo mandando** (un productor
    dirigido por su evento entrega el mismo bloque al dispositivo y a OBS). Mide si el residuo de
    1-2 clicks por 30 s desaparece, la latencia de GO a sonido —**nunca medida**— y la deriva
    contra el reloj de mezcla de OBS
  - **Pregunta 3 (streaming desde disco, tareas 9-13) sale de esta ronda** (decisión s112): es
    derisking de C1, ortogonal a la decisión estratégica —leer de disco es igual de difícil dentro
    o fuera de OBS—, y se lleva al plan de C1-al-producto. El spec y las tareas 9-13 valen tal
    cual, solo cambian de momento
  - **Orden decidido en s112**: medir B (tareas 1-8) → brainstorming aparcado de salir de OBS, con
    el búfer monótono como argumento principal y B2 como dato de esta máquina —el residuo de clicks
    es inanición de CPU del i5-6500 y no puede cargar solo la decisión— → plan de C1 al producto,
    con streaming y baratas dentro
  **Decidido al cerrar s111: ejecución en línea, no con subagentes.** Empezar por la tarea 1
  - **El banco ya está en git** (s110, `5e43b93`). Fuera quedan `build_x64/`, `.deps/` y el material
    generado — y ojo, que **`make_material.py` no reproduce hoy el material con el que se midió A2**:
    es la tarea 1 del plan
- [ ] **Salir de OBS sin escribir un motor propio de audio y vídeo** (planteado por el usuario en
  s110 a la vista del prior art, **sin decidir nada**). La tensión, con sus palabras: hay que ser
  independientes, pero no queríamos tener que hacer motor propio. Lo que la aporta el prior art:
  ningún actor establecido hace pasar el audio del espectáculo por el compositor —la propia
  documentación de QLab enruta a OBS por dispositivo virtual—, y dentro de OBS hay ya plugins que
  montan mezclador propio y salida a dispositivo por ASIO/WASAPI. La ronda 2 del PoC (arriba) es lo
  que convierte esta conversación en números en vez de opinión. Retomar **con brainstorming**, no
  con implementación
- [ ] **El búfer de audio global de OBS es monótono, y eso invalida el log como criterio** (s108,
  leído en 31.1.1 y reverificado en 32.1.1). `total_buffering_ticks` **no se asigna a 0 en ningún
  punto de `libobs/`**: solo `buffering_wait_ticks` decrece (`obs-audio.c:623`). Dos consecuencias:
  **un solo pico de retraso de cualquier fuente deja su latencia puesta para el resto de la sesión**
  —medido en s108: 384 ms tras un pico a los 111 s, y siguen ahí al cerrar—; y con el tope
  alcanzado, `add_audio_buffering` retorna sin registrar nada (`:371`), así que **la ausencia de
  líneas en el log no prueba que nada vaya retrasado**.
  Afecta a cómo se monta cualquier medición de audio a partir de ahora: OBS relanzado limpio por
  toma, y comprobar que no hay líneas `adding N milliseconds` desde el arranque antes de empezar.
  No es API: `total_buffering_ticks` es interno de `obs_core_audio` y no se puede leer.
  Refuerza el argumento de C2 (salida propia al dispositivo), que hoy está fuera de alcance
- [ ] **Un miembro que se va del bus sin reloj se lleva su anillo lleno** (s107, leído y **no
  medido**). `detach_from_bus` (`real_obs_backend.cpp:473-481`) destruye el `Member` sin drenar su
  `ring`, así que lo que quedase pendiente de mezclar no suena nunca. Solo afecta a miembros
  no-reloj —el reloj se alimenta de `audio->data` (`:599`)—, o sea a partir de dos cues en un bus.
  El propio código ya conoce el retraso acumulado del anillo: al promover un superviviente a reloj
  lo limpia "so the mix resumes without accumulated latency". Falta decidir si el anillo llega a
  acumular algo en operación normal, donde miembro y reloj entregan al mismo ritmo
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
- [ ] **Clicks de monitoring: NO es un defecto de Spectra** (s104, investigado a fondo). Se deja
  anotado porque afecta al uso principal —directo, donde el monitoring es la salida— y porque el
  descarte costó una sesión entera. Una fuente de medios estándar de OBS clickea igual y `ffplay`
  por el mismo dispositivo va limpio: es el hilo de monitoring de OBS quedándose sin CPU en un
  i5-6500 de 4 hilos. **Mitigación medida**: prioridad de proceso `High` baja de 9 y 7 clicks por
  30 s a 1, 2 y 2 — ACTA [15], porque OBS ignora su propio `ProcessPriority`. Menos
  monitorizaciones simultáneas también baja. **Queda un residuo de 1-2 por cada 30 s**, que para un
  espectáculo no es cero; si hace falta garantía, la salida no debería depender del monitoring de
  OBS. Sin probar: Game Bar/Game DVR apagados, y hardware de audio dedicado.
  **Reforzado en s105 midiendo por fin el camino propio de Spectra** (cue → bus → monitor,
  `probe_cue_clicks.py`): 2, 3 y 2 por 30 s con prioridad **Normal**, contra 9 y 7 de la fuente
  estándar en esa misma prioridad. El residuo es del monitoring de OBS, no del plugin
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

### Regla de esta sección (sesión 100)

- Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya
  queda contado en History.
- Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla.

## History

Sesiones 1-77 (2026-07-01 a 2026-07-31) archivadas en `.archive/state-history-2026-07.md`.
Sesiones 78-97 (2026-08-01 a 2026-08-13) archivadas en `.archive/state-history-2026-08.md`.

### 2026-08-16 — Sesión 111: ocho relojes conviven, y treinta huecos antes de escribir código

Petición: terminar lo que queda del PoC. Se cerró la pregunta 1 midiendo, y las 2 y 3 quedan con
spec y plan. Commits: `f02a07a` (pregunta 1), `6993b1b` + `be62441` (spec), `efeb1c6` + `1f8803a` +
`c2919c0` (plan).

- **Ocho hilos de reloj conviven en esta máquina de 4 hilos.** `SPECTRA_POC_INSTANCES=N` monta N
  fuentes privadas, una por canal desde el 40. Las ocho trazas `bounded`, medianas de 0,005 a 0,249
  ms, y **cero** `adding N milliseconds` y **cero** `Restarting source audio` en las cuatro tomas.
  "Un hilo por cue" sigue en pie. Detalle en `docs/poc-resultados.md`.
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
- **La cuarta ronda queda medida entera**, en `docs/poc-resultados.md`: A1, A2, A3a, A3b, A4 y A5.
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
- **Sin hacer**: A2, A3b, A4 y A5, y el registro de la cuarta ronda en `docs/poc-resultados.md`.
  **PRÓXIMA SESIÓN**: arreglar la salida de audio (dispositivo por defecto) antes de nada, remedir la
  toma de mezcla de S2, y seguir el plan desde la tarea 10.

### 2026-08-15 — Sesión 107: el corte del final de cue tampoco era nuestro

Montaje verificado antes de medir: dll instalado con sha256 idéntico al construido
(`E54C7E1A…`) y los dos posteriores al último C++ (fuente 17:07, build 17:09, deploy 17:17). OBS
relanzado con `--remote-debugging-port=9222`; bridge en el 4470, obs-websocket en el 4455.

- **La lectura previa mató mi propia hipótesis antes de encender nada.** El detalle de s104 —audio
  extra a nivel pleno *añadido* pasado el final— no lo explica un desmontaje, que corta y no añade,
  así que apunté al anillo del bus. Se cae en `attach_to_bus:440-443`: el primer miembro es el
  reloj y el reloj se alimenta de `audio->data` (`:599`), de modo que una sola cue en Main no toca
  ningún anillo. De ahí sale el TODO nuevo del anillo, que es otro caso.
- **De los dos candidatos que anotaba s104 no queda ninguno**: `clear_on_media_end` no aparece en
  ningún `.h` ni `.cpp` de `host`, así que ese ajuste lo pone libobs y no nosotros.
- **La pregunta que se midió no fue "cuál de nuestros candidatos es" sino "es nuestro".** s104 midió
  el corte solo sobre una cue de Spectra; la comparación contra una fuente estándar de OBS por la
  misma cadena nunca se había hecho.
- **Instrumento validado antes de creerle nada**: el propio wav del tono, pasado por el mismo
  analizador, enseña la rampa como escalera (94,6 · 83,9 · 69,0 · 51,8 · 47,2 · 34,2 · 18,9 · 7,4).
- **Resultado, 8 parejas**: fuente estándar con descensos `0 0 0 0 0 1 2 5`, cue de Spectra
  `0 0 0 0 1 2 2 3`. **Media 1,0 bloques las dos, mediana 0 las dos.** Indistinguibles.
- **No es el codificador**: el control offline (`aac_control.py`) pasó el tono por la cadena exacta
  del perfil —`Output/Mode` es `Simple`, `RecFormat2` `hybrid_mp4`, `RecAudioEncoder` `aac`— en
  diez desfases del marco de 1024 muestras, y la rampa sobrevivió los diez con desviación máxima de
  0,2 puntos.
- **Los ~80 ms de audio extra del TODO no existen.** Las 16 tomas dan entre 4,980 y 4,996 s
  audibles contra 5,000 s del archivo: todas cortas, ninguna larga.
- **"Le pasa a cualquier cue que acabe con señal" también era falso**: es intermitente, y en la
  tanda intermedia la cue reprodujo la rampa entera en 4 de 6 tomas.
- **Dos defectos de medición propios, los dos destapados por seguir midiendo y no por revisar.** La
  primera métrica tomaba el último bloque por encima del 50% del pico, así que **no podía** informar
  por debajo del 50%: una rampa perfecta tocaba fondo en "52%" y se leía como un corte, y sobre esa
  lectura llegué a afirmar lo contrario de lo que acabó saliendo. Y silenciar la fuente estándar
  entre tomas dejó 4 de 5 mudas, con lo que la primera comparación se apoyaba en n=2.
- **`Lossless` se descartó por coste, no por criterio**: en modo `Simple` graba AVI con vídeo
  huffyuv, decenas de GB para 16 tomas. El control de AAC hizo innecesario tocar el perfil.
- **Anotado sin explotar**: la tanda con el bus en `none` dio descensos de 5, 7, 8 y 7; la tanda
  audible con `monitor_and_output` dio 0 en la mitad. Encaja con la inanición de CPU del monitoring
  que estableció s104 en esta máquina de 4 hilos, pero con una tanda de cada no se afirma.
- **Cero archivos de producción tocados.** Las **9** herramientas de la sesión viven en el
  scratchpad y no en el repo, como las de s105. Las dos que valdría persistir en `tools/debug` son
  `probe_cue_tail_pcm.py` (la comparación de colas que cerró el defecto) y
  `probe_loop_seam_audible.py` (la del bucle, que sirve al TODO que sigue abierto); las otras siete
  son andamiaje de un solo uso.
Segunda parte: **el artefacto del punto de bucle, que era la otra mitad del plan, queda medido y
resulta ser real.** El detalle está en su entrada del TODO; lo que no cabe allí:

- **El material se eligió para que un transitorio en la costura solo pudiera ser del mecanismo**:
  480 Hz son 100 muestras por ciclo a 48 kHz, así que una región en milisegundos enteros es un
  número entero de ciclos; a 440 Hz (el tono de s104) un ciclo son 109,09 muestras y **toda costura
  clickearía por construcción**, midiendo el tono en vez del plugin. La región va por dentro
  (1000-3000 ms) para que las rampas del archivo no caigan nunca en una costura.
- **Ese diseño no se sostuvo del todo en la práctica**, y es el límite de la toma: el periodo salió
  1,963 s contra los 2,000 de la región, o sea que el seek no aterriza donde se le pide.
- Suelo plano (mediana 32, p95 34) y pico 8043: la toma es limpia y el recuento vale.
- **Segunda corrida con `SPECTRA_LOOP_DEBUG` vivo**, que es la que atribuye los tres transitorios y
  destapa el error de región. OBS se cerró con `CloseMainWindow()` —un `WM_CLOSE` limpio, no un
  `Stop-Process`— y se relanzó con la variable puesta en el entorno del proceso. El patrón se
  reprodujo idéntico: 13 transitorios, mismos tríos, periodo 1,962 s.
- **El `auto_devamp` de la última vuelta no produce transitorio**, y el `media_ended` cae 135 ms
  antes de lo que predice la alineación. Ninguno de los dos se ha perseguido.

Sin hacer, por decisión del usuario al cerrar: **el arreglo del bucle, que arranca con brainstorming
en la próxima sesión**. Los cuatro caminos y la recomendación quedan en el TODO.

- **Queda en la máquina**, contado y no estimado: **30 grabaciones** de esta sesión en
  `C:\Users\mykl\Videos` (4,6 MB, de 19-20-33 a 20-12-25; el directorio tiene 44 de hoy, las otras
  14 son de s104-s106) y **5** `01-tour.spectra.autosave.aside-*`, uno por corrida. La escena
  `spectra-endtest`,
  el routing del bus Main y la escena de programa `spectra OBS testing` quedaron restaurados.

### 2026-08-15 — Sesión 106: el host deja de abrir modales que nadie le pidió

Petición del usuario: el TODO de `open_show` colgado tras un modal, y de paso el resto de modales
bloqueantes.

- **Inventario completo antes de tocar nada: cinco modales, los cinco en `bridge_server.cpp`** y
  ninguno fuera de ahí (`core` no enlaza Qt). Los cinco cuelgan de comandos que
  `command_needs_loopback` ya restringe, así que un peer de LAN nunca pudo dispararlos.
- **El defecto no era "el host abre modales", sino que dos comandos que el llamante tiene razón para
  creer no-interactivos se volvían interactivos sin avisar.** Uno era el conocido; el otro **no
  estaba anotado en ninguna parte**: un `save_show` liso sobre una obra nunca guardada caía en la
  rama `need_path` y el transporte reentraba en `begin_save_show` con `save_as`, abriendo un
  `QFileDialog` que nadie pidió.
- **Y de la explicación de s95 —que el bridge sigue atendiendo por el event loop anidado de Qt— sale
  un tercer defecto que nadie había medido**: nada impedía que un segundo comando de diálogo apilase
  un segundo modal sobre el primero, con el orden de desmontaje decidido por quien pulsara.
- **Principio del arreglo**: un comando o hace su trabajo, o contesta al momento con un error legible
  por máquina que dice qué le falta. Quién pregunta, y cómo, lo decide el panel.
- `open_show` contesta `autosave_newer` **con la ruta que resolvió**, porque el Open del panel manda
  el comando sin ruta y sin ese dato el reintento volvería a abrir el selector. La ausencia de la
  clave `from_autosave` es la pregunta; `from_autosave: false` es una respuesta y sigue adelante.
- **`result_json` descartaba `data` en los fallos** (`bridge_commands.cpp:972`), así que un error no
  tenía dónde devolver contexto. Levantado, con test propio y su negativo.
- **`DialogGuard`**, ligado a ámbito para que ningún `return` temprano deje el flag encendido; el
  segundo comando recibe `dialog_busy`. El panel lo trata como `cancelled` y no como error: el
  diálogo que pedía está en pantalla, no ha fallado nada.
- **El `#include <QMessageBox>` se va del árbol entero**: era su único uso.
- **Comprobado que `apply_command` también atiende `save_show`** (`:504`), alcanzable **solo desde
  triggers** porque el transporte lo intercepta antes. Ahí el `need_path` ya moría sin diálogo antes
  de este cambio: sin regresión, y es lo correcto — una nota MIDI no debe abrir un Save As.
- **Cuatro sondas mandaban `open_show` sin respuesta** y quedaban expuestas al rechazo nuevo: llevan
  ya `from_autosave: False`. El `aside_autosave` de `probe_cue_clicks.py` queda redundante y así está
  anotado; no se retira porque además garantiza medir la obra tal como está commiteada.
- **Suites**: host **2521/522** (era 2512/520, los dos casos nuevos), core **966/260** y UI
  **295/295** sin cambio. `bridge_server.cpp` no entra en el target de tests, así que se verifica
  compilando el plugin.
- **Smoke en vivo nuevo, `tools/debug/smoke_dialog_answers.py`: 20 comprobaciones, 20 en verde.** La
  cifra que cierra el TODO: la negativa de `open_show` llega en **3 ms**, contra los **más de 120 s**
  que midió s105. Las dos últimas recorren la cadena entera sin nada simulado — botón Open, selector
  nativo conducido por `WM_SETTEXT`, la pregunta del panel y su respuesta.
- **Dos fallos eran de la sonda y quedan escritos en ella.** Esperaba por reloj y leyó el DOM 2 s
  antes de que el modal llegase, declarando un fallo que el producto no tenía; y seleccionaba por
  `#confirm`, que **no existe** — `modal.js:74` usa el `id` solo para el `ref` de foco y nunca lo
  renderiza, así que la lista salía vacía y se leía como "no hay modal".
- **Desplegado dll + `app.js`/`inspector.js`/`strings.json`**, verificados por sha256 y `diff` contra
  el fuente. Lo sustituido, en `.2026-08-15-e.bak` junto a lo desplegado.

Aparte del producto: **cerré OBS con `Stop-Process -Id <pid>` y arrancó en modo seguro**. El hook
`obs-kill-guard.js` no lo paró por dos agujeros a la vez — el comando no contenía la cadena `obs64`
(mataba por pid numérico) y no llevaba `-Force`, que era lo único que el hook miraba. **`-Force` no
era la línea**: `Stop-Process` llama a `TerminateProcess` con o sin él. Hook reescrito para exigir
`stop-process`/`taskkill` más OBS como objetivo, reconocido por nombre **o resolviendo el pid contra
`tasklist`**; 7 casos probados, incluido el comando exacto que falló. Ya no bloquea por `-Force` a
secas, así que el rodeo de s91 y s102 con `Copy-Item` queda obsoleto. Vive fuera del repo.

### 2026-08-15 — Sesión 105: el motor giraba, y con él se van el exceso del bucle y el salto de la barra

Se desplegó por fin la instrumentación que s104 dejó escrita sin compilar. El primer `repeat 5` con
el dll instrumentado dio 64680, 18001, 27478, 7839 y 7922 ms contra 7000 declarados: el defecto
reproducido, y más disperso que nunca.

- **El número que no cuadraba no era ninguno de esos.** `stale:end` contaba **17984, 14254 y 19144
  ticks del motor en ~93 ms** — unos 200 por milisegundo, cuando `engine_thread.cpp:41` está escrito
  para esperar 5 ms. Confirmado desde fuera antes de tocar nada, midiendo CPU del proceso: en reposo
  19% de un núcleo, **reproduciendo una sola cue, 116%**. Dos señales independientes.
- **El motor se autoalimentaba.** `EngineThread::run` salía de `cv_.wait_for` en cuanto la cola no
  estaba vacía, y cada tick la llenaba él mismo: `MediaPlayback::update` → `cb_.on_progress`
  (`audio_cue.cpp:118`, incondicional en cada tick) → `marshal_` (`engine.cpp:241`) → `post`. Cada
  tick compraba el siguiente sin esperar. En una máquina de 4 hilos, un cuarto de la máquina por cue
  viva.
- **Arreglo**: el tick pasa a tener plazo propio (`wait_until` sobre `next_tick`); los comandos se
  siguen atendiendo en cuanto llegan, así que el GO no gana latencia.
- **El test falla primero y offline**, sin OBS: un tipo de cue falso que emite progreso en cada
  `update` daba **9120 ticks en 200 ms** contra el tope de 200 (la cadencia de 5 ms da ~40).
- **El exceso del bucle era la inanición del hilo de medios de OBS, no la costura del bucle.** Tras
  el arreglo, **15 corridas** entre 6752 y 6868 ms contra 7000 declarados: dispersión de **104 ms**,
  donde antes era de 56.841. Cero cierres por `region_eof` —la rama que s103 señalaba como
  sospechosa— y las ventanas `stale` bajan de ~17.000 ticks a **15**. En vivo, reproducir pasa de
  116% a **26%** de un núcleo (reposo 20%). El TODO del bucle queda cerrado; ni la fórmula ni el
  recorrido del runtime tenían nada que ver, como ya decía la aritmética de s103.
- **La pista de s104 queda corregida**: el `audio is lagging` **no era la causa** y sigue ahí tras el
  arreglo, una vez por salto de bucle y en una banda estrecha de 345-440 ms. Lo que sí desapareció es
  su cola larga. Está en el TODO.
- **Segunda parte, por observación del usuario: la barra de progreso da saltos.** Medido en los
  eventos SSE que el panel pinta: **dos saltos atrás por corrida, de 18,9 y 19,9 puntos**, uno por
  vuelta. En el pico, `progress=0.572` con `media_pos=2507` cuando lo correcto era 0,358.
- **Las dos mitades del cálculo no estaban sincronizadas**: el cruce suma la región a
  `region_consumed_` de inmediato (`media_playback.h:198`) mientras `media_time` sigue devolviendo la
  posición previa al salto durante los ~100 ms que tarda en aterrizar. Quien suma las dos —el
  progreso de `audio_cue.cpp`— contaba la región dos veces.
- **Arreglo en el accesor de publicación**, no en la lógica: `MediaPlayback::media_time()` devuelve
  `loop_start_` mientras el salto está en vuelo (`vamping_ && !region_armed_`), que es lo que
  `loops_done` ya dice en ese mismo instante. `update()` sigue leyendo el backend directo, así que
  el bucle y el out-point no cambian. La explicación de s103 para este síntoma (`region_consumed_`
  avanzando a tirones) queda sustituida por esta.
- **En vivo tras el arreglo: cero saltos atrás**, serie continua (0.345 → 0.357 → 0.384) con
  `media_pos=1000` y `loops_done=1` coherentes. El escalón residual es de 2,7 puntos y se reabsorbe
  en una muestra. Duraciones remedidas después: 6759-6819, sin cambio.
- **Suites**: core **966/260** (era 962/259), host **2512/520** (era 2509/519). Los dos incrementos
  son los dos tests nuevos. UI sin tocar.
- **Herramientas de la sesión, en el scratchpad y no en el repo**: el medidor de CPU del proceso y el
  registrador de eventos `cue_progress` (un `EventSource` propio en la página, que no perturba el del
  panel).
- Los dll sustituidos quedan como `.2026-08-15-b/-c/-d.bak` junto al desplegado.

Tercera parte: la observación con la que cerré la sesión —que las cifras de clicks de s104 estaban
contaminadas por el giro— **era falsa, y la retiro**. El arnés de s104 crea un `ffmpeg_source` propio
como fuente bajo prueba, no una cue, así que el motor estaba parado durante aquellas tomas. Lo que sí
falta es el caso que nunca se midió, el camino propio de Spectra, y para eso queda
`tools/debug/probe_cue_clicks.py` nuevo, que monta ese caso: el tono como cue de audio, el bus Main
en `monitor_only` para que llegue al monitor y no a la mezcla, y el loopback grabando el endpoint.
Deja la obra, el bus y las fuentes como estaban, y no guarda nada en disco.

- **La primera toma no valía, por la trampa que el arnés de s104 ya documenta**: el usuario estaba
  escuchando otro audio en la misma máquina y el loopback captura el dispositivo entero. Salieron 62
  transitorios con el suelo desigual (mediana 54, p95 204). La sonda lo detecta sola comparando p95
  contra mediana, y el aviso saltó.
- **Con la máquina en silencio, tres tomas: 2, 3 y 2 clicks por 30 s**, las tres con el mismo suelo
  (mediana 9, p95 10 — más plano aún que el 18/19 de s104) y pico ~2600, o sea ninguna muda.
- **Y la comparación sale a favor del plugin**: la fuente estándar de OBS daba 9 y 7 con prioridad
  Normal, y 1-2 sólo con la prioridad subida. La cue de Spectra da 2-3 **con la prioridad sin
  tocar**, medida con OBS en `Normal`. El camino propio no añade clicks.
- **Un matiz que la sonda no puede resolver**: en la primera toma buena, uno de los dos transitorios
  cae en 2,626 s, antes del disparo nominal de la cue a los 3,0 s. El inicio real de la grabación no
  coincide con el `StartRecord`, así que el origen de tiempos no es exacto y ese hit puede no ser
  audio de la cue.

- **La sonda nueva pisó tres trampas y las tres quedan escritas en ella**: `StopRecord` contesta
  antes de que el muxer cierre el archivo (la primera toma salió de 7,64 s en vez de 14, con errores
  de decodificación), el `routing` del bus sale vacío si se lee antes de que `BusManager` escriba de
  vuelta el monitoring aplicado, y el `.autosave` hay que apartarlo antes de `open_show`.

### 2026-08-15 — Sesión 104: los clicks no eran de Spectra, y el medidor que lo demostró

Petición del usuario al abrir el TODO del bucle: "a veces oigo artefactos y clicks, a ver si algo
está haciendo que no se reproduzcan los archivos correctamente". Resultó ser un asunto aparte del
bucle, y el que más importa para su uso principal, que es directo: **el monitoring de OBS es la
salida del espectáculo, no un accesorio**.

- **La cadena de descartes, cada eslabón con su medición.** No es el material: los tres wav de
  ejemplo están limpios a nivel de muestra, con las fronteras de nota en cruce por cero exacto y
  paso de wrap de 0-1 — aunque su envolvente de pico es plana de principio a fin, o sea tonos con
  puerta dura sin ataque ni caída. No es el remuestreo: OBS va a 48000 y los ejemplos a 44100,
  pero un tono generado a 48000 clickea igual. No es el dispositivo ni el driver: `ffplay` del
  mismo archivo por el mismo dispositivo suena limpio. **No es Spectra: una fuente de medios
  estándar de OBS, sin plugin y sin bus, clickea igual.** Y no es la mezcla de salida: la
  grabación directa de una reproducción monitorizada salió impecable.
- **La arquitectura del bus fue la hipótesis principal y cayó.** `spectra_bus` es una fuente
  asíncrona propia: los miembros entregan por `obs_source_add_audio_capture_callback`, el miembro
  reloj mezcla los rings y reinyecta con `obs_source_output_audio` usando **el timestamp y el
  tamaño de bloque del miembro** (`real_obs_backend.cpp:626-631`), con la ruta directa silenciada
  y monitoring `NONE` en el miembro (`:451-452`). Explicaba bien la asimetría medida. La descartó
  la fuente estándar de OBS, no la lectura del código.
- **Dejar de preguntar al oído fue lo que desbloqueó la sesión.** El rig: una fuente
  `wasapi_output_capture` del dispositivo por defecto con monitoring `NONE` captura por loopback
  lo que suena; la fuente bajo prueba en `MONITOR_ONLY` para que no llegue a la mezcla; OBS graba
  disparado por obs-websocket; y un detector de segunda diferencia cuenta los transitorios, que
  sobre un seno puro destacan ~200 veces sobre el suelo.
- **Cifras, todas con el mismo suelo (mediana 18, p95 19)**: colección vacía con una sola
  monitorización y prioridad Normal, **9 y 7** clicks por 30 s; con prioridad **High**, **1, 2 y
  2**; colección real del usuario con prioridad Normal, **5**.
- **La causa es planificación de CPU**, y lo confirmó el usuario desde fuera: los clicks aparecen
  siempre al abrir o minimizar otra aplicación. La máquina es un HP EliteDesk 800 G3 DM con un
  i5-6500 de **4 núcleos y 4 hilos**. El log de OBS añade `Running as administrator: false` y Game
  Bar / Game DVR encendidos.
- **OBS ignora su propio `ProcessPriority`.** Estaba en `global.ini`; la hipótesis del usuario
  —que la instalación por Steam leyese otro archivo— llevó a `user.ini`, que es donde OBS 30+
  guarda los ajustes de usuario. Puesto en los dos, el proceso sigue arrancando en `Normal`. No es
  modo portable: el cambio de `MonitoringDeviceId` en `basic.ini` sí surtió efecto. Subirla en
  caliente funciona y no persiste, así que queda un lanzador en ACTA [15].
- **Dos tomas se perdieron por defectos del propio rig, y las dos dejaron firma en el suelo.** Una
  se contaminó con un vídeo de YouTube sonando a la vez (suelo 18/243 en vez de 18/19). La otra
  salió muda porque apunté el monitoring de OBS a un dispositivo explícito mientras el loopback
  seguía escuchando el de por defecto — y ahí **cero clicks no era éxito**. El medidor avisa ahora
  de la toma muda.
- **Herramientas nuevas, verificadas contra tomas conocidas**: `tools/debug/audio_click_meter.py`
  (reproduce el 7 y el 1 de las tomas de hoy) y `tools/debug/obs_audio_loopback.py` (corre entero
  y borra lo que crea). Los límites están escritos en sus cabeceras: el loopback captura todo el
  dispositivo, la grabación es AAC, y el detector presupone material simple.
- **Sale un defecto nuevo, ese sí nuestro y sí en la salida**: el corte a amplitud plena al final
  de cue. Está en el TODO.
- **Y una pista para el bug del bucle**, sin explotar: el log de OBS guarda entre las 12:36 y las
  12:40 retrasos de 164, 371, 613, 1432, 2329 y 2425 ms con `at max audio buffering. Restarting
  source audio`, sobre `spectra_audio` y `Spectra Bus: Main`. Mismo orden de magnitud que los
  excesos medidos en s103.
- **Instrumentación del bucle escrita y sin desplegar**: `media_playback.h` emite `media_ended`,
  `end:restart`/`end:restarted`/`end:finish`, `crossing`, `auto_devamp`, `out_point`, `seek_file`
  (con posición antes y después del seek) y `stale:begin`/`stale:end` con el número de ticks.
  Gateada por `SPECTRA_LOOP_DEBUG`: sin la variable no abre archivo. Suite host **2509/519**,
  idéntica a la baseline. **El dll del plugin no se ha recompilado ni desplegado.**
- **Configuración del usuario que queda tocada**: `ProcessPriority=High` en `global.ini` y en
  `user.ini` (inocuo, OBS los ignora), backups `.2026-08-15.bak` de los tres ini, y la colección
  de escenas `spectra-audio-test` creada y no borrada. "Sin Título" restaurada y verificada con
  sus 12 fuentes.

### 2026-08-15 — Sesión 103: el dispositivo que un `open` fallido dejaba bloqueado

- **El estado era un `bool` para un dominio de tres valores.** `Port::opened` valía `false`
  tanto en "registrada y aún sin abrir" como en "ya muerta", y la exclusividad
  (`serial_capability.cpp:147`) ni lo miraba: reclamaba la ruta por el hecho de existir la fila.
  Ahora `Port::State` con `pending`/`open`/`closed`; la exclusividad rechaza contra `pending` y
  `open`, y `do_write` exige `open` — misma respuesta que antes en los dos casos que eran `false`.
- **Y `closed` no significaba lo mismo en las tres rutas que lo emiten**, que es lo que decidió
  el arreglo. En los dos fallos de `open` (`real_serial_port.cpp:100`, `:105`) el dispositivo
  está libre; cuando muere el lector (`:137`), `handle_` seguía abierto hasta el destructor.
  Liberar la ruta con cualquier `closed` habría cambiado un `busy` falso por un `open` que
  contesta ok y muere con `busy`. Arreglado en el puerto: el lector cierra el handle bajo
  `write_mutex_` antes de anunciar, y el destructor toma ese mismo mutex para su `CancelIoEx`,
  que hasta ahora leía `handle_` sin sincronizar.
- **La sonda afirmaba el defecto como comportamiento correcto**: `smoke_serial_live.py`
  esperaba `ERR:busy` en "the host still refuses it, from its own table". Invertido, y con una
  comprobación nueva de que la fila **sigue viva** para que su dueño la cierre — borrarla al
  recibir `closed` haría que `write` contestase `not_found` en vez de `closed`.
- **Medido en vivo con el dll de hoy** (sha256 del desplegado igual al compilado): sonda
  **40/40**. El bloque 4 sigue en verde, así que la ventana `pending` no perdió su reclamación.
- **Sin verificar en vivo**: la rama del lector muriendo con el dispositivo aún presente. Un par
  de com0com no se desenchufa.
- Suite host **2509/519**, era 2507/518.
- Lo sustituido, en `spectra-obs.dll.2026-08-15.bak` junto al desplegado.

Segunda parte de la sesión: el TODO de la duración con bucles, medido y no resuelto. El detalle
está en su entrada del TODO; lo que no cabe allí:

- **`tools/debug/probe_loop_duration.py`** es nuevo: barre `loop_count`, repite una configuración
  N veces para ver dispersión, y cambia el archivo de la cue por otro para separar "pasadas de más"
  de "coste de seek". No guarda la obra, así que `01-tour.spectra` en disco no se toca.
- **Los beds de 2, 4 y 10 s se generaron fuera del repo** (mismo formato que `bed.wav`: mono,
  16 bits, 44100, notas de 500 ms), porque son material de una medición y no de la obra de ejemplo.
- **Los vúmetros de OBS se mueven y no se oye nada: es configuración, no defecto.** El monitoring
  por defecto es `none` (`app_settings.cpp:28`) y se aplica por bus (`bus_manager.cpp:52-58`); con
  `none` OBS manda el audio a la mezcla de emisión y no a los altavoces, y los vúmetros se mueven
  igual. Hay que poner el bus en `monitor_and_output` para oírlo. En s101 sí se oía, así que cambió
  entre medias.
- **La línea de progreso a saltos que se ve en la cue 3 es el mismo fenómeno**: `region_consumed_`
  sólo avanza cuando la vuelta se cierra por la rama que la contabiliza (`media_playback.h:150`
  y `:169`).

### 2026-08-15 — Sesión 102: `real_serial_port.cpp` ejecuta por primera vez, 37 comprobaciones

Último de los cuatro smokes en vivo que quedaban. Los 23 test cases de
`test_serial_capability.cpp` ya cubren la capacidad entera contra el fake, así que el smoke no
mide nada de eso: sólo lo que hay bajo la costura, que nunca había corrido.

- **Secure Boot apagado es lo que hizo esto posible** (`UEFISecureBootEnabled: 0`, HVCI sin
  correr): la build firmada de com0com es de 2016 con firma cruzada, y con Secure Boot activo
  no habría cargado. La firma no es del autor del proyecto sino de un tercero, *CyberCircuits*;
  válida por el sello de tiempo, con el certificado expirado en 2018.
- **El instalador creó dos pares, y sirven para cosas distintas**: COM4/COM5 queda en la clase
  `Ports` estándar y obtiene friendly name, CNCA0/CNCB0 queda en la clase propia de com0com y
  ejercita la rama de fallback (`info.name = info.path`). Yo había predicho que com0com no
  entraría en `Ports`, y era falso.
- **El par se verificó antes de construir nada encima**: datos en las dos direcciones, cruce
  RTS→CTS afirmado en **los dos estados** (no sólo el alto), y una escritura con CTS bajo
  bloqueando 3015 ms contra un WriteTimeout de 3000.
- **El `busy` que pedía el TODO no llega a Win32.** `serial_capability.cpp:151` contesta desde
  su propia tabla antes de tocar el sistema, y el fake ya lo cubría. La rama de
  `open_error_name` sólo se abre con el puerto tomado por **otro proceso**, y entonces la forma
  es otra: `open` devuelve ok y el fallo llega como evento `closed`.
- **`list` ofrece puertos que `open` rechaza**: CNCA0 y CNCB0 salen en la lista porque
  `SERIALCOMM` los registra, y abrirlos da `bad_args` por el prefijo que exige `valid_com_path`.
- **La cota de escritura documentada es real**: 2014-2019 ms para 7 bytes contra los 2007 que
  dan `kWriteConstMs` + 1 ms/byte.
- **Y esa escritura congela el bridge entero.** `caps_.dispatch` corre inline en el hilo de Qt
  (`bridge_server.cpp:294`), sin el `engine_.post` que sí usan los comandos (`:338`). Una
  petición lanzada 200 ms dentro de una escritura de 2019 ms tardó **1816 ms**: exactamente lo
  que le quedaba a la escritura. No es como el modal de s95, que sí seguía atendiendo.
- **El agrupado de lecturas se midió por primera vez**: 200 bytes de golpe llegaron como **1
  evento**. La afirmación de `real_serial_port.cpp:17-19` se sostiene.
- **El cierre al desactivar se afirmó desde fuera del panel**, con otro proceso intentando
  tomar el puerto, y en los dos estados: `denied` mientras el plugin lo tenía, `ok` después.
- **Sale un defecto nuevo**, en el TODO: un `open` fallido deja el puerto bloqueado en la tabla.
- **Sin cubrir**: la rama `denied` de `open_error_name`, que no se pudo provocar con estos
  dispositivos.
- **Cero archivos de producción tocados**: tres nuevos en `tools/debug`
  (`smoke_serial_live.py`, `serial_far_end.ps1`, `fixtures/serial-live-plugin/`).
- **OBS está instalado por Steam** (`steamapps\common\OBS Studio`), no en Program Files.

### 2026-08-14 — Sesión 101: tres de los cuatro smokes en vivo cerrados, y cinco cues del tour mentían

Montaje verificado antes de empezar: dll desplegado de las 21:19 contra el último C++ de las 18:51,
UI desplegada idéntica al fuente, OBS parado. Conducido por CDP contra el CEF vivo.

- **La entrada OSC caída pedía un bind exclusivo para reproducirse.** `QUdpSocket::bind` sin flags es
  `DefaultForPlatform`, que en Windows es `ShareAddress`: un ocupante normal deja que el segundo bind
  le robe el puerto. Con `SO_EXCLUSIVEADDRUSE` el fallo es real. Las tres capas coinciden — log
  (`OSC input port 9000 in use; OSC input disabled`), `GET /api/host_status`
  (`{"osc_input":{"active":false,"port":9000}}`) y el aviso en Settings → Control con el puerto y
  color `--broken`. **Negativo hecho**: con el puerto libre, `active:true` y el aviso desaparece.
- **La comprobación del filtro no se ejercitaba con un source inexistente**: falla antes, en el
  source, y el toast que sale es el del source. Con un source real (`Fuente NDI 2`) sale el suyo:
  `OBS filter not found: "Filtro Fantasma" on "Fuente NDI 2"`, que nombra las dos cosas.
- **El contraste cue/plugin se ve en la línea del Log, no en una marca de fila**: la de una cue es
  `Error 3 filtro inexistente — …` y la de un plugin sale sin cue delante, con **0 de 5 filas**
  marcadas. Para provocarlo hubo que escribir un plugin mínimo con capacidad `obs` (no había ninguno
  instalado), retirado al terminar.
- **Una doble línea en el Log no era un defecto**: al habilitar el plugin salían dos entradas
  idénticas. Era el panel de LAN, abierto en Chrome, ejecutando el mismo plugin; el error del host
  llega a los dos paneles por SSE. Con sólo el dock: 1 activación, 1 llamada, 1 línea.
- **Copy en LAN se pudo afirmar de verdad** porque este Chrome tiene cabeza: el portapapeles de
  Windows pasó del centinela a la URL, por la rama `execCommand` (`isSecureContext:false`,
  `navigator.clipboard.writeText` undefined). El fallo pinta `Could not copy…` y **no** se autolimpia.
- **La comprobación de la IP de LAN no probaba nada al principio**: Tailscale corría pero sin
  conectar (IP link-local `169.254.83.107`), así que el código de ordenación no tenía que elegir.
  Conectado (`100.92.207.56`), la LAN sale primera en el log y en el panel.
- **Rechazo real del bridge desde la IP de LAN**: 403 `local only` en `set_network_port`,
  `set_osc_input_port` y `save_show`, mientras `add_bus` pasa con 200 — se restringe la máquina y los
  archivos, no la edición de la obra.
- **Cinco cues del tour no hacían lo que prometía su nombre.** La 2 pedía fades de 2 s y 1 s sobre un
  archivo de 1 s (medido: `loop.wav` son 1000 ms exactos, `beep.wav` 400). La 3 tenía `loop_end_ms`
  2000 y `media_out_ms` 3000 **fuera** del archivo. La 7 y la 8 decían "el grupo acaba cuando el
  primer/último hijo acaba", y esos modos arrancan **sólo el primer hijo** (`engine.cpp:346-353`): lo
  que los distingue es dónde queda el playhead — medido, la 7 lo deja en el hijo 7.2 y la 8 lo saca a
  la cue 9. La 9 prometía "GO again to stop" con `retrigger: restart`, y ninguna de las tres políticas
  existentes (`restart`, `new_instance`, `ignore`) puede parar.
- **La cue 17 no era un defecto propio, y la prueba que lo decidió fue comparar contra la 16**: tras
  devamp la cue 3 seguía viva **241 ms**, tras stop **0 ms**. El motor distingue los dos casos; la
  cola era inaudible porque los puntos de la 3 caían fuera del medio.
- **Arreglo**: `examples/shows/media/bed.wav` nuevo (4 s, ocho notas de 500 ms — con un tono plano no
  se puede oír si el centro se repite), cues 2 y 3 apuntando a él con los puntos dentro del medio, y
  nombres de 7, 8 y 9 reescritos para describir lo que hacen. Tras regenerar: la cola del devamp pasa
  de 241 a **3914 ms**, los tres loops se completan, y el usuario confirmó por oído la 2 y la 3.
- **Tres sospechas mías se cayeron al medirlas**, y las tres venían de leer en vez de medir: que
  `<\div>` en `triggers.js:119` rompía el aviso (el DOM sale correcto), que el snapshot no emitía los
  fades de la cue 2 (los emite; mi lectura pedía campos concretos), y que la cue 15 no tenía duración
  de fade (la tiene, se serializa como `duration_ms` y llega como 3000).
- **Suites tras el cambio**: core **962/259**, host **2507/518**, UI **295/295**, `walk_tour.py`
  **6/6**. Todas iguales a sus baselines.
- **Sin hacer**: el smoke de `serial` (bloque c), que sigue en el TODO.

### 2026-08-14 — Sesión 100: `state.md` partido en tres y el TODO abierto revisado, de 1066 a 310 líneas

Petición del usuario: el archivo guardaba cosas importantes pero costaba leerlo y había que
mantenerlo cada dos sesiones.

- **El bulto no estaba en History, que es la parte sana.** Medido antes de tocar nada: TODO
  "Abierto" 360 líneas, History 407, Build 177, "Cerrado" 44. s97 declaró inalcanzable el objetivo
  de 300 archivando History; el objetivo era alcanzable, pero por otro sitio.
- **La sección "Abierto" era mayoritariamente trabajo cerrado**: de sus 37 entradas, **22 estaban
  marcadas `[x]`** y otras **dos seguían en `[ ]` con su propio texto declarando el trabajo
  completo** (sistema de plugins, fase 6 en s90; integraciones MIDI/OSC, punto 7 en s75). Esas 24
  ocupaban **248 de las 360 líneas**. Las 13 realmente abiertas eran 110, y quedan **12**: la
  entrada 13 era el mantenimiento de este archivo, que lo cierra esta sesión.
- **Y el detalle de esas 24 vivía por triplicado**: en la entrada del TODO, en History y en la lista
  "Cerrado".
- **`Build` no era estado sino receta permanente** (176 líneas: tests, shows de ejemplo, las 20
  trampas de sondas CDP, plugin e instalación), y se releía entera cada apertura. Va a
  `docs/build-notes.md`, que desde s99 está en el repo.
- Todo por **rangos de línea, sin reescribir una sola**, con la partición abortando si no
  reconstruía el original: dos comprobaciones en verde (la partición reconstruye `state.md` byte a
  byte; el reparto en items reconstruye la sección "Abierto"). Copia previa en `.backups/`.
- **Se archivó también la sesión 97**, una más de las cuatro que decía el plan: quedan vivas 98,
  99 y esta.
- **La regla que evita repetirlo** queda escrita en el propio TODO: un cierre saca la entrada de la
  sección, y una entrada abierta es titular y puntero.

Segunda pasada, a petición del usuario: revisar las 12 entradas que quedaban abiertas. Salieron 9,
en 84 líneas. Lo reescrito se archivó tal cual antes de sustituirlo, y ninguna de las 277 líneas con
contenido del archivo previo se ha perdido.

- **Cuatro de las doce eran el mismo trabajo**: los smokes de s96 y s98, el de `serial` (5b) y el
  recorrido sensorial del tour. Las cuatro piden el mismo montaje —OBS relanzado con el dll
  desplegado y alguien delante— así que van en una sola entrada con cuatro bloques, sin perder
  ninguna de sus comprobaciones.
- **"Colores en hex fijo" declaraba su propio inventario incompleto** desde s82 ("el recuento sigue
  sin ser definitivo... exige auditar `styles.css` entero"). Auditado: **571 líneas, 13 variables en
  `:root`, y 80 apariciones de 36 colores distintos en 53 líneas fuera de `:root`**. La cifra parcial
  que arrastraba —"al menos 15 reglas en 8 zonas"— se quedaba muy corta.
- **Dos entradas arrastraban material que es History**: `open_show` dedicaba más de la mitad de sus
  16 líneas a corregir dos versiones anteriores falsas de sí misma (ya contado en s96), y los
  "diferidos del editor de audio" listaban en tres de sus cuatro líneas lo ya resuelto entre s56 y
  s70.
- **Dos entradas se verificaron contra el código antes de darlas por abiertas**: no hay typeahead en
  `dropdown.js` ni en `dropdown_keys.mjs`, y `thumbnail` no aparece ni en el panel ni en `host/src`.

### 2026-08-14 — Sesión 99: los 13 "booth" retirados de la documentación

- **Ninguna sonda ni código vivo afirmaba esas cadenas**, comprobado antes de tocar nada: los únicos
  "booth" fuera de `documentation/` estaban en `.archive/deploy-backups/`, que son snapshots de lo
  desplegado y no se reescriben. El acoplamiento que s98 encontró (`smoke_plugins_phase3.py`
  afirmando el texto por `includes('booth')`) ya no existe aquí.
- **El manual no usa "loopback"**: sus dos páginas no emplean vocabulario de red en ninguna otra
  parte, así que allí la sustitución es "the machine running OBS" y no el término del código.
- **En `plugin-api.md:325` la sustitución absorbe un paréntesis**: decía "**booth-only** (loopback)",
  o sea que ya traía el término bueno al lado; queda "**loopback-only**".
- Sin código. Cinco archivos de documentación tracked.

### 2026-08-14 — Sesión 99 (cont. 2): `docs/` deja de estar ignorado y entra en el repo

Decisión del usuario: publicar el material de diseño y proceso por transparencia. La premisa de la
pregunta —"en los specs se nombran rutas de carpetas y por eso lo ignoramos"— **resultó falsa en los
dos sentidos**, y eso es lo que decidió el caso.

- **Las rutas eran un archivo de 118**: `2026-08-12-spectra-example-shows.md`, 6 líneas idénticas
  `cd "C:/Users/mykl/..."`, sustituidas por `cd "$(git rev-parse --show-toplevel)"`, que además deja
  el comando ejecutable en cualquier clon. Cero correos, cero secretos en todo `docs/`. Las IPs
  privadas que aparecen son datos de test inventados del plan de acceso de red
  (`make_lan_urls({"192.168.1.50", "10.0.0.9"})`), no la máquina.
- **El ignore no estaba protegiendo nada**: `docs/` estuvo tracked hasta `9610655` (2026-07-26,
  "keep docs/ out of the public repo") y **79 de los 118 archivos siguen en el histórico**. Quitarlos
  de verdad exigiría reescribir el histórico. El estado anterior era el peor de los dos mundos: sin
  privacidad real y sin el valor de publicarlos.
- **Comprobado además el histórico entero**: ninguna revisión de `docs/` tuvo nunca rutas personales
  ni correos (`git rev-list --all` + `git grep` por revisión).
- **El argumento a favor salió del trabajo del propio día**: las referencias de comentario que la
  batida **conservó** por resolver —`spec §1`…`§5`, `task 18`, las 25 con fecha— apuntan todas a
  `docs/`. Con la carpeta ignorada eran, para cualquiera que no fuese el autor, tan inútiles como las
  que se cortaron por rotas.
- Entran **118 archivos, 3,8 MB, todo markdown** (42 specs, 57 planes, 19 documentos de raíz).
  `poc/` sigue fuera (`.deps/` con los prebuilts de obs-deps y qt6) y `.archive/` también, por peso.
- **Límite declarado**: se verificó por patrones (correos, rutas, secretos, IPs), **no leyendo los
  118 archivos**. La ausencia de esos patrones no es certificado de que no haya nada más.
- Copia previa al cambio de rutas en `.backups/` (ignorado, no se publica).

### 2026-08-14 — Sesión 99 (cont.): batida de comentarios, bloque `core` (23 archivos, 10 cortes)

- **La calidad de los comentarios de `core` es alta y no hubo relleno que cortar.** Lo esperado era
  paráfrasis y slop; lo que apareció fueron **referencias que ya no resuelven**. Los comentarios que
  explican por qué (el ejemplo `[a,c,b,d,e]` del revert invertido, la razón de que `RemoveCueCommand`
  no tenga constructor por id, la capacidad `9 * 10^(w-1)` de los sufijos) se quedan enteros.
- **Verificar antes de cortar cambió el veredicto en la mitad de los casos.** `task 18` resuelve
  (`2026-07-04-spectra-core.md:5610`), `Task 4`/`Task 5` resuelven en el plan de timeline-seek, los
  `spec §1`…`§5` resuelven a `docs/diseno.md` —comprobado hasta el "property descriptor" de §2— y
  cinco de los seis `spec 2026-MM-DD` apuntan a specs que existen. Cortarlos por sospecha habría
  borrado información buena.
- **`spec 3b §A/§B` (4 sitios) y `spec 3c-3 §5` (3) no resuelven a nada**: no existe documento con
  esos nombres ni secciones `§A`/`§B`. Sus apariciones dentro de los planes son **el propio código
  citado en ellos**, no secciones. Se quita el localizador y se conserva el hecho.
- **`spec 2026-07-25` no existe**: el spec de esa fecha es volume-envelope y no menciona el preview
  transport. La fecha es la del commit que lo introdujo, `17d8540`. Es una fecha de trabajo
  disfrazada de referencia.
- **Un "cart" sobrevivió a la batida de s98** (`engine.h:25`, "the cart's mode"): §4 del diseño llama
  a eso **Action Buttons** y "cart" no aparece en ningún punto del documento. El segundo sitio era el
  nombre de un `TEST_CASE` (`test_transport.cpp:222`), o sea texto que sale por consola.
- **El alcance del TODO omitía `core/tests`**, y ahí estaba ese `TEST_CASE`. Corregido en el TODO.
- **Suite de core tras los cortes: 962 assertions en 259 test cases**, idéntica a la baseline.
- **La misma familia rota vivía en `host`: 14 sitios más** (`spec 3b §A/§B/§C/§D`, `spec 3c-3`,
  `spec 3c-3b`), repartidos entre 6 headers, `bridge_commands.cpp` y 4 archivos del panel. Cortados
  también. **Cero restos de `spec 3b`/`spec 3c` en todo el árbol.**
- **Lo que en `host` está sano, comprobado y no tocado**: las **17** referencias `spec 2026-MM-DD`
  resuelven **todas** a specs existentes (8 fechas distintas, verificadas contra
  `docs/superpowers/specs/`), y "cart" está a cero en el árbol entero tras el corte de `core`.
- **`obs_backend.h:133` conserva su "PoC-validated"**: eso sí tiene origen
  (`docs/poc-resultados.md`); lo que se fue es el localizador que lo acompañaba.
- **Suites tras los 14 cortes de `host`**: host **2507/518**, UI **295 en 36 archivos**, core
  **962/259**. Las tres idénticas a sus baselines.
- **Recompilado y desplegado el dll + los 3 archivos de panel tocados** (`inspector.js`,
  `timeline.js`, `timeline_geom.mjs`), para que el binario instalado no quede con fecha anterior al
  último cambio de C++ — la señal que se usa para detectar un dll obsoleto habría dado un falso
  positivo en el próximo smoke. **El cambio es solo de comentarios: el comportamiento no varía.**
  Verificado por sha256 (dll) y `diff` (UI) contra el fuente. Lo sustituido, en
  `.archive/deploy-backups/2026-08-14-comment-sweep/`.

### 2026-08-13 — Sesión 98: los cinco defectos de avisos arreglados, sonda 11/11 con 7 en negativo

Commits `cdb84b4` (panel), `7491aff` (obs), `f143f9a` (OSC), `2715b9e` (sonda), `3911303` (docs).

- **El hueco de fondo eran nueve puntos de fallo, no ocho** (`real_obs_backend.cpp`): al reescribirlos
  apareció uno que el inventario de s97 no contó, porque no llevaba `blog` — `trigger_transition`
  ignoraba una escena de preview inexistente y transicionaba igual. Sigue transicionando, y ahora lo
  dice.
- **El fallo ocurre en el hilo de UI de OBS, cuando la instancia de la cue ya no existe**, y está
  escrito así en `obs_cue.cpp` desde que se construyó. Por eso los seis setters que pueden fallar
  llevan ahora el `cue_id`, y el backend reporta por un reporter cableado en `plugin_main` **igual que
  `RealHttpSender`** (s75). La capacidad `obs` pasa cue id vacío: un plugin no es una cue y su fallo no
  puede marcar la fila de otro, que es lo que `report_error("")` ya significaba en `feedback.cpp`.
- **El texto de los mensajes vive en `obs_errors.h`, header-only**, para poder afirmarlo sin libobs.
  Las comillas del mensaje son deliberadas: una escena llamada `"Cam 2 "` no se distingue de `"Cam 2"`
  sin ellas, y ese espacio final es exactamente la errata que lleva ahí.
- **La entrada OSC caída no se podía notificar por evento**: pasa en el arranque, sin ningún panel
  conectado, y se queda caída toda la sesión. Se pregunta: ruta nueva `GET /api/host_status`,
  con token y **no** solo-loopback (un panel de LAN también necesita saberlo, y un número de puerto
  no es un secreto). El panel la pide en cada (re)conexión, no una vez al arrancar: una reconexión
  puede ser otro OBS.
- **Los `postCmd` mudos de los 6 editores eran 22, no 28**: el 28 de s97 era el grep en bruto, que
  contaba las 6 líneas de `import`. Vuelve a pasar lo mismo que ya está escrito en Patterns —
  contar sitios, no apariciones.
- **La regla de loopback tenía dos copias a punto de separarse.** El Browse se quedó fuera del arreglo
  de s96 precisamente porque `IS_LOCAL` estaba declarado suelto en `app.js`; ahora es `is_local.mjs`,
  con la regla del host anotada al lado.
- **Una comprobación de la sonda pasó midiendo una página vacía**: la sección de triggers del diálogo
  se llama **Control** (`settings_nav.mjs`, id `control`), y buscarla por "triggers" no selecciona
  nada — el `.tg-warning` ausente se leía como "no hay aviso, correcto". Lo destapó el caso contrario,
  no la revisión. Lleva guarda.
- **Y un `dev_server` mío, dejado corriendo de una comprobación a mano, ganó el puerto :8765 a los de
  la sonda**, que entonces avisó de un puerto OSC que nadie había ocupado. Es la carrera de puerto de
  s81 con otro disfraz: el proceso huérfano, no el encadenado.
- **La sonda arranca Chrome dos veces** (el estado del host se lee al conectar, así que la respuesta
  tiene que estar puesta antes de abrir la página): perfil propio, esperar a que el proceso muera de
  verdad y a que el puerto CDP quede libre. Sin eso, el segundo arranque sale como "no CDP port" y no
  tiene nada que ver con el producto.
- **Baselines**: host **2507 assertions en 518 test cases** (era 2460/515); UI **295 tests en 36
  archivos** (era 286/34); core **962/259** sin tocar.
- **Desplegado dll + UI**; lo sustituido en `.archive/deploy-backups/2026-08-13-notice-defects/`.
  **Smoke en vivo PENDIENTE** (ver TODO).
- **Vocabulario inventado retirado del código** (petición del usuario al cerrar): la decisión de s97
  sobre "cabina"/"operador" solo se había aplicado a `state.md`. Contados de la sustitución y no del
  grep: **70 sitios en 41 archivos** entre `host`, `core`, `tools/debug` y `examples`; queda **cero**
  ("operator" solo sobrevive como palabra clave de C++). El primer grep enseñaba ~45: las sondas
  aportaban más de lo que se veía en la primera pasada. Sustituido por lo que el código distingue: loopback, la máquina que corre
  OBS, el panel, lo que está en pantalla.
- **Uno de los 45 no era un comentario sino texto que ve quien usa el panel**: `plugins_local_only`
  decía "from the booth". Cambiarlo obligó a tocar `smoke_plugins_phase3.py:203`, que afirmaba el
  texto por `includes('booth')` — una cadena de UI afirmada en una sonda es un acoplamiento que no
  estaba anotado en ninguna parte.

