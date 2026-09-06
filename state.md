---
created: 2026-07-01
last_updated: 2026-09-05 (sesión 135)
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

- [ ] **Housekeeping para publicar el repo en GitHub, privado por ahora** (petición del usuario al
  cerrar s135). El alcance lo define él en s136: aquí solo consta el objetivo, sin lista inventada.
  Lo que esta sesión dejó tocado y le concierne: `dist/` añadido a `.gitignore` (el paquete es
  artefacto, no fuente) y `tools/package_plugin.ps1` versionado. Comprobado al cerrar s135: el
  repo lleva `LICENSE` (GPL-3.0) y cabeceras `SPDX-License-Identifier: GPL-3.0`; **no hay remote
  configurado** (`git remote -v` vacío); `gh` 2.95.0 autenticada como `memoriainfinita`.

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
Sesiones 133-134 (2026-09-01) en `.archive/state-history-2026-09.md`.

### 2026-09-05 — Sesión 135: el paquete para otras máquinas

Petición: probar la app en otras máquinas. Dónde está el dll, cómo se instala, cómo llega el
material de prueba a los testers. El OBS de este equipo es el de Steam; los de los testers, no.

- **El paquete existe**: `tools/package_plugin.ps1` saca `dist/spectra-obs-<fecha>.zip` (80
  archivos, 1,74 MB), y aborta si el dll es más viejo que el `.cpp`/`.h` más nuevo. `dist/` a
  `.gitignore`. Antes no había ni target `install` ni script: el despliegue era copia a mano.
- **Lo que el código busca en `data\` son tres cosas, no las cuatro que decía la nota**: `ui\`
  (`bridge_server.cpp:366`), `shaders\corner_pin.effect` (`real_obs_backend.cpp:241`) y
  `locale\en-US.ini` (`plugin_main.cpp:70`). `panel.html`, que la nota nombraba, no existe desde
  que la UI se movió a `ui\`. `audio\`, `image\`, `video\` y los `.spectra` sueltos de la
  instalación eran poso de despliegues viejos: nada del árbol los nombra.
- **OBS no identifica un plugin por el nombre de su carpeta.** Renombré la instalación a
  `spectra-obs.local-s133` para probar el zip al lado, y OBS **cargó las dos**: dos hosts,
  `Source 'spectra_bus' already exists`, el segundo bridge desplazado a puerto efímero porque
  4470 ya estaba tomado, `Dock id 'spectra_dock' already used`. Se colgó y el usuario tuvo que
  cerrarlo. La copia vieja sale **fuera** de `plugins\`, no renombrada dentro. Está en el
  `INSTALL.txt` del paquete y en `build-notes.md`.
- **El zip verificado contra OBS vivo, no leído**: instalación limpia solo desde el zip, carga
  única sin `Duplicate library`, bridge en 4470, y el panel **renderizado** dentro del CEF —
  `#root` con hijos, botón GO con etiqueta `GO`, cuelist pintada, fondo `rgb(22, 24, 29)`, cero
  errores in-page, y el bridge contestando por el camino del token.
- **Los shows de prueba viajan en el mismo zip**, en `example-shows\` al lado de la carpeta del
  plugin y no dentro: un show se edita y se guarda, y bajo `data\` se pierde en la siguiente
  actualización. `examples/shows` ya tenía la forma portable (targets relativos `media/...` y el
  material versionado, 780K).
- **La portabilidad, medida**: extraídos a una raíz ajena al repo y abiertos con `open_show`
  contra el OBS vivo, los **20 targets del tour resolvieron bajo esa raíz**, ninguno bajo el
  repo, y los cinco archivos existían. Lo sostienen `resolve_media` (`show_io.cpp:517`) y
  `relink_missing_media` (:518), que busca por nombre si aun así falta algo.
- **GO sobre la primera cue: viva y completada.** El primer criterio la dio por muerta a 1,5 s;
  el fallo era mío — `tour-audio-plain` es `media/beep.wav`, que dura 0,4 s.
- **No hay generador oficial de instalador.** Leído `Package-Windows.ps1` de
  `obsproject/obs-plugintemplate` en master: solo `Compress-Archive`, sin `iscc` ni `.iss` en el
  árbol. Quien lo tiene se lo monta con Inno Setup y un `installer.iss.in` propio (obs-noise,
  obs-advanced-masks), que detecta OBS por `HKLM\SOFTWARE\OBS Studio` — clave que **existe
  también con el OBS de Steam**, comprobado aquí. La guía oficial prefiere `ProgramData`, que es
  donde ya instalábamos. Descartado por ahora: el zip no pide elevación ni firma.
- **La instalación local pasa a ser la del paquete**, decisión del usuario. La anterior, movida y
  no borrada, en `C:\ProgramData\obs-studio\plugins-archive\spectra-obs.local-s133`: 277 MB, 31
  `.bak` de dll, 18 de UI, el `.pdb` y el material de desarrollo. Los cuatro mp3 que solo vivían
  ahí (`guitar`, `piano`, `violin`, `lullaby`) tienen original con bytes idénticos en
  `OneDrive\Jamming Sound` y `OneDrive\MUSIQUILLA` — buscados por tamaño exacto. `test.spectra` y
  `test2.spectra` son borrador del 8 de julio con las cues sin nombre, superado por
  `examples/shows/01-tour.spectra`. No se rescata nada; lo único irrecuperable de esa carpeta son
  los `.bak` de dll.
- **Una cifra mía salió falsa y se corrigió**: dije 26 `.bak` de dll leyendo una lista que `head`
  había cortado. Son 31.
- **El zip se retiró a petición del usuario**: le daba error al abrirlo. El archivo no estaba
  roto —se listó y se extrajo desde Python y desde .NET, y de él salió el paquete verificado
  contra OBS vivo—, así que **la causa quedó sin identificar** y así consta en `build-notes.md`,
  sin diagnóstico inventado. Hipótesis no confirmada: `dist\` vive en OneDrive y un archivo sin
  sincronizar es un marcador en la nube. El script saca ahora `dist\spectra-obs-<fecha>\` suelta,
  y al repetir el mismo día **renombra** la anterior en vez de pisarla.
- **Sin hacer**: las tandas 2-5 de la batida de comentarios, intactas. El dll se recompiló
  (exit 0, sin `: error`) pero **no se corrió la suite** en esta sesión.
- **Frente nuevo para s136, puesto por el usuario al cerrar**: housekeeping para publicar el repo
  en GitHub, privado por ahora. Sin alcance definido todavía; está en TODO con lo que se verificó
  del terreno (licencia, ausencia de remote, `gh`).
