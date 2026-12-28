# Spectra Cue OBS (spectra-cue-obs) — history

Lo que salió de `state.md`. Se escribe solo si explica por qué las cosas son como son.

Más reciente arriba.

### 2026-12-28 — Tiempo de archivo y tiempo de escucha en las cues de medios

Al comprobar un fundido que no sonaba con una duración mayor que el archivo salieron varios fallos, todos en la 0.2.0:
la cue de audio no terminaba nunca, la velocidad descuadraba puntos y automatización, el número de pasadas se ignoraba, y
un bucle con fundido de salida bajaba al final de cada pasada.

- Origen: `AudioPlayback` sustituyó a `MediaPlayback` en audio y su lector cuenta muestras entregadas, no posición en el
  archivo. Las pruebas de la cue usan el reproductor antiguo, así que ninguna lo veía.
- Regla desde ahora: `Playback` habla en tiempo de archivo (`media_time` es absoluto, `seek` cuenta desde el punto de entrada);
  la cue y el motor, en tiempo de escucha. La conversión está en `sample_index.h`.
- N pasadas de audio son un bucle de N vueltas sobre la ventana, para que la unión salga del mismo lector.
- Comprobado en el 33.0.3 portable con el audio del bus capturado (`SPECTRA_DERIVE`) y un archivo que cambia de nivel cada segundo.

### 2026-12-28 — Las 15 sondas y el cambio de archivo, con la máquina libre

- Cambio de un archivo de medios con el panel abierto, en el 33.0.3 portable: onda, duración y punto de salida siguen al
  archivo al recuperar el foco y al reabrir la pestaña; si el archivo desaparece no queda onda, y al volver se recupera. 0 fugas al cerrar.
- De las 15 sondas, 14 pasan. Fallaban por la CPU al 100 % (otros programas): el panel, que se pinta en menos de 1 s,
  no llegaba en los 8 s que esperan. El síntoma es un fallo que cambia de sonda en cada pasada, o que no encuentra un botón fijo.
- `probe_trigger.py` tenía un fallo propio, en la sonda y no en el panel: leía el botón Learn antes del repintado. Con una espera, pasa.

### 2026-12-28 — Terminada la batida por los comentarios del código

Leídos enteros `host/src`, `core/tests`, `host/tests`, `tools/debug` y `examples`, y releídos `engine_thread.{h,cpp}`; con lo
de s99, s134 y el 2026-12-27 queda cubierto todo el alcance de la petición de s98. Relleno, casi nada, como en las tandas
anteriores: lo que había era comentario envejecido. Criterio, el de siempre: cierto, con origen, y que diga algo que el código no diga; ante la duda, se queda.

- Falsos: en `peaks_service.h`, lo que pasa con `to` igual o menor que `from`; en `test_remove_descendants.cpp`, que nada
  produce una lista desordenada; en `probe_loop_devamp.py`, dónde escucha el panel el arrastre; en `probe_waveform.py`, que
  el navegador decodifica el audio (los picos vienen de `/api/peaks`); en `diag_midi_listen.py`, el fallo que s91 desmintió.
- Cabeceras de sondas que describían la interfaz de antes: pestañas inferiores que hoy son secciones de Settings, `edit_cue` donde sale `edit_cues`.
- Referencias a líneas de otros archivos, cambiadas por el nombre de la función o del archivo; «el camino viejo», «C1» y números de tarea, fuera.
- Las nueve sondas comentadas en español, a inglés, y las comas decimales a puntos.

Comprobado que solo cambian comentarios comparando el código sin ellos (en Python, el árbol sintáctico sin docstrings).

### 2026-12-28 — Los cinco detalles del panel, y dos fallos más

Arreglados los cinco de la entrada «Los comentarios del panel»: color, onda vieja, nota sin id, grupo de choke y cabeceras SPDX.

- **Un archivo cambiado con el mismo nombre se reconoce por fecha y tamaño** (`file_stamp.h`). `/api/peaks` lo devuelve en
  `version`, y el panel lo compara al mostrar un cue en la pestaña de la onda y al recuperar el foco la ventana. No hay sondeo.
- **El host tenía el mismo fallo con la duración**: la guardaba por ruta hasta reiniciar OBS. Ahora la guarda con esa marca.
- **Al pegar, un destino que era el cue de un botón se vaciaba**: `cue_clone.mjs` solo buscaba en las listas.
- **Las sondas arrancan Chrome en inglés** (`--lang=en-US`): buscan por el texto, y con el sistema en español no lo encontraban.
- **Comprobado**: suites de core, host y panel, y `probe_waveform`, que ya pasa.
- **Sin comprobar**: el cambio de archivo en un OBS real (el panel no llegó a abrirse) y 15 sondas que fallaron dos veces con
  otra tarea ocupando todo el procesador. Los fallos cambiaban de una pasada a otra; `choke_group` y `midi_feedback` ya fallaban antes.

### 2026-12-27 — La duración de los cues de audio y vídeo

Arreglado el fallo encontrado al leer los comentarios (entrada siguiente). Un cue de audio o vídeo no guarda duración: guarda
entrada y salida, posiciones en el archivo.

- **La conversión de shows antiguos solo corre al abrir un archivo.** Antes corría también en cada edición, y como respeta la
  salida que ya hay, descartaba el cambio.
- **La duración la traduce el plugin, no el panel** (`edit_cue`, `edit_cues`, `add_cues`): al editar varios cues, la misma
  duración da una salida distinta según la entrada y la velocidad de cada uno.
- **En un loop es lo que dura una pasada.** El timeline dibuja el total, así que ahí no hay borde derecho que arrastrar.
- **La duración natural tampoco cuenta la salida**: es el tope del borde derecho, y con ella un cue recortado no se podía alargar.
- **El borde izquierdo solo mueve la entrada**, a la velocidad del cue; la salida se queda y el borde derecho no se mueve.
- **Comprobado** en el panel del OBS 33.0.3 portable: la misma prueba falla con la 0.2.0 y pasa con el arreglo, 0 fugas. No se
  reprodujo ningún cue: lo comprobado son los valores y las duraciones, no el sonido.

### 2026-12-27 — Los comentarios del panel

Leído `host/data/ui` entero, sin `vendor/`: 66 correcciones en 21 archivos, solo en comentarios (el código sin ellos es
idéntico). Relleno, cero, como en las dos tandas anteriores. Lo que había: afirmaciones que el código ya no cumple, dos bloques
pegados a otro símbolo, referencias a fases, versiones y documentos que no dicen nada a quien lee, y promesas de futuro.

