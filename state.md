---
created: 2026-07-01
last_updated: 2026-07-12 (sesión 36)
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
  1. Fade cues sin UI: el core ejecuta el tipo `fade` (tests en `test_fades.cpp`) pero el
     desplegable "Add cue" solo ofrece tipos registrados por el host; sin campos de inspector
     para sus params ni para fade in/out por cue (pendiente verificación fina)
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
  5. Logging propio de spectra (eventos de ejecución timestamped, diseño §5): solo `obs_log`
  6. Matriz de niveles por canal (crosspoints) y slices con play count propio: simplificado a
     bus + volumen master ("legacy v1 matrix" en `audio_params.cpp`). Pensarla junto al TODO
     "cues a más de un bus", no por separado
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
- [ ] Documentar el backend y sus capacidades (ObsBackend / RealObsBackend / bridge / cue-types) para referencia rápida en futuras sesiones — revisar contra el código real, no contra los planes
- [ ] Revisar next actions (petición sesión 35): (1) el pre-wait de una cue se respeta siempre
  que se dispara — ¿qué aporta entonces distinguir `trigger_after_postwait`?; (2) las etiquetas
  no aclaran que "after end/postwait" se refiere a la cue ACTUAL (la que lleva el next action),
  no a la anterior — el usuario lo lee al revés; (3) utilidad dudosa de `select_after_*`.
  Revisar semántica real en engine (`handle_finished`/`postwait_elapsed`) y renombrar labels
  o simplificar el set
- [ ] Cues a más de un bus: hoy una cue de audio referencia un solo bus (`params.bus`); poder
  enviarla a varios buses a la vez. Toca modelo de params, attach/mezcla del host y UI del
  inspector. Petición del usuario (sesión 34)
- [ ] Sesión de análisis "ejes de extensibilidad de spectra" (brainstorming + spec propia): el usuario
  quiere que los plugins de terceros puedan añadir no solo cue-types (único eje hoy, `diseno.md` §2)
  sino también superficies de UI y funcionalidad de core. Preguntas de fondo: UI de terceros sin romper
  "sin HTML inyectado", API estable del core sin congelar su evolución, dónde corre la UI de un plugin
  (panel CEF vs dock propio). Hacerla con el motor más asentado; mientras tanto, lo que huela a plugin
  se construye incorporado (patrón cart, sesiones 22/29). Petición del usuario (sesión 34)
- [ ] `play_count` finito (N>1): diferido desde plan 2. Hoy la UI solo ofrece Loop (bool); el motor sigue sin "reproducir N veces" (ffmpeg_source no lo soporta). Retomar solo si se necesita repetición finita real
- [ ] Pitch real (preserve_pitch): sin setting en ffmpeg_source (la casilla se quitó del inspector, sesión 20). Buscar otra vía (filtro/plugin de audio) si se quiere pitch preservado al cambiar velocidad

## History

Sesiones 1-21 (2026-07-01 a 2026-07-08) archivadas en `.archive/state-history-2026-07.md`.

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

### 2026-07-11 — Sesión 33: bug de Action Buttons RESUELTO (select nativo en CEF); tooling persistido

Apertura: 3 sesiones de contexto gastadas en el bug; preocupación del usuario por cambios-relleno y por
la memoria de conexión OBS/backend (20 min perdidos reconectando). Acciones de infraestructura:
- Recuerdo `spectra-obs-cdp-backend-recipe` escrito (receta verificada contra código; grados de
  verificación explícitos). Herramientas de sondas persistidas del scratchpad por-sesión (morían entre
  sesiones) a `tools/debug/` (commit `2d71dae`).
- `dev_server_faithful.py` fusionado en `host/tools/dev_server.py` tras verificarlo en ejecución
  (sonda HTTP 13/13: mutación set_button/set_button_grid + SSE `show_edited`, stock intacto) y borrado
  (commit `2e23e3c`). Límite anotado: no invertir más en fidelidad del dev_server; bugs de CEF solo
  reproducen en OBS vivo.

Canary de caché (plan sesión 32) respondido en minutos: el CEF corría el código actual (divisor OK
manual + `Debugger.getScriptSource` con las keys y sin el focus-ref) → **no era caché; las keys no
eran el fix**.

Diagnóstico en el CEF vivo (CDP :9222), descartando eslabón a eslabón con evidencia:
- Comando y bridge sanos: el create manual siempre llegó (`button_layout` mutado en server).
- Render sano: tras `Page.reload` el botón aparece.
- Tubería viva sana: create sintético por fetch → SSE `show_edited` → resync → DOM actualiza (espía
  EventSource + logger de fetch in-page).
- Listener CDP a nivel de protocolo (red+navegaciones+crash+excepciones, sobrevive recargas;
  `tools/debug/` + scratchpad `obs_netlisten2.py` con captura de cuerpos): en la reproducción manual
  el panel RECIBE el snapshot correcto (`slots=1` capturado con `Network.getResponseBody`) pero el DOM
  no lo pinta, y la excepción `insertBefore` **seguía ocurriendo pese a las keys**, la primera vez al
  interactuar con el `<select>` (antes del create). Pistas falsas descartadas por el camino: caché
  HTTP del snapshot (fetch plano == no-store), carrera FIFO en `engine_.post` (orden correcto leído
  en `bridge_server.cpp:127-161`), `resync`/`applySnapshot` (código correcto; Play/Edit re-render
  probó que el store no tenía el dato).

**Causa raíz confirmada:** interacción manual con el `<select>` nativo en CEF 127 corrompe el commit
de Preact → primera excepción `insertBefore` → vdom↔DOM desincronizados → todo render posterior pinta
mal (botón invisible, `+` duplicado) hasta recargar la página. Solo el gesto humano sobre el menú
nativo lo dispara (ni Chrome ni CDP sintético).

**Fix (commit `ad16d74`, UI-only):** picker de tipos con botones planos (fuera el select nativo) +
error boundary en `draw()` (si un commit lanza: `render(null)` + `replaceChildren` + re-render; la
hardening anotada en `2be25ed` que nunca se implementó). Verificado offline (probe.py adaptado:
create en vivo 2→3, addpage estable, 0 errores) y desplegado con recarga cache-busted. **Smoke del
usuario en OBS: "va perfectamente".** Con esto el slice 3c-2 queda funcionalmente completo. La
deviación de `diseno.md` anotada en sesión 29 se aplicó en sesión 34 (§3 layout a nivel de show,
§4 fila Cart → Action Buttons): **3c-2 cerrado del todo.**

**Segunda parte (pulido a petición del usuario, todo UI-only, smoke OK "va perfecto"):**
- Commit `53d0529`: resaltado `drop-target` también al mover botones dentro de la rejilla (antes solo
  al arrastrar desde la cuelist); badge de cadena (`.ab-ref`, `⛓`) en botones `cue_ref` — los owned no
  llevan nada; columna Next en blanco para `do_nothing`; limpieza de `tools/debug/` (fuera
  `obs_verify.py`/`obs_probe.py` de la era del select, dentro `obs_netlisten.py`).
