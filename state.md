---
created: 2026-07-01
last_updated: 2026-07-26 (sesión 67)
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

- OBS Studio 32.1.1
- Windows 10 Pro

## Build

CMake no está en el PATH de la sesión: anteponer `C:\Program Files\CMake\bin`.
El CWD de la shell puede variar entre llamadas: usar rutas absolutas o `-S`/`-B` explícitos.

### Tests (core y host, sin OBS ni Qt)

- Core: `cmake -S core -B core/build` + `cmake --build core/build --config Debug`.
  Ejecutar `core\build\Debug\spectra-core-tests.exe`.
- Host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`.
  Ejecutar `host\build\Debug\spectra-host-tests.exe`.

### Sondas CDP (UI offline contra dev_server)

Dos trampas del headless verificadas en sesión 28, aplicar en futuras sondas:
- El valor de `Runtime.evaluate` llega en `msg.result.result.value` (doble anidamiento);
  leerlo un nivel arriba devuelve siempre `null`. No `JSON.stringify` la promesa envolvente
  (serializa a `{}`/null); usar `awaitPromise:true` + `returnByValue:true`.
- Chrome headless solo entrega el `pointerup` del **primer** gesto por sesión de página;
  los siguientes quedan encolados (ni waits, ni buttons:0, ni flush-move lo arreglan).
  Navegar fresco (`Page.navigate`) antes de cada gesto de arrastre.
- Ventana baja recorta filas fuera del `.cuelist` (scroll propio); usar `--window-size 1400,1400`.

### Sondas CDP contra el CEF VIVO de OBS (para bugs que no reproducen offline)

Método del precedente (sesiones 16 y 32), la única vía para bugs específicos del CEF de OBS:
- Relanzar OBS con el flag: `obs64.exe --disable-updater --remote-debugging-port=9222` (CWD en
  `...\bin\64bit`). El obs-browser expone DevTools en `:9222`.
- El websocket al target necesita `suppress_origin=True` (CEF 127 rechaza el handshake por Origin).
  Target por título "Spectra", url `http://127.0.0.1:<puerto-bridge>/`.
- `host/tools/dev_server.py` muta el snapshot y emite `show_edited` para `set_button`/`set_button_grid`
  (fusión del "faithful" de sesión 32, verificada en ejecución 13/13 en sesión 33; el faithful se borró).
  Para el resto de comandos sigue enlatado: un bug de refresco de otro comando exigirá extenderlo igual.
  El snapshot muta entre sondas: reiniciar el server entre pruebas.
- Capturar excepciones a nivel protocolo (sobrevive recargas): `Runtime.exceptionThrown`. Ver
  `tools/debug/obs_listen.py`. El `window.__errs` in-page se pierde si la página recarga.
- Herramientas verificadas persistidas en `tools/debug/` (sesión 33): `obs_listen.py` (excepciones
  in-page), `obs_netlisten.py` (listener a nivel de protocolo: red + cuerpos de snapshot + SSE +
  navegaciones + crashes; sobrevive recargas — el que cerró el caso del select), `probe.py` (sonda
  offline del panel contra dev_server). Puerto del bridge real: efímero, se saca de la url del target
  CDP; token: `window.SPECTRA_TOKEN` (leerlo por `Runtime.evaluate`). NO reescribirlas de cero.
- OJO caché CEF: `http_response` no manda cabeceras de caché; recargar con `Page.reload{ignoreCache:true}`
  o el panel puede correr JS viejo pese a redesplegar.

### Plugin OBS (spectra-obs.dll)

Reusa los deps ya descargados de la PoC en `poc/.deps/`: obs-studio 31.1.1 + obs-deps/qt6
prebuilt 2025-07-11; configs de libobs/obs-frontend-api en `poc/.deps/cmake`. Se compila
contra 31.1.1 y carga en el OBS 32.1.1 de Steam (validado, igual que la PoC).

Configurar (rutas absolutas; `<repo>` = raíz del proyecto):

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" \
  -D BUILD_SPECTRA_PLUGIN=ON \
  -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