- **`EventSource` no reintenta tras un 403.** Tres comentarios decían que sí. Medido en Chrome sin ventana: una petición en 25 s.
  Con una conexión cortada sí reintenta, y se para al recibir el 403. El panel ya se comporta bien en los dos casos.
- **Fallo encontrado (arreglado después): la duración en audio y vídeo.** `cue_from_json` lleva dentro la conversión de los shows
  antiguos (`duration_ms` pasa a `media_out_ms`) y las ediciones pasan por ahí. La primera fija el punto de salida; como ya
  existe, las siguientes se descartan y el comando responde bien. La conversión tampoco cuenta la velocidad. Comprobado
  ejecutando el core: 5000 ms y luego 3000 ms dejan `media_out_ms` en 6000 las dos veces (entrada en 1000). Por el código,
  afecta a Duration, Media out, la columna de duración y los bordes del timeline; los tiradores de la onda escriben
  `media_out_ms` y no pasan por esto.
- **Detalles sin arreglar**: `styles.css` usa `--fg`, que no existe, en el botón de recargar de la sesión caducada;
  «grupo nuevo» de choke (`choke_groups.mjs`) no mira los cues de los botones y podría repetir un número; sin cabecera SPDX
  `midi_messages`, `http_headers`, `corner_pin_editor`, `trigger_source` y `osc_args` (`.mjs`);
  `forgetPeaks` solo lo llaman las pruebas, así que un archivo cambiado en la misma ruta conserva la onda vieja hasta recargar
  el panel; `cue_clone.mjs` vacía el destino antes de anotarlo y la nota sale sin id (solo se usa el recuento).

### 2026-12-27 — Los paquetes comprueban la versión del binario

Al preparar la 0.2.0, Xcode reutilizó un objeto viejo y el primer binario de Mac decía 0.1.1, con `Info.plist` y `manifest.json`
ya en 0.2.0. Los dos scripts paran ahora si el binario no lleva la versión del proyecto; el de Mac mira cada arquitectura.
Probado en Windows con la dll buena y la de la 0.1.1, y el de Mac con el binario publicado, dos copias alteradas y un `lipo`
simulado. En un Mac no se ha ejecutado.

### 2026-12-27 — Publicada la 0.2.0

La primera con instalador de Mac, y con los arreglos de MIDI y de OSC. En Windows se probó en el OBS 33.0.3, no en el 32. En el
Mac, el `.pkg` se instaló por terminal; el bloqueo de macOS solo se vio con el paquete anterior. La subieron las dos sesiones a un
borrador, cada una sus archivos, y se publicó tras comprobar los cuatro SHA-256.

### 2026-12-27 — MIDI en Windows: reconectar un puerto y abrir cada uno por su lado

- **Aviso de Windows** (`midi_setup_win.cpp`): da la ruta del aparato, la misma que `DRV_QUERYDEVICEINTERFACE` da para cada
  puerto. Solo se reabre si es de un aparato MIDI; un pendrive o unos auriculares no cortan nada. Se recuerdan las rutas ya
  vistas porque, al reconectar, puede haber un momento en que el puerto no esté en la lista. Un controlador que no da
  ruta se queda con el número de puertos, como antes.
- **El aviso se cancela al cerrar** (`midi_setup_stop`): si no, Windows llamaría a una DLL ya descargada.
- **Cada puerto se abre por su lado**, de entrada y de salida, y el que falla se reintenta solo cada 1,5 s.
- **Dos destinos al mismo puerto lo comparten**: Windows no deja abrirlo dos veces en un programa, y el segundo no iba.
- **Medido** en el 33.0.3 portable con puertos virtuales: antes, ninguna reconexión se recuperaba; ahora, 75 de 75 al azar y
  cuatro pasadas completas, 0 fugas. Una primera versión, sin recordar rutas, dejó una vez el puerto sin abrir tras 16
  reconexiones seguidas; no se reprodujo, así que la causa no está confirmada.
- **En Mac** (sesión del Mac; macOS 26.6.2, Apple Silicon, OBS 32.2.2, puertos virtuales): compila en arm64 y x86_64, y pasan
  cue, disparador, dos destinos al mismo puerto y destino ausente. 40 reconexiones al azar con 6524 cues: vuelve siempre, 1,73 s
  en el peor caso, 0 fugas. No se probó un puerto que no abre: CoreMIDI los comparte.

### 2026-12-27 — El paso 5 del Mac, comprobado en Windows

En el 33.0.3 portable, con un puerto virtual de teVirtualMIDI propio, la 0.1.1 y la rama (a330977):

- **La rama no rompe nada**: suite `host` 3385 comprobaciones; cue y disparador MIDI, nombre con otra posición y cue OSC, bien.
  1114 cues MIDI enviadas con otro puerto entrando y saliendo: llegaron las 1114. Un OSC que el sistema rechaza ya da error.
  Cierre con 0 fugas.
- **Reconectar un puerto en uso lo deja muerto**, con los dos builds y con cualquier pausa (de 0,05 a 8 s), de entrada y de
  salida, y las cues no dan error. Mientras OBS lo tiene abierto, Windows lo sigue listando aunque ya no exista: el número
  de puertos no cambia y `rescan()` no hace nada. Otro programa sí lo abre al volver. Con un aparato USB no se ha probado.

### 2026-12-27 — Paso 6 en Mac: el instalador

`tools/package_plugin_mac.sh` deja en `dist/<fecha>/` un `.pkg` y un zip. Textos en `tools/macos`.

- **Sin contraseña**: el `.pkg` solo admite la carpeta del usuario (`enable_currentUserHome`). Instalado con `installer
  -target CurrentUserHomeDirectory`: sustituye la copia anterior entera, sin mezclar, y copia los 11 archivos de ejemplo.
  Que no pisa un show existente se probó con su script en una carpeta temporal.
- **No reubicable**: por defecto el instalador busca otra copia del mismo plugin en el disco, por ejemplo una apartada, y
  actualiza esa.
- **Los símbolos se quitan** (`strip -S`): el mapa de depuración nombra los objetos por su ruta en el equipo que compila.
  Hay que volver a firmar después.
- **Documentos pide permiso**: al abrir un show que está ahí, macOS pregunta si OBS puede leer la carpeta, y el hilo del
  motor espera en `open()` hasta que alguien responde. Mientras, la petición no contesta y OBS no termina de cerrarse
  («the buses were not released in time»). La guía lo explica; el código no se ha cambiado.
  Con el permiso dado, el show se abre en 0,02 s, sin cues rotas.
