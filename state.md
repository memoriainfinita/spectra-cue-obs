---
created: 2026-07-01
last_updated: 2026-07-13 (sesión 41)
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
  3. Varias cue lists sin superficie: modelo sí (`Show.lists`, `set_active_list`); sin comando
     de bridge ni UI para crear listas o cambiar la activa. **Aplazado (decisión sesión 36):
     una sola lista por show por ahora; cuando toque será solo bridge+UI, sin migración**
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
- [ ] Timeline seek (scrubbing): clic en la regla para mover el playhead. Diferido en sesión 23
  (petición del usuario). Necesita `Engine::seek_group` (recolocar acumulador + seek/start/stop
  por hija), `CueInstance::seek` → `obs_source_media_set_time`, comando `seek_cue` en el bridge y
  clic en la regla en la UI. Slice propio con spec
- [ ] Loop desde el in-point: hoy el loop reinicia desde 0 del archivo cada vuelta (limitación de
  `looping` nativo de ffmpeg_source, sin hook por vuelta). Aceptado en v1 del in-point (slice 3c-3b);
  implementar bien más adelante (petición del usuario, sesión 23)
- [ ] Editor de clip de audio (inspiración Reaper): con un audio seleccionado (no un grupo),
  una pestaña junto a Buses (como Timeline) con la **onda en grande**. Controles: acortar por
  ambos lados (in-point/out-point), fades in/out, loop start y release, y a futuro **keypoints
  de automatización** de volumen y estéreo. Anotado sesión 23. El in-point de audio/vídeo
  (slice actual) es el primer ladrillo. Slice propio con spec; la onda reusa el patrón validado
  del proyecto anterior (`plugin OBS/state.md` → Architecture)
- [x] Balance L/R de buses — **ejecutado sesión 34** (commit `3e084b2`): `Bus.balance` (-1..+1)
  persistido, aplicado en la mezcla propia del `spectra_bus` (no el balance nativo de OBS: la
  columna gris de las props avanzadas es global de OBS y no nos afecta); slider en el panel de
  buses, doble clic centra. Smoke del usuario OK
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
- [ ] Sesión de análisis "ejes de extensibilidad de spectra" (brainstorming + spec propia): el usuario
  quiere que los plugins de terceros puedan añadir no solo cue-types (único eje hoy, `diseno.md` §2)
  sino también superficies de UI y funcionalidad de core. Preguntas de fondo: UI de terceros sin romper
  "sin HTML inyectado", API estable del core sin congelar su evolución, dónde corre la UI de un plugin
  (panel CEF vs dock propio). Hacerla con el motor más asentado; mientras tanto, lo que huela a plugin
  se construye incorporado (patrón cart, sesiones 22/29). Petición del usuario (sesión 34)
- [ ] `play_count` finito (N>1): diferido desde plan 2. Hoy la UI solo ofrece Loop (bool); el motor sigue sin "reproducir N veces" (ffmpeg_source no lo soporta). Retomar solo si se necesita repetición finita real
- [ ] Pitch real (preserve_pitch): sin setting en ffmpeg_source (la casilla se quitó del inspector, sesión 20). Buscar otra vía (filtro/plugin de audio) si se quiere pitch preservado al cambiar velocidad

## History

Sesiones 1-33 (2026-07-01 a 2026-07-11) archivadas en `.archive/state-history-2026-07.md`.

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

Nota de mantenimiento (heredada de s40): state.md ~500 líneas, por encima del umbral ~400. Toca
proponer archivado de History (sesiones 34-38) en la próxima apertura.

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

Nota de mantenimiento: state.md ~455 líneas, por encima del umbral ~400. Proponer archivado de
History (sesiones 34-37) en la próxima apertura.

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

### 2026-07-12 — Sesión 38: gap-check nº 1 cerrado en el registro + diseño del event logger (nº 5)

Sesión de diseño, sin código de producción. Dos cosas:

- **Gap-check nº 1 (fades UI)**: el usuario notó que parecía hecho. Verificado en código
  (`ControlCueType` registrado en `plugin_main.cpp`; `fade_in`/`fade_out` commitean en
  `inspector.js:78-92`, ocultos para grupos y control cues). Era un descuido de redacción: el slice
  "fades UI" (= nº 1) estaba cerrado en sesión 35 pero el punto de la lista quedó sin tachar. Tachado
  con traza a los commits.
