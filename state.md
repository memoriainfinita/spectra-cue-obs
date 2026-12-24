---
created: 2026-07-01
last_updated: 2026-12-24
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
- Lecciones destiladas del proyecto anterior: `plugin OBS/.archive/docs/auditoria-jamming.md`
- Patrones validados (waveform, CEF, message bus): `plugin OBS/state.md` → Architecture

## System

- OBS Studio 32.2.2 (leído del log del 2026-08-20 07:00:24, línea `OBS 32.2.2 (64-bit, windows)`;
  aquí figuraba 32.2.1 y Steam había vuelto a actualizar sin que el proyecto se enterara. Desde la
  32.1.1 trae FFmpeg 8, y eso obliga a la release de obs-deps con la que se compilan los plugins —
  ver `docs/build-notes.md`)
- OBS 33.0 salió estable el 2026-10-23; el de esta máquina sigue en 32.2.2 (s138). Para pruebas,
  un 33.0.3 portable en `D:\OBS-33-portable\OBS-33.0.3`, rehecho en s140 (zip oficial de GitHub,
  SHA-256 verificado) y **mudo a propósito**: su `MonitoringDeviceId` apunta a un dispositivo que no
  existe. Su `plugin_config` está en `config\obs-studio\plugin_config\spectra-cue-obs\`, y
  las sondas lo leen de `SPECTRA_PLUGIN_CONFIG` (s139)
- Windows 10 Pro

## Build

Compilación, tests, generación de shows, sondas CDP, plugin OBS e instalación:
**`docs/build-notes.md`**.

## Status

**Retomar por:** sin siguiente paso decidido; lo abierto está en TODO. El build del 2026-12-24 (`dist\2026-12-24\`) está probado en el 33.0.3 portable (s140) y sin instalar en el de Steam. Instalado con el setup del 2026-11-25 (los dos formatos, dock «Spectra Cue») en el OBS 32.2.2 de Steam; también se probó en un 33.0.3 portable anterior, con las sondas en verde en los dos (s139).

**Fase:** en progreso

## Patterns

- [naming] La jerarquía es Spectra (suite) > Spectra Cue (la pieza) > Spectra Cue OBS (la pieza dentro de OBS), y los textos de este proyecto no mencionan una variante standalone. Confirmed 2026-11.
- [todo] Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya queda contado en `state-history.md`. Confirmed 2026-08 (sesión 100).
- [todo] Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla. Confirmed 2026-08 (sesión 100).

## TODO

- [ ] **Learn con un controlador MIDI físico** (s140): en OBS real solo se ha probado con OSC.

- [ ] **Ejecutar el instalador del 2026-12-24** (s140): en el portable los archivos se copiaron a mano
  en las rutas que escribe el setup.

- [ ] **16 sondas offline desfasadas** (s140): fallan igual con el código anterior, porque buscan una
  interfaz que ya cambió (pestañas que pasaron a Ajustes, `edit_cue` por `edit_cues`, colores).
  `choke_group`, `cue_add_palette`, `cue_color`, `cue_icons`, `fade_curve`, `http_cue`, `loop_count`,
  `midi_feedback`, `obs_cue`, `osc_cue`, `plugins_screen`, `seek_armed`, `seek_row`, `seek_ruler`,
  `trigger`, `volume_envelope`. Ponerlas al día o retirarlas.

- [ ] **El instalador, en una máquina ajena** (s137). `tools\installer.iss`, ver
  `docs/build-notes.md`; verificado aquí en el OBS 32.2.2 de Steam (instalado) y en el 33.0.3
  portable (s139, con los dos formatos). Falta un Windows con OBS que no sea este equipo (no consta
  que lo haya). La desinstalación con los dos formatos no se ha vuelto a probar desde s137.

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

- [ ] **CI en GitHub Actions — aparcado con razón** (s136). Cubriría UI y shot-log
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