- **La ventana del instalador**, vista entera en inglés y la primera página en español. No pide elegir destino.
- **El bloqueo de macOS**, con una copia marcada como descargada (`com.apple.quarantine`), en macOS 26.6.2: la detiene, sale
  en Privacidad y seguridad con «Open Anyway» / «Abrir igualmente», y al permitirla el usuario se abre el instalador.
  Instalado desde su ventana, el plugin queda sin la marca y OBS lo carga; un archivo de ejemplo modificado antes se respetó.
- **El zip a mano**, marcado como descargado: la marca pasa a todos los archivos al descomprimir, las tres órdenes de
  `INSTALL.txt` la quitan y OBS carga el plugin. No se probó qué pasa si no se quita.
- **Capturas**: `tools/screenshots/stage_mac.py` prepara OBS con el show de demostración, mudo, y restaura la configuración.

### 2026-12-26 — Paso 5 en Mac: OSC, HTTP, MIDI y serie con puertos virtuales

Copia de `02-integraciones.spectra`, OBS 32.2.2 mudo. MIDI con puertos virtuales de CoreMIDI creados por otro proceso.

- **Un puerto MIDI podía ser otro**: RtMidi añade la posición al nombre en Windows y no en CoreMIDI. `match_midi_port` la
  quitaba igual, y con «Bus 1» ausente enviaba a «Bus 2». Fuera de Windows, ahora solo vale el nombre exacto, y dos puertos
  con el mismo nombre no se eligen al azar: la cue da error.
- **Desconectar y volver a conectar en menos de 1,5 s dejaba MIDI muerto**, sin error: el repaso solo comparaba el número de
  puertos. `midi_setup_mac.cpp` cuenta los avisos de CoreMIDI. En Windows sigue comparándose solo el número.
- **Dos hilos a la vez en `RealMidiSender`, en todas las plataformas**: `rescan()` va en el hilo de Qt y cerraba puertos
  mientras el motor enviaba. Visto con el thread sanitizer en `tools/midi_check`; resuelto con un mutex.
- **OSC callaba si el sistema no dejaba enviar**: sin permiso de red local para OBS, la cue acababa sin error y HTTP decía
  «Host unreachable». `OscSender::send` devuelve ahora el motivo.
- **Parar un programa de un plugin dejaba vivos a sus hijos**, incluso tras cerrar OBS. Ahora se termina el grupo entero.
- **Sin fallos**: tipos OSC, entrada OSC por local y por la IP del Mac, Learn (OSC, CC, PC), disparador de nota, feedback de
  pausa al conectar y al volver, HTTP con cinco métodos, 500, redirección y servidor ausente; lista de puertos serie, abrir,
  ocupado e inexistente; y con OBS matado de golpe, ningún proceso vivo.
- **Serie virtual**: los terminales virtuales no son `/dev/cu.*` y el panel no los admite, así que leer y escribir se prueba
  solo con `tools/posix_check`.
- **IAC Driver** (2026-12-27): su puerto se llama «IAC Driver Bus 1». Envío, disparador, Learn, puerto fuera y de vuelta, y
  fuera y de vuelta en el mismo repaso, bien. Al activarlo por programa, figuraba en línea sin pasar mensajes, tampoco sin
  OBS, hasta que el servidor MIDI de macOS se reinició solo al cerrarse OBS.
- **Panel por la IP del Mac**, abierto en el propio Mac: carga, PANIC responde y guardar da 403. Desde otro equipo, sin
  probar.
- **El puerto 9000**: es la entrada OSC de Spectra y el destino de la cue 1 del ejemplo. En Mac, otro programa no puede
  abrirlo a la vez salvo que lo pida. Está en el TODO, para la documentación de Mac.

### 2026-12-26 — Publicada la 0.1.1

Al día siguiente de la 0.1.0, porque en esa versión una cue de audio con fundido de entrada no sonaba. Lleva también la
opacidad corregida y el instalador, los ejemplos y el manual en español.

### 2026-12-26 — Los arreglos del Mac, comprobados en Windows

En el 33.0.3 portable, en mudo, con el build anterior (7153ae5) y el nuevo (bb69514), sobre el WAV del bus Main y capturas:

- **Los dos fallos estaban también en Windows.** Una cue con fundido de entrada de 2 s no sonaba en ningún momento, ni al
  acabar el fundido; ahora sube en 2 s y se queda en su nivel. Un blanco al 50 % daba 94; ahora 187. Al 100 % no cambia.
- **PANIC a mitad del fundido de entrada** baja desde el nivel que suena, sin salto.
- **El reloj no cambia en Windows**: `bus lead` como máximo -0,1 ms con los dos builds.
- Suite `host`: 3377 comprobaciones. `walk_tour.py`, 6 de 6 con los dos builds. Cierre con 0 fugas.
- **Con la 0.1.1 instalada por su setup**: en una cue de vídeo, un fundido de volumen a 0,25 y uno de opacidad a 0,5 llegan a
  su nivel y se quedan; las cues 16 a 18 hacen lo que dicen, y la 18 reparte 1, 0,5 y 0,25 entre Main, FX y Monitor.

### 2026-12-26 — La escucha en Mac y el fundido de los vídeos

- **Escucha**: buses al 10 %, monitorización en los altavoces del MacBook. El usuario oyó bien las cues 2, 3, 10 y 11, 12
  dos veces, 18, y la 18 con Main y FX silenciados. Los altavoces eran también la salida predeterminada del sistema, así
  que no se distingue si OBS usa el dispositivo elegido o el predeterminado.
- **Volumen de una cue de vídeo** tras el cambio a `fade_volume_to`, medido en mudo en el WAV del bus Main, con un tono fijo
  en una cue de tipo vídeo: fundido a 0,25 se queda en 0,25; opacidad a 0,5 lleva el volumen a 0,50; un fundido de salida o
  un PANIC a mitad de la entrada bajan desde 0,47 a 0,49, sin salto.

### 2026-12-26 — Qué se oye tras suspender el Mac

Con `medidas.spectra` abierto en OBS 32.2.2 y el Mac suspendido 957 s, sin altavoces, mirando la grabación de OBS.

- **Efecto**: cues lanzadas a los 2, 8, 15 y 25 s salen a los 23,1, 29,1, 36,1 y 46,1 s: 21,1 s tarde, sin recuperarse. Antes
  de suspender, el retraso era de 0,1 s. El Mac volvió a suspenderse durante la medida, unos 45 s después de empezar.