- **Event logger (gap-check nº 5)**: brainstorming → spec → plan.
  - Propósito (decisión del usuario): canal observable de lo que la app hace por dentro, para tres
    consumidores — debug propio/asistido por IA, autores de cue-types de terceros, y una IA que opere
    la app. Divergencia con diseño §5 (que lo pedía como post-mortem) registrada en el spec.
  - Decisiones del usuario: V1 = eventos que el engine YA emite, enriquecidos con número/nombre de cue,
    sin tocar el core; un archivo por sesión de OBS.
  - Diseño: `EventLogger` host en C++ puro (testeable sin Qt/OBS), suscrito al `EventBus`, escribe
    JSONL con hilo escritor propio (el hilo del engine nunca bloquea, `engine_thread.h:15-16`); índice
    id→(número,nombre) cacheado y refrescado vía el poster en `show_loaded`/`show_edited` (patrón
    `BusManager`, porque `EngineThread` encapsula el `Engine`).
  - Búsqueda web (a petición del usuario): `OBSInfoWriter` (partouf) es el precedente directo y valida
    el enfoque (archivo strftime propio + timestamps relativos al arranque). Alternativa
    `base_set_log_handler` evaluada y descartada (es global — captura todo OBS — y texto, no eventos
    estructurados; el `EventBus` tipado es superior).
  - Huecos cerrados en spec/plan durante el diseño: no-bloqueo del hilo del engine (hilo escritor),
    resolución cue vía índice cacheado (no leer el show por evento), ruta `obs_module_config_path("logs")`,
    orden de teardown (contrato del `BridgeServer`: `shutdown()` antes del join, destruir después),
    modelo real del `Show` (`for_each_cue`, no `show.cues` — que no existe), `dump()` con
    `error_handler_t::replace` + try/catch (UTF-8 inválido lanzaría en el hilo del engine), y que el
    logger es C++ puro (el reporte a `obs_log` lo hace `plugin_main` mirando `active()`).
  - Commits: `f749c9f`, `0bf1ea6`, `bf67640` (spec), `eeae81f`, `9d6d05d` (plan).

Próxima sesión: **ejecución inline del plan del event logger** (5 tareas TDD). Tras el smoke OK,
cerrar gap-check nº 5 en el TODO y añadir entrada en History. Quedan abiertos crosspoints (nº 6,
fusionar con multi-bus) y logging ya en marcha.

### 2026-07-12 — Sesión 37: mantenimiento de History + next actions simplificadas + doc del backend

Apertura: archivado de History (sesiones 22-33 movidas a `.archive/state-history-2026-07.md`,
commit `cc5b473`); state.md de 921→331 líneas. Tanda quirúrgica de TODOs (petición del usuario,
"uno a uno").

- **Next actions simplificadas** (`c26dc6a`, TDD): decisión del usuario (AskUserQuestion) —
  eliminar `select_after_postwait`/`select_after_end` del core (enum `cue.h`, `show_io.cpp`,
  `engine.cpp`). Razón: el GO ya adelanta el playhead, así que los `select_after_*` eran
  redundantes y además lo tiraban hacia atrás si el operador lo había movido. Shows viejos que
  los lleven cargan como `do_nothing` (test RED→GREEN en `test_show_json.cpp`; el test de
  sequencer de select se retiró con la feature). `trigger_after_postwait` se queda (auto-continue
  clásico, ancla al post-wait que corre desde el arranque; `trigger_after_end` ancla al fin real).
  Verificado: core 625 / host 505 verdes, sonda CDP offline en verde. Tras el smoke OK del usuario,
  **renombrado de labels a nomenclatura QLab** (petición del usuario, UI-only `strings.json`):
  campo `Next action`→`Continue`; `Do not continue` / `Auto-continue` / `Auto-follow`. QLab llama
  al campo "Continue mode" con esos tres valores; términos estándar de cues de teatro, no marca.
