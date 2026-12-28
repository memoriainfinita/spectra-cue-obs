---
created: 2026-07-01
last_updated: 2026-12-28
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

- OBS Studio 33.0.1 de Steam (leído del log del 2026-12-24). Steam lo actualiza sin que el proyecto
  se entere: leer la versión del log antes de afirmarla. Desde la 32.1.1 trae FFmpeg 8, y eso obliga
  a la release de obs-deps con la que se compilan los plugins — ver `docs/build-notes.md`
- Para pruebas, un 33.0.3 portable en `D:\OBS-33-portable\OBS-33.0.3`, rehecho en s140 (zip oficial de GitHub,
  SHA-256 verificado) y **mudo a propósito**: su `MonitoringDeviceId` apunta a un dispositivo que no
  existe. Su `plugin_config` está en `config\obs-studio\plugin_config\spectra-cue-obs\`, y
  las sondas lo leen de `SPECTRA_PLUGIN_CONFIG` (s139)
- Windows 10 Pro
- Mac de pruebas: Apple M5 Pro, macOS 26.6.2, Xcode 27.3, CMake 4.5.2 y OBS 32.2.2 (solo arm64). Repo en `~/CODE/spectra-cue-obs`

## Build

Compilación, tests, generación de shows, sondas CDP, plugin OBS e instalación:
**`docs/build-notes.md`**.

## Status

**Retomar por:** compilar la 0.2.1 para Mac cuando el usuario encienda el Mac. La de Windows está publicada (2026-12-28):
https://github.com/memoriainfinita/spectra-cue-obs/releases/tag/v0.2.1
La última para Mac es la 0.2.0, con los fallos que arregla la 0.2.1, y el texto de la release lo dice. Los archivos de
Windows son los de `dist\2026-12-28\`. El 33.0.3 portable lleva ese mismo paquete; el OBS de Steam (33.0.1) sigue con la
0.1.0. Después, lo pendiente de TODO.

**macOS**, unido a `master`: el plugin compila (universal, macOS 13+, firma ad hoc) y carga en OBS 32.2.2 en un Mac
Apple. Comprobado el 2026-12-25: suites, panel acoplado, abrir un show, registro de los atajos, cambio de colección con
el show abierto y dos cierres con 0 fugas. El audio del recorrido, medido sin altavoces en los WAV por bus y en la
grabación de OBS; posición, tamaño, giro, relleno, opacidad y esquinas, medidos en píxeles con OpenGL (error máximo 0,9
sobre 255). De oído, por los altavoces del Mac (2026-12-26): cues 2, 3, 10 a 12 y 18, y la 18 solo por el bus Monitor.
Compilar e instalar: `BUILDING.md`. Sin probar: la monitorización por un dispositivo distinto del predeterminado del
sistema, el renderizador Metal, MIDI y serie con un aparato, el plugin en un Mac Intel y OBS 33.

**Fase:** publicado

## Patterns

- [docs] El manual está en inglés (`documentation/manual/`) y en español (`documentation/manual/es/`), con los mismos archivos y secciones: un cambio en uno va también en el otro, y las capturas se rehacen con `capture.py` y con `capture.py --lang es`. Los nombres del panel son los de `strings.es.json`. Confirmed 2026-12 (s140).
- [naming] La jerarquía es Spectra (suite) > Spectra Cue (la pieza) > Spectra Cue OBS (la pieza dentro de OBS), y los textos de este proyecto no mencionan una variante standalone. Confirmed 2026-11.
- [todo] Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya queda contado en `state-history.md`. Confirmed 2026-08 (sesión 100).
- [todo] Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla. Confirmed 2026-08 (sesión 100).

## TODO

- [ ] **La 0.2.1 para Mac**: en el Mac, `git checkout v0.2.1`, compilar y empaquetar con `tools/package_plugin_mac.sh` (`BUILDING.md`),
  probarla en OBS y añadir el `.pkg` y el `.zip` a la release v0.2.1. Después, quitar «For Windows» del `CHANGELOG.md` y rehacer el
  apartado macOS de `docs/release-notes.md` y de la release.
- [ ] **Versión de macOS**: `docs/superpowers/specs/2026-12-25-spectra-macos-design.md`. Hechos los pasos 1 a 4
  y el 6; del 5 falta una interfaz MIDI y un puerto serie reales (el usuario no los tiene a mano), el panel desde otro equipo, y
  OSC y HTTP hacia otro equipo con el permiso de red local dado. El material de medida está en `~/spectra-mac-test`, fuera del repo.
- [ ] **Instalador de Mac, por probar**: otro Mac, también con Intel, y otra versión de macOS.
- [ ] **Reconexión MIDI en Windows, con un aparato USB real** y con un puerto ocupado por otro programa que luego lo suelta.
  Con puertos virtuales va bien. Ver history 2026-12-27.
- [ ] **La comprobación de versión de `package_plugin_mac.sh`, por ejecutar en el Mac** al hacer el próximo paquete. Ver history 2026-12-27.
- [ ] **La 0.2.1 en OBS 32 para Windows**: no hay un OBS 32 portable en este equipo. Lo último probado ahí fue el build del 2026-11-25.
- [ ] **El instalador, en una máquina ajena** (s137). `tools\installer.iss`, ver
  `docs/build-notes.md`; verificado aquí en el OBS de Steam (32.2.2 y 33.0.1, instalado) y en el 33.0.3
  portable (s139, con los dos formatos). Falta un Windows con OBS que no sea este equipo (no consta
  que lo haya).

## Aparcado

- [ ] **Punto de entrada en vídeo con pocos fotogramas clave**: OBS salta al fotograma clave anterior, así que la cue empieza
  antes de lo pedido (visto el 2026-12-28 con un vídeo de uno solo). El manual lo avisa desde la 0.2.1.

- [ ] **Saltar dentro de una cue que se repite**: `seek_cue` cuenta desde el punto de entrada de una pasada, y la barra es el
  total de todas. Un clic más allá de la primera pasada cae tras el punto de salida. Leído en el código, sin probar.

- [ ] **Comentarios fuera de la batida** (terminada el 2026-12-28, ver history): `host/tools/make_example_shows.cpp`,
  `host/tools/dev_server.py` y `tools/audio_bench` no estaban en el alcance y citan líneas de otros archivos que ya no
  coinciden; `make_example_shows.cpp` tiene además comentarios en español. Mismo criterio que en la batida.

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