- **Causa**: al despertar, el bucle recupera de golpe los bloques de toda la suspensión, con sellos adelantados. OBS los
  encola hasta su tope por fuente (1000 bloques de 1024 muestras, 21,3 s a 48 kHz) y descarta el resto; desde ahí la cola
  sigue llena. Con una suspensión más corta, el retraso debería ser lo que durase; no se ha medido.
- **En Windows no debería pasar**: `steady_clock` y `os_gettime_ns()` leen el mismo contador. No se ha probado.
- **Arreglo**: `AudioClock::start()` lleva la rejilla con `now_`, la fuente del sello, y vuelve a preguntarle después de
  cada espera. Prueba en `test_audio_clock_grid.cpp`, con una fuente que se para 600 ms: antes, 604 ms de adelanto. En
  Windows las dos fuentes son la misma; falta pasar allí la suite.
- **Comprobado en Mac** con otra suspensión de 97 s, mismo show y misma medida: cues lanzadas a los 2, 8, 15, 25, 40 y 50 s
  salen con 0,03 a 0,05 s de retraso. `bus lead` máximo al cerrar: 0,0 ms. Sin altavoces: la monitorización no se ha medido.
- **Confirmación de la causa**: el OBS que quedó abierto con el plugin sin arreglar cerró con `bus lead` en 49.408 s, y
  `steady_clock` se había separado de `os_gettime_ns()` 49.408,6 s.

### 2026-12-26 — La opacidad se aplicaba dos veces

Salió al comparar píxeles en el Mac. El código es compartido y no depende del sistema; en Windows no se ha comprobado.

- **Causa**: el filtro de esquinas va en toda cue de vídeo e imagen, detrás del de opacidad. OBS le da la textura ya
  multiplicada por su transparencia, y él la mezclaba como si no lo estuviera y sin luz lineal. Al 50 %, un blanco salía en
  94 en vez de 188, y una imagen sobre sí misma se oscurecía (110 en vez de 128).
- **Arreglo**: mezcla `ONE, INVSRCALPHA` y `OBS_SOURCE_SRGB`, como hace el filtro de color de OBS. No hay prueba automática:
  la suite no tiene gráficos. Medido con capturas antes y después.
- **Un PNG blanco con alfa 128 sale en 128, y es lo normal**: la fuente de imagen de OBS multiplica el alfa sin luz lineal
  salvo que se active `linear_alpha`.
- **Geometría**: once casos (tres de ellos con esquinas, uno girado) coinciden con la calculada y no pintan nada fuera.
- **La cue 5 solo sigue a la 4 si la 4 se lanza con GO**: suelta va fuera de secuencia y no encadena.

### 2026-12-26 — El fundido de audio se multiplicaba por el volumen

Salió al medir en el Mac la cue 2 del recorrido, que duraba lo suyo y no sonaba. El código es compartido y no depende del
sistema; en Windows no se ha comprobado.

- **Causa**: `audio_cue.cpp` pone el volumen a 0 y arma el fundido de entrada. En `MediaPlayback` el fundido escribe el
  volumen; en `CueVoice` lo multiplicaba, y 0 por lo que sea es 0. Por lo mismo, un fundido desde 0,5 empezaba en 0,25, y al
  acabar uno sin parar la cue, el nivel volvía de golpe al de antes.
- **Por qué no lo vio la suite**: la prueba del fundido partía de volumen 1, donde multiplicar y sustituir dan lo mismo, y la
  de la cue de audio usa `MediaPlayback`.
- **Arreglo**: mientras dura, el fundido sustituye al volumen, y al terminar le deja su valor final. Tres pruebas en
  `test_cue_voice.cpp`, vistas fallar antes. Medido en OBS 32.2.2: la cue 2 sube en 2 s y baja en 1 s, y un fundido a 0,25 se
  queda en 0,25.
- **Un fundido que interrumpía a otro saltaba de nivel** (de 0,48 a 1,00 en uno de salida a mitad del de entrada; PANIC, el
  stop con fundido y la cue de control usan el mismo camino). `AudioPlayback::volume()` daba el destino del fundido en curso
  como si ya sonara. Ahora se pide `fade_volume_to` y la voz pone el punto de partida al recibirlo: el hilo del motor solo
  podría saberlo con un bloque de retraso. `volume()` se retiró por quedarse sin uso. Tres pruebas en `test_audio_cue.cpp`,
  sobre la cadena que usa el producto. Medido en OBS: PANIC en 0,49 baja desde 0,49.

### 2026-12-25 — El plugin compila y carga en macOS

Primera compilación en un Mac (Apple M5 Pro, macOS 26.6.2, Xcode 27.3, OBS 32.2.2). Lo que hubo que cambiar y por qué:

- **`IOSSIOSPEED` solo existe en los puertos del controlador serie de IOKit.** En un terminal virtual da `ENOTTY` y el
  puerto no abría; en ese caso la velocidad se pone con `tcsetattr`. En un puerto real (`/dev/cu.debug-console`) ya funcionaba.
- **La prueba POSIX daba por hecho el terminal virtual de Linux.** En macOS, `TIOCEXCL` no impide una segunda apertura en
  él, y lo escrito cuenta como pendiente hasta que el otro extremo lo lee. El `busy` se prueba en el puerto real y la
  prueba lee mientras escribe.
- **Qt 6.8.3 es anterior a las herramientas de Apple actuales.** `qyieldcpu.h` usa `__yield()` sin su cabecera (la pone
  `mac_prefix.h`), y su CMake pide enlazar `AGL`, que el SDK ya no trae (se quita en `host/CMakeLists.txt`).
- **El binario llevaba las rutas de `poc/.deps`** como sitio donde buscar Qt y FFmpeg: podía cargar un segundo Qt dentro
  de OBS. Ahora solo busca en los Frameworks de OBS.
- **La suite `host` da 3358 comprobaciones y no 3360**: el caso `COM3`/`com3` solo se compila en Windows y tiene 2.
- **El reloj de audio y la suspensión**: apareció en la línea `bus lead` del registro. `steady_clock` y `os_gettime_ns()`
  son el mismo reloj en Windows y no en macOS (`CLOCK_MONOTONIC_RAW` y `CLOCK_UPTIME_RAW`): se separan lo que dure la
  suspensión. Sin arreglar; está en el TODO.
- **Las capturas de la ventana de OBS salen con el panel vacío** si OBS está en otro escritorio de macOS. No es un fallo del
  panel: la página se ve por CDP (`--remote-debugging-port=9222`), y el usuario la usó ya acoplada.
- **Windows y Linux no cambian**: con esta rama, las cinco suites dan lo mismo en Windows, y el plugin carga en el 33.0.3
  portable, crea su registro y cierra con 0 fugas. En Linux (VM `arr`), `posix_check` pasa entero tres veces seguidas.

