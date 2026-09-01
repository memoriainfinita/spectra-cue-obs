---
created: 2026-07-01
last_updated: 2026-09-01 (sesión 133)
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
  `host/data/ui`, `host/tests`, `tools/debug` y `examples`.
  **El volumen de s99 ya no sirve** (decisión del usuario, s133): desde entonces se ha escrito
  mucho código, y las cifras de arriba son de hace 34 sesiones. Antes de empezar la batida hay
  que volver a medir el alcance real — archivos y dónde, no solo un recuento de líneas.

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

### 2026-09-01 — Sesión 133: el frente que s132 hizo y no contó

Petición: leer state; al aparecer código sin commitear que state.md no mencionaba, revisar si la
sesión anterior se quedó a medias, probarlo y cerrarlo.

- **s132 siguió trabajando después de su propio cierre y no lo registró.** Su último commit es de
  las 18:47; los seis archivos modificados son de las 19:22 a las 19:32, y son el frente del
  multi-edit por intersección **entero**: `commonProperties` (`multi_edit.mjs`), la sección de tipo
  del inspector, `shared_param_keys` (`bridge_commands.cpp`), tests en los dos lados y la sonda.
  Los mtimes van test antes que implementación en ambos lados. Se cortó al terminar de editar la
  sonda, sin correrla y sin desplegar.
- **Todo lo que dejó escrito estaba bien.** UI 295/295 (`multi_edit` 17/17); host 656 casos y 3257
  assertions en verde; y la sonda offline `probe_multiedit.py` **PASS 27/27 a la primera**, con sus
  tres checks nuevos (13, 13b, 13c) acertando las listas exactas de campos que nadie había ejecutado.
- **Los 17 rojos de la primera pasada del host eran el arnés, no el código**: `ffmpeg_audio_source`
  (11), `peaks_service` (6) y `audio_clock` (1), todos con `open` devolviendo null porque faltaba el
  `bin` de obs-deps en el PATH (nota de s119 en `build-notes.md`). Con el PATH puesto, cero.
- **Smoke en vivo nuevo**, `tools/debug/smoke_multiedit_live.py`: 11 checks dentro de OBS contra el
  `CueTypeRegistry` real, que es lo que la sonda offline no alcanza (mide los descriptores del
  dev_server). PASS. Clave compartida aceptada y aplicada a los dos tipos, clave de un solo tipo
  rechazada sin tocar nada, `params` entero aún rechazado en mezcla, `params_unset` bajo la misma
  regla, y la selección homogénea intacta.
- **Las claves compartidas por audio y vídeo son siete, no ocho.** El TODO contaba `file` entre
  ellas; la regla la deja fuera **a propósito**, porque su `extra` difiere (`*.wav *.mp3 *.flac
  *.ogg *.m4a` contra `*.mp4 *.mkv *.mov *.webm`) y un solo selector ofrecería vídeo a una cue de
  audio. Medido sobre `/api/descriptors` en vivo, no leído de los `.cpp`. Vídeo e imagen comparten
  las siete de geometría (`x`, `y`, `scale`, `rotation`, `opacity`, `anchor`, `fill`).
- **Desplegado**: dll compilada hoy a las 20:54 y copiada con md5 idéntico, más `inspector.js` y
  `multi_edit.mjs`. `.bak` de los tres con sufijo `2026-09-01-s133`.
- **Queda en la máquina**: OBS cerrado, dll del 1-sep 20:54 desplegada. El `.autosave` que el smoke
  apartó está en `.archive/autosave-asides/`.
- **Observación, sin tocar**: `bin/64bit/` de la instalación acumula 31 `.bak` de dll y un
  `.pdb` de 163 MB. La nota de `build-notes.md` dice moverlos a `.archive/deploy-backups/`
  cuando estorben.
- **Sin hacer**: la batida de comentarios de `host`, único frente activo que queda. El usuario
  avisa al cerrar de que su recuento de s99 está caducado y de que la próxima sesión tiene que
  medir el alcance de nuevo antes de leer nada.
