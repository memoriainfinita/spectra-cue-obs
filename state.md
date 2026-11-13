---
created: 2026-07-01
last_updated: 2026-11-12
---

# Spectra Cue OBS (spectra-cue-obs) — State

Qué es verdad ahora. Lo que ya pasó vive en `state-history.md`.

## Project

- **Nombres** (s138): Spectra es la suite; Spectra Cue, la pieza de show control; **Spectra Cue
  OBS**, esa pieza dentro de OBS, y este proyecto. Nombre técnico `spectra-cue-obs` (repo, dll,
  target de CMake, carpeta en OBS, capturas); instalador «Spectra Cue for OBS». Las librerías
  internas `spectra-core` y `spectra-host` conservan el nombre, pendientes de decidir (el
  ecosistema reserva «Spectra Core» para otra pieza)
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
- OBS 33.0 salió estable el 2026-10-23; el de esta máquina sigue en 32.2.2 (s138)
- Windows 10 Pro

## Build

Compilación, tests, generación de shows, sondas CDP, plugin OBS e instalación:
**`docs/build-notes.md`**.

## Status

**Retomar por:** probar el plugin en un OBS 33 portable, en carpeta aparte (primer TODO). Aquí ya está instalado y probado con el OBS 32.2.2 de Steam (s138).

**Fase:** en progreso

## Patterns

- [todo] Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya queda contado en `state-history.md`. Confirmed 2026-08 (sesión 100).
- [todo] Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla. Confirmed 2026-08 (sesión 100).

## TODO

- [ ] **OBS 33** (s138; estaba en Aparcado a la espera de que saliera estable, y salió el
  2026-10-23). El formato actual `plugins\<nombre>\bin\64bit\` pasa a Legacy: sigue cargando
  hasta al menos OBS 34, sin fecha conocida. Primero, probar el plugin en un OBS 33 portable en
  carpeta aparte, sin tocar el de Steam (cubre de paso el modo portable del instalador): carga,
  Plugin Manager, panel bajo CEF 150, sondas CDP. Después, diseñar el layout nuevo (`<nombre>.dll`
  en la raíz de la carpeta, `data\` al lado; si OBS 32 lo ignora, se pueden entregar los dos).
  Lo investigado, en `state-history.md` (s138).

- [ ] **Sondas en vivo** (s138). `smoke_plugins_phase4.py` necesita un plugin `smoke-plugin` que
  existió en la máquina del autor y nunca se versionó: reconstruirlo desde lo que el script afirma,
  o retirar la sonda (es la única que cubre store, obs, MIDI y HTTP reales). `smoke_plugins_phase3.py`
  lee las pestañas del segundo panel sin esperar y falla siempre en «the second panel sees the
  plugin too»; con 4 s de espera pasa. Sus fixtures viven en `host/tools/fixtures/plugins/`.

- [ ] **Etiqueta del dock** («Spectra» en `host/src/plugin_main.cpp:506`): decidir si pasa a
  «Spectra Cue». Es independiente del `<title>` de `host/data/ui/index.html:6`, que es el que
  localizan las sondas CDP; el id `spectra_dock` no cambia (s138).

- [ ] **El instalador, en una máquina ajena** (s137). `tools\installer.iss`, ver
  `docs/build-notes.md`; verificado aquí en instalación limpia, actualización y desinstalación.
  Falta un Windows con OBS que no sea el de Steam de este equipo (no consta que lo haya; el OBS 33
  portable de arriba cubre buena parte). **Modo portable sin registro, sin probar**: comprobar que
  no aparece nada en Aplicaciones de Windows (`Uninstallable=not IsPortable`).

- [ ] **Limpieza tras el renombrado** (s138). Cuando el usuario quiera: `plugin_config\spectra-obs\`
  antigua, `dist\spectra-obs-*` y `.archive\builds-pre-rename-2026-11-13\` (unos 726 MB en OneDrive).


## Aparcado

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
  **Pasada a Aparcado en s138**: dos tandas completas (s99 y s134) dieron cero relleno y solo
  referencias envejecidas, y desde entonces el código casi no ha cambiado; sin un riesgo que
  cubra, no es lo que más vale ahora. Sigue siendo petición del usuario: se retoma cuando quiera.

- [ ] **Nombres de `spectra-core` y `spectra-host`** (librerías internas, s138). El plan del
  ecosistema reserva «Spectra Core» para otra pieza (comunicación y sincronización). Hoy no hay
  colisión real; decidir al abrir el draft de ese Core.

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
