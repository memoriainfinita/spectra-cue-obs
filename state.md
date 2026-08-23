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

Solo la sesión en curso. Todo lo anterior, archivado:
Sesiones 1-77 (2026-07-01 a 2026-07-31) en `.archive/state-history-2026-07.md`.
Sesiones 78-107 (2026-08-01 a 2026-08-15) en `.archive/state-history-2026-08.md`.
Sesiones 108-119 (2026-08-16 a 2026-08-19) en `.archive/state-history-2026-08b.md`.
Sesiones 120-131 (2026-08-20 a 2026-08-23) en `.archive/state-history-2026-08c.md`.

### 2026-08-23 — Sesión 132: History al archivo, y el archivo a git

Petición: leer state, mantener y dejarlo lo más limpio posible; luego, sacar History de state.md y
trackear los archivos. Sin código, sin tomas y sin suites: no se arrancó OBS ni se compiló nada.

- **La regla de corte cambió a mitad de sesión, a petición del usuario.** Primero fue "state.md
  conserva las tres últimas sesiones", aplicada igual a History y a TODO > Cerrado. Después:
  **History entero fuera**, y en `state.md` queda solo la entrada de la sesión en curso.
- **History archivado en dos tandas, ambas en `.archive/state-history-2026-08c.md`**: las sesiones
  120-128 (387 líneas) y luego las 129-131 (134), antepuestas para que el fichero siga descendente
  131->120. Su cabecera pasa a cubrir 120-131.
- **Nada reescrito ni resumido, y probado.** Primera tanda: mismo md5 en origen y destino, y
  `state.md` truncado + el bloque reconstruyen `git show HEAD:state.md` **byte a byte** (`cmp`).
  Segunda: mismo md5 del bloque movido (`ca542db2`), el bloque de 120-128 intacto tras el prepend
  (`07715a83`), y las 160 líneas que quedan idénticas a las 160 primeras de HEAD.
- **TODO > Cerrado hasta s128 archivado** en `.archive/state-todo-archive-2026-08-23-s132.md`: 41
  líneas de prosa sobre cosas ya terminadas, sustituidas por 3 de puntero. Verificado con tres md5:
  el bloque movido, y las 85 líneas de cabeza y las 180 de cola intactas alrededor del puntero.
- **No había ningún TODO `[x]` que borrar.** El único `[x]` del fichero es la cita dentro de la regla
  de s100 que prohíbe marcarlos, o sea que la regla se venía cumpliendo sola.
- **Lo que no sale de state.md, y por qué**: la entrada de la sesión en curso. Cada una lleva un
  "Queda en la máquina" (OBS, fecha del dll, `.bak`, artefactos en `%TEMP%`) y un "Sin hacer / lo que
  abre la próxima sesión". Eso no está en el TODO ni se deduce del código: es el handoff.
- **`.archive/` sale del `.gitignore`, pero solo la documentación.** `deploy-backups/` son **43 de los
  44 MB**, con 10 copias de `spectra-obs.dll` y 527 ficheros de respaldo; eso en git es permanente. El
  patrón pasa a `.archive/*` con `!.archive/*.md` y `!.archive/*.py`: entran 10 ficheros y ~700 KB, y
  siguen fuera `deploy-backups/`, `probe-autosaves/`, `autosave-asides/` y el `.autosave` suelto.
- **695 a 174 líneas**, entrada de esta sesión incluida, y el TODO de 133 a 95. s124 dejó 359 y
  dijo que seguía por encima de ~300 porque el TODO eran 134 de ellas.
- **Los frentes abiertos no se tocaron**: 2 activos (batida de comentarios, multi-edit por
  intersección) y 3 aparcados.
- **Copia previa de `state.md`** en `.archive/state-2026-08-23-s132-pre-mantenimiento.md`, antes de
  truncarlo. Ahora que `.archive/` está en git, esa copia y la de s124 son redundantes con el propio
  historial; se quedan, pero la próxima ya no hace falta.
- **Queda en la máquina**: nada nuevo. OBS sin arrancar, dll del 22 a las 23:12 sin tocar, UI como la
  dejó s131.
- **Sin hacer, y es lo que abre la próxima sesión**: los dos frentes activos, ninguno tocado hoy.