- **Doc del backend** (`docs/backend.md`): referencia trazada al código real (no a los planes) —
  capas core/host/seam/UI, hilos (engine ~5 ms vs Qt main), `ObsBackend` (Real toca libobs con
  mix de buses por callback del clock member; Fake para tests), ChannelPool, BusManager, los 4
  cue-types registrados (`audio`/`video`/`image`/`control`) + contrato `CueType`/`CueInstance`,
  bridge (rutas, token `X-Spectra-Token`/`?token=`, lista de comandos, snapshot, eventos SSE),
  ciclo de vida de `plugin_main` (orden crítico de unload).

Plugin recompilado por el cambio de core (dll 22:14, backup `.20260712-221624.bak`), desplegado,
OBS relanzado; strings del renombrado copiadas aparte (UI-only). **Smoke del usuario: "funciona
todo perfectamente".**

### 2026-07-12 — Sesión 36: tanda quirúrgica — relink automático + hotkeys de transporte

Revisión de los 5 gap-checks restantes contra el código. Decisiones del usuario: varias cue
lists aplazado (una lista por show por ahora); relink y teclado, quirúrgicos con brainstorming
previo (sin spec/plan). TDD por pieza, un commit por pieza, ambos smoke OK ("funciona
perfectamente los dos").

- **Relink automático de media** (`81b3c1c`): corrección de rumbo del usuario durante el
  brainstorming — nada de diálogos ni operación por carpeta: los archivos se esperan en la
  carpeta del show y el relink es automático, como QLab. Core: `relink_missing_media` en
  `load_show` (búsqueda recursiva por nombre de archivo; menos profundo gana, luego alfabético;
  `LoadResult.relinked` informa). Host: `open_show_on_engine` marca dirty si hubo relinks
  (el guardado persiste el fix) y saca la lista; `bridge_server` la loguea con `obs_log`.
  El relink por cue ya existía (Browse… del inspector revalida broken) — el usuario no lo conocía.
- **Hotkeys select prev/next** (`417414c`): `Engine::select_next/select_prev` (DFS aplanado
  como las flechas del panel, clamp en extremos, sin playhead arranca en la primera),
  registrados como hotkeys frontend "Spectra: Select previous/next cue". Petición del usuario
  de categoría propia en Ajustes → Atajos investigada contra el código fuente de OBS
  (`LoadHotkeySettings`, `obs-hotkey.c`): los hotkeys frontend se pintan planos sin encabezado,
  y el encabezado por source exige source pública (libobs rechaza privadas) — el hack de la
  source dummy pública exigiría además persistir bindings a mano. Decisión del usuario:
  prefijo "Spectra:" (contiguos + filtrables) y sin hack. Los defaults del panel
  (Space/Escape/flechas) se quedan como están.

Suites: core 613→623 aserciones (168 casos), host 505 (123). Plugin desplegado (backup
`.20260712-035709.bak`), OBS relanzado. Gap-check: quedan logging propio (nº 5) y crosspoints
(nº 6, fusionar con multi-bus). Nota: state.md supera las ~400 líneas; toca proponer archivado
de History en una próxima apertura.

### 2026-07-12 — Sesión 35: tanda de TODOs sencillos — preview fuera, cue de control, fades UI cerrado

Tanda a petición del usuario ("los más sencillos, uno a uno, sin spec ni plan"), TDD por pieza,
un commit por pieza, sonda CDP offline por cada cambio de UI. Todo con smoke del usuario OK.

- **Preview eliminado** (`048cbcd`): gap-check nº 2 resuelto por eliminación — el ▶ de fila
  (`play_cue` → `trigger direct`) ya cubría la audición; `preview` solo añadía apilar instancias
  ignorando retrigger. Decisión del usuario: quitarlo. `Live::preview` renombrado a
  `out_of_sequence` (el flag es esencial: lo usan la propagación a hijos de grupo, la no-selección
  en start_first_enter y la supresión de next actions).
- **Fade cue → cue de control** (gap-check nº 1, slice "fades UI" cerrado entero):
  - `626cac7`: fade cue expuesta en la UI (FadeCueType metadata-only; el engine ya ejecutaba
    `begin_fade`). Corrección de rumbo del usuario: quería una cue de modificación genérica.
  - `7735bd6`: tipo `control` con `action` fade/start/stop/pause/resume (`begin_control`;
    instantáneas terminan al momento). `show_when` genérico en descriptor (el inspector lo honra),
    kind `cue` (picker con dropdown.js → `cue.target`), `curve_from_json` acepta string plano,
    columna Target resuelve número·nombre. Sin migración (no existían shows con fades).
  - `11cc723`: start+Duration fuerza fade-in en el target (inyección en el snapshot de la
    instancia vía `trigger_cue`, refactor de `trigger`; el show no se toca). Petición del usuario:
    poder relanzar con fundido cues que no tienen fades propios.
  - `b058300`: campo "Fade time" en la sección control (kind genérico `duration` = mismo valor
    que Duration de Basics; "así es más claro" — usuario) y label "Param to fade (volume/opacity;
    blank = auto)".