### 2026-12-24 — Sesión 140: auditoría y arreglo de lo que encontró

- **Learn dejaba los disparadores mudos** si se cerraba el panel que escuchaba: el armado no caducaba.
  Ahora vive 5 s desde el último `learn_poll`. Un disparador MIDI nuevo nacía en el canal 0, que el
  host nunca emite, así que no disparaba hasta cambiarlo.
- **Ajustes que solo estaban en `settings.json`** (fundido de PANIC, autosave, monitorización por
  defecto) y el puerto OSC tienen sitio en el panel. Los puertos conservan sus comandos propios,
  porque se aplican al reiniciar; los demás van por `set_app_settings` y en caliente.
- **Idiomas**: inglés y español, según el de OBS. El inglés es la base de toda traducción y lo que
  falte cae a él. Las etiquetas de los descriptores y del undo nacen en C++ en inglés y se traducen en
  el panel por clave (`i18n.mjs`); los errores del motor se quedan en inglés.
- **Teclado**: lo pulsable que no es `<button>` devuelve el foco tras un clic de ratón, porque Espacio
  es GO salvo con un control enfocado y la celda pulsada se habría comido el siguiente GO.
- **Un diálogo perdía el foco** al desaparecer el control enfocado (elegir en una lista con el ratón):
  Escape no lo cerraba. Lo recoge `modal.js` en el `body`, antes de los atajos globales, para que ese
  mismo Escape no llegue a ser PANIC.
- **El `<title>` del panel sigue siendo «Spectra»**: 18 herramientas de `tools/` lo buscan por ahí.
- **Las sondas offline fallaban a ratos** porque tras `Page.reload` encontraban las filas del documento
  viejo. Corregido en 45. `dev_server` sirve ahora `/api/peaks`, y las del waveform vuelven a medir algo.