- Commit `6bbc297`: **el editor de la columna Next (select nativo) cayó en la misma patología CEF**
  (dejaba elegir pero la celda no actualizaba). Nuevo `dropdown.js`: desplegable propio (botón + lista
  posicionada, cero `<select>`), un solo abierto a la vez, cierra con click fuera/Escape. Sustituye:
  Add… del toolbar, celda Next (doble clic abre; caret discreto al hover) y monitoring de buses.
  **Decisión del usuario: el inspector conserva sus selects nativos** (le funcionan). Y la "línea" en
  la columna target (visible en captura CDP del panel vivo): `display:flex` directamente sobre el `<td>`
  rompe el layout de tabla en CEF y pinta el borde a media altura — el flex vive ahora en `.t-wrap`.
- **Regla de proyecto:** ningún `<select>` nativo nuevo en el panel (CEF lo corrompe); usar
  `dropdown.js`. Si los selects del inspector dan síntomas, migrarlos igual.
- Verificación: sondas CDP offline (7/7 pulido + 13/13 dropdowns/target) + regresión del create de
  Action Buttons en cada tanda + comprobaciones en el CEF vivo (código servido, Next en blanco).

### 2026-07-11 — Sesión 32: causa raíz de los bugs de Action Buttons CAPTURADA (insertBefore en CEF); fix de keys sin confirmar

Petición del usuario: no asumir nada; dos sesiones enteras (5h) sin encontrar el origen apunta a una
asunción falsa en la doc. Debugging sistemático (systematic-debugging).

**Asunciones de la doc DESMONTADAS con evidencia:**
- "Las sondas CDP offline de sesión 31 verificaron el fix" — **imposible**: el `dev_server.py` stock ante
  `set_button` solo guarda `LAST_POST`, **no muta el snapshot ni emite `show_edited`** (`dev_server.py:153-171`).
  El camino real `show_edited→resync→applySnapshot→render` nunca se ejercitó offline. Verificación inválida.
- "Reconciliación keyless como causa" (interpretación de sesión 31) — no reproducía ni forzándola.
- Escribí un **dev_server fiel** (`scratchpad/dev_server_faithful.py`, :8766) que sí muta el snapshot y emite
  `show_edited` como el bridge, con la forma exacta de la owned cue (`cue_to_json`, `show_io.cpp:162-183` +
  `default_params` de image). Aun así: **create OK, sin flood, sin errores offline.** El bug NO reproduce
  offline por más fiel que sea el entorno (confirmado también con Chrome de sistema).

**Descartado con evidencia (leyendo código + log de OBS):** despliegue obsoleto (desplegado==repo byte a byte,
`md5` de 8 archivos MATCH; dll actual Jul-11 14:05); mecánica de refresco (log de OBS: solo 3 `show_edited`,
sin storm; `add_cue` normal refresca por la misma vía; `execute_command` emite `show_edited` `engine.cpp:656`;
SSE lo reenvía `bridge_events.cpp:8-22`); cuelgue por probe (`avformat_open_input("")` falla rápido,
`real_obs_backend.cpp:160`); serialización de la owned cue.

**Método que funcionó (el del precedente, sesiones 15-16):** CDP contra el CEF **vivo de OBS**. Relancé OBS
(Steam, `C:\Program Files (x86)\Steam\steamapps\common\OBS Studio\bin\64bit\obs64.exe`) con
`--remote-debugging-port=9222`; el websocket necesita `suppress_origin=True` (CEF 127 rechaza el Origin);
target por título "Spectra". Listener de excepciones a nivel protocolo en `scratchpad/obs_listen.py`.

**CAUSA RAÍZ (capturada del CEF real, el usuario reprodujo manualmente):**
`DOMException: Failed to execute 'insertBefore' on 'Node': The node before which the new node is to be
inserted is not a child of this node.` — fallo de **reconciliación de Preact en el commit al DOM**, no una
excepción de JS en un componente. Stack: `draw (app.js:521)` ← `setUi (app.js:19)` ← handler de
`ActionButtonsPanel`. **Idéntico patrón al commit `2be25ed` (sesión 16, "inputs 21→854 vía insertBefore"):**
un render falla a mitad de diff → vdom↔DOM se desincroniza → cada `draw` posterior re-lanza → el botón nuevo
no se pinta y **cada clic/toggle acumula un `+` de página**. Detonante: **CEF de OBS (Chromium 127) + el
`<select>` nativo del create**; NO lo dispara el pick sintético por CDP (mi create automático en OBS funcionó),
solo el desplegable nativo manual. La hardening "error boundary en `draw()`" anotada en `2be25ed` **nunca se
implementó** (`draw` en `app.js:521` sigue sin try/catch).

**Fixes aplicados y desplegados (`md5` MATCH), UI-only sin rebuild de dll:**
- `key` en todas las listas dinámicas de `action_buttons.js`: celdas (`page-r-c`, misma clave en ambas ramas
  de `cell()` para actualizar en sitio), botones de página (`pg-i`), `ab-addpage`, y header/grid-config/grid.
- Signo invertido del divisor cues↔botones: `onButtonsResizeDown` (`app.js`) pasa de `ev.clientX - startX`
  a `startX - ev.clientX` (como el inspector; arrastrar izquierda ensancha la columna de botones).

**Estado sin cerrar:** verificación CDP **sintética** tras el fix = limpia (0 excepciones, create OK, 6 toggles
`addpage=1`, nodos estables). PERO **el usuario dice "sigue igual" en prueba MANUAL**, y sospecha caché.
Sin resolver por cierre de OBS: (a) el CEF sirve JS viejo (probable — `http_response` en `bridge_routes.cpp:72-81`
**no manda Cache-Control/Last-Modified/ETag**; mi verificación usó `Page.reload{ignoreCache:true}`, la del
usuario quizá no), o (b) las `key` no bastan para el detonante del `<select>` nativo.

**Plan próxima sesión (arrancar por aquí):**
1. **Resolver caché primero (canary):** relanzar OBS con `--remote-debugging-port=9222`, recargar el panel
   cache-busted, comprobar que el `app.js` en ejecución tiene el signo del divisor arreglado. El divisor es
   trivial y seguro: si sigue al revés tras recarga limpia → es CACHÉ (los fixes nunca llegan al panel vivo,
   explicaría 2-3 sesiones de "fixes que no cuajan") → añadir cabeceras no-cache a `http_response` (rebuild dll)
   o cache-bust de los módulos. Si el divisor ya va bien pero el create sigue roto → las keys no bastan.
2. Si el código es actual y sigue roto: capturar la **PRIMERA** excepción (el origen, no la cascada) durante
   un create **manual** desde panel limpio: resetear `window.__errs`, un solo create con el desplegable, leer
   el stack de origen → nombra el detonante real (probable: el `<select>` desmontado durante su propio
   change/blur, `action_buttons.js` ramas de create).
3. Implementar el **error boundary en `draw()`** (la hardening de `2be25ed` nunca hecha) como red robusta.

