---
created: 2026-07-01
last_updated: 2026-09-08 (sesión 136)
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

- [ ] **El paquete, instalado en una máquina ajena** (decidido en s136 como lo siguiente que mueve
  la app). El zip existe y está verificado aquí: `dist\spectra-obs-2026-09-06.zip`, 1,74 MB, 80
  archivos, con `INSTALL.txt` y los dos shows dentro. Falta que alguien lo instale siguiendo ese
  `INSTALL.txt` tal cual, **sin corregirlo sobre la marcha**, en un OBS que no sea el de Steam de
  este equipo. Lo que falle ahí es la lista de trabajo. Requisito de la máquina destino: OBS
  32.1.1 o superior (`docs/build-notes.md`); por debajo el dll no carga y el único rastro es
  `LoadLibrary failed ... (126)` en el log de OBS.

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
  **Alcance remedido en s134** (clasificador línea a línea, no grep; no distingue un `//` dentro de
  una cadena). Por directorio, archivos / líneas de comentario: `core/src` 9/105, `core/include`
  14/237, `core/tests` 40/156, `host/src` 83/1102, `host/include` 72/985, `host/data/ui` 102/1198,
  `host/tests` 80/736, `tools/debug` 80/1734, `examples` 3/48.
  **`tools/debug` son 80 archivos, no 248**: los otros 168 son perfiles de Chrome de las sondas CDP
  (`cdp_profile*/Default/Extensions/`), código ajeno y ya en `.gitignore`. Fuera de la batida.
  **`core/src` y `core/include` HECHOS s99**: los "23 archivos" de s99 son exactamente esos dos
  (9 + 14). **La calidad era alta y no hubo relleno que cortar**: lo que apareció fueron referencias
  que ya no resuelven. Desde ese corte (`29b74c2`) solo han cambiado `engine_thread.h` y
  `engine_thread.cpp`; reverificar esos dos, no los 23.
  **`core/tests` no se leyó nunca** pese a estar en el alcance: 40 archivos / 156 líneas.
  **`host/include` HECHO s134**: 72 archivos leídos, 12 cortes en 11. **Relleno: cero, otra vez.**
  Lo que hay es comentario que envejece — 3 afirmaciones falsas verificadas contra el código,
  2 bloques pegados al símbolo que no describen, 3 referencias que no resuelven, 3 promesas de
  futuro ya cumplidas o sin origen, 4 de forma. Detalle en History s134.
  **Queda por leer: 388 archivos / 4.974 líneas** — `host/data/ui` (102), `host/src` (83),
  `tools/debug` (80) + `examples` (3), `host/tests` (80) + `core/tests` (40). Orden propuesto por
  densidad, ese mismo. De paso, en `host` las 17 referencias `spec 2026-MM-DD` **resuelven todas**
  (verificado s99) y "cart" está a cero en todo el árbol.

### Abierto — aparcado

- [ ] **CI en GitHub Actions — aparcado con razón** (s136). Cubriría UI (295 tests) y shot-log (6)
  sin dependencias, y `core`, que se configura sin prefijo (`tools/run_tests.ps1:50`). `host` y
  `bench` quedan fuera mientras dependan de `poc/.deps`, 3,7 GB sin versionar; sin ellos las
  piezas tras `SPECTRA_HAVE_FFMPEG` salen del build **sin avisar** y el verde mentiría. No es lo
  que más mueve la app: no toca el camino real (OBS vivo, CEF, dock, puerto).

- [ ] Diferido del editor de audio, grupo C: **(4) thumbnails de vídeo**. Verificado en s131 que
  sigue sin existir — los únicos `thumb` del árbol son el pulgar del scroll del waveform. Feature,
  no deuda. Los otros cinco del grupo se cerraron entre s56 y s70
- [ ] **Familia action/integration restante de QLab** (`investigacion-hallazgos-3.md` §E/F, solapa
  §7/Plan 4): Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo. Paraguas, sin priorizar
- [ ] **Multi-surface — IDEA PARADA** (`investigacion-hallazgos-3.md` §D): mismo vídeo en N geometrías
  independientes. Viable pero rompe "1 cue = 1 geometría" y es de nicho. Retomar solo ante necesidad
  real (decisión s62). **Multi-device DESCARTADO** (OBS ya es la capa de salida)

### Cerrado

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

Solo la sesión en curso. Todo lo anterior, archivado:
Sesiones 1-77 (2026-07-01 a 2026-07-31) en `.archive/state-history-2026-07.md`.
Sesiones 78-107 (2026-08-01 a 2026-08-15) en `.archive/state-history-2026-08.md`.
Sesiones 108-119 (2026-08-16 a 2026-08-19) en `.archive/state-history-2026-08b.md`.
Sesiones 120-132 (2026-08-20 a 2026-08-23) en `.archive/state-history-2026-08c.md`.
Sesiones 133-135 (2026-09-01 a 2026-09-05) en `.archive/state-history-2026-09.md`.