```

Compilar: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Salida: `host/build-plugin/RelWithDebInfo/spectra-obs.dll`

El target `spectra-obs` está gated por `BUILD_SPECTRA_PLUGIN` (OFF por defecto), así el build
de tests no toca OBS/Qt. `plugin_main.cpp` incluye los headers de core/host ANTES que Qt: la
macro `emit` de Qt choca con el método privado `Engine::emit`.

### Instalación en OBS

`%ProgramData%\obs-studio\plugins\spectra-obs\` con `bin\64bit\spectra-obs.dll` + `data\`
(test-show.spectra, panel.html, audio\beep.wav, locale\en-US.ini). Cerrar OBS antes de
recopiar (el dll queda bloqueado mientras OBS corre).

## Plan de trabajo (sesión 62)

Decisión del usuario: ejecutar **todo el backlog abierto menos la familia action/integration
restante (§E/F)**. Orden acordado por valor/coste creciente:

1. ~~Cue-types afines: Camera / Text / Mic~~ — **REPLANTEADO y HECHO como OBS cue** (ver History
   s62 cont.): Camera/Text descartados (OBS los hace nativos), Mic aparcado; en su lugar una cue-type
   `obs` que controla objetos de OBS (escena, mostrar/ocultar source, mute, filtro, transición,
   grabación/streaming, hotkey) vía la frontend API de libobs. Smoke del usuario OK
2. ~~Choke groups~~ — **HECHO s62 cont.2** (ver History): campo `choke_group` por cue (mute-group de
   sampler); disparar corta las vivas del mismo grupo, con fade o corte según el `fade_out` de cada una.
   Smoke del usuario OK
3. ~~Slices de audio~~ — **REDUCIDO a "cuenta finita de la región de loop" (s63) + 3 fixes de loop
   en vivo (s64), CERRADO** (ver History s63/s64). Contador Active Cues, playhead que recorre el loop,
   cuenta finita y auto-devamp verificados en OBS real. **Smoke del usuario OK** ("va perfectamente...
   hace las vueltas, lo marca con el playhead y además hace el devamp").
4. ~~Corner-pin / keystone~~ — **HECHO s65 (11 tasks TDD), smoke del usuario OK** ("el warp funciona
   perfectamente"). Warp proyectivo de 4 esquinas por cue de vídeo/imagen vía filtro shader propio
   (`spectra_cornerpin`), con editor en el panel (pestaña Warp) y preview en vivo. En el smoke surgió
   y se resolvió un bug preexistente de posición (ver History s65)
5. Keypoints de automatización (envelopes) + varispeed ligado (el más grande, estilo Reaper).
   **Parte de volumen HECHA s66 (6 tasks TDD, smoke OK), ver History s66.** Pendientes del punto:
   pan/estéreo automatizado y el varispeed (rate) ligado a envelope (su viabilidad en vivo con
   ffmpeg no está clara; el `rate` es estático en `speed_percent` al crear el source)
6. Ejes de extensibilidad (análisis de arquitectura; los cue-types nuevos son insumo)
7. MIDI/OSC (Plan 4, §7 — control externo, gran alcance)

Fuera: multi-surface (idea parada), multi-device (descartado), familia action/integration §E/F
restante (Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo — el excluido), y Reset +
Load (descartados: stop+retrigger ya reinicia, y el standby visual se hace encadenando mostrar
vídeo + pausar). Arranque: cue-types Camera/Text/Mic vía brainstorming.

## TODO

- [x] Hitos cerrados, detalle en `.archive/state-history-2026-07.md`: investigación (1 y 2),
  PoC (docs/poc-resultados.md), diseño (docs/diseno.md), plan 1 spectra-core, plan 2 host+audio,
  plan 2b vídeo+imagen, plan 3a bridge+UI, 3b edición+buses, 3c-1 media import,
  3c-3 editor timeline, mini-transporte por fila (sesión 18)
- [ ] 3c troceado (decisión sesión 19): relink → cart → timeline. Reordenado en sesión 22:
  timeline antes que cart (el cart es capa de UI, no core; "cart como plugin" chocaría con que
  hoy la extensibilidad solo cubre cue-types, no superficies de UI — verificado en `diseno.md`)
  - [x] 3c-3b media in-point (audio/vídeo): ejecutado en sesión 25, gate del seek superado con el
    mecanismo v3 pause→seek→resume (`MediaPlayback::apply_in_point`; detalle y limitaciones v1 en
    `docs/poc-media-in-point.md`). Media in/out en el inspector (out derivado → `duration_ms`),
    duración/progreso restan el in-point, handle izquierdo pinchado, persistencia verificada.
    Smoke manual recorrido por el usuario: **todo OK. 3c-3b cerrado** (sesión 25)
  - [x] 3c-2 Action Buttons (antes "cart") — **ejecutado sesión 31** (15 tareas TDD + grid-config UI,
    17 commits, plugin compilado e instalado), bugs de CEF resueltos en sesión 33, deviación de
    `diseno.md` aplicada en sesión 34: **cerrado**. Superficie única de show; cada botón dispara una
    cue con play_cue, referenciada o propia (cue detached embebida).
    Spec `docs/superpowers/specs/2026-07-11-spectra-action-buttons-design.md`,
    plan `docs/superpowers/plans/2026-07-11-spectra-action-buttons.md`
  - [x] **BUG Action Buttons (crear botón no aparece + flood de `+` de páginas) — RESUELTO sesión 33**
    (commit `ad16d74`), smoke del usuario OK. Causa raíz confirmada en vivo: la interacción manual con el
    `<select>` nativo en el CEF de OBS corrompe el commit de Preact (`insertBefore` a mitad de diff) →
    vdom↔DOM desincronizados → todo render posterior pinta mal hasta recargar. Fix: picker de tipos con
    botones (sin select nativo) + error boundary en `draw()` (re-monta el root si un commit lanza; la
    hardening pendiente de `2be25ed`). Las `key` de sesión 32 se quedan (correctas, pero no eran el fix).
    Detalle del diagnóstico en History sesión 33.
- [ ] Gap-check diseño vs código (sesión 26), en orden de importancia:
  1. ~~Fade cues sin UI~~ — RESUELTO sesión 35 (slice "fades UI", commits `626cac7` /
     `7735bd6` / `aea5427`): cue `control` (fade/start/stop/pause/resume) en el picker, y
     campos fade in/out por cue (`TimeField` en Basics, `inspector.js`). Verificado en código
     sesión 37: `ControlCueType` registrado, `fade_in`/`fade_out` commitean en el inspector
  2. ~~Preview sin botón~~ — RESUELTO sesión 35 (commit `048cbcd`): el ▶ de fila (`play_cue` →
     `trigger direct`) ya cubre la audición fuera de secuencia; el verbo `preview` (idéntico
     salvo que apilaba instancias ignorando retrigger) se eliminó de core/bridge/strings por
     decisión del usuario. `Live::preview` renombrado a `out_of_sequence`. El dll desplegado
     aún lleva `preview_cue`; desaparece en el próximo rebuild+deploy
  3. Varias cue lists sin superficie: modelo sí (`Show.lists`, `set_active_list`, playheads por
     lista); sin comando de bridge ni UI para crear listas o cambiar la activa. **RETOMADO sesión 46**
     (el usuario quiere multi-listas estilo QLab tras ver su utilidad; QLab sí soporta varias por
     workspace, confirmado en docs). En curso vía el esfuerzo "sidebar tipo QLab" (ver TODO abajo);
     el slice 2 de ese esfuerzo cubre este gap-check
  4. ~~Relink por carpeta~~ — RESUELTO sesión 36 (commit `81b3c1c`) como **relink automático
     estilo QLab**: al cargar, todo target de media inexistente se busca por nombre de archivo
     bajo la carpeta del show (recursivo; gana el menos profundo, luego alfabético), sin input
     del usuario. El show abre dirty para que el guardado persista el fix; cada relink va al
     log de OBS. Sin match → broken como antes. Smoke del usuario OK
  5. ~~Logging propio de spectra~~ — RESUELTO sesión 39 (5 tareas TDD, 4 commits): `EventLogger`
     host C++ puro suscrito al bus escribe JSONL por sesión (`t`/`rel`/`ev`/`cue`/`name`/`msg`) con
     hilo escritor propio (el hilo del engine no bloquea) e índice cacheado id→núm/nombre refrescado
     por el poster en `show_loaded`/`show_edited`. Sustituye la telemetría inline de `plugin_main`
     (que queda reducida a breadcrumb de errores en `obs_log`). Ruta:
     `obs_module_config_path("logs")` = `%APPDATA%\obs-studio\plugin_config\spectra-obs\logs\`.
     Spec `docs/superpowers/specs/2026-07-12-spectra-event-logger-design.md`, plan
     `docs/superpowers/plans/2026-07-12-spectra-event-logger.md`. Smoke del usuario OK (show real
     cargado, grupos y cues disparados, `rel` reset en `show_loaded`, enriquecimiento correcto, sin spam)
  6. ~~Matriz de niveles por canal (crosspoints)~~ — RESUELTO sesión 41 (fundido con "cues a más de
     un bus" y ejecutado con él; ver TODO "cues a más de un bus" y History sesión 41)
  7. ~~Teclado "todo asignable"~~ — RESUELTO sesión 36 (commit `417414c`): transporte completo
     en hotkeys de OBS (GO/PANIC/PAUSE ya existían; añadidos "Spectra: Select previous/next
     cue" → `Engine::select_next/select_prev`, mismo orden aplanado que las flechas del panel).
     El panel conserva Space/Escape/flechas como default. Sin categoría propia en Ajustes →
     Atajos: los hotkeys frontend no la admiten (verificado en el código fuente de OBS;
     libobs rechaza sources privadas como registerer) — decisión del usuario: prefijo
     "Spectra:". Smoke del usuario OK
- [x] Mini-slice "UI fixes" (sesión 26, commit `116cc8f`): colores en filas (tinte + franja),
  target última columna, doble click edita celdas, tiempos `m:ss.mmm` (timefmt.mjs).
  Verificado por CDP offline; **pendiente smoke del usuario en OBS** (ya relanzado con la UI nueva)
- [x] Slice "ergonomía de layout" (spec+plan sesión 27): paneles lateral e inferior redimensionables
  y ocultables, target middle-ellipsis, y drag & drop para reordenar y meter/sacar cues de grupos.
  Ejecutado inline sesión 28 (8 tareas UI-only + fix de selección de texto), smoke del usuario OK.
  Columnas redimensionables descartadas (autoajustan)
- [ ] Slice "fades UI" (= gap-check nº 1), partido en sesión 35:
  - [x] A: fade cues desde la UI — ejecutado sesión 35 (commit `626cac7`) y **generalizado a
    cue `control` por decisión del usuario** (commit `7735bd6`): un solo tipo de cue de
    modificación con `action` = fade (default) / start / stop / pause / resume sobre otra cue.
    Acciones instantáneas terminan la cue al momento; fade conserva `begin_fade` y sus campos
    (param aclarado a "Fade parameter (blank = auto)", to, curve, stop_target) solo se muestran
    con acción fade vía `show_when` genérico en el descriptor (el inspector lo honra).
    `ControlCueType` metadata-only, kind `cue` (picker dropdown.js → `cue.target`),
    `curve_from_json` acepta string plano, columna Target resuelve número·nombre.
    dev_server refleja ahora `select` y `edit_cue`. Sondas CDP offline 7/7.
    Smoke del usuario OK ("funciona todo"). Ampliación pedida tras el smoke (commit
    `11cc723`): **start con Duration fuerza fade-in en el target** (se inyecta en el
    snapshot de la instancia vía `trigger_cue`, el show no se toca; Curve visible también
    en start, `show_when` acepta listas). Plugin desplegado (backup `.20260712-022758.bak`),
    OBS relanzado. Pulido posterior (commit `b058300`): campo "Fade time" en la sección
    control (kind genérico `duration` = mismo valor que Duration en Basics, decisión del
    usuario: "es más claro así") visible en fade y start, y label "Param to fade
    (volume/opacity; blank = auto)". **Smoke del usuario: todo OK ("funciona todo
    perfectamente")**. Aclarado al usuario: el fade de la acción fade nunca depende de los
    fades propios del target (rampa directa); `stop_target` es el tick que evita
    imágenes/vídeos vivos a opacidad 0
  - [x] B: fade in/out por cue — ejecutado sesión 35 (commit `aea5427`, UI-only): toda la
    tubería ya existía (audio/vídeo/imagen aplican `fade_in` al arrancar — verificado en
    código, la nota anterior de que faltaba era errónea —, el engine rampa `fade_out` al
    parar); solo faltaban los campos. Dos TimeFields en Basics commitean
    `fade_in`/`fade_out {duration_ms}` (vacío = sin clave = sin fade), ocultos para grupos
    y control cues. Sonda CDP 4/4. Smoke del usuario OK
- [x] Slice "playlist repeat/shuffle" — **ejecutado sesión 34** (commit `b5ecf14`): flags
  `playlist_repeat`/`playlist_shuffle` en Cue, permutación por pasada sin repetir en la frontera,
  duración indefinida con repeat, checkboxes en el inspector. Smoke del usuario OK
- [x] Renumerado jerárquico por grupos — **ejecutado sesión 34** (commit `b9184d4`): `renumber`
  recorre el árbol; hijas heredan el prefijo del grupo (2 → 2.1, 2.2; subgrupo 2.2 → 2.21) vía
  `child_suffix` (sufijos sin cero final: la normalización decimal recortaría y fusionaría ramas).
  Undo restaura todo el árbol. Smoke del usuario OK
- [x] Timeline seek (scrubbing): **diseñado sesión 42, ejecutado sesión 43** (13 commits
  `4187524`…`db801c5`). `CueInstance::seek` → `MediaPlayback::seek` (reusa el gate del in-point
  pause→seek→resume, offset por el in-point); `Engine::seek` maneja hoja viva, reconciliación de
  grupo timeline (`seek_group`: hijo en ventana se reposiciona en sitio, pasado para, futuro
  reprograma a `off−T`) y **Load to Time** (offset `armed_` aplicado en `begin`/`begin_group`,
  limpiado al mover el playhead); comando bridge `seek_cue`; scrub de la barra de fila y de la
  regla del timeline (commit al soltar), sondas CDP offline. Smoke del usuario OK. Feedback del
  smoke resuelto en la misma sesión (ver History sesión 43): playhead por ms absolutos (aparece con
  grupo indefinido), feedback de Load to Time (armed en snapshot + evento `cue_armed`), y grupo con
  hijo broken **sí** es seekable. Spec/plan en `docs/superpowers/{specs,plans}/2026-07-13-spectra-timeline-seek*`
- [x] Loop desde el in-point + `play_count` finito (N>1) — **ejecutado sesión 45** (8 tasks TDD
  host-only, commits `2c2e537`…). NO eran límites de ffmpeg sino de implementación (verificado en el
  source + spike en vivo, ver History s44/s45): con `looping=false` la señal `media_ended` permite
  dirigir el loop desde el host (`MediaPlayback`: `pending_ends_` atómico procesado en `update()` del
  hilo engine, restart + `apply_in_point()` entre vueltas). N infinito = loop desde el in-point;
  N finito = loop contado con progreso acumulativo; guarda in-point≥duración → broken; el loop nativo
  gapless se conserva solo para infinito-sin-in-point. Campo "Play count" en el inspector (gated on
  loop off). Spec/plan en `docs/superpowers/{specs,plans}/2026-07-15-spectra-loop-counted-in-point*`
- [x] Editor de clip de audio (inspiración Reaper): con un audio seleccionado (no un grupo),
  una pestaña junto a Buses (como Timeline) con la **onda en grande**. Controles: acortar por
  ambos lados (in-point/out-point), fades in/out, loop start y release, y a futuro **keypoints
  de automatización** de volumen y estéreo. Anotado sesión 23. El in-point de audio/vídeo es el
  primer ladrillo. **Diseñado sesión 53** (brainstorming → spec → gap-check → plan → gap-check).
  Slice recortado por decisión del usuario a **onda + in/out + fades** (audio Y vídeo, solo onda;
  loop points y automatización a diferidos), fit-to-width sin zoom. **Hand-rolled, sin librería**
  (descartada WaveSurfer v7 tras investigar: el host es el motor, el modelo de fade del core es
  simple, y una lib imperativa rompe la metodología de módulos puros + test node). Peaks por
  decode en JS al seleccionar (nueva ruta `/api/media?cue=<id>`). **Ejecutado sesión 54** (9 tasks
  TDD, 10 commits `ac94a61`…`1052a86`; smoke del usuario OK, "está todo ok"). Spec/plan en
  `docs/superpowers/{specs,plans}/2026-07-17-spectra-audio-clip-editor*`
  - [ ] Diferidos del editor de audio (sesión 53, para no perderlos). El usuario decidió (sesión 56)
    hacer el grupo **A+B en orden 7→5→1→2**: (7 fade curves, 5 estéreo, 1 zoom+scroll, 2 loop points).
    Estado: (1) zoom + scroll en la onda — **RESUELTO sesión 58** (commits `22ab3e8`…`697bcf2`):
    ventana visible `[startMs,endMs]` efímera en `uiState.waveformView` (reset por cambio de
    selección en `draw`), peaks recomputados por rango desde muestras crudas retenidas (memoizados),
    rueda (zoom al cursor) + botones +/− + barra de scroll + shift-rueda. UI pura. Spec/plan en
    `docs/superpowers/{specs,plans}/2026-07-21-spectra-waveform-zoom*`. Smoke del usuario OK;
    (2) loop start / release points sobre la onda — **RESUELTO sesión 59** (17 tasks TDD, 18 commits
    `172a153`…`d64710b`): región de loop (loop_start_ms/loop_end_ms, ms absolutos) + verbo devamp
    estilo QLab. Parte A: out-point migrado de `duration_override` a `media_out_ms` (era la sede del
    out desde s25 por atajo; el override programaba una parada dura que mataba el vamp), migración de
    esquema en `show_io.cpp`, duración derivada de `media_out−media_in`. Parte B: el host dirige el
    loop por posición (`MediaPlayback::update` sondea `media_time`, salta a loop_start al pasar
    loop_end); `devamp()` baja la bandera → sigue a la cola hasta el out; `Engine::devamp` +
    `cue_devamped` + acción `devamp` en cue control + comando `devamp_cue`; flag `vamping` de core a
    UI (LiveInfo→snapshot→store); handles de loop + sombreado en la onda, botón ⤼ en Active Cues.
    Spec/plan en `docs/superpowers/{specs,plans}/2026-07-21-spectra-loop-devamp*`. Smoke del usuario
    OK tras fix del render de handles (nacían sobre in/out y tapados → banda inferior, verdes,
    encima); (3) keypoints de automatización de volumen y estéreo (editor completo estilo Reaper) —
    fuera del A+B, esfuerzo propio. **En esa sesión de envelopes retomar también el varispeed**
    (control de velocidad, `rate` 0.1–2.0, ya funciona; el usuario lo quiere ligado a los envelopes,
    decisión sesión 60); (4) thumbnails de vídeo — PENDIENTE (grupo C); (5) onda estéreo
    L/R generalizada a N canales, toggle mono/canales — **RESUELTO sesión 57** (commits
    `59a4f5f`…`a545051`): peaks por canal en `waveform_data.js`, flag global `waveformStereo` en
    `layout.mjs`, N bandas apiladas en un canvas único (overlays a altura completa), toggle en la
    cabecera del panel deshabilitado para archivos mono. UI pura. Spec/plan en
    `docs/superpowers/{specs,plans}/2026-07-21-spectra-stereo-waveform*`. Smoke del usuario OK;
    (6) precomputar peaks al importar (solo
    si se quieren ondas en librería o filas de cuelist) — PENDIENTE (grupo C); (7) **fade handles como
    curva — RESUELTO sesión 56** (commits `7d344f8`…`0855b9b`): dropdown de curva por fade en el
    inspector (4 presets del core) + envelope de la rampa dibujada sobre la onda (baseline al fondo =
    silencio, como los DAW). UI pura, el engine ya aplicaba `curve`. Spec/plan en
    `docs/superpowers/{specs,plans}/2026-07-20-spectra-fade-curves*`. Smoke del usuario OKlo
- [x] Balance L/R de buses — **ejecutado sesión 34** (commit `3e084b2`): `Bus.balance` (-1..+1)
  persistido, aplicado en la mezcla propia del `spectra_bus` (no el balance nativo de OBS: la
  columna gris de las props avanzadas es global de OBS y no nos afecta); slider en el panel de
  buses, doble clic centra. Smoke del usuario OK
- [ ] **Slices de audio (feature de QLab, no artefacto)** — verificado en `qlab.app/docs/v5` (sesión 60):
  marcadores de slice (tecla M) que trocean el clip en secciones, cada una con play count propio (números
  verdes bajo la onda; 0 = saltar sección con tinte oscurecido, letra = loop infinito de esa sección).
  Recogido en `docs/investigacion-hallazgos-2.md:30` y en `diseno.md` §1b, sin spec/plan/código. Es la
  generalización de la región de loop de la s59 (una región + cola) a N secciones con repeticiones
  independientes. Sin abrir aún; decidir prioridad
- [ ] Migrar los selects nativos del inspector a `dropdown.js` si dan síntomas (regla sesión 33: el
  `<select>` nativo corrompe el commit de Preact en el CEF; hoy los del inspector funcionan y el
  usuario decidió dejarlos)
- [x] Documentar el backend — **hecho sesión 37**: `docs/backend.md` (capas, hilos, seam
  ObsBackend Real/Fake, ChannelPool, BusManager, 4 cue-types + contrato CueType, bridge
  rutas/token/comandos/snapshot/eventos, ciclo de vida). Verificado contra el código real
- [x] Revisar next actions (petición sesión 35) — **resuelto sesión 37** (commit `c26dc6a`):
  eliminados `select_after_postwait`/`select_after_end` del core (GO ya mueve el playhead, eran
  redundantes y lo tiraban hacia atrás); shows viejos con esos valores cargan como `do_nothing`.
  Set final 3 valores. Labels renombradas a nomenclatura QLab (decisión del usuario): campo
  `Continue`, valores `Do not continue` / `Auto-continue` (=`trigger_after_postwait`) /
  `Auto-follow` (=`trigger_after_end`). Smoke del usuario OK
- [x] Cues a más de un bus (+ crosspoints nº6, fundidos): cue de audio/vídeo enviable a N buses,
  cada envío con su nivel; `volume` de la cue = master. **Ejecutado sesión 41** (12 tasks TDD, 11
  commits `6137a63`…`6df6476`). Modelo `sends:[{bus,level}]` + master; migración `bus`→sends; seam
  `set_send_gain`/`set_source_master` con `capture_ctx_` reindexado a (member,bus) + atomic gain;
  dedup por bus resuelto en el host; borrar bus = drop del send (core `RemoveBusCommand` + bridge);
  editor de sends en el inspector (`Dropdown` propio + faders unity). Spec/plan en
  `docs/superpowers/{specs,plans}/2026-07-13-spectra-multi-bus-sends*`. Smoke del usuario OK
  ("funciona todo perfectamente")
- [x] **Sidebar tipo QLab (3 slices, orden 1→2→3)** — diseñado sesión 46, **completado sesión 52**.
  Esfuerzo hacia un sidebar derecho con pestañas Lists / Active Cues, más reorg de layout. Cada slice su
  propio spec→plan→ejecución. Los 3 slices (+ 2b) cerrados con smoke OK.
  - [x] **Slice 1 — reorg de layout (inspector→panel inferior)** — **ejecutado sesión 47** (6 commits
    `2ff0829`…`3dac1e6`, UI-only). Inspector como pestaña del panel inferior (Inspector | Timeline |
    Buses), pestaña **sticky** vía `resolveBottomTab` (contenido sigue la selección, la pestaña no
    conmuta ni con GO; única conmutación auto: entrar en Edit de Action Buttons enfoca Inspector).
    Lateral derecho retirado (cuelist más ancha, sin toggle "Inspector"); `.inspector` llena el panel y
    `.insp-fields` reflowa a columnas; `layout.mjs` sin `inspectorWidth`/`inspectorHidden`. Suite UI
    46/46, sonda `probe_inspector_bottom.py` PASS. Smoke del usuario OK ("va todo perfectamente"). Spec
    `docs/superpowers/specs/2026-07-15-spectra-layout-inspector-bottom-design.md`, plan
    `docs/superpowers/plans/2026-07-15-spectra-layout-inspector-bottom.md`
  - [x] **Slice 2 — sidebar + listas múltiples** (cubre gap-check nº3): **ejecutado sesión 49** (12 tasks
    TDD, 11 commits `2e5274d`…`226f4ec`). Core: evento `active_list_changed` + comandos con undo
    `AddListCommand`/`RenameListCommand`/`ReorderListCommand`/`RemoveListCommand`. Bridge:
    `add_list`/`rename_list`/`reorder_list`/`set_active_list`/`remove_list` (guarda de última lista,
    auto-nombre único "Cue List N"). UI: persistencia de layout del sidebar + `sidebar.js` (3ª columna a la
    extrema derecha, pestañas Lists & Carts | Active Cues, Carts/Active en stub). Cambiar lista activa =
    navegación (`active_list_changed` manejado en el store, no marca dirty). `dev_server` + sonda
    `tools/debug/probe_sidebar_lists.py` PASS. Smoke del usuario OK ("va todo perfectamente"). Spec/plan en
    `docs/superpowers/{specs,plans}/2026-07-16-spectra-sidebar-multi-lists*`. Refs cruzadas entre listas:
    fuera de alcance, futuro. Reproducción paralela ya funciona (`set_active_list` no hace teardown)
  - [x] **Slice 2b — Button Sets** (surgido sesión 48, idea del usuario; renombrado sesión 50: el usuario
    no quiere "cart", término de QLab): **ejecutado sesión 51** (10 tasks TDD, 9 commits
    `ac15cc6`…`fa58939`). Varias button-grids con nombre, mostrando la activa;
    `button_layout`+`button_rows/cols/pages` planos → `vector<ButtonSet>{id,name,rows,cols,pages,layout}` +
    `active_set_id`, migración de la grid única a "Set 1", comandos Add/Rename/Reorder/Remove espejando los
    de lista, `set_button`/`set_button_grid` con `set_id`, sección del sidebar "Button Sets". Smoke del
    usuario OK ("todo ok"). Spec `docs/superpowers/specs/2026-07-16-spectra-button-sets-design.md`, plan
    `docs/superpowers/plans/2026-07-16-spectra-button-sets.md`
  - [x] **Slice 3 — Active Cues** — **ejecutado sesión 52** (6 tasks, 6 commits `12cbada`…`a4c1bd2`,
    UI-only + dev_server). Pestaña Active Cues con cabecera Pause/Resume/Stop All, filas por cue viva en
    orden del show con jerarquía ligera (`flattenActive`: depth = nº de ancestros vivos, así una hija
    disparada directa aparece aunque su grupo esté parado), controles ⏸/▶/⏹ (`pause_cue`/`resume_cue`/
    `stop_cue`), barra arrastrable (`seek_cue`; loops/indefinidas visual-only), tiempo restante y
    click-to-select (activa la lista dueña antes si no es la activa; inerte para cues de button set). Sin
    backend nuevo. `active_cues.mjs` puro (5 tests node), `dev_server` con `_set_live`+`TICK_IDS` (fixture
    por defecto intacto → sondas de seek sin tocar), sonda `tools/debug/probe_active_cues.py` PASS (11
    aserciones). Smoke del usuario OK ("va todo perfecto"). Spec/plan en
    `docs/superpowers/{specs,plans}/2026-07-17-spectra-active-cues*`
- [x] Iconos por tipo de cue (columna izquierda de la cuelist) — **diseñado y ejecutado sesión 55**
  (5 tasks TDD UI-only, commits `bea6dce`…`68f843c`). Módulo puro `cue_icons.mjs` (`iconForCue` + diccionario
  SVG Lucide inline, `stroke=currentColor`), columna extrema izquierda con la franja de color movida
  a ella, mapeo por `group_mode`/`cue.type` con fallback genérico y hook opcional `descriptors[type].icon`
  para el futuro (extensibilidad, sin abrir la API C++). Sonda `probe_cue_icons.py` PASS. Smoke del
  usuario OK ("me encanta cómo está"). Spec/plan en `docs/superpowers/{specs,plans}/2026-07-20-spectra-cue-type-icons*`.
  Petición original (sesión 46). **Surgió tras el smoke: paleta de iconos pulsable+arrastrable en el
  toolbar para añadir cues (ver TODO abajo)**
- [x] Paleta de iconos pulsable+arrastrable en el toolbar para añadir cues — **diseñada y ejecutada
  sesión 55** (4 tasks UI-only, commits `9bdd04f`…`fec8d9e`). Fila de 5 iconos (`cue_icons.mjs`) que
  reemplaza el dropdown de "añadir cue"; click = `add_cue` tras la selección; arrastrar a la cuelist =
  crear en la posición soltada reusando las drop-zones before/after/into del D&D de mover cues. Grupo =
  un icono, modo `timeline` al crear (ajustable en inspector). `resolveDropTarget` extraído de
  `computeMove` (DRY). Sonda `probe_cue_add_palette.py` PASS (verifica por `/api/lastpost`, el `add_cue`
  del dev_server es enlatado). Smoke del usuario OK ("todo está perfecto"). Spec/plan en
  `docs/superpowers/{specs,plans}/2026-07-20-spectra-cue-add-palette*`
- [ ] Sesión de análisis "ejes de extensibilidad de spectra" (brainstorming + spec propia): el usuario
  quiere que los plugins de terceros puedan añadir no solo cue-types (único eje hoy, `diseno.md` §2)
  sino también superficies de UI y funcionalidad de core. Preguntas de fondo: UI de terceros sin romper
  "sin HTML inyectado", API estable del core sin congelar su evolución, dónde corre la UI de un plugin
  (panel CEF vs dock propio). Hacerla con el motor más asentado; mientras tanto, lo que huela a plugin
  se construye incorporado (patrón cart, sesiones 22/29). Petición del usuario (sesión 34)
- [ ] Integraciones MIDI/OSC (= "Plan 4" del roadmap, `diseno.md` §7; sin spec/plan/código aún). Dos vías:
  (1) Triggers de entrada — disparar cues por MIDI note / OSC message (hoy solo hotkey de OBS); el core ya
  define el concepto de trigger, cada fuente sería un plugin de integración. (2) Cue-types de salida — cues
  que emiten OSC/MIDI/HTTP/vendor-request de obs-websocket para dirigir luces, otro software o el propio OBS.
  El modelo de botones/triggers/cue-type ya lo soporta en cuanto se registre el cue-type (el spec de Action
  Buttons lo dejó explícitamente "Fuera", territorio §7/Plan 4). Relacionado con "ejes de extensibilidad".
  Recuperado del diseño en la revisión del 2026-07-20
- [x] **Choke groups / exclusividad (no es de QLab, idea del usuario 2026-07-22)** — **HECHO
  s62 cont.2**. Resuelto como campo `int choke_group` por cue (mute-group de sampler), NO como group
  mode ni flag de button set (ambos subsumidos: mismo número a las cues que quieras exclusivas).
  `Engine::choke` en `trigger_cue` para las instancias vivas de otras cues con el mismo grupo vía
  `stop()` (honra el `fade_out` de cada víctima; grupo víctima = corte seco del subárbol). Campo en el
  inspector para todos los tipos. Spec/plan en `docs/superpowers/{specs,plans}/2026-07-23-spectra-choke-groups*`.
  Smoke del usuario OK ("funciona todo perfectamente")
- [x] **Nuevos cue-types afines de QLab** — **REPLANTEADO y HECHO como OBS cue (s62 cont.)**. En vez de
  recrear sources (duplicar OBS = slop), una cue-type `obs` que **controla** objetos de OBS. Camera/Text
  descartados (se montan en OBS y la OBS cue los muestra/oculta); **Mic aparcado** (su valor era enrutar
  entrada viva a los buses de spectra; retomar solo ante necesidad real). Spec/plan en
  `docs/superpowers/{specs,plans}/2026-07-23-spectra-obs-cue*`. Smoke del usuario OK
- [x] **Auto fade-out antes del final natural (decisión del usuario s66)** — **HECHO s67, smoke OK**
  ("todo funciona perfectamente"). Multiplicador dirigido por posición (elegido A sobre rampa armada:
  spectra es seek-heavy y la rampa se rompe bajo scrub). Función pura `fadeout_gain(remaining,window,curve)`
  = `1 − curve_value(t)`, idéntica al fade del stop. `MediaPlayback::fadeout_factor()` (ancla = out_ o
  duración base sondeada; solo última pasada finita o cola devampada; ventana `dur×rate`), aplicado en
  `update()` como `base·env·factor` con arreglo del early-return (`media_playback.h:191` no escribía el
  gain sin envelope ni rampa) + escritura de restauración tras seek. Audio/vídeo pasan `fade_out`+ancla vía
  `MediaSettings`; vídeo acopla opacity·factor; imagen usa tiempo-de-engine (`elapsed_` vs `duration_override`,
  congela en pausa). Core/show_io/dev_server/UI sin tocar. 5 tasks TDD, host 1001 aserciones/247 casos.
  Spec/plan en `docs/superpowers/{specs,plans}/2026-07-26-spectra-auto-fade-out*`. Ver History s67
- [ ] **Corner-pin / keystone de una superficie de vídeo (recomendado, `investigacion-hallazgos-3.md` §C/D)** —
  warp de las 4 esquinas para proyección en superficies no perpendiculares. Vía filtro shader
  (`obs-shaderfilter` de exeldro o StreamFX 3D Transform), NO toca el modelo de cue (1 cue = 1 source con
  warp). Mejor relación valor/coste del mapping de vídeo. Sin spec/plan/código
- [ ] **Multi-surface — IDEA PARADA (no en cola), `investigacion-hallazgos-3.md` §D)** — mismo vídeo en N
  geometrías independientes dentro del program. Viable (N regiones de render con transform propio) pero
  rompe "1 cue = 1 geometría" y es de nicho. Decisión del usuario 2026-07-22: no comprometer; retomar solo
  ante necesidad real. **Multi-device DESCARTADO** (OBS ya es la capa de salida; no encaja)
- [ ] **Familia action/integration restante de QLab (`investigacion-hallazgos-3.md` §E/F)** — solapa con
  §7/Plan 4: Light/DMX, MIDI File, Timecode, Script (automatización), y los de control GoTo/Target/Wait/Memo
  (Devamp ya hecho s59; Arm existe en core `cue.armed`). Sin priorizar; paraguas para no perderlos
- [x] `play_count` finito (N>1): **fundido con "Loop desde el in-point"**, ejecutado sesión 45 (ver
  la entrada de arriba). El motor lo cuenta vía `media_ended`, no lo necesita de ffmpeg

## History

Sesiones 1-38 (2026-07-01 a 2026-07-12) archivadas en `.archive/state-history-2026-07.md`.

### 2026-07-26 — Sesión 67: auto fade-out antes del final natural — HECHO, smoke OK

Slice del hallazgo abierto en s66, ejecutado entero con `superpowers` (brainstorming → spec con gap-check
→ plan con gap-check → ejecución inline 5 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-26-spectra-auto-fade-out*`. Commits `44c8086`(spec)…`fa00f2d`+deploy.

