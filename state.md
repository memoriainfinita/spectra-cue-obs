---
created: 2026-07-01
last_updated: 2026-09-27 (sesión 137)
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

- [ ] **El instalador, en una máquina ajena** (s137). `dist\spectra-obs-setup-2026-09-27.exe`
  (`tools\installer.iss`, ver `docs/build-notes.md`), verificado aquí en instalación limpia,
  actualización y desinstalación. Falta instalarlo en un OBS que no sea el de Steam de este
  equipo; lo que falle ahí es la lista de trabajo. El zip lo prueba el usuario.
  **Modo portable sin registro, sin probar**: comprobar en el primer uso real que no aparece nada
  en Aplicaciones de Windows (`Uninstallable=not IsPortable`).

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

- [ ] **Formato bundle de OBS 33**, cuando salga estable (decisión s137: 32 por ahora). En 33 los
  plugins de Windows van en `plugins\<nombre>\<nombre>.dll` con `data\` al lado; el formato actual
  sigue cargando pero marcado como Legacy (PR obsproject/obs-studio#13594, presente en
  33.0.0-beta4). El plugin localiza sus datos con `obs_module_file`, así que el cambio es de
  empaquetado e instalador, no de código.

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
Sesiones 133-136 (2026-09-01 a 2026-09-06) en `.archive/state-history-2026-09.md`.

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