### 2026-09-06 — Sesión 136: el repo sale de esta máquina

Petición: housekeeping para publicar el repo en GitHub, privado por ahora. El alcance lo fijó el
usuario sobre el inventario: el registro interno se queda (`state.md`, `.archive/`,
`docs/superpowers/`, `docs/`), `poc/` se queda, y el historial no se reescribe.

- **Publicado**: `https://github.com/memoriainfinita/spectra-obs`, privado, rama por defecto
  `master`, topics `obs-studio` `obs-plugin` `show-control` `cpp`. `qlab` se dejó fuera a
  propósito: el README ya dice "in the spirit of QLab", y como etiqueta invita a confusión de
  marca. 1064 commits empujados, `HEAD` local idéntico a `origin/master` (`3c537ec`).
- **Las siete sondas no corrían en un clon**: las 5 de `tools/debug` y las 2 de `poc/tools`
  llevaban escrita a mano la ruta absoluta de este checkout, y las de `poc/tools` además metían
  `tools/debug` en `sys.path` por ruta absoluta. Derivan la raíz de `__file__` (`parents[2]`, que
  es la raíz desde las dos ubicaciones); verificado que resuelve al show y a `tools/debug`, y las
  siete compilan. No era solo privacidad: era un defecto.
- **Identidad personal fuera de HEAD**: el email en `poc/buildspec.json` y en la cabecera de
  copyright de `poc/src/plugin-main.cpp` pasa al noreply de GitHub; la ruta absoluta a un mp3
  personal, escrita dos veces en ese mismo archivo, pasa a la constante `kBusMusicFile` con
  placeholder; el fixture `C:/Users/mykl/Videos/...` de `host/tests/test_obs_capability.cpp`, en
  sus dos apariciones, pasa a `C:/recordings/...`. El `website` del buildspec seguía siendo
  `https://example.com`, de la plantilla.
- **Se quedan con rutas personales, por decisión**: los cuatro `.md` de registro — tres de
  `.archive/` y el plan `2026-08-15-own-audio-decoder-poc.md`. Reescribir un registro ya ejecutado
  lo falsea, y no exponen más que el usuario `mykl`, que está en la autoría de los 1063 commits.
- **El primer recuento de finales de línea era falso**: los "177 archivos con CRLF" salieron de un
  `git grep`, que mira el árbol de trabajo y no el índice. Medido con `git ls-files --eol`, el
  índice es **867 LF, 0 CRLF, 0 mixed**, más 17 binarios y 4 vacíos. Por eso el `.gitattributes`
  nuevo (`text=auto`; `.ps1/.bat/.cmd` CRLF; `.sh/.zsh` LF; wav/mp4/png binarios) **no renormalizó
  nada**: `git add --renormalize .` no tocó un solo archivo. Los 3 `mixed` que sí existen
  (`tools/audio_bench/*.py`) lo son solo en el árbol de trabajo.
- **`user.email` del repo** al noreply, para que los commits futuros enlacen con el perfil. Los
  1055 anteriores, como `mykl@scriptorium.local`, se quedan: corregirlos exigía reescribir 1063
  commits y ni así borraba el email del contenido de `poc/`.
- **`poc/.github` (34 archivos) no se ejecuta**: Actions solo lee el `.github/` de la raíz, y en la
  raíz no hay ninguno.
- **La suite entera en verde**, que no se corría desde s134: core 969 assertions / 261 casos, host
  3257 con el único rojo del test invertido del empalme de s129, ui 295, shot-log 6, bench 303.
  `tools/run_tests.ps1`, exit 0.
- **El zip vuelve, y la causa de s135 era ajena al archivo**: el usuario identificó en s136 el
  error al abrirlo como cosa del Explorador de Windows, no del `.zip`. La hipótesis del marcador
  de OneDrive queda descartada. El script deja ahora las dos salidas, carpeta y `.zip` al lado, y
  renombra el zip anterior del mismo día en vez de pisarlo. Verificado sobre el producido: 83
  entradas, una sola raíz `spectra-obs-<fecha>/` con `INSTALL.txt`, `example-shows/` y
  `spectra-obs/` dentro, `testzip` limpio, 1,74 MB.
- **El guardián del dll obsoleto daba falso positivo**: barría `core` y `host` enteros, y `tests/`
  no entra en el dll (`host/CMakeLists.txt:201` lista `src/`, `include/`, `third_party/rtmidi` y
  `spectra-core`). Un cambio en un test bloqueaba el empaquetado con el dll al día, y hoy pasó con
  `test_obs_capability.cpp`. Excluido `	ests\` del cálculo; `third_party` se queda dentro, que
  `RtMidi.cpp` sí entra.
- **Sin hacer**: las tandas 2-5 de la batida de comentarios, intactas.