- **Verificación del hallazgo de s66 (a petición del usuario)**: leído el código real. Confirmado exacto —
  `fade_out` solo en `stop()`/panic (`engine.cpp:638`), nunca en `handle_finished` (`engine.cpp:577`);
  `fade_in` siempre al arrancar (`audio_cue.cpp:46`, `video_cue.cpp:74`, `image_cue.cpp:38`). Los handles
  de la waveform (`waveform.js:351`) sí commitean `fade_out` bien; lo que faltaba era que el motor lo
  aplicara en el final natural. El envelope solo lo hizo visible.
- **Decisión de mecanismo (A vs B)**: el usuario pidió "lo mejor para la app". Reexaminado B (rampa armada,
  más simétrica en código) — se rompe bajo scrub (Active Cues/timeline/preview son de primera clase): al
  soltar en el 90% arma una rampa de duración completa que se pasa del fin, y arrastrar atrás sigue
  bajando. **A (multiplicador por posición) elegido**: seek/rate-proof por construcción, compone con el
  envelope por la misma multiplicación, sin coordinación con el stop.
- **Gap-checks que evitaron bugs**: (spec) imagen quedaba fuera en silencio — su fin lo programa el engine
  por `duration_override` con corte duro, mecanismo distinto → incluida con factor en tiempo-de-engine
  host-only; el early-return de `update()` (`media_playback.h:191`) mataría el fade sin envelope → guarda
  extendida + escritura de restauración; curva imprecisa → fijada a `1 − curve_value` (idéntica al stop y
  a lo dibujado). (plan) re-probe redundante del ancla — reusar el `base` ya sondeado en `create_instance`.
- **Implementación**: función pura `fadeout_gain` (header-only `fadeout.h`); `MediaPlayback::fadeout_factor()`
  + campos `MediaSettings` (`fade_out_ms`/`fade_out_curve`/`natural_end_ms`) + fix del gain; `AudioParams.fade_out`
  y wiring de audio/vídeo (pasan fade + ancla file-end); vídeo acopla opacity·factor con escritura on-change;
  imagen con `elapsed_`/`have_last_now_` (congela en pausa) que funde antes de `duration_override`.
  **Core, show_io, dev_server y UI sin tocar** (los handles ya existían).
- **Verificación offline**: host **1001 aserciones / 247 casos PASS** (baseline 960/231; +4 fadeout, +6
  media_playback, +1 audio_params, +1 audio_cue, +1 video_cue, +3 image_cue), sin regresión. Sin sonda CDP
  (comportamiento de motor, sin UI nueva).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo recompilado (5 .cpp modificados confirmados en el build;
  backup `20260726-135636.bak`), OBS (Steam) cerrado y relanzado limpio.
- **Smoke del usuario OK**: "todo funciona perfectamente". Los 4 caminos (audio a fin natural funde, stop
  sigue fundiendo, vídeo funde imagen+sonido, imagen temporizada funde) validados. Slice CERRADO.

### 2026-07-26 — Sesión 66: envelope de volumen (punto 5, parte de volumen) — HECHO, smoke OK