- **Fade in/out por cue** (`aea5427`, UI-only): la tubería entera ya existía (audio/vídeo/imagen
  aplican `fade_in` al arrancar; el engine rampa `fade_out` al parar) — solo faltaban los dos
  TimeFields en Basics. La nota de sesión previa que decía que faltaba en audio/vídeo era errónea.
- **dev_server extendido**: refleja `select` y `edit_cue` (necesario para sondear el inspector
  y la UI condicional offline). Trampa de sonda: commits de inspector via
  `dispatchEvent(new FocusEvent('blur'))`, no `blur()`.

Suites finales: core 601 aserciones (162 casos), host 501 (122). Cuatro despliegues de dll
(backups `.20260712-002531/-020759/-022758/-023242.bak`), OBS relanzado en cada uno.
TODO nuevo: revisar next actions (semántica/labels/utilidad de select_after). Próxima sesión:
documentar backend o varias cue lists.

### 2026-07-11 — Sesión 34: deviación de diseno.md aplicada (3c-2 cerrado) + tanda quirúrgica (3 slices)

Apertura: deviación de Action Buttons aplicada a `diseno.md` (§3 layout a nivel de show, §4 fila
Cart → Action Buttons; commit `61b42e5`) — **3c-2 cerrado del todo**. Pregunta del usuario sobre
plugins: hoy el único eje de terceros son cue-types; su visión (plugins de UI y de core) quedó
como TODO "ejes de extensibilidad" con spec propia (commit `94c611a`). "Mostrar HTML" cabe ya como
cue-type futuro.

Tanda quirúrgica a petición del usuario ("uno a uno, sin specs ni planes"), TDD por pieza, un
commit por pieza, verificación CDP offline de cada UI:
- **Playlist repeat/shuffle** (`b5ecf14`): decisiones del usuario — permutación por pasada
  (rebaraja cada vuelta, la nueva no abre con la que acaba de sonar) y repeat infinito hasta stop.
  `Live.playlist_order` + `build_playlist_order` (mt19937 del engine), duración indefinida con
  repeat, flags serializados solo cuando true, checkboxes en inspector para grupos playlist.
- **Renumerado jerárquico** (`b9184d4`): decisión del usuario — recursivo con dígitos.
  `child_suffix(k, n)`: ancho por nivel según n, sufijos nunca acaban en '0' (CueNumber normaliza
  recortando ceros finales → fusionaría ramas anidadas); 10+ hermanos van 01..09, 11..19, ...
  `RenumberCommand` guarda (id, número) de todo el árbol y revert restaura por find_cue.
- **Balance L/R de buses** (`3e084b2`): `Bus.balance` -1..+1 en el show file, seam
  `set_bus_balance`/`bus_balance` en ObsBackend, aplicado en la mezcla del clock member de
  `spectra_bus` (atenúa el lado contrario; atomic leído en el hilo de audio) — independiente del
  balance nativo de OBS (su columna gris en props avanzadas es global de OBS, no nos afecta).
  Sin señal nativa que lo espeje: `set_level` marca dirty él mismo. Slider en el panel de buses
  (throttle 80 ms como el fader), doble clic centra; `bus_levels` y read-back al guardar lo llevan.

Suites: core 529→585 aserciones (160 casos), host 478→485 (120). Sondas CDP: checkboxes playlist
(edit_cue correcto por click) y balance (2 sliders, native 0.25 leído, move → balance -0.5,
dblclick → 0). Trampa menor de sonda: esperar por el elemento concreto, no por `.inspector`
(timing del primer render). Plugin recompilado, dll archivado (`.20260711-232453.bak`), desplegado,
OBS relanzado (bridge :57866). **Smoke del usuario: todo OK en las tres piezas.**