Herramientas reusables: `obs_listen.py` (CDP→OBS :9222, captura de excepciones),
`obs_verify.py`/`obs_probe.py` (conducción del panel por CDP) — persistidas en `tools/debug/` en
sesión 33 (antes morían con el scratchpad por-sesión). El `dev_server_faithful.py` se fusionó en
`host/tools/dev_server.py` en sesión 33 (verificado 13/13 en ejecución) y se borró.
Sin commits de código verificado como funcional: el fix de keys + divisor está desplegado pero NO confirmado.

### 2026-07-09 — Sesión 22: 3c reordenado y 3c-3 (editor timeline) diseñado y planificado

El usuario cuestionó el orden de 3c: el cart (rejilla) parecía candidato a plugin, el timeline
es lo importante. Verificado contra `diseno.md`: la extensibilidad de spectra hoy es solo de
cue-types (líneas 110-116), no hay eje de plugins de superficie de UI; cart y timeline son ambos
vistas de la UI web (§4). El cart casi no toca C++ (dispara cues con `play_cue`→`trigger direct`,
que ya existe desde sesión 18; su layout ya tiene sitio en el show file, `diseno.md:121`), así que
es capa de UI, no core; "cart como plugin de verdad" obligaría a inventar el eje UI-plugins, un
rediseño mayor. El timeline arrastra offsets = `pre_wait` de las hijas, dato del modelo, acoplado
a edit_cue. **Decisión del usuario: reordenar — timeline (3c-3) antes que cart (3c-2); el cart,
cuando toque, como vista incorporada, no como plugin.**

Brainstorming del editor timeline (superpowers:brainstorming). Modelo del core confirmado leyendo
`engine.cpp`: grupo timeline arranca las hijas a la vez, `pre_wait` = offset, duración del grupo =
máx(`pre_wait`+duración) (`engine.cpp:195-198,318-327`). Decisiones del usuario (AskUserQuestion):
editor en el panel inferior con pestañas `[Buses] [Timeline]` (modelo QLab), conmutación manual, la
pestaña Timeline solo aparece con un grupo timeline en contexto; arrastre = mover offset **y**
acortar (nota del usuario sobre la opción "solo mover"); acortado con restauración hasta el natural
(media capa al final del archivo, imagen libre); playhead animado incluido.