- **El paquete no llevaba la licencia** ni la de terceros; van en `data\`, la única carpeta que
  recibe todo tipo de instalación.

- **Probado en OBS 33.0.3 portable** (copiando los archivos, sin el setup): panel, dock y hotkeys en
  español, panel en inglés al cambiar OBS; fundido de PANIC a 0,5 / 3 / 0 s sin reiniciar, autoguardado
  a los 5 s, los ajustes sobreviven al reinicio; Learn por OSC desde el panel, y los disparadores
  vuelven tras 5 s sin sondeo. `walk_tour` 6/6 y `smoke_dialog_answers` en verde.
- **OBS se caía al cerrarse con un show abierto** (`0xC0000005` en `obs.dll`, `copy_audio_data`), también
  con el build del 2026-11-25. Aquí se había anotado un cierre limpio sin mirar el código de salida.
  `obs_shutdown()` retira el audio antes de descargar los módulos, y todo se soltaba en
  `obs_module_unload`: el reloj seguía entregando bloques, y también el media source de cada cue de
  vídeo viva. Ahora se suelta todo en `OBS_FRONTEND_EVENT_EXIT`. Parar solo el reloj no bastaba.
- **Quitar un bus, una voz o un miembro liberaba memoria que el bloque en curso podía estar leyendo.**
  `remove_*` espera ahora a que ese bloque acabe; el render sigue sin esperar a nadie.
  `test_audio_clock_retire.cpp` falla con el código anterior.
- **`obs_session.close()` anota el código de salida**, y las herramientas que abren OBS fallan si no es 0.
- **Cierres de hasta 86 s: es OBS con la máquina cargada, no Spectra.** El hilo principal espera en el
  `obs_module_unload` de obs-browser a que terminen los procesos de CEF. Medido en el portable: libre, 8 de 8 en
  unos 2 s; procesador saturado, 10 de 10 entre 26 y 105 s; disco saturado, 8 de 8 entre 21 y 35 s. **Sin Spectra**, con un
  dock de navegador vacío: libre, 4 de 4 en 2 s; saturado, 7 de 7 entre 34 y 57 s. No eran descargas de
  Chromium (dos horas antes de la racha). Cerrar antes el navegador del panel no lo cambia y se queda
  porque es el orden correcto. Una vez OBS salió con `0xffff7003`; eso sigue sin explicar.
- **Instalado en el OBS 33.0.1 de Steam** con su setup: tres sesiones, `walk_tour` 6/6 y cierre a 0 con
  tres cues vivas en cada una. El build final, con 300 saltos seguidos sobre una cue de audio
  viva por sesión, igual.
- **El salto de posición podía leer el audio a la vez que el reloj**: `CueVoice::render()` miraba la
  suspensión antes de anunciar que estaba leyendo. Reproducido con un test (entre 181 y 452 veces de cada 200.000);
  ahora cada lado anuncia lo suyo antes de mirar lo del otro, en orden total (`seq_cst`).
- **En modo seguro (`/?safe=1`) no se podía apagar un plugin**: el interruptor seguía a lo que corre, y ahí
  no corre nada, así que solo ofrecía activar. Igual con un plugin que falla al arrancar. Ahora sigue a
  lo activado. Lo tapaba una sonda desfasada.
- **Las barras de desplazamiento salían blancas** en todo el panel: faltaba `color-scheme: dark`.
- **16 sondas offline puestas al día**; ninguna sobraba. Lo que habían dejado de encontrar: destinos, feedback y
  disparadores viven en Ajustes, el inspector envía `edit_cues`, el volumen va en `automation`, y un
  `select` de otro cliente no cambia la selección del panel. Cinco sondas de arrastre soltaban en el
  mismo instante de pulsar, y el `select` y la edición podían llegar cambiados de orden.
- **Learn por MIDI, probado en el OBS de Steam** con un puerto loopMIDI: nota, CC y cambio de programa, y la
  nota aprendida dispara GO. Sale del TODO sin haber enchufado un controlador: para el plugin es otro
  puerto MIDI de Windows.
- **Desinstalar y reinstalar con los dos formatos, en Steam**: no queda carpeta ni entrada en Windows, y
  configuración, shows de ejemplo y otros plugins siguen idénticos por hash. OBS arranca bien sin el plugin.
- **Accesibilidad, por el árbol de Chromium y no con NVDA**: ningún control sin nombre en Ajustes, inspector,
  waveform, timeline, warp y barra lateral, con los dos shows de ejemplo. Dice qué recibe un lector, no
  cómo suena.
- **Modo seguro, probado dentro de OBS** (portable) con un plugin que corre y otro que falla al arrancar. El
  OBS 33 lee `plugins\spectra-cue-obs\data`: al copiar a mano hay que actualizar esa y la de 32.
- **Un show guardado perdía su puerto MIDI de salida** cuando Windows cambiaba el número que RtMidi pone al
  final del nombre (`loopMIDI Port 1`): se exigía el nombre exacto. Ahora gana el exacto, luego se ignora el número, y con
  dos iguales no se adivina (`midi_port_match`). Salió al hacer las capturas. Probado en el portable con el puerto en
  bucle: tres cues enviadas, tres notas recibidas por Learn.
- **Las capturas de la documentación se generan** (`tools/screenshots`) con un show inventado y material hecho por
  código, para que no haya derechos de nadie ni datos de este equipo. Hacerlas destapó tres defectos del
  panel: envíos tapados en el inspector, filas de buses que no cabían y botones sin estilo.
- **Cambiar de colección de escenas con un show abierto cerraba OBS.** Los buses son fuentes públicas y Spectra solo
  las soltaba al salir; OBS, si al vaciar la colección queda alguna, muestra un error y se cierra
  (`OBSBasic::ClearSceneData`, 33.0.3). Ahora las suelta en `SCENE_COLLECTION_CLEANUP`, tras cortar las cues y
  guardar los niveles en el show, y las rehace en `SCENE_COLLECTION_CHANGED`. Reproducido con el build anterior y probado en
  el portable: tres cambios seguidos, el volumen movido en el mezclador se conserva y GO vuelve a sonar.
  La pista llevaba días en el registro de cada cierre: «Not all sources were cleared».
- **Los tests llevaban las direcciones reales de este PC** (red local y Tailscale); cambiadas por otras de ejemplo.
  Siguen en el historial de git.
- **La guía de instalación lleva capturas del instalador**, tomadas recorriéndolo y cancelando
  (`tools/screenshots/installer.py`), y el `README.md` una animación. El aviso de SmartScreen va solo en texto: este
  Windows lo muestra en español y el manual está en inglés.
- **macOS, paso 1**: el código que depende del sistema va aparte (puerto serie y procesos hijos). En Windows, igual que
  antes: 41 de 41 en `smoke_serial_live` sobre com0com, y al matar OBS se va el proceso hijo. Tres comprobaciones de ese smoke
  esperaban la escritura bloqueante que ya no existe; puestas al día.
- **La parte POSIX se probó en Linux** porque aún no hay sesión en un Mac, y encontró un fallo: `poll` da por
  escribible una línea parada por control de flujo, y el límite de tiempo solo se miraba cuando decía que no. `core` y
  `host` se compilaron por primera vez fuera de Windows; los tests del puerto serie daban por hechos los nombres `COM`.
- **La API de plugins nombraba las funciones de cada capacidad sin decir sus argumentos ni sus eventos**; escritos leyendo
  el código de cada una.
- **Publicada la 0.1.0** (2026-12-25): repo público y release con instalador y zip. Se mantuvo el historial sin
  reescribir y los documentos internos en español. El `.dll` llevaba dentro la ruta de este PC a su `.pdb`: ahora
  `/PDBALTPATH` deja solo el nombre, y el manifiesto lleva las `urls` que lee el gestor de plugins de OBS.
- **Manual en español**, después de publicar. Capturas propias, con OBS, el panel y la obra de ejemplo («El faro») en
  español.
- **Shows de ejemplo en español**: `01-recorrido` y `02-integraciones`. Se generan de los ingleses cambiando solo los
  nombres, y un test comprueba que no difieren en nada más. No van en la 0.1.0: entran en la próxima versión.
- **Instalador en español**, con sus dos capturas. Recorrido e instalado en el 33.0.3 portable en los dos idiomas; el modo
  «OBS instalado» no se ha recorrido en español. De paso, dos fallos que la 0.1.0 publicada tiene: la página final salía con
  el texto genérico de Inno (se sobrescribía `FinishedLabel`, que solo sale si hay accesos directos) y el resumen previo cortaba
  una línea.

### 2026-11-25 — Sesión 139: el smoke-plugin no estaba perdido, y el dock pasa a «Spectra Cue»

- **El fixture `smoke-plugin` existía**: s86 lo archivó al cerrar la fase 4 en
  `.archive/deploy-backups/2026-08-05-plugins-phase4/smoke-plugin/`, que `.gitignore` excluye
  (`.archive/*`). Por eso s138 no lo encontró y lo dio por no versionado. Copiado sin su `data.json`
  a `tools/debug/fixtures/smoke-plugin/`, junto a `smoke5-plugin` y `serial-live-plugin`. No hubo que
  reconstruirlo.
- **Etiqueta del dock**: «Spectra» → «Spectra Cue» (`plugin_main.cpp:506`), por el Pattern de
  nombres. El id `spectra_dock` y el `<title>` del panel, que es lo que buscan las sondas CDP, no
  cambian.
- **Limpieza tras el renombrado**: borrados `.archive/builds-pre-rename-2026-11-13/` (2,26 GB, no
  los 726 MB que se apuntaron en s138, que eran solo `host-build-plugin`; build regenerable) y
  `plugin_config\spectra-obs\` (verificado antes por hash: 376 de 377 archivos idénticos en
  `spectra-cue-obs`; el que faltaba era un log de 0 bytes). **`dist\spectra-obs-*` se conserva**:
  22 MB, y es lo que se entregó en septiembre, con el instalador del 2026-09-27.
- **Sondas en vivo, en verde** contra el OBS 32.2.2 de Steam con el build del 2026-11-25, instalado
  con su setup: `smoke_plugins_phase3.py` 15/15 (en s138 fallaba siempre en «the second panel
  sees the plugin too»), `smoke_plugins_phase4.py` 21/21 (aquí ponía 23/23: mal contado, el script
  tiene 21 comprobaciones), `smoke_phase4_regressions.py` 11/11.
  Al acabar: carpeta de plugins y `settings.json` del usuario restaurados, destino de prueba
  quitado del show, escena de programa devuelta a la guardada y OBS cerrado limpio (0 leaks).
- **El despliegue a mano falló por permisos**: desde el instalador, la carpeta de `ProgramData`
  solo admite escritura de administrador. Anotado en `docs/build-notes.md`.
- **OBS 33.0.3 portable** (zip oficial, SHA-256 de GitHub verificado). Lo que vale para el diseño:
  - El zip trae `bin`, `core` y `data`, y **ya no trae `obs-plugins`**. Notas de la 33.0: los
    plugins propios van a `core`. Según la KB `legacy-plugin-locations`: el formato nuevo es
    `<OBS>\plugins\<p>\<p>.dll` + `data\` en portable, y `ProgramData\obs-studio\plugins\<p>\<p>.dll`
    + `data\` instalado; se prueba primero el nuevo y, si carga, se omite la copia legacy; la
    portable no lee `ProgramData`; el formato legacy carga hasta al menos la 34.0, prevista hacia
    agosto de 2027.
  - **El setup actual en modo Portable**: escribe `obs-plugins\64bit\` + `data\obs-plugins\`
    (creando `obs-plugins`), no registra nada en Windows (era lo que faltaba por probar del modo
    portable) y el plugin carga **marcado Legacy** en el Plugin Manager. Panel bajo CEF
    150.0.7871.287 sin excepciones; `smoke_plugins_phase3.py` 15/15.
  - **Formato nuevo, movido a mano**: carga **sin marca Legacy** (visto por el usuario), encuentra
    `data\ui`, y pasan `smoke_plugins_phase3.py` 15/15, `smoke_plugins_phase4.py` 21/21 (corregido),
    `smoke_phase4_regressions.py` 11/11 y `smoke_phase5.py` 34/34 (todas las del script).
  - `plugin_manager\modules.json` guarda el módulo con `display_name`, `id` y `version` vacíos.
  - Sin probar: si OBS 32 lee el formato nuevo, y el shader de corner pin en la ruta nueva
    (ninguna sonda crea una fuente `spectra_cornerpin`).
  - Las sondas que leen `plugin_config` (phase3, phase4, phase5) toman la ruta de
    `SPECTRA_PLUGIN_CONFIG`; por defecto, la de `APPDATA`, como antes.
  - **OBS 32 no lee el formato nuevo**, según su código (32.2.2): instalado busca solo
    `ProgramData\obs-studio\plugins\%module%\bin\64bit` con `data` al lado
    (`frontend/widgets/OBSBasic.cpp:149-180`), y en portable solo `<OBS>\obs-plugins\64bit` +
    `data\obs-plugins\%module%` (`libobs/obs-windows.c:37-39`), porque `AddExtraModulePaths` sale
    antes en modo portable.
  - **OBS 33 con las dos copias carga una sola**, medido: `Skipping legacy plugin 'spectra-cue-obs'
    at '../../obs-plugins/64bit/spectra-cue-obs.dll', already loaded from
    '../../plugins/spectra-cue-obs/spectra-cue-obs.dll'`.
  - **Metadatos del Plugin Manager**: OBS 33 los lee de `<data>\manifest.json`
    (`libobs/obs-module.c:101`, 33.0.3): `display_name`, `id`, `version`, `os_arch`, `name`,
    `description`, `long_description`, `urls.{repository,website,support}`, `has_banner`,
    `has_icon`. No está en la documentación ni en `obs-plugintemplate`. Si el archivo existe sin
    `display_name`, el nombre sale vacío en vez del de `obs_module_name` (`obs-module.c:270`).
  - **Corner pin en el formato nuevo**: el filtro se añade sin error en el log y el `.effect` está en
    `data\shaders\`. No es prueba total: sin archivo, `cp_render` deja pasar la imagen sin avisar
    (`real_obs_backend.cpp:276`); `ui\` y el shader se resuelven con el mismo `obs_module_file`.
- **Instalador para OBS 33, diseño aprobado por el usuario e implementado**: el paquete lleva el dll
  en la raíz y en `bin\64bit` con un `data\` compartido y un `data\manifest.json` generado
  (`display_name` «Spectra Cue», elegido por el usuario; sin `urls` mientras el repo sea privado).
  En portable se escriben siempre los dos formatos (decisión del usuario: actualizar esa OBS de 32 a
  33 no rompe nada). Verificado: en el 33.0.3 portable, instalación limpia con el setup, carga el
  formato nuevo, salta el legacy, el Plugin Manager recibe «Spectra Cue» 0.1.0, y pasan phase3
  15/15, phase4 21/21, regresiones 11/11 y phase5 34/34. En el OBS 32.2.2 de Steam, modo instalado:
  carga una vez, desde `bin\64bit` (ruta leída de los módulos del proceso), y el panel pinta sin
  excepciones. Cierra el TODO «OBS 33».

### 2026-11-13 — Sesión 138: el nombre del proyecto

El proyecto tenía cinco nombres a la vez: carpeta `plugin spectra v0`, repo y dll `spectra-obs`,
instalador «Spectra for OBS», «Spectra Cue (plugin OBS)» en el plan del ecosistema y «Spectra» en
el dock. Se fijó la jerarquía: Spectra (suite) > Spectra Cue (la pieza) > Spectra Cue OBS (la
pieza dentro de OBS), con `spectra-cue-obs` como nombre técnico.

- **El nombre del dll lo decide todo**: OBS carga cada `bin\64bit\*.dll` que encuentra y deriva de
  él la ruta de datos (`obs_module_config_path`). Cambiarlo deja la copia vieja cargando como
  segundo plugin (dock duplicado, OBS colgado) y los datos del usuario en la carpeta antigua. Por
  eso el instalador borra `spectra-obs` en los dos modos y la copia de datos es manual.
- Sin tocar: el historial narrado, los planes y las notas de smoke, que dicen lo que se llamaba
  entonces.
- **Hecho y probado en el OBS de Steam de esta máquina**: target, instalador (con el borrado de
  `spectra-obs`), scripts, docs, capturas, repo de GitHub y carpeta renombrados. Las carpetas de
  build guardaban la ruta vieja en la caché de CMake: se movieron a
  `.archive/builds-pre-rename-2026-11-13/` y se reconfiguraron (core 261 casos, host 656, verdes).
  Los datos de `plugin_config` se copiaron a mano (376 archivos, bytes idénticos). OBS carga
  `spectra-cue-obs.dll` una vez, sin segundo plugin; el log y los datos van a
  `plugin_config\spectra-cue-obs\`, el bridge responde y un GO de audio suena. `smoke_phase5.py`
  35/35. `smoke_plugins_phase3.py` 13/14: el fallo es una carrera del propio script (con 4 s de
  espera pasa). `smoke_plugins_phase4.py` no se pudo valorar: falta su fixture `smoke-plugin`.
- **Revisión de pendientes (misma sesión)**: el «Formato bundle de OBS 33» salió de Aparcado porque
  su condición («cuando salga estable») se cumplió: OBS 33.0.0 salió el 2026-10-23. Lo investigado:
  - **FFmpeg no repite lo de la 32.1.1.** OBS 33 retira FFmpeg 6.x y 7.x, y sus deps de 2026-06-25
    traen FFmpeg 8.1.2. `obs-deps-2026-07-15`, con el que se compila aquí, trae `n8.1.2` con
    `avformat-62`, `avcodec-62`, `avutil-60` y `swresample-6`, las mismas DLL que el OBS 32.2.2
    instalado. No se ha confirmado la versión de deps de la 33.0 concreta.
  - **El panel CEF no cambia de interfaz.** `host/src/browser-panel.hpp` es idéntico, salvo las
    llaves de los `if`, al de `obs-browser` en `master`; lo que sí cambia es CEF, de 127 a 150.
  - **APIs que 33 rompe**: `gs_image_file` (libnsgif 1.0.0), que el plugin no usa. La API de
    `monitoring_type`, que sí se usa, figura como obsoleta pero sigue presente.
  - **Layout**: `plugins\<nombre>\<nombre>.dll` con `data\` al lado, y OBS lo busca primero y
    omite la copia legacy si ya cargó. El legacy carga hasta al menos OBS 34. La documentación no
    dice si OBS 32 lee el layout nuevo: sin comprobar.
- **Dos pendientes estaban mal planteados**: el título de `index.html` y la etiqueta del dock son
  cadenas distintas, y las sondas CDP solo dependen de la primera; y la batida de comentarios pasó
  a Aparcado tras dos tandas completas sin relleno que cortar. «Nombres de `spectra-core` y
  `spectra-host`» entró en Aparcado, sin colisión real hasta que se abra el draft del Core del
  ecosistema.

### 2026-09-27 — Sesión 137: un instalador para Windows

Petición: facilitar la instalación con un instalador, como hacen otros plugins de OBS.

- **La plantilla oficial no lo trae en Windows**: `obs-plugintemplate` saca instalador `.pkg` en
  macOS y solo zip en Windows (`Package-Windows.ps1`, y la copia de `poc/` igual). Inno Setup
  6.7.3 instalado con winget, para el usuario (`%LOCALAPPDATA%\Programs\Inno Setup 6`).
- **Decisiones del usuario**: OBS anterior a 32.1.1 o no encontrado → avisar y dejar seguir (OBS
  se actualiza mucho y no toda versión nueva rompe); copia duplicada en `plugins\` → avisar con No
  por defecto, sin tocar la otra carpeta; desinstalar deja las shows; avisar si ya hay una versión
  instalada; una página que explique qué se instala y dónde.
- **El OBS de Steam de este equipo escribe `HKLM\SOFTWARE\OBS Studio`** (default = carpeta de
  Steam), y `obs64.exe` informa 32.2.2.0: la comprobación de versión funciona con Steam.
- **Verificado aquí**: instalación sobre la copia manual (71 archivos idénticos por hash al paquete,
  más `unins000.*`), actualización encima, OBS carga `spectra host loaded (version 0.1.0)`,
  desinstalación. El usuario vio la página de información y el aviso de versión existente.
- **La primera desinstalación dejó `spectra-obs\` vacía**: Inno solo borra las carpetas que creó, y
  esta venía de la instalación manual. Arreglado con `[UninstallDelete] dirifempty`; verificado.
- **Visto en el log, ajeno al instalador**: `Failed to load 'es-ES' text for module:
  'spectra-obs.dll'` — solo se empaqueta `en-US.ini`, y OBS está en español.
- **`INSTALL.txt` decía que una OBS portable lee `ProgramData`, y era falso**: en 32.1.1
  `AddExtraModulePaths` hace `if (portable_mode) return;` antes de añadir esa ruta, y solo quedan
  las de libobs bajo su carpeta (`obs-plugins\64bit`, `data\obs-plugins\<módulo>`). Corregido ahí
  y en el instalador. Verificado: OBS 32.2.2 portable (zip oficial, `portable_mode.txt`) carga el
  plugin en esa estructura — `Portable mode: true`, `spectra host loaded`.
- **El instalador pregunta en qué OBS** (decisión del usuario: soportar instalado y portable, 33
  cuando salga). Hubo una variante con dos AppId, una portable a la vez y desinstalación previa,
  que pasó sus pruebas con log de Inno; **se descartó** porque una portable no debe dejar rastro
  en Windows. Queda portable sin registro. La primera ejecución de aquella variante dio un
  resultado sin explicar (instalación en modo instalado y una portable desinstalada), sin log;
  las repeticiones con log salieron bien.
- **Verificado con la versión final**: modo instalado con aviso de reemplazo, desinstalador y
  entrada de registro. El modo portable sin registro no se probó.

### Cerrados hasta la sesión 136 (salieron del TODO de state.md el 2026-11-12)

El housekeeping para publicar en GitHub, s136: **cerrado**. El repo privado existe y está empujado,
y de HEAD salieron el email personal, las rutas absolutas de las siete sondas y dos fixtures de
prueba. Alcance fijado por el usuario: el registro interno y `poc/` se quedan, el historial no se
reescribe. Detalle en History.

El multi-edit por intersección, s133: **cerrado**. Lo implementó s132 después de su propio cierre
sin registrarlo, y s133 lo probó en las tres capas (módulos, sonda offline, smoke en vivo dentro de
OBS) y lo desplegó. La intersección va por `key` + `kind` + `extra`, con la misma regla escrita dos
veces — `commonProperties` en la UI y `shared_param_keys` en el bridge, porque el bridge es público.
`params` entero sigue rechazado en mezcla: reemplaza la sección y ninguna regla por clave lo hace
seguro. Detalle en History.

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
decisión y sus números ya están en History s114 y en `docs/archive/poc-resultados.md`, y no necesita un TODO.
**Familia action/integration de QLab y multi-surface se quedan.** Thumbnails de vídeo se queda: es
feature, no deuda. **Precomputar peaks al importar, fuera**: optimización sin síntoma medido —
ninguna sesión ha registrado lentitud ahí, y hoy se calculan bajo demanda (`peaks_service.h`), con
caché solo de metadatos en la UI. Multi-edit por intersección sube a frente activo.

### Históricos anteriores a la sesión 137, archivados

Sesiones 1-77 (2026-07-01 a 2026-07-31) en `.archive/state-history-2026-07.md`.
Sesiones 78-107 (2026-08-01 a 2026-08-15) en `.archive/state-history-2026-08.md`.
Sesiones 108-119 (2026-08-16 a 2026-08-19) en `.archive/state-history-2026-08b.md`.
Sesiones 120-132 (2026-08-20 a 2026-08-23) en `.archive/state-history-2026-08c.md`.
Sesiones 133-136 (2026-09-01 a 2026-09-06) en `.archive/state-history-2026-09.md`.