Parte de volumen del punto 5 ejecutada entera con `superpowers` (brainstorming → spec con gap-check →
plan con gap-check → ejecución inline 6 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-25-spectra-volume-envelope*`. Commits `fd98be4`(spec)…deploy.

- **Decisiones del usuario**: solo volumen en este slice; convivencia multiplicativa con los fades
  (`gain = master · fade_in · fade_out · env`); envelope en tiempo de archivo (se repite por vuelta
  con el loop); rango atenuación 0..unity (el master es el techo); segmentos lineales; edición en
  modo dedicado (toggle "Volume"). Pan y varispeed-ligado quedaron fuera (siguientes del punto 5).
- **Vía elegida**: composición en el host, dentro de `MediaPlayback::update()` (ya sondea `media_time`
  y ya escribe el gain). Descartadas: `fade_to` por segmento (frágil con loop/seek) y envelope
  por-muestra en el callback (sobredimensionado).
- **Modelo**: `EnvPoint{pos,level}` (ms absolutos de archivo, 0..1) en `AudioParams::volume_envelope`,
  persiste en `cue.params.volume_envelope` (`[[pos_ms,level],…]`), ausente = plana unity, sin
  migración. **Core y show_io NO se tocan** (params es JSON genérico); **dev_server NO se toca**
  (su `edit_cue` ya es genérico). Host + UI solo.
- **Módulo puro host** `envelope.{h,cpp}`: `envelope_gain(pts,pos)` (interp lineal, hold en extremos,
  coincidentes → gana el posterior, clamp [0,1]).
- **Composición** (`MediaPlayback`): guarda `envelope_`; cada tick escribe `base_volume · env(media_time)`
  por el `set_source_master`/`set_volume` de siempre. `base` = salida del fade o el master estático;
  `last_volume_` pasa a ser el BASE (pre-envelope) del que rampa un `fade_to` posterior. **NO se toca
  `FadeRamp` ni `fade_to`** (rampan el master a un absoluto; normalizarlos lo rompería). Con envelope
  vacío el comportamiento actual queda intacto (solo escribe en fade). Pasado desde audio y video cue.
- **UI**: módulo puro `volume_envelope.mjs` (add/move/remove/clamp/hit-test) + editor en `waveform.js`
  (toggle Volume, línea verde distinta de la naranja del fade, puntos `.wf-env-pt` arrastrables en 2D,
  doble clic añade/borra, línea plana implícita a 1.0 sin puntos). Estado `waveformEnvMode`/`envLive`
  en `app.js` (drag redibuja local vía rAF, commit `edit_cue` al soltar). `onSeek` cede la lane en
  modo envelope. Toma efecto en el próximo disparo (sin live-apply).
- **Gap-checks que evitaron bugs**: (spec) la normalización de `FadeRamp` propuesta rompía `fade_to`;
  (plan) un off-by-one en `update()` — evaluar `!vol_.active()` tras `advance()` se saltaba la
  escritura del valor final del fade (un fade_out no llegaría a 0). Ambos corregidos antes de codificar;
  el 2º con test de regresión.
- **Verificación offline**: core sin cambios; host **960 aserciones / 231 casos PASS** (envelope 13 +
  audio_params 6 + media_playback 3 nuevos, sin regresión). Módulo UI 5/5 node. Sonda CDP offline
  `tools/debug/probe_volume_envelope.py` **PASS a la primera** (toggle, add×2, drag mueve el punto,
  delete, sin errores).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo recompilado (símbolos `envelope_gain`/`volume_envelope`
  en binario; backup `20260726-000626.bak`) + 5 UI (`waveform.js`, `app.js`, `styles.css`,
  `strings.json`, `volume_envelope.mjs`). OBS (Steam) estaba cerrado; relanzado limpio.
- **Smoke del usuario OK**: "funciona todo perfectamente". Parte de volumen del punto 5 CERRADA.
- **Known-minor anotado** (sin arreglar): una cue cuyo envelope abre por debajo de 1.0 suena a master
  pleno un tick del engine antes de caer (`start()` escribe el master crudo; el envelope se compone en
  el 1er `update()`). El usuario no reportó clic. Follow-up posible: componer la escritura inicial.
- **Tras el smoke, el usuario reportó** que con keyframes + fade in/out, el fade-in multiplica bien con
  el envelope pero el fade-out no aparece al final. Debugging sistemático → **NO es el envelope**: causa
  raíz verificada = el `fade_out` solo se aplica al parar (`stop()`/panic), nunca en el final natural
  (`handle_finished` no lo toca); el `fade_in` sí en `start()`. Pre-existente, el envelope lo hizo
  visible. Verificado offline que al parar el fade-out sí multiplica con el envelope (test faithful
  1.0→0.5→0.0). Decisión del usuario: auto-aplicar el fade-out antes del final (nuevo slice, ver TODO
  "Auto fade-out antes del final natural"). Se hará en sesión nueva.

### 2026-07-25 — Sesión 65: corner-pin / keystone (punto 4 del plan) — HECHO, smoke OK

Punto 4 del plan ejecutado entero con `superpowers` (brainstorming → spec con 2 gap-checks → plan
con 2 gap-checks → ejecución inline 11 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-24-spectra-corner-pin*`. Commits `4afe4fb`…(deploy s65).

- **Diseño (decisiones del usuario)**: warp proyectivo de 4 esquinas por cue de vídeo/imagen (1 cue =
  1 warp). Flujo de ajuste en vivo arrastrando + botón "Preview on output"; shader propio dentro del
  plugin (nada de StreamFX/shaderfilter externo).
- **Modelo**: `CornerPin` (4 esquinas normalizadas 0..1, orden tl,tr,br,bl) dentro de `GeometryParams`;
  persiste en `cue.params.corners` (`[[x,y]×4]`), ausente = identidad, sin migración. El warp pasa
  SIEMPRE por el seam `set_corner_pin`, no por `set_geometry`.
- **Homografía**: función pura host (`corner_pin.cpp`, Heckbert cuadrado→quad + inversa) → matriz de
  muestreo 3x3 que consume el shader. Clamp de esquinas a [0,1] en v1 (keystone hacia dentro).
- **Frontera core/host**: virtual `CueInstance::set_corner_pin(array<double,8>)` (tipos de core),
  impl vídeo/imagen traduce a `CornerPin` y llama al backend. `Engine::set_corner_pin(cue_id, corners)`
  aplica al preview y a `live_of(cue_id)`.
- **Preview aislado**: slot `preview_` del engine FUERA de `live_` (no snapshot, no Active Cues, no
  choke/auto-follow), instancia congelada en in-point (start+pause), audio silenciado por el pause.
  Teardown en toggle off / cambio de selección / carga de show. Gated a tipos visuales en el bridge.
- **Shader real**: filtro `spectra_cornerpin` (`obs_source_info` de vídeo) + `.effect` HLSL
  (`data/shaders/corner_pin.effect`, muestreo perspectiva-correcto, transparente fuera de [0,1]); los
  9 valores de la matriz viajan por settings `m0..m8`, `video_render` los pasa como `cp_row0/1/2`.
  Corre en el hilo del engine como `set_geometry`.
- **UI**: pestaña Warp del panel inferior (`resolveBottomTab` + `canWarp`), módulo puro
  `corner_pin_editor.mjs` (hit-test/drag/clamp) + `warp.js` (canvas con quad y diagonales, 4 handles,
  Reset, toggle Preview; live `set_corner_pin_live` throttled por rAF, commit `edit_cue` al soltar).
- **Comandos bridge**: `preview_corner_pin{cue_id,on}` (gated visual) y
  `set_corner_pin_live{cue_id,corners}` (clave `cue_id`, no `cue`; corren en el hilo del engine).
- **Verificación**: core 221 casos / host 216 casos, todos PASS (los nuevos rojos antes del fix).
  Sonda CDP offline `tools/debug/probe_corner_pin.py` PASS (pestaña Warp, 4 handles, arrastrar →
  `set_corner_pin_live`, soltar → `edit_cue` con `corners`, toggle → `preview_corner_pin`, sin errores).
  Plugin `spectra-obs.dll` recompilado limpio (verificado símbolos `spectra_cornerpin`/`shaders/corner_pin.effect`).
- **Deploy**: dll (backup con fecha 20260725) + `data/shaders/corner_pin.effect` + UI
  (`warp.js`, `corner_pin_editor.mjs`, `layout.mjs`, `app.js`, `strings.json`). OBS (Steam) relanzado.
- **Smoke del usuario OK**: "el warp funciona perfectamente" (deformación en vivo en el program,
  preview, persistencia). Punto 4 CERRADO.
- **Bug de posición preexistente (resuelto en el mismo smoke, commit posterior)**: al probar, el
  usuario notó que una cue de vídeo con posición 0,0 aparecía en la esquina superior izquierda, no
  centrada. Causa raíz (systematic-debugging): `set_geometry` (`real_obs_backend.cpp`) pasaba x/y como
  coordenadas absolutas de escena con origen arriba-izquierda y alignment center, así que (0,0) ponía
  el CENTRO del vídeo en la esquina del canvas. Contradecía el diseño (`2026-07-05...:71` default
  "posición centrada") y el propio comentario de `GeometryParams` ("x/y offset from the anchor"). Fix
  (confirmado con el usuario, cambia dónde caen las cues con x/y no-cero previas): función pura nueva
  `resolve_position(anchor, x, y, canvas_w, canvas_h)` (host, 3 tests) que mapea el anchor a su punto
  de referencia en el canvas (center→centro, top_left→(0,0), bottom_right→(w,h)…) y suma el offset;
  `set_geometry` la usa. Ahora anchor center + (0,0) = centrado; x/y son offset desde el anchor. Host
  219 casos PASS. dll redesplegado (backup 20260725), OBS relanzado. **Smoke del usuario OK** ("va
  perfecto").
- **Mejora del preview: transporte + scrub (petición del usuario, brainstorming corto)**. El usuario
  pidió play/pause y un indicador pinchable de posición para ajustar sobre el vídeo en marcha (loop
  descartado por él para simplificar). Backend: `Engine::preview_play/pause/seek/preview_state`
  (delegan en la instancia `preview_`, sin ticking; loop no), comandos bridge
  `preview_play/pause/seek` + `preview_state` (devuelve `data`; sin ruta GET nueva). UI: fila de
  transporte en `warp.js` (▶/⏸ + barra de scrub con cabeza amarilla), el panel **sondea**
  `preview_state` cada 120 ms mientras el preview está on (`setWarpPreview` gestiona el intervalo;
  se autolimpia cuando el server reporta `active:false`). Core 11 casos corner_pin + host dispatch
  PASS; sonda extendida con round-trip del poll (fila aparece, ▶→⏸, scrub 50%). **Smoke OK**.
- **Fixes de UI del panel Warp (reportados en el smoke, systematic-debugging)**:
  1. El panel no tenía CSS → recuadro no encajaba y empujaba los controles fuera. Añadido CSS flex
     (`.warp` columna, `.warp-lane` crece, transporte fijo abajo).
  2. Recuadro pequeño + handles desalineados: el `<canvas>` es elemento reemplazado; con
     `position:absolute` y tamaño auto mantenía su 300×150 intrínseco. Fix: `width/height:100%`
     explícitos (verificado midiendo canvas vs lane en la sonda: `canvas_fills_lane`).
  3. Proporción: el recuadro se estiraba. Fix: `.warp-stage` centra un `.warp-lane` con
     `aspect-ratio:16/9` + `height:100%` (deriva el ancho; el panel siempre es ancho-corto).
     Letterbox/pillarbox que mantiene 16:9 (canvas OBS por defecto; si el canvas fuera otra
     proporción no coincidiría — pendiente si surge). Sonda: `lane_is_16_9`.
  4. Al pinchar una esquina el preview se destruía: `onCorner` posteaba `select` y `Engine::select`
     hacía `preview_stop()` incondicional. Fix: `select` solo tira el preview si cambias a **otra**
     cue; el arrastre ya no postea `select`. Core: tests "otra cue lo tira" / "misma cue lo mantiene".
  **Smoke del usuario OK final** ("todo perfecto"). Todos los fixes desplegados, OBS relanzado.

### 2026-07-24 — Sesión 64: 3 fixes de loop en vivo (cierre del bug abierto de s63)

Retomada la s63 desde su bug abierto. El usuario reportó tres síntomas en OBS real; los tres
resueltos con `superpowers:systematic-debugging`. Dos causas raíz distintas. Commits `17b7a48`
(contador) y `97b01ff` (playhead + doble conteo).

- **Síntoma A — contador de Active Cues invisible en vivo** (el bug abierto de s63). Causa
  confirmada en código: `loops_done/loops_total` solo viajaban en el snapshot completo
  (`applySnapshot`); las entradas `live` que nacen de los eventos SSE (`cue_started`/`cue_progress`)
  durante la reproducción no los llevaban → etiqueta vacía. La sonda offline pasaba porque
  `_set_live` inyecta por el camino del snapshot (patrón "offline pasa, real falla"). **Fix**
  (`17b7a48`): `Event` gana `loops_done/loops_total`, rellenados desde la instancia media en el
  callback `on_progress`; bridge los serializa en el frame SSE; `store.js` los aplica en
  `cue_progress`. Comando `_sse_live` nuevo en dev_server (crea la entrada solo por eventos, sin
  refetch) + escenario de regresión en `probe_active_loops`.
- **Síntoma B — playhead de la onda no recorre el loop; con fade "se para y no hace el loop"**
  (mismos síntomas 1 y 3 del usuario = una causa). El playhead estaba atado a `live.position`, que
  es monótona (acumula las vueltas cerradas para que la barra no retroceda). Al llegar a la duración
  se satura y el playhead se queda clavado al final —encima del fade— sin volver. **Fix** (`97b01ff`):
  `cue_progress` lleva ahora un `media_pos` aparte (posición real relativa al in-point, que sí salta
  atrás); `CueInstance::media_position()` nuevo (default nullopt → fallback a la monótona), audio/vídeo
  lo devuelven, `store.js` guarda `mediaPos`, la onda lo usa para el playhead.
- **Síntoma C — puso loop_count=3, hizo 2 y saltó**. OBS aplica los seeks en el hilo de media, así
  que tras el salto atrás `media_time` sigue devolviendo una posición pasada `loop_end` durante varios
  ticks; esos sondeos rancios contaban vueltas de más → auto-devamp prematuro (y con `loop_end == out`
  disparaban el fin por out-point antes de tiempo). **Fix** (`97b01ff`): detector de cruce armado
  (`region_armed_`), que solo cuenta un cruce estando armado y se re-arma con un sondeo desde dentro
  de la región (`rearm_if_landed`). `FakeObsBackend` gana `seek_latency` para reproducir el seek
  asíncrono; 2 tests de regresión (doble conteo y caso `loop_end == out`).
- **Verificación offline**: core 215 casos / host 205 casos, todos PASS (los tests nuevos rojos antes
  del fix). Sondas `probe_active_loops` (con escenario SSE), `probe_active_cues`, `probe_loop_count` PASS.
- **Deploy**: dll RelWithDebInfo recompilado (17:29, verificado fresco y con símbolos `media_pos`/
  `loops_total` en binario; backup con fecha 20260724) + `store.js`/`waveform.js`. OBS relanzado
  **pero quedó en el diálogo "Se ha detectado un error"** por un cierre con `Stop-Process -Force`
  (lección: cerrar OBS con gracia, no matar el proceso). El usuario debe elegir **Ejecutar
  normalmente** (no Modo Seguro, que desactiva el plugin) antes del smoke.
- **Smoke del usuario OK** (tras Ejecutar normalmente): "va perfectamente... hace las vueltas, lo
  marca con el playhead y además hace el devamp". Punto 3 del plan CERRADO.

### 2026-07-24 — Sesión 63: cuenta finita de loop (punto 3 reducido) — BUG ABIERTO en real

Punto 3 del plan ("slices de audio") **reducido por decisión del usuario** a lo único con valor para
directo: repetir la región de loop N veces y salir sola (auto-devamp), más un contador de vueltas en
Active Cues. Brainstorming → spec (2 gap-checks) → plan (2 gap-checks) → ejecución inline (7 tasks).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-23-spectra-loop-count*`. **Aparcados** N tramos,
skip (0) y múltiples regiones.

- **Diseño**: campo `loop_count` por cue (0/ausente = infinito; N≥1 = N vueltas y auto-devamp).
  Opción A elegida: duración finita para barra real + auto-follow. Contador Active Cues formato "2/3"
  (vuelta actual/total; ∞ = infinito; 1 = nada).
- **Ejecutado (commits `f34fc06`…`8931021`)**: `loop_count` en AudioParams+MediaSettings, conteo y
  auto-devamp por posición (`MediaPlayback`), conteo en camino EOF, helper `finite_loop_duration`,
  progreso monótono (`region_consumed`), campo "Loop count" en el inspector (`show_when loop:true`).
- **FIX de alcance (commit `5ae845b`)**: el primer smoke falló (loop infinito con y sin región). Causa:
  el conteo exigía handles de región explícitos en params. Ampliado: clip entero sin región + loop_count
  se pliega a `play_count=N` en `audio_params` (reusa la maquinaria de play_count); región explícita o
  derivada del out mantiene play_count 0. `finite_loop_` ya no exige handles.
- **Contador Active Cues (commit `8931021`)**: `loops_done`/`loops_total` de `CueInstance`→`LiveInfo`→
  snapshot→store→`sidebar.js` (`loopsLabel`). Getters en `MediaPlayback`.
- **Verificación offline**: core 213, host 202 (todos los nuevos + regresiones), sondas
  `probe_loop_count` y `probe_active_loops` PASS.
- **BUG ABIERTO (sin resolver al cierre)**: en OBS real el contador de Active Cues **no se ve** y la
  finitud del loop no se pudo verificar en vivo.
  - **Causa confirmada del 1er fallo**: el dll desplegado a media sesión era VIEJO — el deploy
    (15:22:59) corrió antes de que terminara el build del plugin (15:23:41) y copió el binario de
    anoche (sin `loops_total`, sin remap). Redesplegado el dll correcto (verificado en binario:
    contiene `loops_total`, +8KB). Tras redeploy el usuario seguía sin ver el contador.
  - **Diagnóstico live-CEF (read-only, :9222)**: el campo del inspector SÍ commitea `loop_count` y el
    bridge SÍ lo persiste (verificado con `edit_cue` directo, status 200); el descriptor del dll trae
    `loop_count`. El `live` del snapshot con el dll viejo NO traía `loops_done/loops_total`.
  - **Hipótesis principal para la próxima**: los campos `loops_*` viajan solo en el snapshot completo
    (`bridge_snapshot.cpp`), no en los eventos SSE incrementales (`cue_started`/`cue_progress`) que
    crean/actualizan las entradas `live` del store durante la reproducción → el contador queda vacío
    hasta un snapshot completo. Revisar `store.js` (handlers de eventos live) y si el engine emite
    snapshot en transiciones de vuelta. Verificar también en vivo la finitud del loop (no se pudo:
    OBS entró en diálogo de crash/safe-mode por cierres forzados repetidos, bloqueando el CDP).
  - Scripts de diagnóstico en scratchpad (`diag_loops.py`, `diag_field2.py`, `diag_bridge.py`,
    `diag_run.py`), no commiteados.
- **Estado del deploy**: dll correcto en `%ProgramData%\...\spectra-obs\bin\64bit\` (backups de la
  sesión con fecha 20260724). UI (`sidebar.js`/`store.js`/`styles.css`) desplegada. La cue 1 del show
  real quedó con `loop_count=2` de las pruebas.

### 2026-07-23 — Sesión 62 (cont.2): choke groups (punto 2 del plan)

Punto 2 del plan ejecutado. Brainstorming → spec (2 rondas de gap-check) → plan (2 rondas de
gap-check) → ejecución inline (5 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-23-spectra-choke-groups*`. Commits `b0b8156`…`f806c04`.

- **Modelo (decisión del usuario)**: campo `int choke_group{0}` por cue, estilo mute-group de sampler.
  Descartados en brainstorming group mode nuevo (sobrecarga un eje que va de secuenciar hijas, y no
  cubre cues detached de botón) y flag de button set (atado a esa superficie); el número por cue
  subsume ambos. Fade o corte: **lo elige el usuario con el `fade_out` que cada cue ya tiene**, sin
  campo nuevo (verificado que `Engine::stop` ya lo honra).
- **Engine**: `Engine::choke(const Cue&)` en `trigger_cue` (paso común de GO/directo/auto-follow),
  antes de `start_instance`. Escanea `live_`, recoge ids distintos de otras cues con el mismo
  `choke_group` (cualquier estado no `done`), y `stop()` cada uno. No se dispara en secuenciación
  interna de grupos ni en seek (esos llaman a `start_instance` directamente). Nunca se choka a sí
  misma (el retrigger ya lo gestiona).
- **Serialización**: un solo cambio en `cue_to_json`/`cue_from_json` cubre archivo + snapshot del UI
  (`show_to_json`) + commit del inspector (`edit_cue` usa `cue_from_json`). Sin tocar bridge.
- **UI**: campo numérico "Choke group" en `BasicsTab` para todos los tipos (junto a Armed), clamp a
  entero ≥ 0.
- **Casos límite documentados**: víctima que es grupo = corte seco del subárbol (comportamiento
  existente de `stop_now`, sin fade); chokar una hija secuenciada por un grupo vivo notifica al padre
  como hija terminada (aceptado; el uso de pads crea instancias independientes con `parent_serial=0`).
- **Gap-checks**: 2 rondas en spec (recogida de víctimas, asimetría de grupo, hija secuenciada,
  serialización única, validación del campo) y 2 en plan (bug real: el test de grupo referenciaba
  hijas por número cuando `live_count` toma el id → habría sido test falso; ids concretos del fixture
  en el probe; `<algorithm>` ya incluido; añadidos tests de pre-wait y de secuenciación interna que
  faltaban). En ejecución: el probe localiza el campo por texto de la label (el `id` de `Field` es la
  `key` de Preact, no un atributo HTML).
- **Verificación**: core 213 casos / 781 assertions PASS (+22 vs s62 cont.), 7 tests de choke, sonda
  `probe_choke_group` PASS (campo en hoja y grupo, `edit_cue` con `choke_group`). Plugin recompilado
  limpio.
- **Deploy**: dll (backup `spectra-obs.dll.20260723-212344.bak`) + `inspector.js` + `strings.json`,
  OBS (Steam) relanzado. **Smoke del usuario: "funciona todo perfectamente"**.

### 2026-07-23 — Sesión 62 (cont.): OBS cue ejecutada (punto 1 del plan)

Punto 1 del plan (originalmente Camera/Text/Mic) **replanteado y ejecutado como una sola cue-type
`obs`** que controla objetos de OBS, tras un brainstorming que descartó recrear sources. Brainstorming
→ spec (2 rondas de gap-check) → plan (2 rondas de gap-check) → ejecución inline (10 tasks TDD).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-23-spectra-obs-cue*`.

- **Replanteo (decisión del usuario)**: Camera/Text descartados (OBS los hace nativos y mejor;
  recrear el source = duplicar OBS = slop); Mic aparcado (su único valor era enrutar entrada viva a
  los buses de spectra). Línea: **OBS posee la composición; spectra la secuencia y dispara.** Como
  plugin nativo, llama a la frontend API de libobs directamente (sin obs-websocket).
- **Diseño**: cue-type `obs`, instantánea, con `CueInstance` real (NO interceptada por el engine como
  la control cue). Acciones v1: set escena, mostrar/ocultar source, mute/unmute, activar/desactivar
  filtro, transición (modo estudio), grabación/streaming start-stop, disparar hotkey (escotilla).
  Verbos explícitos. Target compuesto en params (`action`+`scene`/`source`/`filter`/`hotkey`),
  `cue.target` sin usar. Validate estructural por acción; existencia del objeto = blanda (edición +
  disparo), no rompe la carga.
- **Infraestructura nueva**: seam `ObsBackend` gana `enumerate_environment()` + 8 setters; bridge
  sirve `GET /api/obs_environment` (patrón del snapshot; `BridgeServer` gana un `ObsBackend&`);
  inspector con kinds dinámicos+dependientes `obs_scene`/`obs_source`(dep. scene)/`obs_filter`(dep.
  source)/`obs_hotkey` poblados desde la query, con `dropdown.js` (no select nativo). Icono `obs` +
  variantes por acción en la paleta. Columna Target vía `obsTargetLabel`.
- **Hilos**: queries any-thread (ref-counted); setters marshallados al hilo de UI con
  `obs_queue_task(OBS_TASK_UI)` (primer uso en el código); la tarea captura strings resueltos, nunca
  la instancia (que ya se destruyó). Errores al log, no por `on_error`.
- **Backend real**: enumeración excluye los wrappers privados (libobs no los enumera) y los buses
  `spectra_bus` (públicos); scene item por primera coincidencia recursiva en grupos; grabación/
  streaming idempotentes; transición no-op sin modo estudio; hotkey por nombre de registro estable.
- **Gap-checks**: 2 rondas en spec (camino de ejecución vs control cue, campos dinámicos/dependientes,
  modelo de datos, hilos, vida de la tarea, hotkey id estable, exclusión de buses…) y 2 en plan
  (CMake con dos listas, BridgeServer sin `ObsBackend&`, estilo `node:test`, store inmutable) — todos
  corregidos antes de ejecutar. En ejecución: include de Catch2 (`catch_amalgamated.hpp`), y la sonda
  usa IIFE async para leer `/api/lastpost`.
- **Verificación**: core 759, host 772 (+ tests de obs), node 13, sonda `probe_obs_cue` PASS (paleta,
  sección, show_when, dependencia scene→source, post de edit_cue, label de Target);
  `probe_cue_add_palette` actualizada al 6º icono. Plugin recompilado limpio.
- **Deploy**: dll (backup `spectra-obs.dll.20260723-154318.bak`) + 7 archivos UI, OBS (Steam)
  relanzado. **Smoke del usuario: "funciona todo perfectamente"** (incluida la escotilla del hotkey).

### 2026-07-22 — Sesión 62: plan de trabajo del backlog (orden acordado)

Continuación de la 61. Sin código. El usuario decide ejecutar todo el backlog abierto menos la
familia action/integration restante (§E/F) y pide orden de arranque. Orden acordado por valor/coste
creciente (registrado en la sección "Plan de trabajo" arriba): (1) cue-types Camera/Text/Mic,
(2) choke groups, (3) slices de audio, (4) corner-pin, (5) keypoints de automatización + varispeed,
(6) ejes de extensibilidad, (7) MIDI/OSC. Fuera: multi-surface (parado), multi-device (descartado),
§E/F restante (el excluido). El usuario pidió barrer la investigación 3 por si había más cue-types
afines: dentro de la categoría source solo hay 3 (Camera/Text/Mic, confirmado en §F). Los dos únicos
huecos extra de la tabla §E eran de transporte/control (Reset, Load) — se evaluaron y **se
descartaron** (decisión del usuario): stop+retrigger ya reinicia el estado (Reset redundante), no hay
latencia de carga que justifique Load, y el standby visual de vídeo se resuelve encadenando mostrar
vídeo + pausar (no hace falta un cue-type nuevo). Razonamiento del arranque: los cue-types afines son
casi triviales sobre el motor de sources, alto valor, y dan material empírico para el análisis
posterior de ejes de extensibilidad. Próximo: brainstorming para acotar Camera/Text/Mic antes de
tocar código.

### 2026-07-22 — Sesión 61: gap-check roadmap + features de QLab no cubiertas (investigación 3)

Sesión de análisis, sin código. Arranca leyendo `state.md`; deriva a revisar el roadmap y qué queda
diseñado por implementar.

- **Roadmap**: confirmado en `.archive/state-history-2026-07.md` (sesión 4) que eran **4 planes
  secuenciales** (core / host / bridge+UI / control externo). **No hay Plan 5**: el Plan 4 (§7 control
  externo, MIDI/OSC) es el último. Todo lo posterior fueron slices de gap-check, no planes numerados.
- **Gap-check dominio QLab (inv 1 y 2)**: todo implementado o en TODO. Verificado en código que faltaba
  confirmar: fill modes fit/fill/stretch **sí existen** (`enum FillMode` en `obs_backend.h`, en host no
  en core — por eso un grep a core dio vacío); campo `notes` existe (`cue.h:65`); arm/disarm existe en
  core (`cue.armed`). Curvas de fade separadas subida/bajada: **subsumido en los keypoints** (decisión
  del usuario), sin TODO propio; los fades actuales (modos + tiempos) se quedan como están.
- **Choke groups**: idea del usuario (no es de QLab). Exclusividad estilo drum pads para Action Buttons.
  Apuntado como TODO nuevo. Decidir si group mode nuevo, flag de button set, o ambos.
- **Investigación 3** (`docs/investigacion-hallazgos-3.md`, nueva): el usuario detecta que las
  investigaciones 1/2 no barrieron todo QLab. Búsquedas web (docs oficiales v5 + foros/GitHub OBS):
  - **Modelo de vídeo QLab v5**: jerarquía Stage → Region → Output Route → Device; stages ilimitados;
    cues targetean stages no devices; warp Perspective/Linear/Bézier; edge blending; masking; per-region
    warping. Spectra hoy = un stage con una region rectangular sin warp.
  - **Viabilidad OBS**: corner-pin viable (shader `obs-shaderfilter`/StreamFX); bézier/mesh y edge-blend
    difíciles (shader propio); masking viable (filtro nativo); multi-device no encaja (OBS ya es la capa
    de salida); multi-surface viable pero complejo.
  - **Tipos de cue v5**: ~20 (Audio, Mic, Video, Camera, Text, Light, Network, MIDI, MIDI File, Timecode,
    Group, Start/Stop/Pause/Load/Reset, Devamp, GoTo, Target, Arm, Disarm, Wait, Memo, Script).
- **Decisiones del usuario**: multi-device **descartado**; corner-pin de una superficie **recomendado**
  (mejor valor/coste, filtro shader, no toca el modelo de cue); multi-surface **idea parada** (sin cola);
  nuevos cue-types afines **Camera/Text/Mic** a TODO (fáciles en OBS, altos en valor); familia
  action/integration restante (Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo) bajo el
  paraguas §7/Plan 4.
- **5 TODOs nuevos** en `state.md`: choke groups, cue-types afines, corner-pin, multi-surface parado +
  multi-device descartado, familia action/integration.
- Sin cambios de código; árbol solo con `state.md` + `docs/investigacion-hallazgos-3.md`.

### 2026-07-22 — Sesión 60: gap-check diseño vs código, `preserve_pitch` eliminado

Revisión de `diseno.md` completo contra los TODO buscando huecos perdidos (petición del usuario).
Cubierto ya: crosspoints, geometría vídeo/imagen (`geometry_params.cpp`), autosave + recuperación
de crash (§3, en `bridge_server.cpp`/`plugin_main.cpp`), multi-listas, Action Buttons, logging,
hotkeys. Tres huecos reales encontrados:

- **`preserve_pitch` (flag que miente) — ELIMINADO del código vivo.** No era código muerto: el rate
  es una feature viva (campo "Speed" en el descriptor de audio y vídeo, 0.1–2.0, aplicado vía
  `speed_percent`). Lo falso era `preserve_pitch`: parseado, guardado y pasado al backend, pero
  **nunca honrado** (ffmpeg no preserva pitch), sin UI, default `true`. Decisión del usuario:
  preservar pitch (time-stretch) **descartado totalmente** (territorio de DAW, no se hará bien); el
  **varispeed se conserva** (control de velocidad con el tono desplazándose, útil en directo; el
  usuario lo retomará al construir los envelopes). Quitado de `audio_params.{cpp,h}`, `obs_backend.h`,
  `audio_cue.cpp`, `video_cue.cpp`, `test_audio_params.cpp`, `test-show.spectra`; nota falsa de
  `real_obs_backend.cpp` (que decía "recorded in state.md TODO" sin existir) corregida a la realidad;
  campo relabelado a "Speed (1 = normal; pitch shifts)" en ambos descriptores y en `dev_server`.
  `diseno.md` §1b actualizado. Behavior-preserving → **sin redeploy del dll** (sale con el próximo).
  Verificación: host 707 assertions / 180 test cases PASS (−1 assertion vs s59, la de `preserve_pitch`).
- **Slices de audio** — verificado como feature real de QLab (`qlab.app/docs/v5`), no relleno del
  diseño. Añadido como TODO nuevo (ver TODO). Sin abrir.
- **Rate 0.03–33** del diseño: inalcanzable (ffmpeg clampa 1..200 → 0.1..2.0). Anotado en `diseno.md`.

### 2026-07-22 — Sesión 59: loop points + devamp (diferido nº2 del editor de audio)

Cuarto y último slice del grupo A+B (orden 7→5→1→2). Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (17 tasks TDD), todo en una sesión. **No UI pura**: toca core, host
y UI, con recompilación de dll. Commits `172a153`…`d64710b` (spec `dc68cf8`, plan `3a69de4`).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-21-spectra-loop-devamp*`.

- **Precedente QLab** (verificado en docs durante brainstorming): slices con cuenta de repeticiones;
  salir del loop es un verbo propio (Devamp cue), no el stop; salida precisa al final del loop. Se
  copió el verbo aparte; NO los slices de N tramos (una región + cola basta). El usuario validó QLab
  como referencia ("mucho mejor").
- **Diseño** (decisiones del usuario, una a una): región de loop gateada en Loop on; devamp por dos
  vías (cue control + botón Active Cues), sin hotkey; el out corta la cola; seek más allá de loop end
  = devamp implícito. La costura del salto ya estaba medida (spec s45: ~44 ms, inapreciable) → sin
  spike. El usuario paró a preguntar "¿es lo mejor para la app?" cuando el spec creció; se acordó
  **partir en parte A (mover el out) + parte B (loop/devamp)** dentro de un solo slice/deploy.
- **Parte A — el out-point deja de ser `duration_override`**: hallazgo crítico del gap-check del spec.
  El override no solo daba duración finita (cortaba el vamp) sino que programaba una **parada dura**
  (`engine.cpp:254`). Cuarta vía elegida (recomendación mía sobre las 3 del spec): sacar el out a
  `media_out_ms` **siempre** (simétrico con `media_in_ms`), no solo con Loop on. Migración de esquema
  en `show_io.cpp` (`duration_ms`→`media_out_ms`, suma el in-point porque pasa de longitud a posición
  absoluta); `duration_of` deriva de `media_out−media_in`. El show real (`test-show.spectra`) intacto:
  su único `duration_ms` está en una cue image, que conserva el override. Consecuencia: el corte en
  out lo hace ahora el sondeo de posición de `update()` (Task 8), no el reloj del engine.
- **Parte B — el loop vuelve por posición**: `MediaSettings` transporta loop+out; `MediaPlayback`
  gana `setup_region` (clamp a [in,out], región efectiva solo con play_count 0 y end>start),
  `update()` sondea `media_time` y salta a loop_start con `seek_file` (coordenadas de archivo, sin
  sumar in-point — por eso helper aparte de `seek()`); `devamp()` baja la bandera; el bucle de
  `pending_ends_` gana `devamped_end` (una cue de región devampeada cuya cola llega al fin del archivo
  termina en `media_ended`, no reinicia — el loop infinito sin región de s45 queda intacto).
- **El verbo por las capas**: `CueInstance::devamp/vamping` (virtuales no-op); `Engine::devamp` +
  evento `cue_devamped`; acción `devamp` en la cue control; comando `devamp_cue`; flag `vamping` en
  `LiveInfo`→snapshot JSON→`store.js` (reset por `cue_devamped`, preservado entre ticks de progreso);
  `flattenActive` lo lleva a la fila; botón ⤼ en Active Cues solo si vampea.
- **Gap-check del plan** (7 huecos corregidos antes de ejecutar): cadena de `vamping` rota (el bridge
  no ve `live->media`, el flag debía nacer en core); corte del devamp roto para colas al fin del
  archivo; el out sin funcionar entre tasks 1 y 8; `pass_ms_` en `create_instance` no en `start()`;
  `Engine::devamp` con `live_of`/`live_` reales; 3 llamadas a `effective_media_duration` por archivo
  no 2; forma de fila `row.cue.id`. Hallazgo extra en ejecución: **vídeo comparte `AudioParams`**, no
  hay params separados.
- **Verificación**: core 759, host 708, node 97, sondas `probe_loop_devamp` (nueva) +
  `probe_waveform`/`probe_fade_curve`/`probe_stereo_waveform`/`probe_waveform_zoom` PASS en
  aislamiento. dev_server refleja `devamp_cue` + flag `vamping` en `_set_live`; la sonda activa Loop
  vía `edit_cue` para no tocar el fixture (probe_waveform sigue viendo 4 handles).
- **Deploy**: dll recompilado (backup `spectra-obs.dll.20260722-134924.bak`) + 6 archivos UI
  (`waveform.js`, `sidebar.js`, `active_cues.mjs`, `styles.css`, `strings.json`, `store.js`), OBS
  (Steam) relanzado.
- **Smoke del usuario**: destapó que los handles de loop nacían **sobre** los de in/out (loop_start=in,
  loop_end=out por defecto) y pintados debajo → se veían azules, parecía que in/out desaparecían; y sin
  poder mover loop_end hacia dentro no había cola. Fix (commit `d64710b`, UI pura): handles de loop a
  la banda inferior, verdes, pintados encima (z-index 3). Redeploy de `waveform.js`+`styles.css`.
  **Revalidación del usuario OK ("ahora está perfecto").** Aclarado al usuario: in/out (recorte del
  clip) y loop (subtramo que repite) conviven, no se sustituyen; la cola es el tramo loop_end→out.

**Grupo A+B COMPLETO (7→5→1→2, sesiones 56/57/58/59).** Diferidos del editor que quedan fuera del
A+B: (3) automatización de keypoints, (4) thumbnails de vídeo, (6) precomputar peaks al importar.

### 2026-07-21 — Sesión 58: zoom + scroll en la onda (diferido nº1 del editor de audio)

Tercer slice del grupo A+B (orden 7→5→1→2). Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (5 tasks), todo en una sesión. UI pura (el host ya entrega los
bytes por `/api/media`; decode, peaks y vista viven en JS). Commits de ejecución `22ab3e8`…`697bcf2`;
spec `44a867f`/`dff1f51`, plan `f025e29`/`1930f11`. Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-21-spectra-waveform-zoom*`.

- **Diseño**: ventana visible `[startMs,endMs] ⊆ [0,fileMs]`, todo el pintado/interacción mapea
  contra ella. Decisiones del usuario (una pregunta a la vez): rueda (zoom al cursor) + botones +/−;
  nitidez recomputando peaks desde las muestras crudas (no estirando los 2000); estado **efímero**
  (al cambiar de cue vuelve a full, no recuerda); sin auto-scroll del playhead (YAGNI).
- **Ejecución**: (1) `waveform_peaks.mjs` puro (`computePeaksRange`/`zoomWindow`/`clampWindow`, 11
  tests node); (2) `envelopePoints` gana `viewStartMs`/`viewSpanMs` retrocompatibles; (3) retención
  de `rawChannels`+`mono`+`sampleRate` en el decode y `paint` reescrito a ventana con **memo** de
  peaks por `(target,ventana,canales,ancho)` (playback no recomputa cada frame), `overflow:hidden`
  en `.wf-lane`, refactor fijado a full verificado por las sondas existentes; (4) vista efímera en
  `uiState.waveformView` con **reset por cambio de selección en `draw`** (no por escritura en
  render → evita `draw` re-entrante), controles rueda/botones/barra/shift-rueda + estilos + strings
  + sonda `probe_waveform_zoom.py`; (5) verificación + deploy.
- **Gap-checks**: spec — vista en `uiState` (precedente del timeline zoom) no en variable de módulo;
  memo de peaks por perf; retener `mono` completo además de `rawChannels`; firma de `envelopePoints`
  fijada; `.wf-lane` sin `overflow:hidden` hoy. plan — aserción de seek contra la ventana **actual**
  (post-scroll `s3,e3`) no la previa; `view()` de la sonda defensivo ante remonte del canvas;
  `fileMs≈500` (WAV fixture) aunque `durations["c1"]=83500`; `c2` (video) para el reset, no un grupo.
- **Tropiezo en ejecución**: `probe_waveform` falló una vez en el drag de fade-in (`select` en vez de
  `edit_cue`) — flake de timing (PASS al reejecutar sobre los mismos cambios y sobre baseline). No era
  regresión.
- **Verificación**: node 96/96; `probe_waveform_zoom` PASS (wheel 500→334, +botón →222 centrado,
  scroll mantiene span, seek dentro de ventana, reset a full, sin errores); regresiones
  `probe_waveform`/`probe_fade_curve`/`probe_stereo_waveform` PASS en aislamiento.
- **Smoke del usuario OK ("todo ok").** Deploy: 7 archivos UI (`waveform_peaks.mjs`, `curves.mjs`,
  `waveform_data.js`, `waveform.js`, `app.js`, `styles.css`, `strings.json`) al plugin instalado, sin
  recompilar dll, OBS relanzado.
- **Bug post-smoke: el thumb de la barra no se desplazaba** (la onda sí). Causa: el thumb usaba
  `pct()`, que es relativo a la **ventana visible**, así `pct(v.startMs)` valía 0 siempre y quedaba
  clavado en `left:0%`. Fix (commit `4f5b701`): posicionar el thumb contra el eje del **archivo**
  (`v.startMs / fileMs`). La sonda no lo cazó porque solo miraba `dataset.viewStart/viewEnd` (el
  estado, correcto), no la posición visual; ampliada con aserción de que el `left` del thumb crece
  tras el scroll (27.8% → 36.5%). **Revalidación del usuario OK ("va todo perfecto").**
- **Incidente de proceso**: reinicio del PC del usuario a mitad de sesión, sin poder atribuirlo a un
  comando concreto (no se ejecutó ninguno en ese turno). Precedente relacionado: BSOD en sesión 24.
  Candidato con más filo en el ciclo actual: el `taskkill /F /T /PID <chrome>` del `finally` de las
  sondas CDP (mata el árbol; sin verificar que el PID siga siendo Chrome). Sin endurecer.

**Próximo del grupo A+B: #2 loop start / release points sobre la onda.**

### 2026-07-21 — Sesión 56: fade handles como curva (diferido nº7 del editor de audio)

Primer slice del grupo A+B (orden 7→5→1→2, decisión del usuario) de los 7 diferidos del editor de
audio. Brainstorming → spec → gap-check spec → plan → gap-check plan → ejecución inline (4 tasks),
todo en una sesión. UI pura (el backend ya aplicaba `curve` en los fades por-cue). Commits de
ejecución `5a6e085`…`0855b9b`; spec `7d344f8`/`850c103`, plan `b7f2eb9`/`f40d88b`. Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-20-spectra-fade-curves*`.

- **Diseño**: (A) elegir la forma de `fade_in`/`fade_out` desde el inspector; (B) dibujar la rampa
  como línea de envelope sobre la onda **intacta** (decisión del usuario: opción envelope, no atenuar
  la onda — "se ve lo original que es más útil"). 4 presets del core (linear/ease_in/ease_out/s_curve),
  `custom` no se crea desde UI. Hallazgo clave: el engine y los cue-types **ya aplican** `curve`
  (`audio_cue.cpp:56`, `video_cue.cpp:70`, `image_cue.cpp:38`, `engine.cpp:608`) → item 7 = UI pura.
- **Ejecución**: (1) `curves.mjs` puro (`curveValue` espejo de `core/src/curve.cpp` + `envelopePoints`,
  11 tests node); (2) `Dropdown` de curva por fade en el inspector + fix de que commitear la duración
  descartaba la curva; (3) envelope en `waveform.js` (`paint` extendido con fades+curvas); (4) sonda
  `probe_fade_curve.py` PASS + regresión `probe_waveform` PASS + node 80/80.
- **Gap-checks**: spec — `edit_cue` del dev_server muta (no enlatado), sonda no toca el fixture por
  defecto, geometría de envelope como función pura (canvas no inspeccionable por DOM), `custom` con
  objeto `{shape,points}`. plan — hueco crítico: el panel inferior monta SOLO la pestaña activa
  (Inspector y Waveform mutuamente excluyentes, app.js:579-585) → sonda partida en 2 fases.
- **Tropiezo en ejecución**: un test de `envelopePoints` asumía un punto de muestreo exacto (`x===500`)
  que con fades de 700 no cae en la rejilla; reescrito a "ningún punto alcanza el tope". Implementación
  correcta.
- **Smoke OK** ("todo ok"). **Dos ajustes post-smoke** (commit `0855b9b`): (a) baseline de la envelope
  al **fondo** (`y=height·(1−g)`, silencio=−∞ como los DAW) en vez del centro; (b) preservar la curva al
  arrastrar el handle de fade en el waveform — `onFadeIn`/`onFadeOut` la reseteaban a linear (mismo bug
  que tenía el inspector). Sonda ampliada con aserción del arrastre (`drag_curve==ease_out`). Redeploy
  de `curves.mjs`+`waveform.js`, OBS relanzado. **Smoke final OK ("todo está ok").**
- Deploy: 4 archivos UI (`curves.mjs` nuevo, `waveform.js`, `inspector.js`, `strings.json`) al plugin
  instalado, sin recompilar dll (servido estático por path, `bridge_routes.cpp:resolve_static`).

### 2026-07-21 — Sesión 57: onda estéreo/multicanal toggleable (diferido nº5 del editor de audio)

Segundo slice del grupo A+B (orden 7→5→1→2). Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (8 tasks), todo en una sesión. UI pura (el host ya entrega los
bytes del media por `/api/media`; decode y peaks viven en JS). Commits de ejecución
`59a4f5f`…`a545051`; spec `d9ecf39`/`5e3e357`, plan `67554a8`/`4220727`. Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-21-spectra-stereo-waveform*`.

- **Diseño**: toggle mono/canales como **preferencia global de UI** (no por-cue), archivo mono →
  una sola onda, y **generalizado a N canales** (petición del usuario: hay audios de 3+ canales;
  5.1/7.1 → una banda por canal, alto repartido a partes iguales, sin scroll, el panel es
  redimensionable). La vista mono actual (`mixdown`) se conserva.
- **Ejecución**: (1) `channelBands(height,n)` puro en `waveform_peaks.mjs` (geometría de bandas
  apiladas, `n===1` = geometría mono, 3 tests node); (2) flag `waveformStereo` en `layout.mjs`
  (default false, persistido); (3) peaks por canal en `waveform_data.js` (`channelPeaks[]` +
  `channels`, junto al `peaks` mono); (4) `paint` de `waveform.js` reescrito a N bandas en un
  **canvas único** (overlays —handles/seek/playhead/envelope— a altura completa del stack,
  separador fino entre bandas, `dataset.view`/`dataset.channels`); (5) wiring del prop desde
  `BottomPanel` (patrón `zoom`/`setZoom`, `toggleWaveformStereo`→`setLayout`) + strings + CSS;
  (6) fixture WAV del dev_server pasado a estéreo (L base, R octava a media amplitud); (7) sonda
  `probe_stereo_waveform.py` PASS + regresiones `probe_waveform`/`probe_fade_curve` PASS + node
  84/84; (8) deploy 7 archivos UI + smoke.
- **Gap-checks**: spec — `WaveformPanel` recibe solo `st` (el layout vive en `uiState.layout`) →
  props desde `BottomPanel`; init de `channelPeaks/channels` en loading/error; el toggle solo con
  onda lista (panel contextual) + deshabilitado en mono; fixture mono confirmado → pasarlo a
  estéreo sin regresar sondas. plan — ubicación del helper `toggleWaveformStereo` (hoisting, movido
  tras `setLayout`).
- **Tropiezo en ejecución**: `probe_waveform` falló al correrlo encadenado (`&&`) justo tras
  `probe_stereo` — contención del puerto 8765 (cada sonda arranca su propio dev_server, el teardown
  no libera el puerto a tiempo). En aislamiento PASS; no era regresión del código.
- **Smoke del usuario OK ("todo ok").** Deploy: 7 archivos UI (`waveform_peaks.mjs`,
  `waveform_data.js`, `layout.mjs`, `waveform.js`, `app.js`, `strings.json`, `styles.css`) al plugin
  instalado, sin recompilar dll, OBS relanzado.

**Próximo del grupo A+B: #1 zoom + scroll en la onda.**

### 2026-07-20 — Sesión 55: iconos por tipo de cue ejecutados (columna izquierda)

Repaso de estado (multi-listas, MIDI/OSC) → brainstorming → spec → gap-check spec → plan → gap-check plan
→ ejecución inline (5 tasks), todo en una sesión. UI-only (`host/data/ui/**` + `dev_server.py` + sonda).
Commits de ejecución `bea6dce`…`68f843c`; spec `78adfd8`/`b2f2379`, plan `831b8c0`/`a9b2777`.

- **Repaso previo**: aclarado que el fade-handles-como-curva es el diferido nº7 del editor de audio (no
  task aparte); que el "sidebar tipo QLab" tiene solo 3 slices (1/2/2b/3, completo s52), sin slice 4; y
  que MIDI/OSC vive solo en `diseno.md` §7 ("Plan 4"), sin spec/plan/código — **anotado como TODO nuevo**
  de integraciones para no perderlo.
- **Diseño**: decisiones del usuario (una pregunta a la vez): solo tipo base (5 iconos), cada cue muestra
  su icono incluidas las hijas de grupo, monocromo `currentColor`, columna propia a la extrema izquierda
  (no se indenta), Lucide inline sin dependencia. Enfoque "preparado para tipos futuros" resuelto barato:
  fallback genérico + hook opcional `descriptors[type].icon` (sin abrir la API C++ de extensibilidad).
  Gap-check del spec (5 huecos: franja de color a la celda de icono, `<th>` vacío, `currentColor` en SVG,
  grupos sin descriptor, fixture de la sonda). Gap-check del plan (5: forma real de la cue del fixture sin
  `duration_ms`/`notes`/`color`, `tdStyle` opcional verificado, `descriptors` inicial `{}`,
  `dangerouslySetInnerHTML` sin precedente, regresiones ampliadas).
- **Ejecución**: (1) `cue_icons.mjs` puro + 5 tests node; (2) celda de icono como primera de `CueRow` +
  franja movida + `<th>` + selector running a `nth-child(2)` + CSS `.cue-icon`; (3) cue `image` (`i1`) al
  fixture del dev_server (los otros 4 tipos + grupo con hija ya estaban); (4) `probe_cue_icons.py` PASS
  (9 headers, svg por fila, 6 `data-icon` correctos incluida la hija g1a=audio, `currentColor`);
  (5) suite node 65/65, deploy de 3 archivos UI al plugin instalado (sin recompilar dll), OBS relanzado.
- **Tropiezo en las regresiones**: 3 sondas parecían fallar; causa = las sondas **antiguas** (seek_row,
  seek_ruler, inspector_bottom) asumen un `dev_server` externo ya corriendo (las nuevas lo arrancan solas),
  y el comando de regresión del plan no lo contemplaba. Con server externo las 3 PASS. Descartada regresión
  de código restaurando los archivos a pre-ejecución (fallaban igual sin server). Y `node --test <dir>` no
  descubre en Node 24: usar glob `host/data/ui/*.test.mjs`.
- **Smoke del usuario OK** ("me encanta cómo está"). **Ajuste post-smoke**: icono de audio cambiado de
  `audio-lines` (onda de líneas) a `volume-2` (altavoz con ondas) por preferencia del usuario; redeploy +
  OBS relanzado.

### 2026-07-20 — Sesión 55 (cont.): paleta de iconos para añadir cues (click + drag)

Segunda feature de la sesión, salida del smoke de iconos. Brainstorming → spec → gap-check spec → plan →
gap-check plan → ejecución inline (4 tasks). UI-only. Commits de ejecución `9bdd04f`…`fec8d9e`; spec
`8ea5491`/`0a59bbd`, plan `357b556`/`0fb88d1`.

- **Diseño**: reemplazar el dropdown "add-cue" por una fila de 5 iconos (`cue_icons.mjs`). Decisiones del
  usuario: grupo = un icono con modo `timeline` por defecto (ajustable en inspector), no submenú de modos;
  click = añadir tras la selección; drag = drop-zones before/after/into del D&D de mover cues; soltar fuera
  = cancela. Gap-check del spec (4: `add_cue` del dev_server es enlatado → verificar por `/api/lastpost`;
  `group` no es descriptor, se añade aparte; `uiState.drag` render-safe; click sin selección hereda el add
  actual). Gap-check del plan (5: espera del playhead en la sonda tras `select`; `LAST_POST`/endpoints;
  import `Dropdown` se mantiene; orden `DESCRIPTORS`; propagación de `select`).
- **Ejecución**: (1) `resolveDropTarget(show, overId, zone)` extraído de `computeMove` (DRY), 12/12 dnd
  tests; (2) `Toolbar` con la paleta (`onPalettePointerDown` + `addCueOfType`), quitados los locals
  `add`/`groupModes`, CSS `.cue-palette`; (3) `probe_cue_add_palette.py` PASS (5 iconos en orden, click
  tras c1, drags before/after/into resuelven la location, drop-fuera no postea); (4) node 69/69, regresión
  `probe_seek_row` PASS, deploy de 3 archivos UI, OBS relanzado.
- **Tropiezo en la sonda**: los drags no posteaban porque dispatchaba `pointermove`/`pointerup` en `window`,
  y el handler (como `onRowPointerDown`) escucha en `document` — un evento sintético en `window` no baja a
  `document` (window es su ancestro). Arreglado dispatchando en `document`; el código de producción era
  correcto. `add_cue` del dev_server es enlatado (no muta), así que la sonda verifica el comando por
  `/api/lastpost`.
- **Smoke del usuario OK** ("todo está perfecto").

### 2026-07-20 — Sesión 54: editor de clip de audio ejecutado (onda + in/out + fades)

Ejecución inline del plan del editor de audio (9 tasks TDD, 10 commits `ac94a61`…`1052a86`).
Interfaces verificadas contra el código real antes de cada task.

- **Task 1 (`ac94a61`)**: `waveform_peaks.mjs` puro (`mixdown` + `computePeaks`), 6 tests node.
- **Tasks 2-3 (`6767933`/`a078e7e`)**: ruta `GET /api/media?cue=<id>` + MIME audio/vídeo en
  `bridge_routes`; `BridgeServer::begin_serve_media`/`serve_media` sirven los bytes del target de la
  cue cruzando al hilo del engine para resolverla (mismo hop que `api_snapshot`), 404 si falta.
  Plugin recompila con el switch exhaustivo.
- **Task 4 (`6381270`)**: `resolveBottomTab(chosen, canTimeline, canWaveform)` honra `waveform`.
- **Tasks 5-6 (`4b5e682`/`4b12eaf`)**: pestaña Waveform contextual (audio/vídeo, sticky como
  Timeline); `waveform_data.js` (fetch + `decodeAudioData` + cache de peaks por target, redraw async
  vía `setRedraw`); `waveform.js` pinta la onda en canvas por callback `ref` (eje = archivo, región
  fuera de in/out atenuada) y añade handles de trim in/out, fades in/out, seek por click y playhead
  vivo (`inMs + live.position`), reusando el patrón drag+`edit_cue`/`seek_cue` del timeline.
- **Task 7 (`6c4ea98`)**: `dev_server` genera un WAV fixture en memoria y lo sirve en `/api/media`.
- **Task 8 (`1052a86`)**: sonda `tools/debug/probe_waveform.py` (dev_server propio + Chrome headless),
  PASS 8/8: tab para audio y no para grupo, canvas + 4 handles tras el decode, drags in/out/fade →
  `edit_cue`, click a media onda → `seek_cue`, sin errores.
- **Task 9**: suite offline verde (node 60/60, host 661 aserciones, sonda PASS). Plugin recompilado
  (RelWithDebInfo), backup `spectra-obs.dll.20260717-191642.bak`, dll + 7 archivos UI
  (`waveform_peaks.mjs`/`waveform_data.js`/`waveform.js`/`layout.mjs`/`app.js`/`strings.json`/
  `styles.css`) copiados al instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("está todo ok").**

Dos desviaciones del plan cazadas en ejecución: (1) el test single-channel de `mixdown` comparaba un
`Float32Array` contra literales dobles (0.2 no es representable en f32) — corregido a comparar contra el
input roundtrippeado; (2) **bug real destapado por la sonda** (`4470ba4`): en el primer render `st.show`
es `null` y `waveformAvailable`→`findCue` desreferenciaba `show.lists`, reventando todo el árbol de
render — añadido guard `if (!st.show) return false;` (el gap-check del plan no cubrió ese primer render).
La ruta va en `tools/debug/`, no `host/tools/debug/` como decía el plan.

**Petición del usuario tras el smoke** (nuevo diferido nº7 del editor): los fade handles deben dibujar
la rampa como **curva** sobre la onda (para ver que hacen un fade) y la forma ser elegible entre las 3
típicas (ease in / ease out / linear). Anotado en el TODO del editor.

### 2026-07-17 — Sesión 53: diseño del editor de clip de audio (spec + plan), sin código de producción

Brainstorming → spec → gap-check del spec → plan → gap-check del plan, todo en una sesión. Cero
código de producción. Commits: `a8b27ad` (spec), `e201465` (gap-check spec), `34a494d` (plan),
`565b7be` (gap-check plan).

- **Decisiones del usuario** (brainstorming, una pregunta a la vez): alcance recortado a **onda +
  in/out + fades**, para **audio Y vídeo** (solo la onda; thumbnails de vídeo a diferidos);
  **fit-to-width sin zoom**. Regla explícita del usuario: todo lo diferido va a un TODO propio
  (cumplido, 6 ítems).
- **Investigación (a petición del usuario, no de memoria)**: (1) sacar la onda vía C++/OBS media
  source queda **descartado por diseño** — el audio de libobs es tiempo real pull-based (1024
  muestras/tick), no decode offline del archivo entero. (2) Estado del arte = eje decode-al-vuelo
  vs precomputar (BBC waveform-data/peaks.js). (3) **WaveSurfer v7** (BSD-3, plugins Regions +
  Envelope que cubrirían in/out y fades/automatización) evaluado y **descartado**: el host es el
  motor único (sincronizar el cursor de la lib sería costura viva), el modelo de fade del core es
  simple (Envelope es puntos arbitrarios), y una lib imperativa de canvas rompe la metodología de
  módulos puros + test node. Decisión tomada con criterio y validada por el usuario ("hazlo todo
  nosotros").
- **Spec** (`...specs/2026-07-17-spectra-audio-clip-editor-design.md`): hand-rolled; ruta
  `/api/media?cue=<id>` sirve los bytes por id de cue (confinamiento natural); decode en JS al
  seleccionar → `waveform_peaks.mjs` puro; pestaña Waveform contextual (audio/vídeo) en el panel
  inferior, sticky como Timeline; edición reusando el patrón drag+`edit_cue` del timeline;
  playhead reflejado de `st.live`. **Gap-check (7 huecos)**: cruce de hilos `engine_.post` para
  resolver la cue (el show vive en el Engine); `case` en el switch de `handle()`; el snapshot
  `live` no trae position (playhead arranca en el in-point hasta el primer `cue_progress`);
  playhead dibujado en `media_in_ms + position` (eje = archivo, position = elapsed); `canWaveform`
  reusa `findCue` de `dnd_drop.mjs`; `decodeAudioData` en el CEF es **asunción a validar en el
  smoke** (la sonda headless sí lo tiene); clamps de fade.
- **Plan** (`...plans/2026-07-17-spectra-audio-clip-editor.md`, 9 tasks TDD): (1) `waveform_peaks.mjs`
  puro; (2) ruta + MIME; (3) servido cross-thread en `bridge_server`; (4) `resolveBottomTab` gana
  `canWaveform`; (5) milestone de render (`waveform_data.js` cache/decode + `waveform.js` +
  wiring); (6) edición (trim/fades/seek/playhead); (7) fixture WAV en `dev_server`; (8) sonda CDP;
  (9) deploy + smoke. **Gap-check del plan (3 arreglos)**: verificado que los tests de 2 args de
  `resolveBottomTab` en `layout.test.mjs` siguen verdes con la firma de 3 args y que `app.js:502`
  es el único call site de producción; arreglado el desajuste `durations` (83500 en el fixture) vs
  duración real del WAV de prueba (500 ms) clampando `outMs` al eje del archivo (Task 5) y los
  fades a la ventana real `winMs` (Task 6).

**Próxima sesión: ejecución INLINE del plan** (9 tasks con checkpoints, como sesiones
41/43/45/47/49/51/52). El riesgo del codec en el CEF se cierra solo en el smoke (Task 9).

### 2026-07-17 — Sesión 52: slice 3 ejecutado (Active Cues) — sidebar tipo QLab completo

Brainstorming → spec → gap-check del spec → plan → gap-check del plan → ejecución inline (6 tasks), todo en
una sesión. Cero backend nuevo (solo `host/data/ui/**` + `dev_server.py` + sonda). Commits de ejecución
`12cbada`…`a4c1bd2`; spec `1282977`, plan `b69d5de`.

- **Diseño**: decisiones del usuario vía preguntas — controles Pause/Resume + Stop + scrub (reusan comandos
  existentes, sin fader de volumen en vivo); jerarquía ligera para grupos; extras Pause/Resume/Stop All +
  click-to-select + tiempo restante. Gap-check del spec cerró 4 huecos verificados en código: click-select
  no basta con `select` para listas no activas (postear `set_active_list` primero) ni para cues de button
  set (`list_of` null → inerte); `applySnapshot` fija `progress:0`; Stop All = panic (fade + doble corte);
  recorrido de button sets solo por slots con `cue` embebida (los `cue_ref` ya van por las listas).
- **Gap-check del plan (crítico)**: la versión previa sembraba `g1` live en el SNAPSHOT por defecto →
  habría roto `probe_seek_armed`/`probe_seek_ruler` (exigen g1 parado) que usan ese fixture; y el ticker
  `("c1",)` resucitaba cues tras Stop. Rediseñado a comando dev-only `_set_live` + `TICK_IDS` (default
  `["c1"]`, byte-idéntico para las sondas existentes); los handlers de transporte mantienen `TICK_IDS`.
- **Task 1** (`12cbada`): `active_cues.mjs` puro. El test destapó un fallo de diseño: una hija disparada
  directa está viva con su grupo parado; `flattenActive` recorre todo el árbol con `depth` = nº de ancestros
  vivos (no "descender solo bajo grupo vivo", que la habría ocultado). 5 tests node.
- **Tasks 2-3** (`c0dabeb`/`31ca7a5`): `ActiveCuesPanel`+`ActiveCueRow` en `sidebar.js` (cabecera global,
  fila con estado/indent/nombre/restante/⏸▶⏹/barra), strings y CSS. `listOfCue` no la usa el panel (el
  `listId` viaja en la fila); queda para su test.
- **Task 4** (`a370927`): `dev_server` con `_set_live`, `pause_cue`/`resume_cue`/`stop_cue`/`pause`/`resume`/
  `panic` y ticker por `TICK_IDS`. Smoke por curl OK; `panic` deja `live` vacío.
- **Task 5** (`a4c1bd2`): `tools/debug/probe_active_cues.py` instala la jerarquía por `_set_live` y verifica
  cabecera, `row_ids` `["1","3","3.1","3.2"]`, indents `[0,0,14,14]`, grupo indefinido con `.ac-track.loop`,
  pausa, click-select (playhead→c1), stop quita fila, Stop All → vacío + botones deshabilitados. PASS 11/11.
- **Task 6**: node 53/53, regresión `probe_sidebar_lists`/`probe_button_sets` PASS (fixture por defecto
  intacto). Desplegados 4 archivos UI (`active_cues.mjs`/`sidebar.js`/`strings.json`/`styles.css`) al plugin
  instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("va todo perfecto").**

Con el slice 3 cerrado, el **esfuerzo "sidebar tipo QLab" (slices 1, 2, 2b, 3) queda completo**. Sin
próximo slice definido; TODOs abiertos: iconos por tipo de cue, editor de clip de audio, ejes de
extensibilidad, migrar selects nativos si dan síntomas.

### 2026-07-16 — Sesión 51: slice 2b ejecutado (Button Sets)

Ejecución inline del plan del slice 2b (10 tasks TDD, 9 commits `ac15cc6`…`fa58939`). Interfaces
verificadas contra el código real antes de cada task.

- **Task 1 — swap del modelo (`ac15cc6`)**: `ButtonSet{id,name,rows,cols,pages,layout}` +
  `Show.button_sets`/`active_set_id`/`find_set`/`active_set`; `find_cue`/`for_each_cue` recorren todos
  los sets; engine siembra "Set 1" en el constructor y normaliza en `load_show`; `SetButtonCommand`/
  `SetButtonGridCommand` con `set_id` primero; `show_io` migra el formato plano legacy a un único
  "Set 1" (helpers `slot_to_json`/`slot_from_json`); bridge `set_button`/`set_button_grid` resuelven
  set (default activo, `no such set` si no existe).
- **Tasks 2-3 (`11d088d`/`1fbb95a`)**: `EventType::active_set_changed` con `Event::set_id` dedicado,
  `Engine::set_active_set` (navegación), `EngineSnapshot::active_set_id`; `sse_frame` lleva `set_id`
  y el snapshot del bridge `active_set_id`.
- **Tasks 4-5 (`d416a68`/`e3341d3`)**: `AddSetCommand`/`RenameSetCommand`/`ReorderSetCommand`/
  `RemoveSetCommand` (out-of-line, reactiva vecina, `cues_removed_on_apply`); 5 handlers de bridge con
  `unique_set_name` ("Set N") y guarda de último set; `remove_set` recolecta owned cues (con hijos)
  para parar instancias vivas.
- **Tasks 6-7 (`7a494d6`/`82c505f`)**: helper puro `activeSet(show, activeSetId)` (fallback al primero);
  panel de botones lee el set activo y todos los posts llevan `set_id`; hotkeys locales miran solo el
  set activo; store `activeSetId` + caso `active_set_changed`; sidebar con `SetRow` (activar/renombrar/
  reordenar/borrar, ✕ deshabilitado en el último), strings "Lists & Sets"/"Button Sets"/"+ New Set".
- **Tasks 8-9 (`55e2ee4`/`fa58939`)**: dev_server reformado a `button_sets` + 5 comandos de set; sonda
  `tools/debug/probe_button_sets.py` PASS (sección, add/activar con el panel siguiendo el set, drag
  reorder vía DataTransfer sintético, borrar, sin errores); sonda de listas re-scoped y re-PASS.
- **Task 10 — deploy**: plugin recompilado (RelWithDebInfo), backup `spectra-obs.dll.20260716-203047.bak`,
  dll + 8 archivos de UI copiados al instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("todo ok").**

Desviaciones del plan cazadas en ejecución: dos consumidores más del modelo plano que el grep del plan
no listaba (`host/tests/test_bridge_commands.cpp:484-549` y el lookup de botón seleccionado de
`inspector.js:295`), migrados en Tasks 1/6; y `SetRow` compartía la clase `.list-row` con las filas de
lista, ambiguo para las sondas → clase adicional `.set-row` y sonda de listas ajustada a `:not(.set-row)`.

Suites finales: core 742 aserciones (199 casos), host 656 (163), UI node 48/48.
**Próximo: slice 3 (Active Cues)** — la otra pestaña del sidebar, sin diseñar aún.

### 2026-07-16 — Sesión 50: diseño del slice 2b (Button Sets), sin código de producción

Brainstorming → spec → plan del slice 2b, con gap-check del spec y del plan contra el código real.
Cero código de producción. Commits: `3816b12` (spec), `d0630fc` (gap-check spec), `737496b` (plan),
`89aac2a` (gap-check plan).

- **Decisiones del usuario** (brainstorming): nada de "cart" (término QLab) — cada grid conmutable es un
  **Button Set** ("Set N", sección del sidebar "Button Sets"; internos `button_sets`/`active_set_id`);
  **páginas se mantienen por set** (páginas paginan una superficie; sets son superficies con nombre);
  puntero `active_set_id` independiente de la lista activa; cambiar de set = navegación, no dirty;
  no se puede borrar el último set; hotkeys locales de botones miran solo el set activo.
- **Spec** (`...specs/2026-07-16-spectra-button-sets-design.md`): swap del modelo plano a
  `vector<ButtonSet>{id,name,rows,cols,pages,layout}`; migración legacy → único set "Set 1" en
  `show_io`; 4 comandos con undo espejando los de lista; 5 handlers de bridge (`unique_set_name`,
  guarda de último set); panel/hotkeys/sidebar/store en UI. **Gap-check del spec (5 huecos, `d0630fc`)**:
  `active_set_changed` necesita plumbing dedicado (`Event::set_id` + `sse_frame` +
  `EngineSnapshot::active_set_id` — las listas reusaron el `list_id` que el frame ya llevaba, los sets no);
  `find_cue` debe recorrer los owned cues de todos los sets (es la ruta de disparo de un botón:
  `play_cue`→`trigger`→`find_cue`), `erase_cue` no cambia (solo listas); fallback de `active_set_id` en
  `show_io` para round-trip sin Engine; SNAPSHOT del `dev_server` reformado a `button_sets`; tests con el
  modelo plano a migrar.
- **Plan** (`...plans/2026-07-16-spectra-button-sets.md`, 10 tasks TDD): Task 1 = swap del modelo
  (refactor C++ atómico: struct + serialización + migración + comandos SetButton* con `set_id` + bridge +
  tests existentes + siembra del set por defecto en el Engine); 2 = evento + `set_active_set` + snapshot;
  3 = wiring host (sse_frame/bridge_snapshot); 4 = comandos core; 5 = handlers bridge; 6 = panel UI +
  hotkeys + store; 7 = sección del sidebar + strings + css; 8 = dev_server; 9 = sonda CDP
  `probe_button_sets.py`; 10 = deploy + smoke. **Gap-check del plan (8 huecos, `89aac2a`)**:
  `ShowParseResult` es `{ok,show,error}` (no optional); registro de tests en `core/CMakeLists.txt`
  (lista explícita, no `tests/CMakeLists.txt`); valores reales de strings ("+ New Cart",
  `tab_lists`="Lists & Carts" → "Lists & Sets"); `test_bundled_show.cpp` limpio (fuera del plan) y el
  que sí toca botones es `test_bridge_snapshot.cpp:165`; receta concreta para `test_action_buttons.cpp`
  (los Shows a mano deben sembrar un set; comandos con `set_id` primero); setter `editingSetId` concreto
  en `app.js`; aserción de snapshot ubicada en el test real; y **la siembra del set por defecto movida de
  Task 2 a Task 1** (los fixes de tests basados en Engine del propio Task 1 llaman `active_set()`, que
  sería null sin ella).

**Próxima sesión: ejecución INLINE del plan del slice 2b** (10 tasks con checkpoints, como sesiones
41/43/45/47/49). Al cerrar el smoke, tachar el slice 2b, añadir History y encarar el slice 3 (Active Cues).

### 2026-07-16 — Sesión 49: slice 2 ejecutado (sidebar + listas múltiples, gap-check nº3 cerrado)

Ejecución inline del plan del slice 2 (12 tasks TDD, 11 commits `2e5274d`…`226f4ec`). Interfaces
verificadas contra el código real antes de cada task.

- **Core (Tasks 1-5, commits `2e5274d`/`27f2f72`/`62f718d`/`217d83f`/`076fe25`)**: `EventType::active_list_changed`
  y `Engine::set_active_list` lo emite (navegación, no dirty). Cuatro comandos con undo espejando los de bus:
  `AddListCommand` (append + activa, revert restaura activa previa), `RenameListCommand`, `ReorderListCommand`
  (mueve a índice, no toca activa), `RemoveListCommand` (out-of-line en `commands.cpp` como `RemoveBusCommand`;
  reactiva vecina por índice, `cues_removed_on_apply` para que el engine pare instancias). Test nuevo
  `test_list_commands.cpp` (7 casos `[lists]`). Suite core 700 aserciones (188 casos).
- **Bridge (Tasks 6-7, commits `fc7fd47`/`2b3a301`)**: 5 handlers en `bridge_commands.cpp` con helpers
  `unique_list_name` (auto-nombre "Cue List N" sin colisión) y `collect_cue_ids` (recursivo para grupos);
  `remove_list` rechaza la última lista. Suite host 634 aserciones (159 casos).
- **UI (Tasks 8-9, commits `407f90e`/`32e23a4`)**: `layout.mjs` gana `sidebarWidth`/`sidebarHidden`/
  `clampSidebarWidth` (180..480, node 11 tests). `sidebar.js` nuevo (pestañas Lists & Carts | Active Cues;
  filas de lista con activar/renombrar-doble-clic/arrastrar-reordenar/borrar; secciones Carts y Active en stub);
  store maneja `active_list_changed`; `app.js` añade 3ª columna, toggle Sidebar en el Transport, resize handler,
  `sidebarTab`/`editingListId`, registro de strings; strings + CSS. Node UI 47/47.
- **Verificación offline (Tasks 10-11, commits `c4cddd1`/`226f4ec`)**: `dev_server.py` refleja los 5 comandos
  (mutación de SNAPSHOT + `GENERATION`); sonda `probe_sidebar_lists.py` (arranca su propio dev_server, Chrome
  headless) PASS en 14 aserciones: estructura, secciones, add/activar/reordenar-implícito/borrar, cuelist sigue la
  lista, toggle oculta/restaura, sin errores de página.
- **Task 12 — deploy**: plugin recompilado (RelWithDebInfo), backup `spectra-obs.dll.20260716-164831.bak`, dll +
  6 archivos de UI (sidebar.js/app.js/store.js/strings.json/styles.css/layout.mjs) copiados al `data\ui\`
  instalado, OBS (Steam) relanzado. **Smoke del usuario OK ("va todo perfectamente").**

Tropiezos resueltos durante la ejecución: build de host inconsistente por dos `cmake --build` concurrentes
(error C1041 de PDB) → rebuild limpio; huérfano de `dev_server` de una prueba con curl secuestró el 8765 → matado
por CommandLine; en la sonda, `REPO` mal calculado (`dirname` una vez en vez de dos), `finally` sin guarda para
`chrome` (dejaba huérfanos ante fallo temprano), y espera de readiness sobre `.list-row` (las pestañas estáticas
renderizan antes de cargar el show).

**Próximo: slice 2b (carts múltiples), aún sin diseñar** — segundo eje simétrico: `button_layout` plano →
`vector<ButtonGrid>` + `active_cart_id`, comandos Add/Rename/Remove/Reorder espejando los de lista, rellena la
sección Carts del sidebar. Luego slice 3 (Active Cues).

### 2026-07-16 — Sesión 48: diseño del slice 2 (sidebar + listas múltiples), sin código de producción

Brainstorming → spec → plan del slice 2, con dos gap-checks (spec y plan) contra el código real. Cero
código de producción. Commits: `a93dd11` (spec), `0e2ceba` (gap-check spec), `28a6d05` (plan), `c239763`
(gap-check plan).

- **Investigación QLab (no de memoria, a petición del usuario)**: el sidebar de QLab va a la **derecha**
  (⌘L), con pestañas **Lists & Carts** y **Active Cues**; lists y carts conviven; un cart es una cue list
  mostrada como rejilla que ocupa el área principal al activarse (docs v5). Fuentes en el spec.
- **Decisiones del usuario** (brainstorming): sidebar a la **extrema derecha** → 3 columnas cuelist |
  action-buttons | sidebar. Desviación deliberada de QLab: **se conserva ver cuelist y botones a la vez**
  (QLab reemplaza el área principal con el cart; nosotros no). El toggle de botones ya permite recuperar
  ese ancho. Pestaña sticky no aplica aquí (es del panel inferior, slice 1).
- **Eje de carts partido**: la idea del usuario de "múltiples botones como los carts de QLab" dobla el
  alcance (segundo eje simétrico: `button_layout` plano → `vector<ButtonGrid>` + `active_cart_id`).
  Decisión: **dividir** en slice 2 (listas; sección Carts en stub) y **slice 2b** (multi button-grids,
  rellena Carts). Dos punteros de activo independientes (lista activa ↔ columna izq; cart activa ↔ columna
  media).
- **Spec** (`...specs/2026-07-16-spectra-sidebar-multi-lists-design.md`): core ya casi hecho
  (`Show.lists`, `active_list_id`, playheads por lista, `set_active_list`); faltan comandos con undo,
  bridge y UI. **Gap-check (5 huecos, commit `0e2ceba`)**: `set_active_list` hoy no emite nada → la UI no
  refrescaría → evento nuevo `active_list_changed` manejado directo en el store (navegación, **no** marca
  dirty, decisión del usuario); auto-nombre único (no `size()+1`); refs colgantes al borrar (consistente
  con borrar cue suelta, sin poda); `dev_server` obligatorio para la sonda; fallback de nombre vacío.
- **Plan** (`...plans/2026-07-16-spectra-sidebar-multi-lists.md`, 12 tasks TDD): evento + 4 comandos core
  (Add/Rename/Reorder/Remove, plantilla comandos de bus) + 5 comandos bridge + `layout.mjs` + `sidebar.js`
  nuevo + store + wiring + `dev_server` + sonda CDP + deploy/smoke. **Gap-check del plan (commit
  `c239763`)**: `.sidebar-col` necesitaba `flex:none` (si no, se encoge como no hace `.buttons-col`);
  fixture del Task 1 corregido (`EngineFixture`, el Engine siembra lista "Main"); anclas exactas para
  strings.json y el bloque de boot; auto-nombre esperado "Cue List 1" (la lista sembrada no tiene nombre);
  reorder-drop off-by-one documentado como v1. Verificado sin cambio: `sse_frame` ya lleva `list_id` (el
  evento no toca `bridge_events.cpp`), `execute_command` ya para instancias por `cues_removed_on_apply`.

**Próxima sesión: ejecución inline del plan del slice 2** (12 tasks con checkpoints, como sesiones
41/43/45/47). Al cerrar el smoke, tachar el slice 2, añadir History y encarar el slice 2b.

### 2026-07-16 — Sesión 47: slice 1 del sidebar ejecutado (inspector → panel inferior)

Ejecución inline del plan del slice 1 (7 tasks UI-only, 6 commits `2ff0829`…`3dac1e6`; la Task 7 es
deploy+smoke, sin commit de código). Interfaces verificadas contra el código real antes de cada edición.

- **Task 1** (`2ff0829`): helper puro `resolveBottomTab(chosen, canTimeline)` en `layout.mjs` + 3 tests
  (honra la elegida; timeline sin contexto cae a inspector, no a buses; valor desconocido → inspector).
- **Task 2** (`746f3e5`): `BottomPanel` gana la pestaña Inspector (orden Inspector | Timeline | Buses),
  `bottomTab` default `inspector`, string `tab_inspector`; entrar en Edit de Action Buttons pone
  `bottomTab:"inspector"`. Estado transitorio esperado: inspector duplicado (abajo y al lado).
- **Task 3** (`ca4a400`): retirado el inspector del lateral — fuera el toggle `toggle_inspector` del
  Transport, `onInspectorResizeDown`, la columna Inspector y `--inspector-w`/`effInspW` de `App`, y
  `clampInspectorWidth` del import.
- **Task 4** (`d9f2d3d`): CSS — `.inspector` pasa a `flex:1` llenando el panel (sin `--inspector-w`,
  sin `border-left`); `.insp-fields` reflowa a `grid` `repeat(auto-fill, minmax(260px,1fr))`.
- **Task 5** (`1687167`): `layout.mjs` sin `inspectorWidth`/`inspectorHidden`/`clampInspectorWidth`/
  `INSP_MIN/MAX`/`CUELIST_MIN`; `parseLayout` descarta las claves viejas del inspector (test dedicado).
  Suite UI completa 46/46.
- **Task 6** (`3dac1e6`): sonda `tools/debug/probe_inspector_bottom.py` (offline, dev_server). PASS:
  inspector en `.bottom-panel` y no en `.main-row`, pestañas Inspector|Timeline|Buses, sticky en Buses
  (ni select ni GO conmutan), sticky en Inspector con contenido siguiendo la selección, Edit enfoca
  Inspector, sin errores de página.
- **Task 7**: UI copiada al `data\ui\` instalado (5 archivos idénticos), OBS (Steam) relanzado. **Smoke
  del usuario OK ("va todo perfectamente").**

Sin tocar core, bridge, persistencia de show ni comandos. El lateral derecho queda libre para el
sidebar del slice 2. **Próximo: slice 2 (sidebar + listas múltiples), aún sin diseñar** — cubre el
gap-check nº3.

**Fix post-smoke 1** (`ef06710`): en modo Edit de Action Buttons el inspector daba prioridad absoluta al
botón seleccionado (`abSelected`) e ignoraba la cuelist hasta salir del modo (comportamiento
preexistente, más visible ahora con inspector y cuelist juntos). Ahora seleccionar una cue en la
cuelist limpia `uiState.abSelected` → "last click wins" simétrico (clicar botón ya tenía prioridad;
clicar cue ahora la limpia), sin salir del modo edit. UI-only, `app.js:397`. Smoke del usuario OK.

**Fix post-smoke 2** (`58973b5`): la pestaña Timeline ahora **sigue solo a la selección**. Se eliminó el
fallback `liveTimelineGroup` de `timeline_geom.mjs` (mantenía visible el grupo timeline en
reproducción tras mover la selección — decisión previa "editar el timeline mientras suena", que el
usuario juzgó confuso). Ahora: seleccionar una cue sin ancestro timeline → la pestaña Timeline
desaparece (salta a Inspector vía `resolveBottomTab`); volver a seleccionar el grupo, aunque esté
live, lo reabre con progreso (`anchoredGroup` + `st.live`). `timelineContext(show, selectedId)`
sin `liveIds`; dos call sites en `timeline.js` actualizados; test del nuevo contrato en
`timeline_geom.test.mjs`. Suite UI 45/45. Nota QLab-like aceptada: al hacer GO la selección avanza,
así que el timeline sigue a la nueva cue (desaparece o cambia). Smoke del usuario OK ("va todo perfecto").

### 2026-07-16 — Sesión 46: diseño del "sidebar tipo QLab" (spec+plan slice 1), sin código de producción

Sesión de decisiones + brainstorming + spec + plan. Cero código de producción.

- **Pitch real: descartado** (commit `093e480`). Decisión del usuario con acuerdo técnico: el time-stretch de
  calidad lo hacen mejor otros softwares; nunca daríamos algo fiable en vivo con material arbitrario. TODO
  eliminado (las menciones en History s44/s45 se conservan como registro).
- **Multi-listas: reactivado.** El usuario primero quiso cerrar "una lista por show", luego cambió al ver su
  utilidad. Verificado en docs de Figure 53 que **QLab sí soporta varias cue lists por workspace** (arranca con
  una por defecto; de ahí que en sus shows siempre tuviera una). Gap-check nº3 pasa de aplazado a en curso.
- **Brainstorming del sidebar**: el alcance creció de "listas múltiples" a **sidebar tipo QLab (Lists + Active
  Cues) + reorg de layout**. Descompuesto en **3 slices** (orden 1→2→3, cada uno spec→plan→ejecución):
  1 = inspector→panel inferior; 2 = sidebar + listas múltiples; 3 = Active Cues. El core de listas ya está casi
  hecho (modelo `Show.lists`, `active_list_id`, playheads por lista, UI que ya renderiza solo la activa;
  reproducción paralela ya funciona porque `set_active_list` no hace teardown).
- **Slice 1 — spec** (`docs/superpowers/specs/2026-07-15-spectra-layout-inspector-bottom-design.md`, commits
  `093e480`/`3014feb`/`9bcdcc4`): mover el inspector a pestaña del panel inferior (Inspector | Timeline | Buses),
  Buses como pestaña global (decisión: los buses con nombre son concepto propio de spectra, sin equivalente QLab).
  Decisión clave del usuario: **pestaña sticky** (el contenido sigue la selección, la pestaña nunca conmuta, ni
  con GO) — modelo QLab confirmado en docs. Eso **eliminó** la maquinaria de auto-focus que en la 1ª pasada del
  spec habría saltado en cada GO (el playhead ES la selección y GO lo mueve). Gap-check en 2 pasadas.
- **Slice 1 — plan** (`docs/superpowers/plans/2026-07-15-spectra-layout-inspector-bottom.md`, commits
  `a91a94a`/`10c674c`): 7 tasks UI-only (helper puro `resolveBottomTab` + test, inspector como pestaña, retirar
  lateral, CSS reflow, limpiar `layout.mjs`, sonda CDP, deploy+smoke). Gap-check del plan verificado contra el
  código real: ruta de deploy `data\ui\` (`obs_module_file("ui")`), `dev_server` refleja `select`, imports y
  selectores OK; arreglados 2 huecos CSS (regla base `.inspector` con `--inspector-w` muerto; `.insp-fields` que
  no reflowaba).
- **TODO nuevo**: investigar iconos por tipo de cue como columna de la cuelist. Petición del usuario.

**Próxima sesión: ejecución INLINE del plan del slice 1** (7 tasks, con checkpoints). Al cerrar el smoke, tachar
el slice 1 y añadir History.

### 2026-07-15 — Sesión 45: loop contado / desde in-point ejecutado + barra por-vuelta

Ejecución inline del plan loop-counted/in-point (8 tasks TDD host-only, commits `2c2e537`…`0f57c36`) más
un mini-slice de UI salido del smoke (barra por-vuelta, commits `32837aa`/`d2e800f`). Interfaces
verificadas contra el código real antes de cada task; el core no se tocó.

- **Tasks 1-2** (`2c2e537`, `9a7838f`): `effective_media_duration` multiplica la ventana usable por N;
  mapeo `play_count` en `audio_params` con schema nuevo (`loop` bool + `play_count` finito ≥1) y legacy
  preservado (shows sin clave `loop`: 0→loop, resto→single).
- **Task 3** (`5be563c`): motor de loop host-driven en `MediaPlayback`. La señal `media_ended` (hilo OBS)
  solo incrementa un atómico `pending_ends_`; `update()` (hilo engine) procesa las pasadas: cuenta,
  `media_restart`+`apply_in_point()` entre vueltas, `on_finished_` solo en el fin verdadero. Guard
  `handle_ && !done_` cubre la carrera tras `stop()`. El caso nativo infinito-sin-in-point deja el loop a
  ffmpeg (on_ended nulo).
- **Tasks 4-5** (`066dcf7`, `c9a0445`): audio y vídeo cablean el loop host-driven (`looping` nativo solo
  si infinito Y sin in-point), guarda `startable_` (in-point ≥ duración → `start()` false, cue broken sin
  restart storm), y progreso acumulativo para N finito (evita diente de sierra). Vídeo mantiene geometría
  y fade de opacidad intactos.
- **Task 6** (`7e2a2a5`): campo "Play count" (`number`, min 1, `show_when {loop:false}`) en los
  descriptores audio/vídeo y en `default_params`; reflejado en `dev_server.py`.
- **Task 7** (`0f57c36`): corregido el comentario de `media_ended` en el real backend; TODOs de loop
  reencuadrados como hechos (eran límites de implementación, no de ffmpeg).
- **Mini-slice barra por-vuelta** (feedback del smoke: "en loop se pierde la barra de progreso"). Causa:
  loop infinito → `duration_` nulo → `seekable()` falso → sin barra (comportamiento previo, no regresión).
  Fix host (`32837aa`): guardar la ventana de una pasada (`pass_ms_`) y reportar `progress` = fracción
  dentro de la pasada cuando no hay total finito (resetea cada vuelta); N finito sigue acumulativo. Fix UI
  (`d2e800f`): `showBar()` dibuja la barra para cualquier cue viva aunque no haya duración; el scrub sigue
  gated a duración finita (loop no arrastrable, clase `.seektrack.loop` con cursor default). Decisión del
  usuario: visual-only, no scrubbable.

Gaps críticos cazados en gap-check del plan y respetados: restart fuera del hilo de la señal (atómico);
progreso acumulativo; guard de in-point≥duración; `done_` contra `media_ended` extra.

Suites finales: core 671 aserciones (181 casos, sin cambios — core intacto), host 615 (156). Plugin
desplegado 2 veces (backups `.20260715-220730.bak` y `.20260715-225053.bak`), UI (`app.js`/`styles.css`)
copiada al `data\` instalado, OBS relanzado. **Smoke del usuario OK en ambas rondas** ("funciona todo
perfectamente" y "va todo perfecto" tras la barra por-vuelta). `preserve_pitch` sigue como único límite
real de ffmpeg pendiente (TODO propio).

### 2026-07-15 — Sesión 44: investigación ffmpeg + spike + diseño de loop contado / desde in-point (solo docs)

Investigación de las "limitaciones de ffmpeg_source" del TODO, leyendo el source real de OBS 31.1.1
(`poc/.deps/obs-studio-31.1.1/plugins/obs-ffmpeg/obs-ffmpeg-source.c` y `shared/media-playback/.../media.c`)
y el código host. Veredicto:
- **Loop desde in-point** y **play_count N>1**: NO son límites de ffmpeg. El loop nativo reinicia a
  `start_time` (=0, cableado) y no da hook por vuelta, pero con `looping=false` la señal `media_ended`
  permite dirigir el loop desde el host. Implementables.
- **Pitch preservado**: SÍ es límite real. El `speed` reetiqueta el samplerate (`audio.samples_per_sec =
  sample_rate * speed/100`) → el pitch se desplaza; no hay time-stretch y los `ffmpeg_options` son
  opciones de demux, no filtros (no se puede inyectar `atempo`). Queda fuera del slice.

**Spike en OBS 32.1.1 vivo** (`tools/debug/spike_loop_seam.lua`, script Lua autónomo sobre un Media
Source normal, sin tocar spectra; la versión .py no arrancó por config de Python):
- Modo A (restart + seek al in-point): funciona, reentra exacto en el in-point, costura ~40-50 ms
  (media ~44). El usuario la juzgó **inapreciable** → no hace falta vía gapless de doble fuente.
- Modo B (seek+resume sin restart): no re-arma, descartado.
- Loop nativo: **cero** `media_ended` por vuelta (34 s sobre archivo ~16 s) → los comentarios de código
  que decían lo contrario están equivocados. Y volvió al principio del audio (ignora el in-point,
  confirmado de oído).

**Brainstorming → spec → plan** (todo commiteado, sin código de producción):
- Spec `docs/superpowers/specs/2026-07-15-spectra-loop-counted-in-point-design.md` (commits `42ee3a6`,
  `235ce81`, `b8ce793`). Gap-check en 2 pasadas: progreso acumulativo para N finito (evita diente de
  sierra), migración legacy de `play_count` preservada, guarda in-point≥duración → broken, `done_`
  contra `media_ended` extra, reposición vía `apply_in_point()` (contrato "seek_media solo en pausa").
- Plan `docs/superpowers/plans/2026-07-15-spectra-loop-counted-in-point.md` (commits `6676501`,
  `b8ce793`), 8 tasks TDD host-only. **Gap crítico cazado en el gap-check**: el restart no puede correr
  en el hilo de la señal `media_ended` (carrera con `stop()`/`update()` del hilo engine → use-after-
  release). Fix: la señal solo incrementa un atómico `pending_ends_`; `MediaPlayback::update()` (hilo
  engine, tick ≤5 ms, `engine_thread.cpp:41`) procesa las pasadas. Todo el control de la source en un
  solo hilo.

**Decisión de diseño (bifurcación validada con el usuario)**: conservar el loop nativo gapless solo para
el caso infinito-sin-in-point; host-driven cuando hay in-point o N finito.

**Próxima sesión: ejecución inline del plan** (8 tasks). Al cerrar el smoke, tachar los dos TODO de abajo
y añadir History. OBS quedó abierto con el script del spike cargado (throwaway, en `tools/debug/`).

### 2026-07-15 — Sesión 43: timeline seek ejecutado + feedback de playhead + broken seekable

Ejecución inline del plan de timeline seek (10 tasks TDD) más dos rondas de arreglos salidos del
smoke del usuario. Interfaces verificadas contra el código real antes de cada task.

- **Seek base (Tasks 1-9, commits `4187524`…`d78f6f9` + `cbb6cf9`/`6f198d3`)**: `CueInstance::seek`
  virtual → `MediaPlayback::seek` (reusa el gate del in-point, `t + start_ms_`) → override en
  audio/video; `Engine::seek` (hoja viva; `seek_group` reconcilia hijos de grupo timeline;
  Load-to-Time con `armed_` aplicado en `begin`/`begin_group`); `start_instance` con `delay_override`;
  comando bridge `seek_cue`; UI scrub de barra de fila y regla (commit al soltar). Desviaciones del
  plan: `test_media_playback.cpp` ya existía (ampliado); las sondas viven en `tools/debug/` (no
  `host/tools/debug/`); el `live` del dev_server es lista, no dict; las sondas necesitaban desactivar
  la caché del `cdp_profile` (`Page.reload{ignoreCache}`) — el ruler pasó de FAIL a PASS. **Smoke del
  usuario OK.**
- **Feedback de playhead (commits `d58c76b`/`ecfa857`/`e00c66f`)**: el smoke destapó que (1) con una
  cue broken en el grupo no salía la línea roja, y (2) un grupo parado no daba feedback de dónde
  arrancaría. Raíz común: el playhead se dibujaba por `progress × total`, que falla sin `total`. Fix:
  el grupo timeline emite `cue_progress` con `position=elapsed` **siempre** (aunque el total sea
  indefinido: hijo broken/imagen/loop); `armed_` se expone en el `EngineSnapshot` y se refleja en
  vivo con un evento nuevo `EventType::cue_armed` (patrón snapshot+evento, como el playhead); la UI
  pinta la línea por ms absolutos (`live.position`, si no `armed`). Centralizado en `Engine::set_armed`.
  Un test viejo (`timeline group ... emits no progress`) se actualizó al nuevo contrato. Sonda nueva
  `probe_seek_armed`. **Smoke OK.**
- **Broken seekable (commit `db801c5`)**: el smoke destapó que un grupo con hijo broken no dejaba ni
  preposicionar ni reposicionar. `Engine::seek` cortaba con `if (!total) return`. Fix: solo las
  **hojas** exigen duración finita; un grupo timeline reconcilia por posición absoluta sin total. La
  regla (`onRulerDown`) relaja el clamp a `contentMs` cuando el total es indefinido. `probe_seek_ruler`
  corre ahora contra un `g1` sin duración (con el guard viejo no habría posteado). **Smoke: "funciona
  todo".**

Suites finales: core 671 aserciones (181 casos), host 566 (140). 3 sondas CDP offline PASS (cada una
con su perfil CDP; recordar reiniciar el dev_server entre sondas — el SNAPSHOT muta). Plugin desplegado
3 veces (backups `.20260713-215923`, `.20260715-164231`, `.20260715-165931`).

### 2026-07-13 — Sesión 42: diseño de timeline seek (spec + plan), sin código de producción

Brainstorming → spec → plan de "Timeline seek / scrubbing" (commits `2f61ff4`/`a5316e6`/`ddb9b52`/
`c0ae2c0`, solo docs). La sesión se cerró **sin registrar History ni tocar el TODO** — de ahí que el
state marcara sesión 41 al abrir la 43. Spec `docs/superpowers/specs/2026-07-13-spectra-timeline-seek-design.md`,
plan `docs/superpowers/plans/2026-07-13-spectra-timeline-seek.md` (10 tasks TDD). Decisiones: seek en
vivo (hoja + grupo) y Load to Time; primitivo `Engine::seek` que reposiciona si hay instancia viva o
arma un offset transitorio si no; scrub por barra de fila y regla, commit al soltar. Ejecutado en la 43.

### 2026-07-13 — Sesión 41: multi-bus sends ejecutado (gap-check nº6 cerrado)

Ejecución inline del plan de multi-bus sends (12 tasks TDD, un commit por task salvo Tasks 3-5 que
landan juntas). Interfaces verificadas contra el código real antes de cada task.

- **Tasks 1-2** (`6137a63`, `ce380e9`): `AudioParams.sends:[{bus,level}]` + master con migración
  (`sends` explícito gana; `bus` legacy → un send a unity; ninguno → main), aditiva conservando
  `bus` para no romper el build. Seam `set_send_gain(bus,member)` + `set_source_master(member)`;
  fake con `SourceRec.sends` (map bus→trim) + `master`; real backend con `capture_ctx_` reindexado a
  `(member,bus)` y `CaptureCtx.gain` atomic (audio thread lee, engine escribe), mix `master × trim`.
- **Tasks 3-5** (`e6a0144`, `26ad82a`, `0f0e7c2`): la API de MediaPlayback (`attach_send`/`set_master`,
  fade rampa el master; `stop` desadjunta todos los buses) elimina `attach_to_bus`, así que el binario
  de tests solo linka cuando audio_cue y video_cue migran — las tres tasks se compilan y verifican
  juntas (como anticipaba el propio plan en Task 5), commits separados. audio/video resuelven+dedupan
  sends (fallback a main puede colisionar, último gana), attach_send cada uno, set_master.
- **Task 6** (`c39625e`): descriptor property `sends` (kind `sends`) sustituye a `bus`;
  `default_params` llevan un send único a main; comentario de kinds en `cue_type.h`.
- **Task 7** (`eb850b3`): limpieza — fuera `set_member_gain` del seam, mirrors `bus`/`member_gain`
  del fake, y `AudioParams::bus`.
- **Tasks 8-9** (`48f41cb`, `ea5c886`): `RemoveBusCommand` (core) hace **drop** de los sends al bus
  borrado con undo (reinserción en orden ascendente); el bridge detecta las cues afectadas escaneando
  `params["sends"]`. Borrar un bus deja la cue muda y honesta, no la re-rutea a main.
- **Task 10**: plugin recompilado (RelWithDebInfo) — el real backend compila con el ctx reindexado.
- **Task 11** (`6df6476`): editor de sends en el inspector — `case "sends"` en `TypeField` con
  `Dropdown` propio (no `<select>` nativo, regla CEF s33) + fader dB unity, add/remove, commit del
  array por `edit_cue`. `dev_server` refleja el descriptor y round-trip de `sends`. CSS y string
  `pick_bus`. Sonda CDP offline 6/6 (editor presente, add→2 filas+servidor, fader→0.125, remove→1
  fila, sin errores de Preact).

Desviaciones del plan corregidas sobre la marcha: Task 3 requería migrar 4 tests de MediaPlayback y
uno de audio_cue no listados (el fade ahora mueve el master, no `member_gain`); Task 6, el test
`descriptors_json` de bridge_snapshot asertaba kind `bus`; Task 8, el test del plan usaba `s.lists[0]`
sobre un Show sin listas (añadida una); Task 9, un segundo test de botón por bus también migrado.

Suites finales: core 626 aserciones (168 casos), host 552 (135). Plugin desplegado (backup
`.20260713-174645.bak`), OBS relanzado. **Smoke del usuario: "funciona todo perfectamente".**

Gap-check: todos cerrados salvo nº3 (varias cue lists, aplazado por decisión — una lista por show).

### 2026-07-13 — Sesión 40: diseño de multi-bus sends (spec + plan), sin código de producción

Brainstorming → spec → plan para "cues a más de un bus", que absorbe el gap-check nº6 (crosspoints):
un envío cue→bus con su nivel es una fila de la matriz, así que son la misma feature.

- **Decisiones del usuario** (brainstorming): nivel por envío (funde nº6); modelo master × por-envío
  (el `volume` de la cue sigue siendo el master, no rompe fades ni el control cue); audio y vídeo;
  editor de sends en el inspector (no matriz global); borrar bus = **drop** del send, no reasignar a
  main (evita reruteo silencioso a la PA en vivo y fusiones de nivel).
- **Spike (a petición implícita del enfoque "offline pasa, real falla"):** verificado leyendo el
  libobs 31.1.1 exacto (`poc/.deps/obs-studio-31.1.1/libobs/obs-source.c`), no el arnés. Dos riesgos
  despejados: `obs_source_add_audio_capture_callback` hace `da_push_back` sin dedup y dispara todas
  las callbacks (varias por source con ganancias distintas OK); `obs_source_add_active_child` solo
  rechaza ciclos y activa por `activate_refs` atómico (mismo source hijo de N buses, refcontado). Un
  decode, N sends. No se compiló spike runtime: la fuente es incondicional, mayor señal que el arnés.
- **Spec** (`docs/superpowers/specs/2026-07-13-spectra-multi-bus-sends-design.md`, commits `f2bc2e0`,
  `85c4695`, `6cfc1fa`, `c1006aa`): modelo `sends:[{bus,level}]` + master; migración del `bus` único;
  backend seam (`set_send_gain` por (bus,member) + `set_source_master`, `capture_ctx_` reindexado);
  dedup por bus resuelto en el host; UI con `Dropdown` propio (no `<select>` nativo, regla CEF s33) y
  fader unity. Huecos cerrados en dos pasadas: el borrado de bus es **core** (`RemoveBusCommand`),
  invalidó el "Core: ninguno" inicial.
- **Plan** (`docs/superpowers/plans/2026-07-13-spectra-multi-bus-sends.md`, commits `50bd77d`,
  `60107f8`): 12 tasks TDD, código completo. Correcciones tras cazar huecos: Task 1 aditiva (conserva
  `AudioParams::bus` para no romper build hasta Task 7); `CaptureCtx` init campo a campo (el
  `std::atomic gain` rompe la asignación agregada del código real); fader de send commitea en release,
  no por frame.

Próxima sesión: **ejecución inline del plan** (12 tasks, con checkpoints). Al cerrar el smoke, tachar
gap-check nº6 y el TODO "cues a más de un bus", y añadir History.

### 2026-07-12 — Sesión 39: event logger ejecutado (gap-check nº 5 cerrado)

Ejecución inline del plan del event logger (5 tareas TDD, un commit por task). Interfaces del plan
verificadas contra el código antes de arrancar (bus, `Show::for_each_cue const`, `Engine::show()`,
`Cue::make`, orden de teardown de `plugin_main`) — todo coincidía.

- **Tasks 1-3** (`event_logger.h/.cpp` + `test_event_logger.cpp`, host puro sin Qt/OBS): esqueleto
  con apertura de archivo y degradado a no-op ante path inválido; formateo JSONL con filtro de spam
  (`cue_progress`/`bus_level`) y regla de `rel` (t0 = creación del logger, reset en `show_loaded`);
  enriquecimiento `cue_id`→número/nombre vía índice cacheado (`refresh_index` con `for_each_cue`).
  Hilo escritor propio (mutex+cv), `dump()` con `error_handler_t::replace` + try/catch (el hilo del
  engine nunca lanza). 5 casos EventLogger, suite host 521 aserciones (128 casos) verde.
- **Task 4** (`plugin_main.cpp`): global `g_logger`, construcción tras `g_engine`/`set_poster` con
  poster `g_engine->post([fn](Engine& e){ fn(e.show()); })`; ruta `obs_module_config_path("logs")`
  con nombre `spectra-%Y%m%d-%H%M%S.log`; telemetría inline sustituida por breadcrumb de solo
  errores en `obs_log`. Orden de unload replicando el contrato del `BridgeServer`: `shutdown()`
  (unsubscribe) antes del join del engine, `g_logger.reset()` (join escritor + close) después.
- **Task 5** (despliegue): dll recompilado (RelWithDebInfo), archivado
  (`spectra-obs.dll.20260712-234143.bak`), desplegado, OBS (Steam) relanzado. Verificación propia
  dirigiendo el bridge por HTTP (token extraído del `index.html` servido): add_cue→edit_cue→go→panic
  escribió `cue_started`/`cue_stopped` enriquecidos con número y nombre.

Desviaciones del plan corregidas: include de Catch (`<catch2/catch_amalgamated.hpp>`, no
`<catch_amalgamated.hpp>`); ruta real del log es `plugin_config\spectra-obs\logs\`, no `plugins\...`.

**Smoke del usuario: "va todo perfectamente".** El log de su sesión real registró `show_loaded`
con `rel:0`, cues y grupos disparados con número+nombre resueltos, `cue_started`/`cue_finished`
emparejados, sin una sola línea de spam. Observación al usuario: número de cue `3` duplicado en su
show (dos cue_ids con el mismo número; el modelo lo permite como aviso).

Gap-check restantes: nº 3 (varias cue lists, aplazado) y nº 6 (crosspoints, fusionar con multi-bus).