Spec escrito → `docs/superpowers/specs/2026-07-08-spectra-timeline-editor-design.md`. Caza de huecos
a petición del usuario (verificada contra el código, no releyendo el doc): 5 cerrados. Los graves:
H1 — clic en bloque = `select` de la hija ocultaría la pestaña (se pisa con "pestaña solo si el
seleccionado es grupo timeline"); fix: la pestaña se ancla al **grupo timeline ancestro más cercano
de la selección, incluyéndose**. H2 — el spec decía "congela vía `timeline_.now()`", falso: `pause_all`
pausa por-cue y el reloj del transporte sigue corriendo (`engine.cpp:487-495`), y la instancia de
grupo no se tiquea (media null); fix: acumulador de tiempo gateado por `paused`, total del snapshot
vivo, el store guarda `progress` (no `position`, `store.js:79`). H3 playhead solo con total finito;
H4 editar en caliente mueve el bloque, no la reproducción; H5 `natural_durations` solo con override,
reusa la cache de probe.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-08-spectra-timeline-editor.md`:
7 tareas TDD, commit por tarea. Core: `Engine::cue_natural_duration` (duración con el override borrado)
y emisión de progreso del grupo timeline (acumulador en `tick`, seed en `begin_group`). Host:
`natural_durations` en el snapshot. UI: módulo puro `timeline_geom.mjs` con tests node (`anchoredGroup`,
conversiones ms↔px, clamps, snap); panel inferior con pestañas + `TimelinePanel` (regla, pistas,
bloques, zoom, playhead); arrastre mover/redimensionar (commit al soltar, un undo por gesto). Smoke
en OBS. Verificación offline por CDP contra `dev_server.py` (fixture de grupo timeline). Revisor de
plan (pre-autorizado, verificó contra el código real): core y host correctos; un fallo real cerrado —
el `dev_server` no refleja `select` de vuelta, así que la fixture preselecciona el grupo y los probes
actúan sobre el timeline ya renderizado. Self-review añadió: subgrupo hijo no redimensionable (su
duración es derivada; el override de grupo se ignora).

Decisión del usuario: **ejecutar 3c-3 inline en la sesión siguiente** (patrón de todos los slices).
Sin código tocado esta sesión; solo spec/plan/docs.

### 2026-07-10 — Sesión 23: Plan 3c-3 ejecutado (editor timeline) + opción B y dos mejoras

Antes de ejecutar, caza de huecos del plan a petición del usuario (verificada contra el código
real, no releyendo el doc): anclas de línea, APIs de fixtures (`FakeCueType.instance_duration`,
`build_group`), claves JSON (`pre_wait_ms`→`pre_wait`, `duration_ms`→`duration_override`,
`show_io.cpp:171-196`), semántica de pausa (`pause_all` marca `paused` en el grupo top-level) y
reenvío SSE genérico de `cue_progress` — todo correcto. Un hueco de diseño encontrado: el playhead
se anclaba solo a la selección, pero el GO de transporte adelanta la selección fuera del grupo
(`engine.cpp:36`), cerrando la pestaña Timeline y ocultando el playhead. **Decisión del usuario:
opción B** — el contexto del panel se resuelve por selección o, si la selección no tiene ancestro
timeline, por el primer grupo timeline **vivo**; además el play de fila (`trigger direct`) no mueve
la selección (`engine.cpp:64-79`, verificado), así se edita mientras suena. Resuelve la fricción de
QLab. Spec y plan actualizados a opción B antes de ejecutar (`liveTimelineGroup`/`timelineContext`).

Plan 3c-3 ejecutado inline con superpowers:executing-plans, directo en master, un commit por tarea
(7 de plan + 2 de mejoras + docs). Core (T1-T2): `Engine::cue_natural_duration` (duración intrínseca
ignorando el override, para el tope del acortado) y emisión de progreso del grupo timeline en `tick`
(acumulador gateado por `paused`, congela en pausa aunque el reloj del transporte corra; sin emisión
si el total es indefinido, H3). Host (T3): `natural_durations` en el snapshot. UI (T4-T6): módulo puro
`timeline_geom.mjs` con tests node (11), panel inferior con pestañas `[Buses][Timeline]`, `TimelinePanel`
(regla, pistas, bloques, zoom, playhead), arrastre mover (offset) y redimensionar (override) con commit
al soltar. Suites: core 489→498, host 431→435, node 11.

Verificación offline por CDP contra `dev_server.py`: render (`{tabs:2,tracks:2,blockLeft:"100px",
playhead:true}`), arrastre (move→`pre_wait_ms:2500`, resize→`duration_ms:2000` capado al natural).
Bug encontrado en la sonda CDP del plan: `JSON.stringify(promesa)` da siempre `{}`; corregido (resolver
la promesa con `awaitPromise` y serializar en node) en scratchpad y en el plan. Nota: el `dev_server`
falsea el progreso del grupo (emite `g1` a mano), así que la emisión real del core no se ejercitó
offline — se validó en el smoke.

Plugin compilado (RelWithDebInfo), dll anterior archivado (`.20260710-013715.bak`), dll + data
instalados en `%ProgramData%`, OBS relanzado por mí. Smoke-test superado por el usuario (todos los
ítems). El playhead no se veía al principio: era **caché del panel CEF**, no un bug — apareció solo
tras refrescarse, sin tocar código (la emisión del core es correcta con media finita).

Dos mejoras del smoke (petición del usuario, UI-only, sin rebuild de dll): etiqueta del bloque con
fallback al nombre de archivo (`cue.name || fileBase(cue.target)`), y **handle izquierdo** que recorta
el inicio manteniendo el borde derecho fijo (media no pasa del natural, imagen libre; commit de
`pre_wait_ms`+`duration_ms` juntos). Verificadas offline por CDP (2 handles izquierdos, etiqueta
"3.2 Hit", left-drag→`pre_wait_ms:1500,duration_ms:2500`). Redesplegadas copiando solo los .js/.css.

Diferido a TODO (decisión del usuario): timeline seek (clic en la regla para mover el playhead) —
necesita `Engine::seek_group` + `CueInstance::seek` + comando de bridge; slice propio.

### 2026-07-10 — Sesión 23 (cont.): 3c-3b (media in-point) diseñado y planificado

Tras el smoke de 3c-3, el usuario detectó que el handle izquierdo recortaba la ventana del bloque pero
el audio seguía empezando desde el principio del archivo: no hay in-point en el modelo. Verificado en
código: params de audio `file/bus/volume/loop/rate`, `Cue` con `pre_wait`/`duration_override`/`post_wait`;
ninguno arranca el archivo desde un punto interior. Backend viable: ya usa `obs_source_media_get_time`
(`real_obs_backend.cpp:141`), su contraparte `set_time` existe para ffmpeg_source.

Decisiones del usuario (AskUserQuestion): aplicar a **audio y vídeo**; **solo in-point primero**, la onda
después; opción B ya cerrada en 3c-3. Añadido a TODO por petición: **editor de clip de audio estilo
Reaper** (pestaña con onda grande, recorte por ambos lados, fades, loop start/release, keypoints de
automatización) y **loop-desde-in-point** (hoy el loop reinicia desde 0 cada vuelta). El usuario preguntó
si complicábamos de más; se simplificó quitando la conciencia de `rate` en v1.

Brainstorming (superpowers:brainstorming). Spec escrita →
`docs/superpowers/specs/2026-07-10-spectra-media-in-point-design.md`. Revisor de spec pre-autorizado
(verificó contra código): 4 técnicas plegadas — la más grave (ALTA), el seek en `create_media_source`
sería no-op (fuente sin activar); va en el seam **post-activación** (tras `attach_to_bus`/`attach_to_channel`).
También: los 4 callsites de `effective_media_duration` (incluido el que fija el `duration_` de la instancia
para el progreso), cableado de `start()`, fórmula `/rate`. Dos de diseño confirmadas por el usuario: D1
(handle izquierdo pasa a ser solo in-point; mover antes se hace con el cuerpo) y D2 (loop reinicia desde 0,
limitación aceptada v1).

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-10-spectra-media-in-point.md`:
6 tareas TDD. T1 param `media_in_ms`→`MediaSettings.start_ms`; T2 seam `ObsBackend::seek_media` aplicado
tras activar; **T3 impl libobs + PoC del seek en OBS (gate del riesgo)**; T4 duración/progreso restan el
in-point (4 callsites); T5 UI handle izquierdo modelo "pinchado" (commit de pre_wait+duration+media_in,
imagen sin in-point); T6 smoke. Self-review corrigió que el handle no escriba `media_in_ms` en imágenes.

**Pendiente para la próxima sesión: correr el revisor de plan pre-autorizado (no se llegó a lanzar) y luego
ejecutar 3c-3b inline** (T3 es un PoC manual en OBS que gate el resto). Sin código tocado en esta parte;
solo spec/plan/docs. Siguiente tras 3c-3b: 3c-2 cart.

### 2026-07-10 — Sesión 24: 3c-3b Tasks 1-2 + PoC del seek NO SUPERADO + BSOD

Revisión inline del plan de 3c-3b a petición del usuario (verificada contra el código, no releyendo el
doc): plan bien anclado. Cuatro huecos, arreglados en plan y spec: (1) [MEDIO] Task 3 solo conducía audio —
ampliado a audio+vídeo con nota de que los seams de activación difieren (bus vs canal); (2) rango de líneas
del progreso de vídeo 83-88→83-89; (3) inconsistencia spec↔plan en `usable<=0` (alineado a `nullopt`);
(4) ancla `return p;` 30→31. El revisor formal como subagente no se corrió (cubierto inline).

Ejecución inline (executing-plans) de Tasks 1-2, commit por tarea, master:
- **Task 1** (`d704c51`): `media_in_ms` param → `AudioParams.media_in` → `MediaSettings.start_ms`, cableado
  en audio y vídeo. TDD, host 435→439.
- **Task 2** (`c735bbf`): seam `ObsBackend::seek_media` (virtual puro) + `FakeObsBackend` override +
  `MediaPlayback::seek_to_start()` llamado tras activar (audio tras `attach_to_bus`, vídeo tras
  `attach_to_channel`). TDD, host 439→441.

**Task 3 (PoC del seek en OBS real) = GATE NO SUPERADO.** Método de medición objetivo (sin oído): montar el
show por API (`/api/cmd`, header `x-spectra-token`; `new_show`/`add_cue`/`edit_cue`/`play_cue`) y leer
`position` (= `media_time`) del SSE `cue_progress`. Media: guitar.mp3 (82 s) + clip.mp4 (3 s). Cuatro
intentos (detalle en `docs/poc-media-in-point.md`):
1. `set_time` inmediato tras attach → NO-OP (posición arranca en ~0; el ffmpeg_source no ha abierto el
   archivo, latencia ~70-250 ms).
2. Diferir a la señal `media_started` con `restart_on_activate=yes` → el audio del bus SE REAPA
   (`cue_finished` ~92 ms; `media_ended` al hacer seek en el miembro); el vídeo no aterriza (posición desde 0).
3. `restart_on_activate=false` + seek en `media_started` → el reap SE ARREGLA, pero **`media_started` no
   dispara** con `restart_on_activate=false` (confirmado por log): el handler nunca corre, seek nunca ocurre.
4. Reintento de `set_time` por tick desde `update()` hasta que `media_time` refleje el in-point (compilado,
   Debug verde, **NO instalado**). No validado: **BSOD** — BugCheck `0x0000000A` IRQL_NOT_LESS_OR_EQUAL
   (fallo de driver en kernel, DISPATCH_LEVEL, escritura a `0x48`; volcado en `C:\Windows\MEMORY.DMP`,
   14:24). Un plugin de usuario no BSODea por sí solo, pero el martilleo de OBS (callbacks de audio del bus,
   ciclos play/panic, y sobre todo tandas de seeks) puede gatillar un bug latente en un driver de audio/GPU.
   El patrón de reintento por tick es justo ese martilleo.

Cierre cauto: revertido el bucle de reintento (`media_playback.h` a la versión de Task 2) y el
`restart_on_activate=false` (sin seek activo no aporta y cambia comportamiento global). Master queda
compilable (plugin build exit=0) y suites verdes (host 441); `RealObsBackend::seek_media` es un `set_time`
mínimo que aún no aterriza. Los hallazgos y leads viven en `docs/poc-media-in-point.md`, no en código.
No se relanzó OBS tras el BSOD. Imprecisiones del plan verificadas y corregidas: endpoint `/api/cmd` (no
`/api/command`), header `x-spectra-token` (no `Authorization: Bearer`), header del backend en `host/src/`
(no `host/include/`).

Preferencia confirmada del usuario: puedo cerrar OBS yo en los ciclos de instalación (antes se lo pedía).

**Próxima sesión: diseñar el disparo del seek sin martilleo** — poll de `OBS_MEDIA_STATE_PLAYING` o señal
`media_play`, seek one-shot acotado, NUNCA por tick. Luego Tasks 4-6. `restart_on_activate=false` es un
lead válido (arregla el reap, seguro para reproducción normal).

### 2026-07-10 — Sesión 25: 3c-3b ejecutado — seek resuelto (pause-seek-resume) + Media in/out en inspector

Mantenimiento de state.md al abrir (archivado sesiones 1-21 a `.archive/`, TODOs podados, 1066→275
líneas). Revisión previa: el cierre de la sesión 24 (Opus) verificado commit a commit contra el código
y el registro de eventos de Windows — sin invención; el BSOD (BugCheck 0xA) es fallo de driver en kernel
sobre una máquina con historial de LiveKernelEvent 141 (GPU Intel HD 530, driver 2022) desde nov 2025,
anterior al proyecto. El diálogo de modo seguro de OBS = cierres sucios; desde esta sesión cierro OBS
con `CloseMainWindow()` (validado: relanzar tras cierre limpio ya no pregunta).

Ampliación pedida por el usuario (feature básica, prerequisito de loops): **in/out por cue en el
inspector**. Spec §4b + plan Task 5b: `media_in_ms` entra al descriptor de audio/vídeo; "Media out"
es campo derivado (out = in + duration×rate) que comitea `duration_ms` — sin dato nuevo en el modelo,
`duration_override` sigue siendo la única verdad.

Ejecución inline de Tasks 3-6 (+5b), commit por tarea:
- **T3 (gate) SUPERADO tras dos iteraciones medidas por SSE contra OBS vivo.** v2 "seek armado"
  (gate `PLAYING && media_time>0` + deadline) aterrizaba en wav/mp4 pero dejaba ~100-200 ms sonando
  desde 0 y seguía reapeando guitar.mp3. Root cause leído en el código de OBS 31.1.1 (`media.c`,
  `obs-ffmpeg-source.c`): un seek con la media sonando flushea decoders en vuelo y puede disparar el
  detector de EOF (`stopping`→`media_ended`→reap); además `ffmpeg_source_update` con
  `restart_on_activate=false` arranca la reproducción EN LA CREACIÓN, así que los guards `m->active`
  aceptan pause/seek síncronos pre-attach. **v3: `apply_in_point()` = pause→seek→resume en el start**
  (en pausa el hilo de media procesa el seek sin pasar por el EOF check). Sin polling, sin deadline,
  1 set_time, nunca suena desde 0. Medido: mp3 con carátula 20112/20000; wav 20185/20000; mp4 con
  keyframes densos 4840/5000 (cae al keyframe anterior, `AVSEEK_FLAG_BACKWARD` — limitación v1);
  el clip.mp4 de la fixture tenía UN keyframe (no puede in-point) → regenerado 10 s con `-g 15`.
  Falsa pista descartada por medición: loop.wav dura 1000 ms y el primer test le pedía in de 2000
  (EOF legítimo). El seam `media_playing` de v2 se añadió y se retiró en la misma sesión (muerto).
- **T4**: `effective_media_duration(base, rate, play_count, media_in)` (usable ≤ 0 → nullopt), 4
  callsites, progreso emite `played = pos − media_in` (barra arranca en 0). Verificado en vivo:
  naturals 82104→62104 y 10000→5000.
- **T5**: handle izquierdo modelo pinchado (commit único pre_wait+duration+media_in; imagen sin
  in-point). CDP: +600 ms → {1600, 2400, 1100}; restaura; suelo exacto en in=0.
- **T5b**: descriptor `media_in_ms` (audio+vídeo) + `MediaOutField` derivado en el inspector +
  `dev_server` alineado (fixture preselecciona g1b). CDP: Media in 500, Media out 3500; commit de
  2500 → `duration_ms: 2000`. Trampa de verificación: caché de módulos del Chrome headless (reload
  normal servía el inspector.js viejo) → recarga con `Page.reload ignoreCache` por CDP; y huérfanos
  de `dev_server.py` acumulados en :8765 (allow_reuse_address en Windows permite doble bind) — matar
  por CommandLine antes de verificar.
- **T6**: checklist `docs/smoke-test-media-in-point.md`; la mitad API verificada por mí contra OBS
  (aterrizajes, cascada de duración, persistencia save/open de `media_in_ms`, no-in-point intacto).
  **Pendiente: pasada manual del usuario (blip a oído, vídeo a vista, handles+inspector en el panel).**

Suites: host 446→457 (T5b) sobre 441 de la 24; core 498 sin cambios. El usuario recorrió el checklist
manual del smoke: todo OK. **3c-3b cerrado.** Siguiente: 3c-2 cart.

### 2026-07-10 — Sesión 26: gap-check diseño vs código + mini-slice "UI fixes"

Pasada diseño vs código a petición del usuario (leyendo el código, no los planes). Ya implementado
y verificado: autosave completo (atómico + `.bak` + timer + diálogo de recuperación), settings de
app, renumerado, retrigger con instancias múltiples, curvas, múltiples cue lists en el modelo, i18n.
Siete huecos anotados en TODO en orden de importancia (fades UI el primero). Aclarados al usuario:
next action se configura en la cue anterior igual que QLab (no es desviación); enter/exit = dónde
queda el playhead tras el GO. Nuevas peticiones del usuario a TODO: slice "ergonomía de layout"
(drag & drop, columnas y paneles redimensionables/ocultables, antes del cart), slice "playlist
repeat/shuffle", y el orden acordado: UI fixes → ergonomía → cart → fades UI.

Mini-slice "UI fixes" ejecutado (commit `116cc8f`, UI-only, sin rebuild de dll):
- Colores: `CueRow` pinta tinte translúcido (salvo fila playhead, la clase debe ganar) + franja
  izquierda de 3px. El bug era que el picker guardaba pero la fila no pintaba.
- Target a última columna de datos, con ellipsis (`td.target`).
- `timefmt.mjs` nuevo (formatMs/parseTime; número pelado = ms, sufijo `s` = segundos, `:` = m:ss
  o h:mm:ss; round-trip seguro; 11 tests node). Aplicado a columnas de la lista, campos de tiempo
  del inspector y params de descriptor `*_ms` (Media in/out).
- Doble click edita celdas (número, nombre, pre/duración/post): Enter/blur commitea (no-op si no
  cambia), Escape cancela. Lección CDP: el commit no puede depender de `blur()` programático (no
  dispara sin foco real en headless); `finish()` corre en el propio keydown con flag anti-doble.
Fixture del `dev_server` extendida (color en c1, duración >60 s). Sonda CDP completa en verde
(8 probes: render, orden de columnas, formatos, commits por dblclick, cancelación, inspector).
Suites node 22 (11 timefmt + 11 timeline_geom). UI copiada a `%ProgramData%` y OBS relanzado
(cierre limpio). Nit para el próximo rebuild de dll: las labels de descriptor aún dicen
"Media in (ms)" pero el campo ya acepta/muestra `m:ss`/`Ns`.

Smoke del usuario: todo OK. Tres retoques de su feedback (commit `a165e7b`, verificados por CDP
y redesplegados, OBS relanzado): elipsis del target al principio (rtl + text-align left, se ve
el nombre de archivo), altura de fila estable durante la edición (input con margen vertical
negativo), y doble click en la columna Next abre un select con las 5 opciones (change commitea,
Escape/blur cierra). Cuarto retoque (commit `e5e9541`): el input de edición ensanchaba la columna
(tamaño intrínseco ~20 chars); se congela el ancho de la celda capturado en el dblclick (input
`size=1`, también el select de Next). CDP: ancho estable en las 4 columnas editables.
Validado por el usuario en OBS: todo OK. **Mini-slice UI fixes cerrado** (sesión 26).
Siguiente: slice "ergonomía de layout" (brainstorming + spec corta antes de código).

### 2026-07-11 — Sesión 27: slice "ergonomía de layout" — brainstorming, spec, caza de huecos y plan

Sin código tocado; solo spec/plan/docs. Petición del usuario al abrir: añadir a TODO **renumerado
jerárquico por grupos** (grupo 2 → hijas 2.1, 2.2; siguiente top-level → 3; hoy `renumber` es plano).

Brainstorming (superpowers:brainstorming) del slice. Negociación de alcance: el usuario primero pidió
partir en dos, luego lo unió todo en un slice ("¿por qué no?") incluyendo el drag & drop. **Columnas
redimensionables descartadas** (autoajustan al crecer los nombres); en su lugar, **target legible por
ambos extremos** (truncado en medio por el último separador de ruta) + columna más estrecha, sin resize
de columna. Cinco piezas, todas UI-only (sin rebuild de dll): (1) persistencia en localStorage
`spectra.layout`; (2) inspector + panel inferior redimensionables (divisores pointer-based, clamps);
(3) ambos ocultables (toggles en Transport); (4) target middle-ellipsis; (5) drag & drop de cues,
pointer-based, línea indicadora entre filas, **modelo B** (entre filas = padre de la fila de debajo;
sobre cabecera de grupo = mete dentro; posición top-level = saca del grupo), un `move_cue` por gesto.

Spec escrita → `docs/superpowers/specs/2026-07-10-spectra-layout-ergonomics-design.md` (commit `e99d5b1`).

Caza de huecos a petición del usuario (verificada contra el código, no releyendo el doc). Siete, uno
grave (commit `97ba285`): **[ALTA] off-by-one del índice en `move_cue`** — `MoveCueCommand::apply`
quita-y-luego-inserta (`commands.h:81-84`), el índice se interpreta en la lista ya sin la cue arrastrada
(confirmado con el `down()` actual que mueve a `index+1`); el destino visual debe restar 1 en mismo
padre con posición posterior. [MEDIA] el panel inferior no tiene altura propia hoy (no hay `.bottom-panel`
en CSS; la fijan `max-height:220px` en `.bus-panel` y `.tl-scroll`) → reestructurar para que la altura
la lleve `.bottom-panel` y el interior rellene y haga scroll. [MEDIA] el inicio del arrastre debe excluir
hijos interactivos (botones ▶/❚❚/■, chevron de grupo, inputs/select de edición) y respetar el umbral, el
click de select y el dblclick. [BAJA] el `dev_server` no reaplica `move_cue` (solo guarda `LAST_POST`,
expuesto en `GET /api/lastpost`) → el CDP afirma el comando emitido, no el re-render; la corrección del
índice se valida en tests node de `dnd_drop.mjs`. [BAJA] target sin separador → fallback al string entero.
[BAJA] clamp contra el ancho de ventana (mínimo de cuelist). [BAJA] persistencia localStorage del panel
CEF solo verificable en smoke. Los siete plegados al spec.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-10-spectra-layout-ergonomics.md`
(commit `b54f770`): 8 tareas, un commit por tarea, todas UI-only. Módulos puros con tests node
(`layout.mjs`: defaults/parse/serialize/clamps; `dnd_drop.mjs`: `findCue`/`isSelfOrDescendant`/`computeMove`
con el off-by-one y el guard de descendiente). Wiring en `app.js`: layout como CSS vars `--inspector-w`/
`--bottom-h` sobre `.app`, divisores pointer-based, toggles, middle-ellipsis, drag & drop con línea
indicadora. Verificación offline: `node --test`, `node --check`, sonda CDP contra `dev_server.py`
afirmando por `/api/lastpost`. Fuente de strings verificada: único `host/data/ui/strings.json` (sin `.ini`).

Decisión del usuario: **ejecutar inline la próxima sesión** (patrón de todos los slices).

### 2026-07-11 — Sesión 28: slice "ergonomía de layout" ejecutado y cerrado

Plan de layout ergonomics ejecutado inline (executing-plans), directo en master, un commit por
tarea. 8 tareas UI-only (sin rebuild de dll): `layout.mjs` (persistencia+clamps, 6 tests node,
`bea2383`); inspector redimensionable + localStorage (`3523e37`); panel inferior con altura propia
`--bottom-h` + relleno interior (`0cb8883`); paneles ocultables con toggles en Transport (`6963a73`);
target middle-ellipsis (`t-start`/`t-end`, columna 150px, `b0dc5fe`); `dnd_drop.mjs` (off-by-one +
guard descendiente, 8 tests node, `cc9345e`); drag & drop cableado con línea indicadora (`bc533ac`);
checklist smoke (`d3863e9`). El `move_cue` emitido reusa la forma ya existente (`app.js:103`), backend
sin tocar. Suites node: 14 nuevas (layout 6 + dnd 8).

Verificación offline por CDP contra `dev_server.py` (fixture ya traía grupo timeline + `/api/lastpost`):
5 sondas verdes — resize 320→400, bottom 220→280, hide (ambos paneles + persistencia), target
`audio`+`/loop.wav`, dnd reorder→`index:1` (off-by-one) e into→`parent_id:g1,index:2`. Tres trampas
de la sonda (no del código de producto; plegadas a Build → "Sondas CDP"): (1) `evalJs` del plan leía
la respuesta CDP un nivel de anidamiento de menos → siempre `null` (misma clase que el bug de sesión 23);
(2) headless solo entrega el `pointerup` del primer gesto por sesión de página → navegar fresco antes
de cada arrastre; (3) ventana baja recortaba las filas del grupo tras el panel inferior → `--window-size
1400,1400`. El gesto de arrastre aislado siempre funcionó (código correcto).

UI desplegada a `%ProgramData%`, OBS (Steam) relanzado por mí. Smoke del usuario: todo OK. Un feedback:
al arrastrar se seleccionaba el texto de la tabla → fix acotado al gesto (`body.dragging { user-select:
none }`, clase puesta al superar el umbral y quitada en cleanup; cubre soltar y Escape; `60f9f41`),
CDP-verificado y redesplegado. Usuario validó: perfecto. **Slice cerrado.** Siguiente: 3c-2 cart
(vista web incorporada, no plugin).

### 2026-07-11 — Sesión 29: 3c-2 Action Buttons — brainstorming, spec, caza de huecos y plan

Sin código tocado; solo spec/plan/docs. Descubierto al abrir: el core **ya traía** `CartSlot`/
`cart_layout` (modelo + serialización + snapshot vía `show_to_json`), pero sin comando que lo mutara.

Brainstorming (superpowers:brainstorming). El usuario cuestionó plugin vs core: resuelto que el cart
**no es plugin** (el eje de plugins es solo cue-types; no aporta cue-type ni verbo; "plugin de UI"
sería rediseño mayor) ni del motor — es **vista incorporada respaldada por el show file**. Decisiones
(AskUserQuestion): teclas **locales del panel** (no hotkeys globales de OBS, eso es Plan 4); layout
**tres columnas `CueList | Action Buttons | Inspector`** redimensionables/ocultables (orden fijado por
el usuario: inspector a la derecha para configurar los botones); **modo Edit/Play** con toggle;
naming **"Action Buttons"/"button"** en UI + **renombrar el modelo interno** (`cart_layout`→
`button_layout`, `CartSlot`→`ButtonSlot`); **rejilla configurable + páginas**; **clic dispara,
clic-derecho para**.

Giro importante del usuario: los botones deben poder ser **independientes de las cues** (un audio/
vídeo/comando que no está en ninguna lista). Resuelto sin inventar ejecutor: un botón es siempre una
cue disparada con `play_cue`, **referenciada** (`cue_ref`) o **propia** (cue detached embebida en el
botón, editable con el inspector normal). El motor la ejecuta si `find_cue` la resuelve. Segunda
decisión (AskUserQuestion): superficie **única de show** (no por lista) → el modelo se mueve de
`CueList` a `Show`. MIDI concreto queda para un cue-type MIDI futuro (Plan 4); el modelo del botón lo
soporta en cuanto exista.

Spec escrito → `docs/superpowers/specs/2026-07-11-spectra-action-buttons-design.md` (commit `f1c464f`).

Caza de huecos a petición del usuario (leyendo el código, no el doc). Nueve cerrados (commit `fa0ae8d`),
el central: las cues propias deben entrar en **toda travesía de cues del show** (`find_cue`,
`duplicate_numbers`, `validate_all`, `next_auto_number`, dup-check de `edit_cue`, `remove_bus`,
duraciones del snapshot) o quedan sin broken/duración/número único/reasignación de bus → helper
`Show::for_each_cue`. El grave de UI: el `Inspector` toma la cue del playhead en `list.cues`
(`inspector.js:195-196`), no puede mostrar una cue propia → selección UI-local del botón + resolución
independiente del playhead. A favor (verificado): `trigger/preview/duration/edit/revalidate` resuelven
por `find_cue` (habilitar cues propias sin tocarlos); snapshot reusa `show_to_json`; `execute_command`
emite `show_edited` y para instancias de `cues_removed_on_apply`.

Plan escrito con superpowers:writing-plans → `docs/superpowers/plans/2026-07-11-spectra-action-buttons.md`
(commit `8c5ad1e`): 15 tareas TDD, un commit por tarea. Arnés verificado leyendo el código real
(`test_bus_commands.cpp` para comandos a nivel Show/UndoStack, `test_robustness.cpp` Fixture para
engine + FakeCueType, `bridge_snapshot.cpp:62` show_to_json, `commands.cpp` for_each_cue local). T1-6
core (modelo+serialización, for_each_cue, SetButton/SetButtonGrid, validate_all, RemoveBus), T7-9 host
(bridge + snapshot), T10 `action_buttons.mjs` puro con tests node, T11-14 UI (panel, tercera columna,
Edit/Play, teclas, sección inspector), T15 smoke + build.

Deviación anotada en el spec (a aplicar a `diseno.md` al cerrar el slice): §4 el cart ya no es "misma
cue list, distinta presentación" sino superficie de show con acciones propias; §3 layout a nivel de
show. Decisión del usuario: **ejecutar inline la próxima sesión** (patrón de todos los slices).

### 2026-07-11 — Sesión 30: caza de huecos del plan 3c-2 verificada contra el código y plegada

Sin código tocado; solo docs. Petición del usuario al abrir: nuevo TODO **buses sin balance L/R**
(no exponen paneo estéreo; core + UI).

Caza de huecos del plan Action Buttons a petición del usuario, verificada leyendo el código real (no
releyendo el doc). Las 15 tareas comprobadas. Bien anclado (confirmado): anclas del core (`show_io.cpp`
cart 224-227/248-250, `commands.cpp` for_each_cue helper 11-16 y RemoveBus 19-36, `engine.cpp`
validate_all 700-729, `show.cpp` find_cue 45/duplicate_numbers 116); firmas (Command base ya declara
`cues_removed_on_apply/_revert` virtuales con default `{}`; `RemoveBusCommand(bus_id, affected)`; Engine
API completa; CueType con `default_params`/`descriptor`/`validate`; `Cue::make`; `FakeCueType.instance_duration`);
bridge (`next_auto_number` 29-44, `edit_cue` dup-check 154-165); snapshot (`collect_durations/naturals`
23-37, loops de listas 74/76, firma `snapshot_json(engine,session,buses)`); UI (`inspector.js` cue-pick
194-197, `layout.mjs` patrón de clamps, `app.js` onRowPointerDown 37/onInspectorResizeDown 447/Space-Escape
por `e.code` 507-508, `st.live` objeto, `st.broken` Set, `st.descriptors` objeto).

Hallazgos, todos plegados al plan (commit de docs):
- **H1 [MEDIA]**: el comando `remove_bus` del bridge (`bridge_commands.cpp:250-258`) arma la lista
  `affected` (cuyas instancias vivas el engine detiene antes de borrar el bus) recorriendo solo
  `show.lists` con un walk manual. Un owned button cue **sonando** en el bus borrado no entra → su
  instancia queda huérfana (Task 6 reasigna su `params["bus"]` a main vía for_each_cue, pero no la para).
  El spec de la sesión 29 listaba `remove_bus` entre las travesías a cubrir; el plan solo cubría la
  reasignación. Plegado a **Task 8**: tercer walk convertido a `engine.show().for_each_cue` + test que
  lo aísla (`remove_bus stops a live owned button cue on the removed bus`, usando `HoldType`/`two_cue_show`
  ya presentes en el archivo de test). Files y Self-Review actualizados.
- **N2 [BAJA]** (nota de ejecución): los tests del plan usan `make_test_context()`/`make_snapshot_context()`
  que **no existen**. El harness real de `test_bridge_commands.cpp` es `struct EngineFixture` (`f.ctx`,
  `f.engine`, `f.registry`; su ctor ya registra `StubType("audio")`) + `two_cue_show()`; el de
  `test_bridge_snapshot.cpp` es `struct Fixture` que llama `snapshot_json(f.engine)` (session/buses por
  defecto) y **sin BridgeContext** → el owned cue se inyecta directo en `button_layout` y hace falta un
  tipo fake con `duration_of` finito (`AudioCueType` real no probea sin archivo). Fijado con código
  concreto en Tasks 7-8 (EngineFixture) y Task 9 (Fixture + `DurType` local).
- **N3 [BAJA]**: anclaje de Task 14 "194-206" es en realidad el cue-pick 194-197 (el cuerpo 198-213 se
  conserva). Corregido.
- **M1**: `clampButtonsWidth` es clamp absoluto min/max, no reserva `CUELIST_MIN` como
  `clampInspectorWidth(w, windowWidth)`; con dos columnas redimensionables la cuelist se puede exprimir.
  Anotado v1-aceptado en Task 11 (lo pilla el smoke).
- **M2**: el listener local de teclas (Task 13) coexiste con el keydown global de window; el global keya
  por `e.code` (Space/Escape/flechas/Delete), así una letra no colisiona, pero se añade `e.stopPropagation()`
  en la tecla manejada por robustez futura. Anotado en Task 13.

Decisión del usuario: **implementar inline la próxima sesión** (T1). Cierre con commit de docs.

### 2026-07-11 — Sesión 31: 3c-2 Action Buttons ejecutado (15 tareas + grid-config), smoke con 2 bugs abiertos

Plan 3c-2 ejecutado inline (executing-plans), directo en master, un commit por tarea. 17 commits: 15
del plan + grid-config UI + fix de smoke. Suites: core 507→529, host 461→478, node 7 nuevos
(action_buttons.test.mjs). Verificación offline por CDP contra `dev_server.py` en todas las tareas de UI.

Core (T1-T6): `CartSlot`→`ButtonSlot` movido de `CueList` a `Show` (`button_layout`+dims, show_io v3);
`Show::for_each_cue` (listas recursivas + owned cues) con `find_cue`/`duplicate_numbers` cubriéndolas;
`SetButtonGridCommand`; `SetButtonCommand`; `validate_all` y `RemoveBusCommand` vía `for_each_cue`.
Host (T7-T9): comandos `set_button_grid` y `set_button` (assign_ref/create/move/remove/set_key), con
`next_auto_number`/edit dup-check/remove_bus-affected re-enrutados a `for_each_cue`; snapshot de duraciones
sobre owned cues. UI (T10-T14): `action_buttons.mjs` puro (7 tests node), panel + tercera columna
redimensionable, edición (drag desde lista, crear, mover/intercambiar, eliminar), play (click dispara,
click-derecho para, teclas locales), sección de inspector con selección UI-local del botón.

**Tres correcciones de diseño del plan** (las cazas de sesiones 29-30 no las pillaron):
1. **T4 [MEDIO]**: el engine consulta `cues_removed_on_apply()` **antes** de `apply()` (`engine.cpp:649`
   antes de 655), así el `SetButtonCommand(label, after)` del plan devolvía vacío en el primer execute y
   **no detenía la instancia de una owned cue eliminada**. Cambiado a `(label, before, after)` como
   `RemoveBusCommand`; el bridge (T8) pasa `engine.show().button_layout` como before.
2. **v3 bump**: rompía tres aserciones de versión en `test_show_v2.cpp` (líneas 8/22/50) no mencionadas.
3. **Grid-config UI** (aprobado por el usuario, AskUserQuestion): `set_button_grid` estaba en el bridge sin
   nada que lo llamara; añadido inputs filas/cols + botón añadir-página en la cabecera de Edit. Cierra la
   decisión de sesión 29 ("rejilla configurable + páginas").

Plugin compilado (RelWithDebInfo; un `LNK1163` de `test_video_cue.obj` corrupto se arregló borrando el
.obj y recompilando — ajeno a los cambios), dll anterior archivada, dll + UI + test-show v3 copiados a
`%ProgramData%`, OBS relanzado (cierre limpio con `CloseMainWindow`). Plugin carga OK
(`[spectra-host] spectra host loaded 0.1.0`).

Smoke del usuario: mayormente OK. Tres feedbacks; **arreglados y verificados por CDP** (commit
`fix(ui): Action Buttons smoke feedback`, UI redesplegada sin rebuild de dll):
- **Botón nuevo no aparecía en vivo**: el `ref=${el=>el.focus()}` del `<select>` de crear (función nueva por
  render + efecto focus) corrompía la reconciliación de Preact de esa celda — la función `cell` **devolvía**
  el vnode `filled` correcto pero el DOM no se commiteaba (cazado instrumentando rama-decidida vs DOM real).
  Quitado el ref → filled 2→3 en vivo offline. **PERO el usuario sigue viéndolo en OBS real** (ver BUG en TODO).
- **Teclas solo con panel enfocado**: movido el manejo del `onKeyDown` local del panel al `keydown` global
  de window (`app.js`); disparan con la app enfocada en Play. Verificado con foco en fila de cues.
- **Feedback de arrastre débil**: la celda destino se resalta (`drop-target`, borde de acento) durante el
  arrastre de una cue. Verificado a mitad de gesto.

**Parado por el usuario para investigar con contexto limpio.** Dos bugs abiertos (ver TODO): (1) create no
refresca en vivo en OBS real pese al fix del ref; (2) entrar/salir de Edit duplica el botón `+` de añadir
página. Ambos apuntan a reconciliación de children del panel sin `key` — investigar holísticamente
(keys en `.ab-grid` y `.ab-pages`, y el resync real del bridge vs el dev_server).

Trampa de sondas CDP nueva (aplicada al arnés del scratchpad): el headless cachea módulos ES; añadido
`Network.setCacheDisabled(true)` en connect (misma clase que la trampa de sesión 25). El dev_server con
estado `SNAPSHOT` persistente entre sondas confunde el diagnóstico de refresco: reiniciarlo entre pruebas.

Deviación de `diseno.md` (anotada en el spec, sesión 29): §4 el cart ya no es "misma cue list, distinta
presentación" sino superficie de show con acciones propias; §3 layout a nivel de show. **Aplicada en
sesión 34.**
