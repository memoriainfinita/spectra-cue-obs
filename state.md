---
created: 2026-07-01
last_updated: 2026-08-14 (sesión 99)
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
- UI (módulos puros, Node sin deps): `cd host/data/ui` + `node --test *.test.mjs`. Pasarle el
  directorio en vez del glob falla (verificado s77). Suite completa: **220 tests en 29 archivos**
  (s86; era 211/28 en s85, 201/27 en s84 y 179/25 en s81).
- Baselines s98: host **2507 assertions en 518 test cases**; core **962 en 259**; UI **295 tests en
  36 archivos** (`plugin_api.js` sigue sin ser importable en Node, ver abajo).
- **Plugin de referencia (s90)**: `cd examples/shot-log` + `node --test *.test.mjs`, **6 tests en 1
  archivo**. Suite propia, fuera de `host/data/ui`: `main.mjs` recibe `ctx` e importa por URL absoluta,
  así que la lógica testeable vive en un `.mjs` hermano sin imports.
- **`plugin_api.js` no se puede testear con `node --test`** (s88): importa `/vendor/preact.mjs` y
  compañía por URL absoluta, que Node resuelve fuera del repo, a la raíz del disco. Lo cubre la
  sonda CDP, no `node --test`.
- **Una coma dentro del nombre de un `TEST_CASE` parte el filtro de Catch2** (s86): la lee como
  separador y contesta "No test cases matched" por cada mitad, el mismo falso verde que los tags.
  Escaparla (`spectra-host-tests.exe "a\, b"`) o correr la suite entera y leer el recuento.
- La nota "los `TEST_CASE` del proyecto no llevan tags" es cierta en general pero **no universal**:
  `test_midi_parse.cpp` los lleva (`"[trigger][osc]"`, s86).

### Shows de ejemplo (`examples/shows/`)

Se **generan**, no se editan a mano (ver History s95). Tras tocar
`host/tools/make_example_shows.cpp`:

```
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe examples/shows
```

Se le pasa la **carpeta**, no un archivo, y conviene darla absoluta o desde la raíz del repo: con
una ruta relativa a otro cwd, los targets salen relativos a ese cwd y `relativize_media` no los
corrige, porque solo reescribe absolutas. Regenerar sin cambiar contenido da un archivo byte a
byte idéntico, así que `git diff --exit-code examples/shows` es la comprobación de que lo
commiteado sigue coincidiendo con el generador. Recorrido medible: `tools/debug/walk_tour.py`.

### Sondas CDP (UI offline contra dev_server)

Dos trampas del headless verificadas en sesión 28, aplicar en futuras sondas:
- El valor de `Runtime.evaluate` llega en `msg.result.result.value` (doble anidamiento);
  leerlo un nivel arriba devuelve siempre `null`. No `JSON.stringify` la promesa envolvente
  (serializa a `{}`/null); usar `awaitPromise:true` + `returnByValue:true`.
- Chrome headless solo entrega el `pointerup` del **primer** gesto por sesión de página;
  los siguientes quedan encolados (ni waits, ni buttons:0, ni flush-move lo arreglan).
  Navegar fresco (`Page.navigate`) antes de cada gesto de arrastre.
- Ventana baja recorta filas fuera del `.cuelist` (scroll propio); usar `--window-size 1400,1400`.
- **Un control dentro de un `<details>` plegado está en el DOM pero no es enfocable** (s81):
  `querySelector` lo encuentra, `focus()` no hace nada y `dispatchEvent` funciona igual, así que una
  sonda que solo dispare teclas pasa sin que nada haya estado enfocado nunca. Desplegar la sección y
  **afirmar `document.activeElement`** tras cada `focus()`. Afecta al inspector: Behavior arranca
  plegada (`layout.mjs:13`).
- **El fixture de `dev_server` no es lo que emite el bridge real** (s81): sus cues no traen
  `retrigger`, mientras `cue_to_json` (`show_io.cpp:308`) lo emite siempre. Una sonda que dependa de
  un campo ausente falla por el fixture, no por el producto. Comprobar el campo en el fixture antes de
  apoyar una aserción en él.
- **Un toast `info` se autolimpia a los 3 s** (`store.js:54`), así que afirmar su texto después de un
  paso lento (una recarga de página, un build) mide el reloj y no el producto (s84: el smoke falló ahí
  con el código correcto). Afirmar el toast solo justo después de la acción; para lo demás, buscar una
  señal duradera (un contador, un intervalo vivo).
- **Una sonda debe seguir informando cuando el producto no está** (s84): leer `window.__loQueSea` sin
  `|| 0` devuelve `None` y la comparación revienta con `TypeError`, de modo que la comprobación en
  negativo muere en vez de listar los FAIL. Toda lectura de `window` con valor por defecto.
- **`import('/app.js')` desde la sonda devuelve la instancia ya cargada**, no una copia: `index.html`
  lo carga con `type="module"` y el módulo queda cacheado. Sirve para accionar funciones exportadas
  del panel real cuando aún no hay UI que las llame (s84).
- **Una sonda que no arranca su `dev_server` reporta todo en falso, igual que una regresión** (s85):
  `probe_inspector_bottom.py` lo esperaba ya corriendo y no lo decía en ninguna parte, así que una
  ejecución normal daba `PASS: false` completo. Diagnostiqué "caduca" y **la comprobación contra el
  código anterior no probaba nada**, porque corrió sin servidor en los dos lados. Arreglado: arranca el
  suyo, como el resto. (Además sí estaba caduca: usaba la pestaña **Buses** del panel inferior, que se
  fue en s78; ahora usa una pestaña de plugin, que es igual de incondicional.)
- **Una sonda puede pasar midiendo el fixture y no el producto** (s86): la comprobación "el plugin
  tiene `ctx.capability`" leía `typeof window.__probeRun`, un global que define el propio fixture,
  así que pasaba también con el código viejo. Lo destapó la comprobación en negativo, no la
  revisión. Afirmar siempre estado que sólo el producto puede haber puesto.
- **Una espera fija mide el reloj cuando el otro lado es la red** (s86): QNAM tarda más de 2 s en
  rendirse contra un puerto cerrado, y el smoke daba FAIL con el código correcto. Sondear con tope.
- **`tools/debug/negcheck.py <sha> <sonda> [rutas]`** (s85) hace la comprobación en negativo y **se
  niega a empezar** si la ruta a retroceder tiene cambios sin commitear: el restaurar
  (`git checkout HEAD -- <ruta>`) los destruye, y pasó en s85 con un arreglo aún en el árbol. Usarlo en
  vez de encadenar los `git checkout` a mano.
- **Las evaluaciones CDP llevan `timeout: 8000` y el socket 30 s** (s85, `probe.py`): un bucle de
  repintado en la página no contesta nunca, y sin eso la sonda **se cuelga en vez de fallar**, se come
  la ejecución entera y no dice qué comprobación se rompió.
- **El puerto del `dev_server` es `:8765`; `:9333` es el puerto CDP** (s85). Confundirlos en una sonda
  nueva da un `ConnectionReset` que parece del producto.
- **`tr.cue` no vale como señal de arranque contra la instalación real** (s85): una obra vacía es un
  panel sano sin una sola fila, y la espera no termina nunca. Usar `.transport .go`.
- **Encadenar sondas en un solo comando provoca carrera de puerto** (s81): la siguiente arranca antes
  de que la anterior libere `:9333` / el `dev_server`, y falla con `URLError ... 10061` que no tiene
  nada que ver con el producto. Correrlas de una en una, o dejar margen entre ellas.
- **Afirmar "existe X" puede pasar por un defecto del navegador, no por el código** (s81): la sonda del
  anillo de foco comprobaba `outlineWidth != 0`, y Chrome pinta su propio `:focus-visible`
  (`1px rgb(16,16,16)`), así que pasaba con y sin la regla nueva. Afirmar el **valor exacto**
  (`2px rgb(122, 167, 255)`). Lo destapó la comprobación en negativo, no la revisión del código.
- **Un `<details>` cerrado no es `display:none` en Chrome actual** (s96): se implementa con
  `content-visibility`, así que sus filas **conservan caja de layout** y `offsetParent` sigue sin ser
  nulo — medido, y hacía que toda la lista se leyera como visible. Usar
  `checkVisibility({contentVisibilityAuto:true, visibilityProperty:true})`.
- **El portapapeles real no se puede afirmar en headless** (s96): la API asíncrona se rechaza sin
  permiso y `execCommand` tampoco copia, así que afirmar "pone Copied" mide el navegador. Afirmar el
  estado que pinta el panel, y para lo enfocable, `document.activeElement` (la lección de s81).
- **Para simular una pestaña con token caducado, plantar `SPECTRA_TOKEN` como no escribible** con
  `Page.addScriptToEvaluateOnNewDocument` (s96): el `<script>` de `index.html` corre después y una
  asignación normal lo pisaría; siendo no escribible, esa asignación es un no-op silencioso.
- **`dev_server` acepta `SPECTRA_DEV_BIND`** (s96) para escuchar en otra dirección de 127/8 y poder
  medir la rama "no local" del panel (`IS_LOCAL` mira `location.hostname`) sin exponer el fixture a la
  red. Rechaza además un token presente y **distinto**; sin token sigue pasando, para no romper las
  sondas anteriores.
- **La comprobación en negativo también se puede engañar** (s81): `git stash` a secas guarda la sonda
  junto al arreglo, así que corre sin la comprobación nueva y pasa. Retroceder solo el código:
  `git checkout <sha> -- host/data/ui` si ya está commiteado, o `git stash push <ruta-del-arreglo>` si
  no lo está.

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

Cada deploy deja un `.bak` del dll y de cada archivo UI tocado: se acumulan sin límite (en s77
eran 70 archivos / 132 MB con un `.pdb` obsoleto de 41 MB). Cuando estorben, **mover a
`.archive/deploy-backups/`, nunca borrar** (regla del proyecto: se archiva, no se elimina). Los
`.bak` de UI son redundantes con git; los dll históricos no (un build no es reproducible bit a
bit), así que son los que hay que conservar.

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
5. ~~Keypoints de automatización (envelopes) + varispeed ligado~~ — **CERRADO s70**. Volumen s66,
   auto fade-out s67, **pan/estéreo automatizado + abstracción de automation lanes s70** (smoke OK).
   El **varispeed-en-envelope se DESCARTÓ** (s70, decisión del usuario): inviable dentro de OBS
   (`speed_percent` horneado al crear el source; cambiarlo en vivo reinicia la media; sería DAW
   territory ya descartado). El `rate` fijo por cue ya cubre la necesidad.
6. ~~Ejes de extensibilidad (análisis de arquitectura)~~ — **ANÁLISIS HECHO s71** (ver History).
   Mapa de ejes de plugin en `docs/superpowers/specs/2026-07-27-spectra-plugin-extensibility-design.md`:
   modelo Obsidian de 2 niveles, catálogo de extension-points, veredicto por eje y conjunto v1
   fundacional. Construir el sistema de plugins v1 queda como trabajo futuro (ver TODO)
7. MIDI/OSC (Plan 4, §7 — control externo, gran alcance). **Slice 1 (salida OSC) HECHO s72**;
   **Slice 2 (ENTRADA MIDI+OSC) HECHO s73, smoke OSC en vivo OK; MIDI real sin probar (sin hardware)**;
   **Slice 3 (SALIDA MIDI + feedback a superficies) HECHO s74, smoke MIDI-out+feedback en vivo OK contra
   puerto real; MIDI-in end-to-end pendiente de loopMIDI** (ver History s74): cue-type `midi` (params-opaca,
   fire-and-forget), destinos MIDI con nombre, encoder puro, seam `MidiSender`; feedback como colección propia
   `FeedbackBinding{state,output}` + `FeedbackDriver` (suscrito al EventBus, postea al engine para evaluar/enviar);
   RtMidiOut + hotplug. **Slice 4 (SALIDA HTTP) HECHO s75, smoke en vivo OK contra receptor local** (ver History
   s75): cue-type `http` (params-opaca, fire-and-forget), destinos HTTP con nombre (base_url + headers por defecto),
   resolver puro `http_request`, seam `HttpSender`, `RealHttpSender` (QNAM en hilo GUI, marshal engine→GUI), error
   async → `Engine::report_error`→`cue_error`→toast `.notice`. **MIDI-in live smoke CERRADO s75** (loopMIDI instalado;
   notas MIDI reales por winmm → toggle pause/resume del transporte verificado, ver History s75). **PUNTO 7 COMPLETO.**

Fuera: multi-surface (idea parada), multi-device (descartado), familia action/integration §E/F
restante (Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo — el excluido), y Reset +
Load (descartados: stop+retrigger ya reinicia, y el standby visual se hace encadenando mostrar
vídeo + pausar). Arranque: cue-types Camera/Text/Mic vía brainstorming.

## TODO

### Abierto

- [x] **Punto 5 del plan (s62) CERRADO s70**: pan/estéreo automatizado + abstracción de automation
  lanes (smoke OK). Varispeed-en-envelope descartado (ver Plan de trabajo punto 5 e History s70)
- [x] **Documentación para usuarios + API de control del plugin — HECHO s76** (ver History): (1) manual
  de usuario en `documentation/manual/` (índice + 10 páginas); (2) referencia de la API de control del
  bridge en `documentation/control-api.md`. Carpeta nueva `documentation/` en la raíz, tracked (separada
  del `docs/` privado gitignored). En inglés. Todo verificado contra el código y auditado (2 pasadas por
  documento). `docs/backend.md` corregido (token en descriptors) + puntero a `control-api.md` (s76,
  gitignored, no entra en git). La doc del nivel 1 de plugins (bridge + host de extensión del panel) queda
  ligada al TODO "Sistema de plugins v1", a documentar cuando se construya
- [ ] Diferidos del editor de audio pendientes (grupo C, tras el A+B cerrado en s56/57/58/59):
  (4) thumbnails de vídeo; (6) precomputar peaks al importar. Resueltos: (1) zoom+scroll s58,
  (2) loop points+devamp s59, (3) keypoints de automatización volumen s66 + estéreo/pan s70 (el
  varispeed ligado se descartó s70), (5) onda estéreo/N-canales s57, (7) fade curves s56
- [x] **Slices de audio (feature QLab) — DESCARTADO s77** (decisión del usuario): la región de loop
  (s59) con cuenta finita + devamp ya cubre la necesidad; no se generaliza a N secciones con marcadores
  (tecla M). Referencia histórica en `docs/investigacion-hallazgos-2.md:30` y `diseno.md` §1b
- [ ] **Sistema de plugins — EN CURSO desde s83; FASES 1 Y 2 DE 6 HECHAS**. Petición s34. El análisis de
  s71 se **auditó y corrigió en s83** contra el código (7 correcciones en el spec de extensibilidad;
  la de fondo: el runtime nativo MIDI/OSC/HTTP que ese análisis daba como el bloque de trabajo del v1
  **ya estaba construido** en s72-s75, así que la única pieza nativa pendiente era la persistencia).
  Spec propio: `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md` (nivel JS +
  capacidades del host; el **nivel nativo con ABI estable** entra en el producto pero con spec aparte,
  aún sin escribir). Decisiones del usuario s83: los dos niveles; modelo Obsidian potenciado con
  **capacidades del host** (el panel es CEF sin Node, así que el "solo JS" de Obsidian sería aquí más
  pobre); **confianza total, sin sistema de permisos**; 10 capacidades. **El spec se auditó contra el
  código en s84: 7 correcciones marcadas `[s84]`, con tabla de revisión y tabla de estado de ejecución
  al principio** (ver History s84). **Deuda que esas correcciones dejan asignada**: el evento
  `plugins_changed` y su consumo van en la fase 3; el etiquetado de recursos y eventos de capacidad
  por (cliente, plugin) tiene que nacer con la fase 4, no añadirse después. Fases: **1 host (manifiesto,
  escaneo, `enabled_plugins`, rutas y comandos) HECHA s83** — plan
  `docs/superpowers/plans/2026-08-03-spectra-plugins-phase1.md`, 7 tasks, 7 commits
  (`07a6fe7`…`f7d074e`); **2 host de extensión del panel HECHA s84** — plan
  `docs/superpowers/plans/2026-08-04-spectra-plugins-phase2.md`, 11 tasks, 10 commits
  (`9910132`…`5282d1f`), smoke en vivo OK; **3 huecos de UI + pantalla de plugins + modo seguro HECHA
  s85** — plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase3.md`, 12 tasks, 13 commits
  (`3b08a34`…`d7e5e9f`), sonda 24/24 y smoke en vivo 15/15 con dos paneles (ver History s85; el evento
  `plugins_changed` y su consumo, que la revisión s84 dejó asignados a esta fase, entran aquí);
  **4 registro de capacidades + `plugin_call` + `obs`/`midi`/`http`/`store` HECHA s86** — plan
  `docs/superpowers/plans/2026-08-04-spectra-plugins-phase4.md`, 14 tasks, 15 commits
  (`cab5cf7`…`17b3c52`), sonda 16/16 (12 de 16 caen en negativo) y smoke en vivo 20/20 con dos
  paneles, MIDI real por loopMIDI y receptor HTTP local (ver History s86). **La deuda de s84 queda
  saldada**: los recursos se etiquetan por (cliente, plugin, ref) desde el primer commit de la fase.
  **Fase 5 AUDITADA s87, partida en dos y EJECUTADA s88**: **5** (`udp`, `tcp`, `fs`, `process`) HECHA —
  plan `docs/superpowers/plans/2026-08-06-spectra-plugins-phase5.md`, 16 tasks, 12 commits
  (`3e7b9b9`…`8b785a6`), sonda 19/19 (16 de 19 caen en negativo) y smoke en vivo 35/35 con endpoint
  real por capacidad y dos paneles (ver History s88). **Los cuatro `[PENDIENTE]` del spec quedan
  cerrados**: `ctx.local`, la política de tasa, qué hace `reload_plugin` con un hijo vivo, y los
  huérfanos si OBS cae. **Fase 5b (`serial`) HECHA s89** — spec propio
  `docs/superpowers/specs/2026-08-08-spectra-serial-capability-design.md` (23 huecos en dos pasadas),
  plan `docs/superpowers/plans/2026-08-08-spectra-plugins-phase5b.md` (9 defectos del plan corregidos
  antes de ejecutar), 7 tasks, 7 commits (`c51b63c`…`ffa7dc6`), sonda 8/8 con 7 de 8 cayendo en
  negativo. **Sin smoke en vivo: ver TODO propio.** Queda **6 ejes declarativos + plugin de referencia
  + documentación**.
  **Dos restricciones que la fase 4 deja escritas para las siguientes** (decididas en su plan, que es
  gitignored, por eso constan aquí): (a) en la **fase 5**, `plugin_capability_needs_loopback`
  (`bridge_routes.cpp:127`) pasa a ser **lo único** entre la LAN y escribir ficheros o lanzar procesos
  en la máquina que corre OBS — es allow-list y falla cerrado, verificado en vivo en s86 (`store` 200,
  `fs` 403); añadir un nombre a esa lista es una decisión de seguridad, no una línea de cableado.
  (b) **Un plugin no puede descubrir qué capacidades existen**: `CapabilityRegistry::names()` existe y
  no se expone, a propósito, porque el catálogo no está completo hasta la fase 5 y una lista que crece
  entre versiones invita a consultarla en vez de declarar lo que se necesita. Se decide en la **fase 6**,
  con el manifiesto delante.
  **FASE 6 HECHA s90 — EL SISTEMA DE PLUGINS QUEDA COMPLETO.** Ejes declarativos
  (`declareTrigger` + `declareFeedback`; `declareDestination` descartado, ver History), `capabilities`
  en el manifiesto, `ctx.store`, plugin de referencia `examples/shot-log/` y documentación reescrita.
  Plan `docs/superpowers/plans/2026-08-08-spectra-plugins-phase6.md`, 12 tasks, 11 commits
  (`b80de14`…`c2fab35`), sonda 18/18 con **18 de 18 cayendo en negativo** y smoke en vivo 28/28 con
  MIDI real por loopMIDI. **Las dos preguntas que la fase 4 dejó abiertas quedan resueltas**: el
  catálogo se declara en el manifiesto y no se puede consultar en runtime, y `declare` **no** entra en
  la allow-list de loopback, por consistencia con la edición de triggers del show. **Queda fuera el
  nivel nativo (ABI), que tiene spec propia sin escribir**
- [x] **Slice de UX — 7 planes, LOS 7 EJECUTADOS (s78-s81). CERRADO.** Spec único
  `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md` (12 secciones, 8 fases). Planes
  just-in-time, uno por fase: **1 teclado y modales HECHO s78** (`docs/superpowers/plans/2026-08-01-spectra-ux-keyboard-modals.md`),
  **2 diálogo de configuración HECHO s78** (`docs/superpowers/plans/2026-08-01-spectra-ux-settings-dialog.md`),
  **3 inspector agrupado + choke group HECHO s78** (`docs/superpowers/plans/2026-08-01-spectra-ux-inspector-groups.md`),
  **4 color de cue y estados HECHO s79** (`docs/superpowers/plans/2026-08-01-spectra-ux-cue-color.md`),
  **5 errores con severidad + pestaña Log HECHO s80**
  (`docs/superpowers/plans/2026-08-02-spectra-ux-errors-log.md`),
  **6 foco + teclado del `Dropdown` + migración de los 9 `<select>` HECHO s81**
  (`docs/superpowers/plans/2026-08-02-spectra-ux-focus-dropdown.md`; secciones 7, 8 y 9 del spec),
  **7 capa de consistencia HECHO s81**
  (`docs/superpowers/plans/2026-08-02-spectra-ux-consistency.md`; secciones 6, 10, 11 y 12).
  **Las 12 secciones del spec tienen fase ejecutada.** El spec se auditó en s81 y lleva su tabla de
  Estado de ejecución al principio
- [x] **Documentación desincronizada por el slice de UX — HECHA s80** (detectado al escribir el plan 5;
  el usuario pidió no aplazarla al cierre del slice). Revisadas las 11 páginas del manual contra la UI:
  6 archivos corregidos. `03-interface.md` (Network→Settings en el transporte, columna de estado y
  colores de fila, panel inferior sin las 6 pestañas globales, sección nueva del diálogo con el reparto
  Show/Application y el criterio alcance-no-tema); `04-working-with-cues.md` (inspector de 2 a 5
  secciones, color de paleta que pinta la fila y colorea grupos con un solo undo, choke group como
  desplegable); `05/06/09` (destinos y buses y triggers y feedback → `Settings → …`);
  `02-getting-started.md` (diálogo Network → Settings). Verificado que las menciones restantes a
  pestañas (Timeline, Waveform, Warp, Inspector, Log, Lists & Sets, Active Cues) siguen siendo ciertas.
  **Añadidos además los atajos de teclado del panel**, que no estaban documentados en ninguna parte
  (hueco preexistente, no del slice): los 6 de `app.js:828-870` — Espacio/Escape/flechas/Delete/Ctrl+Z/
  tecla de Action Button — con sus tres condiciones de inhibición (campo de texto, diálogo abierto,
  control activable enfocado) y la distinción frente a los hotkeys de OBS, que sí funcionan sin foco
- [x] **Bug preexistente: `RenumberModal` renumeraba desde 1 en silencio — ARREGLADO s78**. `start` y
  `step` eran variables de la función, reinicializadas en cada render, mientras los `<input>` conservaban
  lo tecleado por ser no controlados. Reproducido en vivo contra el código anterior (teclear 50 +
  repintado → `{"cmd":"renumber","start":1}`) y verificado con el arreglo (→ `start:50`). Ahora los
  valores se leen del DOM al pulsar OK, idioma de `EditCell`
- [x] **Revisión de UX: inspector sobrecargado + diálogo de configuración global — HECHO s78**
  (petición s78; lo cerraron los planes 2 y 3 del slice de UX y el TODO se quedó sin marcar hasta s82).
  Verificado en s82 contra el código: `layout.mjs:13` define las 5 secciones del inspector
  (identity/type/timing/behavior/buttons, con Behavior plegada por defecto) y `resolveBottomTab`
  (`layout.mjs:77`) solo devuelve inspector/timeline/waveform/warp — las 6 pestañas globales ya no
  están en el panel inferior. El criterio de corte aplicado fue el acordado: al diálogo la *definición*
  de los objetos globales (crear/editar buses y destinos osc/midi/http, triggers, feedback, red); en el
  inspector la *asignación* por cue (a qué buses manda con sus crosspoints, qué destino usa la cue de
  integración)
- [x] **UI: paleta de 6 colores de cue + personalizado — HECHO s79** (petición s78, plan 4 del slice):
  paleta de 6 + None + Custom en el inspector, colores de fila compuestos por luminancia, columna de
  estado y playhead de contorno. **El síntoma "se ven oscuros" queda cerrado**: la causa era el alfa `40`
  (25% sobre fondo oscuro) que la fila concatenaba en un `background` en línea; ese estilo en línea era
  además el que obligaba a descartar el color en la fila del playhead. Ver History s79
- [ ] **Integraciones MIDI/OSC** (= Plan 4, `diseno.md` §7). **Salida OSC HECHA s72**; **ENTRADA
  MIDI+OSC HECHA s73** (modelo unificado `TriggerBinding{source,action}`; smoke OSC OK, MIDI-in real sin probar);
  **SALIDA MIDI + feedback HECHOS s74** (cue-type `midi` + `MidiDestination` + encoder + seam `MidiSender`;
  feedback `FeedbackBinding` + `FeedbackDriver` sobre el EventBus; RtMidiOut + hotplug; **smoke MIDI-out+feedback
  en vivo OK contra "Microsoft GS Wavetable Synth"** — ver History s74). **SALIDA HTTP HECHA s75** (cue-type `http`
  + `HttpDestination{base_url,headers}` + resolver puro `http_request` + seam `HttpSender`/`RealHttpSender` con QNAM
  en hilo GUI + error async por `Engine::report_error`→`cue_error`; smoke en vivo OK contra receptor local — ver
  History s75). **MIDI-in live smoke CERRADO s75**: loopMIDI 1.0.16 instalado (el usuario aprobó el UAC), puerto
  virtual "loopMIDI Port" creado por el usuario (en Windows solo la GUI de loopMIDI crea puertos virtuales); notas
  MIDI reales enviadas por winmm (`midiOutShortMsg`) → `RtMidiIn`→`parse_midi`→dispatch→pause/resume del transporte
  verificado en vivo (ver History s75). **Integraciones (Plan 4/§7) = punto 7 del plan: COMPLETO.**
- [x] **Contraste de Active Cues bajo AA con la fila en pausa — ARREGLADO s81** (`93e7903`). Detectado
  al auditar los hallazgos del slice: el spec §11 solo inventarió 2 de los 6 sitios de atenuación por
  opacidad. `.ac-row.paused` atenuaba al 70% el contenido, dejando `.ac-num` (`#888`) en **2.90:1** y
  `.ac-remain` (`#aaa`) en **4.08:1** sobre `--panel`, con el mínimo AA en 4.5 — el número de cue y el
  tiempo restante, lo que se lee en directo. `.ac-num` ya estaba en **4.44:1** en reposo. La pausa pasa
  a **marcador** (barra interior de 2 px en `--paused`, variable nueva compartida con el punto de
  estado) en vez de atenuación; `.ac-num` a `var(--dim)` (4.85:1) y el fondo de hover de `#2a2a2a` a
  `var(--row)`, porque sobre el hex viejo `--dim` daba 4.42, otra vez marginal. Comprobación añadida a
  `probe_consistency.py` afirmando los valores exactos, **vista fallar** contra el CSS anterior
  (`0.7/rgb(136, 136, 136)`). Las otras tres reglas de opacidad medidas (`.wf-title`, `.warp-title`,
  `.wf-empty`) dan 7.67, 7.67 y 5.09: no hacía falta tocarlas
- [ ] **Colores en hex fijo fuera del sistema de variables** (visto en s81; `.ac-num` y el hover de
  `.ac-row` ya migrados al arreglar el contraste). **Alcance recontado en s82: el inventario de s81
  listaba 7 sitios y hay al menos 15 reglas en 8 zonas de `styles.css`** — `.bottom-tabs` (borde `#333`,
  botón `#222`/`#ccc`, activo `#333`/`#fff`), `.tl-ruler`/`.tl-tick` (`#333`/`#888`), borde de
  `.sidebar` (`#333`), `.log-row` (`#ccc`), `.list-row:hover` (`#2a2a2a`) y `.list-row.active`
  (`#3a5`/`#fff`), `.list-del` (`#999`), `.sidebar-new` (`#2a2a2a`/`#ccc`/`#444`), `.ac-header button`
  y `.log-header button` (`#2a2a2a`/`#ccc`), `.ac-state.running` y `.ac-track .progress` (`#3a5`),
  `.ac-remain` (`#aaa`), `.ac-track` (`#333`), el bloque `.wf-*` (`#3a4353`/`#262c36`/`#cdd3dd`) y
  `.warp-playpause` (`#232a35`/`#3a4353`/`#cdd6e4`). **El recuento sigue sin ser definitivo**: el grep
  de s82 buscaba solo los hexes ya listados, así que cerrar esto exige auditar `styles.css` entero, no
  ampliar el grep. No se miden contra `--panel`/`--row` ni siguen al tema. Cosmético mientras el tema
  sea único; bloquearía cualquier trabajo de tematización
- [x] **Selección múltiple en la lista de cues — COMPLETA s95**: las 4 fases y **los dos smokes en
  vivo**, con dos defectos del panel encontrados por el smoke y arreglados (`37c2646`, `2084833`).
  Petición
  dejada fuera del slice de UX en s78. Spec
  `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md` (v3, dos gap-hunts: 12 huecos
  el primero y 8 el segundo, 3 de ellos afirmaciones falsas de la propia v2; versiones previas en
  `.backups/`). Decisión del usuario: **sin recortes de alcance**, entran también copiar, cortar,
  pegar y duplicar, así que son **8 verbos** y **5 comandos plurales** en el core. Reparto: el
  conjunto seleccionado y el portapapeles viven en el **panel** (dos paneles simultáneos es caso
  soportado); el playhead sigue siendo del motor y es el ancla. Cuatro fases: **1 backend plural
  HECHA s92** — plan `docs/superpowers/plans/2026-08-10-spectra-multiselect-phase1.md`, 14 tasks,
  9 commits (`a607823`…`eab496b`); **2 selección en el panel HECHA s92-s93** — plan
  `docs/superpowers/plans/2026-08-10-spectra-multiselect-phase2.md`, 10 tasks, 10 commits
  (`4612017`…`a7030c6`), sonda 21/21 con 20 de 21 cayendo en negativo y smoke en vivo del usuario OK
  con dos paneles (ver History s93); **3 inspector multi-cue HECHA s94** — plan
  `docs/superpowers/plans/2026-08-12-spectra-multiselect-phase3.md` (gap-hunt de 8 huecos antes de
  ejecutar), 9 tasks, 9 commits (`979e713`…`d499f8c`), sonda 23/23 con 15 de 23 cayendo en negativo y
  **predicción del negativo acertada aserción por aserción**; **smoke en vivo PENDIENTE** (ver TODO);
  **4 portapapeles HECHA s94** — plan `docs/superpowers/plans/2026-08-12-spectra-multiselect-phase4.md`
  (gap-hunt en dos pasadas, 14 huecos, tres de ellos hechos falsos del propio plan), 7 tasks, 7 commits
  (`ab41fb9`…`6578949`), sonda 25/25 con 15 de 25 cayendo en negativo; **smoke en vivo PENDIENTE**.
  **LA MULTI-SELECCIÓN QUEDA COMPLETA** salvo los dos smokes
- [x] **Settings → Network lista todas las IPv4 de la máquina, sin decir cuál sirve — ARREGLADO s96**
  (`2602248`). El host pregunta al SO qué interfaz usaría una ruta de salida (`QUdpSocket` conectado a
  192.0.2.1:53, que no envía nada; la dirección local que elige es la respuesta) y entrega la lista con
  esa primera (`order_by_preferred`, puro, 2 tests); el panel enseña la primera y pliega el resto bajo
  "Other addresses". **No se descarta ninguna**: la lista es además la allow-list de `Host` y el acierto
  puede fallar. Sonda `probe_network_addresses.py` 5/5, caen 2 en negativo. **La IP elegida no está
  verificada en vivo**: eso es el smoke
- [x] **Un token caducado se presenta como "Reconnecting…", que oculta la causa — ARREGLADO s96**
  (`139a689`). Una petición los distingue: si el bridge contesta algo, está vivo, así que un 403 es el
  token (`connection.mjs`, puro, 4 tests). Se pregunta **en el arranque** —una pestaña caducada no
  llega nunca al stream, porque `refreshPlugins` revienta antes— y una vez por caída del stream. El
  panel dice que la pestaña es de una sesión anterior y ofrece Reload. `index.html` se sirve con
  `Cache-Control: no-store`, o el recargar devolvía el mismo token muerto. Sonda
  `probe_stale_token.py` 7/7 (la pestaña vieja se simula plantando `SPECTRA_TOKEN` no escribible antes
  de los scripts de la página, no con un stub), caen 3 en negativo
- [ ] **El `Dropdown` no tiene búsqueda por escritura** (teclear "n" para saltar a la primera opción que
  empiece por n), única capacidad del `<select>` nativo que la migración de s81 no replica. Afecta sobre
  todo a las listas largas: cues (`cueOptions`) y objetos de OBS. Límite conocido y aceptado al migrar;
  retomar si estorba en uso real
- [x] **Migrar los selects nativos a `dropdown.js` — HECHO s81** (TODO abierto desde s33). Fueron **9**,
  no los 5 que inventarió el spec: los 4 de `feedback.js` no estaban en la auditoría de s78. Cero
  `<select>` en toda la UI, verificado por grep y por la sonda
- [x] **Smoke en vivo de la fase 4 (portapapeles) — HECHO s95, OK**. Copiar, pegar y duplicar una cue
  (tras los arreglos `37c2646`/`2084833`), pegar un bloque, copiar un grupo con sus hijos, y cortar
  una cue sonando: verificados por el usuario. **Pegar en otra obra verificado por sonda**
  (`verify_cross_show_paste.py`): la cue de A que manda a `bus-fx-a` aterriza en B mandando a
  `bus-fx-b-different-id`, o sea el envío **se reengancha por nombre**, que es el paso intermedio de
  la decisión 20 y lo único que este caso prueba; entra además renumerada como 2 y no repitiendo el 1.
  El procedimiento es **el mismo OBS y el mismo panel** (copiar, Open de la obra B, pegar): dos OBS
  serían dos paneles con dos portapapeles, y **recargar la página entre copiar y pegar lo vacía**,
  porque es estado del panel. `navigator.clipboard` **no existe** en el panel de LAN y no hace falta.
  Fixtures en el scratchpad de s95
- [x] **Smoke en vivo de la fase 3 de multi-selección — HECHO s95, OK**. Editar un campo con N cues
  marcadas con el cambio visible en el otro panel; el undo **único** (lo que la sonda no puede medir,
  porque el `undo` de `dev_server` está enlatado); el inspector con un Action Button seleccionado, que
  es donde estaba el bug preexistente; el campo mixto que no escribe hasta tocarlo; y el parámetro de
  tipo en bloque sin pisar el archivo de cada cue. Los dos últimos exigen selección **homogénea**: con
  tipos mixtos no hay sección de tipo, por la decisión 7 del spec
- [ ] **Recorrido sensorial del tour de ejemplo — PENDIENTE desde s95**, lo único que le falta al
  entregable. Lo medible ya está automatizado y en verde (`tools/debug/walk_tour.py`, 6/6: duración
  real del fade, choke, los dos retriggers, la desarmada y el Action Button). Queda lo que exige
  ojos y oídos: los fades de la cue 2, el barrido de pan de la 3, la geometría deformada de la 4, y
  que los cuatro modos de grupo (6-9) se comporten distinto entre sí. **Si una cue no hace lo que
  promete su nombre, se arregla la cue y se regenera**: pasó una vez en s95, la 12 prometía apilar
  una segunda voz con un audio de 400 ms y se cambió a `loop.wav`. De las 26 cues, **hoy no se sabe**
  si alguna miente: eso es lo que mide este recorrido
- [x] **Auditoría de avisos: toasts, modales y fallos silenciosos — LOS CINCO PUNTOS ARREGLADOS s98**
  (commits `cdb84b4`, `7491aff`, `f143f9a`, `2715b9e`, `3911303`). Sonda `probe_notices.py` 11/11,
  con **7 de 11 cayendo en negativo** contra `fcaa086`; las 4 que sobreviven son las previstas (dos
  de higiene de la propia sonda y los dos casos en que no pasa nada y no hay que decir nada). **El
  smoke en vivo queda pendiente**, con TODO propio. Detalle en History s98. Petición s96; inventario
  hecho s97, con cifras que hay que corregir otra vez: **eran 22 `postCmd` mudos en los 6 editores,
  no 28** — el 28 era el grep en bruto, que cuenta las 6 líneas de `import`. Inventario original:
  **Medido en s97, y las cifras de s96 eran falsas**: son **10** llamadas a `setNotice`
  (no 17), **3** `setConfirm` (no 5; el 5 contaba la definición y el cierre) y **3** `Modal`
  (correcto). Y **135 `postCmd`: ~30 capturan la respuesta, ~104 la tiran**; ese ~104 es un
  suelo, porque `pick_file` (`inspector.js:362`) captura y calla igual. La familia ya tiene
  cuatro casos arreglados (s95 `insertClone`; s96 `copyUrl`, token caducado y los tres botones
  de fichero). Por orden de gravedad:
  (1) **8 fallos de cue `obs` mueren en el log de OBS** (`real_obs_backend.cpp:729-805`: scene,
      source y filter missing, studio mode, hotkey). La cue no hace nada y el panel calla. El
      canal existe: `report_error`→`cue_error`→toast+Log, el de s75 y s91.
  (2) **Browse del inspector es un botón muerto y mudo en LAN**: `pick_file` es loopback-only
      (`bridge_routes.cpp:121`) y `inspector.js:362` solo actúa si `r.ok`. Mismo defecto que
      s96 arregló para Open/Save/Save As; se quedó fuera. `import_media` sí avisa (`:377`).
  (3) **28 `postCmd` mudos en los 6 editores de Settings**: `buses.js`, `feedback.js`,
      `http_destinations.js`, `midi_destinations.js`, `osc_destinations.js`, `triggers.js`.
  (4) **La entrada OSC se desactiva en silencio** si el puerto está ocupado
      (`real_trigger_input.cpp:24`).
  (5) **La trampa de los 3 s sigue viva en el arreglo de s96**: `app.js:137` avisa de que no
      pudo copiar con severidad por defecto, así que se borra sola.
  Sin salida posible, para constancia: bridge que no arranca, `settings.json` inválido y event
  log que no abre — no hay panel a quien decírselo.
  Clasificación por alcance, que es el criterio acordado: motor/obra → evento para todos los
  paneles; panel → local; pregunta → quien preguntó.
  **Decisión del usuario (s97): los cinco puntos se arreglan en la sesión siguiente.** Hecho en s98.
- [ ] **Smoke en vivo de los arreglos de avisos (s98) — PENDIENTE**. Lo que ninguna sonda offline
  puede afirmar: (1) una cue `obs` que apunta a una escena, un source, un filtro o un hotkey que ya
  no existe, y una `transition` con Studio Mode apagado — que salga el toast y la línea del Log con
  el nombre exacto, y que el mismo fallo desde un plugin (capacidad `obs`) salga **sin** marcar
  ninguna fila; (2) la entrada OSC caída de verdad: ocupar el 9000 con otro programa antes de
  arrancar OBS y ver el aviso en Settings → Control con el puerto; (3) el Browse deshabilitado en el
  panel de LAN y vivo en el dock; (4) un rechazo real de un editor de Settings (el de la sonda es
  `fetch` saboteado, no el bridge)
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
- [x] **13 "booth" en `documentation/` — HECHO s99**: `plugin-api.md` (7), `control-api.md` (3),
  `manual/03-interface.md` y `manual/11-plugins.md`, y `examples/shot-log/README.md`. Sustituido por
  lo que el código distingue: `loopback` en la documentación técnica, "the machine running OBS" en
  el manual, que no usa vocabulario de red en ninguna otra página. Cero restantes en texto fuente
- [ ] **Smoke en vivo de los arreglos de s96 — PENDIENTE**. Lo que ninguna sonda offline puede afirmar:
  (1) en el panel de LAN, que **Copy copia de verdad** (el fallback de `execCommand`) y que dice que no
  cuando no puede; (2) que la IP que Network enseña la primera es la de la LAN (`192.168.1.34`) y no la
  de Tailscale — mirar además la línea `spectra: panel on …` del log de OBS, que ahora sale ordenada;
  (3) que Open/Save/Save As salen deshabilitados en LAN y **siguen vivos en el dock**; (4) el token
  caducado end-to-end: abrir el panel en otro dispositivo, por navegador, reiniciar OBS, y ver "This tab is from an earlier
  session" + Reload que revive la pestaña (es donde entra el `no-store`); (5) un Action Button con
  media propio: guardar, mover la carpeta de la obra, abrir y comprobar que ese botón sigue sonando
- [ ] **Smoke en vivo de `serial` (fase 5b) — PENDIENTE desde s89**, la única cobertura prevista de
  `real_serial_port.cpp`, que hoy está **construido y sin ejecutar ni una vez** (~300 líneas de Win32:
  `CreateFile` overlapped, DCB, `COMMTIMEOUTS`, hilo lector, enumeración por registro + SetupAPI).
  El usuario estaba en remoto en s89 y no podía instalar drivers ni enchufar hardware. Plan:
  **com0com** (par de puertos virtuales enlazados, el papel que hizo loopMIDI en s75) para datos reales
  en las dos direcciones, y el **COM3 real de la máquina** (`Intel(R) Active Management Technology -
  SOL (COM3)`, presente y OK) para `list` y para provocar `busy` al segundo `open`. Comprobar también:
  el `timeout` de escritura con control de flujo, el cierre al desactivar el plugin, y el 403 de LAN
  (`serial` es solo-loopback por la allow-list de `bridge_routes.cpp:127`)
- [ ] **Mantenimiento de `state.md`: 843 líneas, objetivo 300** (s97; eran 1212 al empezar la sesión y
  1324 antes de s91). s78-s86 movidas en s91 y **s87-s93 en s97**, las dos tandas a
  `.archive/state-history-2026-08.md` **por concatenación, sin reescribir una línea**, con cuatro
  comprobaciones: la partición reconstruye el original, el bloque entra intacto, el cuerpo previo del
  archivo no cambia, y la parte conservada es idéntica al original. **El objetivo de 300 no se alcanza
  archivando History**: medido hoy, History son 241 líneas y el resto es TODO (353), Build (177) y 72
  entre la cabecera, Goal, Origin, System y el plan de s62. Archivando también las sesiones vivas
  (s94-s96) quedarían ~600. Bajar a 300 exige decidir sobre TODO y Build, que no es archivar sino
  reescribir
- [x] **El feedback declarado no se ha visto salir por un puerto real (s90) — CERRADO s91**: oído
  físicamente dando la vuelta por loopMIDI (`[144, 40, 127]`, lo declarado). Sonda permanente
  `tools/debug/diag_declared_feedback.py`
- [x] **`send_raw` con un puerto inexistente falla en silencio (s90) — ARREGLADO s91**: `midi.send`
  contesta `not_found` antes de encolar, y el feedback (declarado **y** del show) reporta por
  `report_error`, una vez por dispositivo y por racha. Ver History s91
- [x] **`midi.listen` no entregó nada en el smoke de s90 — NO ERA REGRESIÓN, CERRADO s91**: entrega
  hoy con el mismo dll y el mismo fixture, medido en dos aislamientos (sin panel y con panel). El
  smoke commiteado nunca llamó a `__s6Listen`: aquel intento fue manual y midió un instrumento
  (`window.__s6Heard` + un listener del cliente del panel) que no sobrevive a los `Page.navigate` de
  sus comprobaciones 5 y 6. Ver History s91
- [ ] **`open_show` se queda colgado tras un modal de Qt que quien usa el panel puede no ver** (s95).
  `begin_open_show` (`bridge_server.cpp:434`) abre un `QMessageBox` en el hilo Qt cuando hay un
  autosave más reciente, y el comando no contesta hasta que alguien pulsa. **Medido: 36,9 s colgado,
  exactamente lo que el diálogo estuvo en pantalla, y `200 ok` al pulsar No.** El resto del bridge
  **sí** sigue atendiendo mientras tanto —`QMessageBox::exec` corre un bucle de eventos anidado, y
  tres snapshots seguidos con el diálogo abierto contestaron en 0,01 s—; una versión anterior de esta
  entrada afirmaba lo contrario y era falsa. **Corregido en s96 el resto de la entrada, que también era
  falso**: `open_show` está en `command_needs_loopback` (`bridge_routes.cpp:120`) y el bridge contesta
  403 "local only" a un peer no-loopback (`bridge_server.cpp:247`), así que **un cliente no-loopback
  no puede disparar ese modal**, y el `QMessageBox` lleva la ventana principal de OBS como padre, o sea que no
  puede quedar detrás de ella. Lo que queda afectado son los clientes de loopback que no son la persona
  sentada delante: sondas, scripts en la máquina, un segundo panel local. **Decisión: no desactivar el
  autosave** (es lo que salva una función caída); si se retoma, que `open_show` conteste al momento que
  hay un autosave más reciente y que el panel pregunte y reemita con `from_autosave`. Mientras tanto las
  sondas apartan el `.autosave` antes de abrir. **Prioridad baja**: el Open desde la máquina que corre OBS ya bloquea
  igual con su `QFileDialog`, por diseño
- [x] **`copyUrl` dice "Copied" en el panel de LAN sin copiar nada — ARREGLADO s96** (`a7ba316`).
  `clipboard.mjs` (puro, 5 tests) intenta la API asíncrona, cae al `textarea` + `execCommand` —la única
  vía que funciona sobre HTTP plano— y **devuelve si copió algo**; el panel lo dice cuando no. Sonda
  `probe_copy_url.py` 5/5 (quita las dos vías a mano: eso es del navegador, no del panel), caen 3 en
  negativo. **La rama de LAN no se puede medir offline**: `127.0.0.1` es contexto seguro y allí la API
  existe siempre
- [ ] **Multi-edit por intersección en selecciones de tipos mixtos** (s95, petición del usuario). Hoy
  la decisión 7 del spec deja la sección de tipo **solo con tipos homogéneos**, y el host rechaza un
  `params_patch` sobre tipos heterogéneos. Pero audio y vídeo comparten `volume`, `rate`, `loop`,
  `sends` y `media_in_ms`, y "bajar el volumen a estas cinco cues" es operación normal.
  Propuesta: ofrecer la intersección por clave **y** por tipo de campo, y levantar el rechazo del host
  solo para claves presentes en el descriptor de todos los tipos seleccionados. Toca C++ y UI
- [x] **El media de una cue *owned* de Action Button no se relativiza ni se resuelve — ARREGLADO s96**
  (`54eb4a2`). Eran **cuatro** bucles, no los tres que decía esta entrada: `relink_missing_media` tenía
  el mismo agujero. Las tres funciones pasan a operar sobre una `Cue&` y un recorrido único
  (`for_each_cue_deep`) que incluye las cues *owned* y sus hijos. Tres tests de core **vistos fallar**
  antes (ruta absoluta guardada, relink que no llegaba, autosave igual). Los shows de ejemplo
  regenerados salen byte a byte idénticos, así que el cambio no altera lo commiteado
- [ ] **Familia action/integration restante de QLab** (`investigacion-hallazgos-3.md` §E/F, solapa
  §7/Plan 4): Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo. Paraguas, sin priorizar
- [ ] **Multi-surface — IDEA PARADA** (`investigacion-hallazgos-3.md` §D): mismo vídeo en N geometrías
  independientes. Viable pero rompe "1 cue = 1 geometría" y es de nicho. Retomar solo ante necesidad
  real (decisión s62). **Multi-device DESCARTADO** (OBS ya es la capa de salida)

### Cerrado (detalle en History / `.archive/state-history-2026-07.md` / `.archive/state-history-2026-08.md`)

- [x] Hitos base: investigación, PoC (`docs/poc-resultados.md`), diseño (`docs/diseno.md`), planes
  1/2/2b/3a/3b, media import, timeline, mini-transporte — detalle en el archivo del mes
- [x] 3c troceado: media in-point (s25), Action Buttons (s31/33/34), bug crear-botón (s33 `ad16d74`)
- [x] Gap-check diseño vs código (nº1-7): fades UI (s35), preview (s35), multi-listas (s49), relink
  automático (s36 `81b3c1c`), event logger (s39), crosspoints (s41), teclado asignable (s36 `417414c`)
- [x] Mini-slice UI fixes (s26 `116cc8f`); slice ergonomía de layout (s28)
- [x] Fades UI: cue `control` + fade in/out por cue (s35 `626cac7`/`7735bd6`/`aea5427`/`b058300`)
- [x] Playlist repeat/shuffle (s34 `b5ecf14`); renumerado jerárquico por grupos (s34 `b9184d4`)
- [x] Timeline seek / scrubbing + Load to Time (s43, `4187524`…`db801c5`)
- [x] Loop desde in-point + play_count finito (s45, `2c2e537`…) — dirigido por el host vía `media_ended`
- [x] Editor de clip de audio: onda + in/out + fades, hand-rolled (s54, `ac94a61`…`1052a86`)
- [x] Balance L/R de buses (s34 `3e084b2`)
- [x] Documentar el backend (s37, `docs/backend.md`); revisar next actions / Continue (s37 `c26dc6a`)
- [x] Cues a más de un bus (multi-bus sends) + crosspoints (s41, `6137a63`…`6df6476`)
- [x] Sidebar tipo QLab (slices 1/2/2b/3, s47/49/51/52): inspector→panel inferior, listas múltiples,
  Button Sets, Active Cues
- [x] Iconos por tipo de cue (s55 `bea6dce`…`68f843c`) + paleta de iconos para añadir cues (s55 `9bdd04f`…`fec8d9e`)
- [x] Choke groups (s62); OBS cue (Camera/Text descartados, Mic aparcado, s62)
- [x] Corner-pin / keystone (punto 4 del plan, s65) — warp proyectivo 4 esquinas vía shader propio
- [x] Envelope de volumen (punto 5, parte volumen, s66) + auto fade-out antes del final natural (s67)
- [x] Automation lanes + envelope de pan (punto 5 CERRADO, s70; varispeed-en-envelope descartado)
- [x] Ejes de extensibilidad — análisis y mapa (punto 6 del plan, s71): 2 niveles Obsidian, catálogo + veredicto por eje + conjunto v1
- [x] Cue OSC de salida (punto 7, slice 1, s72): cue-type `osc` que emite por UDP a destinos con nombre; encoder OSC propio i/f/s/T/F; smoke real OK con receptor local
- [x] Salida MIDI + feedback a superficies (punto 7, slice 3, s74): cue-type `midi`, destinos MIDI con nombre, encoder puro, seam `MidiSender`/`RealMidiSender` (RtMidiOut + hotplug); feedback `FeedbackBinding` + `FeedbackDriver` (EventBus → post → send); ruta `/api/midi_ports`; smoke MIDI-out+feedback en vivo OK contra puerto real. MIDI-in end-to-end pendiente (loopMIDI)
- [x] Capa de consistencia (plan 7 del slice de UX, s81, CIERRA EL SLICE): `ui_icons.mjs` con
  `icon(key,size)` (5 casos); 17 sitios de glifo migrados a SVG con una sola grafía, más caret, columna
  de estado y warp; acciones de fila siempre visibles derivando de `--cue-fg-dim`; contraste medido
  (3.41:1 y 2.33:1 → `--dim`); celdas editables con cursor y subrayado; smoke en vivo 8/8
- [x] Foco + teclado del Dropdown + migración de los `<select>` (plan 6 del slice de UX, s81): regla
  global `:focus-visible` con variable `--focus`; `dropdown_keys.mjs` puro (9 casos) y patrón combobox
  con `aria-activedescendant`, `role=listbox/option` y `stopPropagation` de toda tecla consumida;
  `focusables` de `modal.js` filtra por `tabIndex >= 0`; 9 `<select>` migrados (5 inspector + 4
  feedback); familias `rt_`/`gm_` en `strings.json`; smoke en vivo 10/10
- [x] Errores con severidad + pestaña Log (plan 5 del slice de UX, s80): `log_buffer.mjs` puro (filtro
  de `cue_progress`/`bus_level`, severidad, recorte a 200, hora de pared); `notice` pasa a
  `{message, severity}` con los errores esperando descarte; pestaña Log en el sidebar alimentada desde
  `onEvent`; `_emit_event` dev-only en `dev_server`; smoke en vivo 16/16
- [x] Color de cue y estados (plan 4 del slice de UX, s79): `ColorCuesCommand` en core + `color_cue` en
  el bridge; `cue_color.mjs`/`cue_status.mjs`; fila pintada por `--cue-bg`/`--cue-fg`/`--cue-fg-dim`,
  columna de estado, playhead de contorno, Action Buttons con el mismo contraste; smoke en vivo 9/9
- [x] Salida HTTP (punto 7, slice 4, s75): cue-type `http` (params-opaca, fire-and-forget), `HttpDestination{base_url,headers}` con nombre, resolver puro `http_request` (URL join + merge de headers), seam `HttpSender`/`RealHttpSender` (QNAM en hilo GUI, `send()` marshala engine→GUI, `sendCustomRequest` para todos los verbos), error async → `Engine::report_error`→`cue_error`→toast; smoke en vivo OK contra receptor local (POST con headers fusionados + body; 500 y connection-refused → cue_error). Punto 7 completo salvo MIDI-in en vivo

## History

Sesiones 1-77 (2026-07-01 a 2026-07-31) archivadas en `.archive/state-history-2026-07.md`.
Sesiones 78-93 (2026-08-01 a 2026-08-11) archivadas en `.archive/state-history-2026-08.md`.

### 2026-08-14 — Sesión 99: los 13 "booth" retirados de la documentación

- **Ninguna sonda ni código vivo afirmaba esas cadenas**, comprobado antes de tocar nada: los únicos
  "booth" fuera de `documentation/` estaban en `.archive/deploy-backups/`, que son snapshots de lo
  desplegado y no se reescriben. El acoplamiento que s98 encontró (`smoke_plugins_phase3.py`
  afirmando el texto por `includes('booth')`) ya no existe aquí.
- **El manual no usa "loopback"**: sus dos páginas no emplean vocabulario de red en ninguna otra
  parte, así que allí la sustitución es "the machine running OBS" y no el término del código.
- **En `plugin-api.md:325` la sustitución absorbe un paréntesis**: decía "**booth-only** (loopback)",
  o sea que ya traía el término bueno al lado; queda "**loopback-only**".
- Sin código. Cinco archivos de documentación tracked.

### 2026-08-14 — Sesión 99 (cont. 2): `docs/` deja de estar ignorado y entra en el repo

Decisión del usuario: publicar el material de diseño y proceso por transparencia. La premisa de la
pregunta —"en los specs se nombran rutas de carpetas y por eso lo ignoramos"— **resultó falsa en los
dos sentidos**, y eso es lo que decidió el caso.

- **Las rutas eran un archivo de 118**: `2026-08-12-spectra-example-shows.md`, 6 líneas idénticas
  `cd "C:/Users/mykl/..."`, sustituidas por `cd "$(git rev-parse --show-toplevel)"`, que además deja
  el comando ejecutable en cualquier clon. Cero correos, cero secretos en todo `docs/`. Las IPs
  privadas que aparecen son datos de test inventados del plan de acceso de red
  (`make_lan_urls({"192.168.1.50", "10.0.0.9"})`), no la máquina.
- **El ignore no estaba protegiendo nada**: `docs/` estuvo tracked hasta `9610655` (2026-07-26,
  "keep docs/ out of the public repo") y **79 de los 118 archivos siguen en el histórico**. Quitarlos
  de verdad exigiría reescribir el histórico. El estado anterior era el peor de los dos mundos: sin
  privacidad real y sin el valor de publicarlos.
- **Comprobado además el histórico entero**: ninguna revisión de `docs/` tuvo nunca rutas personales
  ni correos (`git rev-list --all` + `git grep` por revisión).
- **El argumento a favor salió del trabajo del propio día**: las referencias de comentario que la
  batida **conservó** por resolver —`spec §1`…`§5`, `task 18`, las 25 con fecha— apuntan todas a
  `docs/`. Con la carpeta ignorada eran, para cualquiera que no fuese el autor, tan inútiles como las
  que se cortaron por rotas.
- Entran **118 archivos, 3,8 MB, todo markdown** (42 specs, 57 planes, 19 documentos de raíz).
  `poc/` sigue fuera (`.deps/` con los prebuilts de obs-deps y qt6) y `.archive/` también, por peso.
- **Límite declarado**: se verificó por patrones (correos, rutas, secretos, IPs), **no leyendo los
  118 archivos**. La ausencia de esos patrones no es certificado de que no haya nada más.
- Copia previa al cambio de rutas en `.backups/` (ignorado, no se publica).

### 2026-08-14 — Sesión 99 (cont.): batida de comentarios, bloque `core` (23 archivos, 10 cortes)

- **La calidad de los comentarios de `core` es alta y no hubo relleno que cortar.** Lo esperado era
  paráfrasis y slop; lo que apareció fueron **referencias que ya no resuelven**. Los comentarios que
  explican por qué (el ejemplo `[a,c,b,d,e]` del revert invertido, la razón de que `RemoveCueCommand`
  no tenga constructor por id, la capacidad `9 * 10^(w-1)` de los sufijos) se quedan enteros.
- **Verificar antes de cortar cambió el veredicto en la mitad de los casos.** `task 18` resuelve
  (`2026-07-04-spectra-core.md:5610`), `Task 4`/`Task 5` resuelven en el plan de timeline-seek, los
  `spec §1`…`§5` resuelven a `docs/diseno.md` —comprobado hasta el "property descriptor" de §2— y
  cinco de los seis `spec 2026-MM-DD` apuntan a specs que existen. Cortarlos por sospecha habría
  borrado información buena.
- **`spec 3b §A/§B` (4 sitios) y `spec 3c-3 §5` (3) no resuelven a nada**: no existe documento con
  esos nombres ni secciones `§A`/`§B`. Sus apariciones dentro de los planes son **el propio código
  citado en ellos**, no secciones. Se quita el localizador y se conserva el hecho.
- **`spec 2026-07-25` no existe**: el spec de esa fecha es volume-envelope y no menciona el preview
  transport. La fecha es la del commit que lo introdujo, `17d8540`. Es una fecha de trabajo
  disfrazada de referencia.
- **Un "cart" sobrevivió a la batida de s98** (`engine.h:25`, "the cart's mode"): §4 del diseño llama
  a eso **Action Buttons** y "cart" no aparece en ningún punto del documento. El segundo sitio era el
  nombre de un `TEST_CASE` (`test_transport.cpp:222`), o sea texto que sale por consola.
- **El alcance del TODO omitía `core/tests`**, y ahí estaba ese `TEST_CASE`. Corregido en el TODO.
- **Suite de core tras los cortes: 962 assertions en 259 test cases**, idéntica a la baseline.
- **La misma familia rota vivía en `host`: 14 sitios más** (`spec 3b §A/§B/§C/§D`, `spec 3c-3`,
  `spec 3c-3b`), repartidos entre 6 headers, `bridge_commands.cpp` y 4 archivos del panel. Cortados
  también. **Cero restos de `spec 3b`/`spec 3c` en todo el árbol.**
- **Lo que en `host` está sano, comprobado y no tocado**: las **17** referencias `spec 2026-MM-DD`
  resuelven **todas** a specs existentes (8 fechas distintas, verificadas contra
  `docs/superpowers/specs/`), y "cart" está a cero en el árbol entero tras el corte de `core`.
- **`obs_backend.h:133` conserva su "PoC-validated"**: eso sí tiene origen
  (`docs/poc-resultados.md`); lo que se fue es el localizador que lo acompañaba.
- **Suites tras los 14 cortes de `host`**: host **2507/518**, UI **295 en 36 archivos**, core
  **962/259**. Las tres idénticas a sus baselines.
- **Recompilado y desplegado el dll + los 3 archivos de panel tocados** (`inspector.js`,
  `timeline.js`, `timeline_geom.mjs`), para que el binario instalado no quede con fecha anterior al
  último cambio de C++ — la señal que se usa para detectar un dll obsoleto habría dado un falso
  positivo en el próximo smoke. **El cambio es solo de comentarios: el comportamiento no varía.**
  Verificado por sha256 (dll) y `diff` (UI) contra el fuente. Lo sustituido, en
  `.archive/deploy-backups/2026-08-14-comment-sweep/`.

### 2026-08-13 — Sesión 98: los cinco defectos de avisos arreglados, sonda 11/11 con 7 en negativo

Commits `cdb84b4` (panel), `7491aff` (obs), `f143f9a` (OSC), `2715b9e` (sonda), `3911303` (docs).

- **El hueco de fondo eran nueve puntos de fallo, no ocho** (`real_obs_backend.cpp`): al reescribirlos
  apareció uno que el inventario de s97 no contó, porque no llevaba `blog` — `trigger_transition`
  ignoraba una escena de preview inexistente y transicionaba igual. Sigue transicionando, y ahora lo
  dice.
- **El fallo ocurre en el hilo de UI de OBS, cuando la instancia de la cue ya no existe**, y está
  escrito así en `obs_cue.cpp` desde que se construyó. Por eso los seis setters que pueden fallar
  llevan ahora el `cue_id`, y el backend reporta por un reporter cableado en `plugin_main` **igual que
  `RealHttpSender`** (s75). La capacidad `obs` pasa cue id vacío: un plugin no es una cue y su fallo no
  puede marcar la fila de otro, que es lo que `report_error("")` ya significaba en `feedback.cpp`.
- **El texto de los mensajes vive en `obs_errors.h`, header-only**, para poder afirmarlo sin libobs.
  Las comillas del mensaje son deliberadas: una escena llamada `"Cam 2 "` no se distingue de `"Cam 2"`
  sin ellas, y ese espacio final es exactamente la errata que lleva ahí.
- **La entrada OSC caída no se podía notificar por evento**: pasa en el arranque, sin ningún panel
  conectado, y se queda caída toda la sesión. Se pregunta: ruta nueva `GET /api/host_status`,
  con token y **no** solo-loopback (un panel de LAN también necesita saberlo, y un número de puerto
  no es un secreto). El panel la pide en cada (re)conexión, no una vez al arrancar: una reconexión
  puede ser otro OBS.
- **Los `postCmd` mudos de los 6 editores eran 22, no 28**: el 28 de s97 era el grep en bruto, que
  contaba las 6 líneas de `import`. Vuelve a pasar lo mismo que ya está escrito en Patterns —
  contar sitios, no apariciones.
- **La regla de loopback tenía dos copias a punto de separarse.** El Browse se quedó fuera del arreglo
  de s96 precisamente porque `IS_LOCAL` estaba declarado suelto en `app.js`; ahora es `is_local.mjs`,
  con la regla del host anotada al lado.
- **Una comprobación de la sonda pasó midiendo una página vacía**: la sección de triggers del diálogo
  se llama **Control** (`settings_nav.mjs`, id `control`), y buscarla por "triggers" no selecciona
  nada — el `.tg-warning` ausente se leía como "no hay aviso, correcto". Lo destapó el caso contrario,
  no la revisión. Lleva guarda.
- **Y un `dev_server` mío, dejado corriendo de una comprobación a mano, ganó el puerto :8765 a los de
  la sonda**, que entonces avisó de un puerto OSC que nadie había ocupado. Es la carrera de puerto de
  s81 con otro disfraz: el proceso huérfano, no el encadenado.
- **La sonda arranca Chrome dos veces** (el estado del host se lee al conectar, así que la respuesta
  tiene que estar puesta antes de abrir la página): perfil propio, esperar a que el proceso muera de
  verdad y a que el puerto CDP quede libre. Sin eso, el segundo arranque sale como "no CDP port" y no
  tiene nada que ver con el producto.
- **Baselines**: host **2507 assertions en 518 test cases** (era 2460/515); UI **295 tests en 36
  archivos** (era 286/34); core **962/259** sin tocar.
- **Desplegado dll + UI**; lo sustituido en `.archive/deploy-backups/2026-08-13-notice-defects/`.
  **Smoke en vivo PENDIENTE** (ver TODO).
- **Vocabulario inventado retirado del código** (petición del usuario al cerrar): la decisión de s97
  sobre "cabina"/"operador" solo se había aplicado a `state.md`. Contados de la sustitución y no del
  grep: **70 sitios en 41 archivos** entre `host`, `core`, `tools/debug` y `examples`; queda **cero**
  ("operator" solo sobrevive como palabra clave de C++). El primer grep enseñaba ~45: las sondas
  aportaban más de lo que se veía en la primera pasada. Sustituido por lo que el código distingue: loopback, la máquina que corre
  OBS, el panel, lo que está en pantalla.
- **Uno de los 45 no era un comentario sino texto que ve quien usa el panel**: `plugins_local_only`
  decía "from the booth". Cambiarlo obligó a tocar `smoke_plugins_phase3.py:203`, que afirmaba el
  texto por `includes('booth')` — una cadena de UI afirmada en una sonda es un acoplamiento que no
  estaba anotado en ninguna parte.

### 2026-08-13 — Sesión 97: revisión de slop, mantenimiento por archivado, e inventario de avisos

Commit `94fbd76`. Sin código: solo documentación y medición.

- **Petición del usuario**: revisar que las sesiones anteriores no hayan añadido afirmaciones sin
  origen, a partir de un ejemplo suyo — "no sé qué tiene que ver la tablet".
- **El slop estaba concentrado en una sola familia**, la tablet, cuatro sitios. El peor,
  `state.md:691` (s95): "muy probablemente afectaba igual a Safari en iPad, **que es el caso de uso
  real del panel de LAN**" — una especulación y una intención del usuario inventada, colocadas junto
  a datos reales de la misma medición (`readyState=0`, 57 ms, los cinco endpoints), que es lo que las
  hacía pasar. Corregido con marca visible, no borrado en silencio. Los otros tres estrechaban a un
  aparato concreto un hecho medido sobre **cualquier cliente no-loopback**.
- **Un grep de marcadores de especulación sobre las 1210 líneas devolvió un solo caso.** El slop de
  este documento no es fraseo blando sino **concretar detalles que nadie aportó**: no deja huella
  léxica y no se caza con grep, hay que leer.
- **Dos concreciones sospechosas resultaron ciertas, medidas contra la máquina**: Tailscale existe
  como interfaz y el `Intel(R) AMT - SOL (COM3)` está presente. La máquina tiene **cuatro** IPv4
  no-loopback, que es exactamente lo que dice `2602248`. Lo que fallaba era la trazabilidad, no el
  hecho: s96 no anotó de dónde salía Tailscale.
- **"Cabina" y "operador" retirados por decisión del usuario**: no se sabe qué tipo de usuarios
  serán. Sustituidos por lo que el código distingue — loopback, la máquina que corre OBS, quien usa
  el panel. Quedan **13 "booth" en `documentation/`** (`plugin-api.md`, `control-api.md`,
  `03-interface.md`, `11-plugins.md:91`, `shot-log/README.md:53`): TODO propio.
- **El panel es navegador en cualquier dispositivo, y no hay app nativa**: el manual decía "a phone
  or tablet as a remote". Corregido en las tres páginas y en el README de `shot-log`.
- **Una máxima inventada retirada** (`:470`): "un tour que miente es peor que no tenerlo" era mía. En
  su lugar el hecho: la cue 12 sí mintió y se arregló en s95; de las otras 25 no se sabe.
- **Mantenimiento por concatenación**: s87-s93 a `.archive/state-history-2026-08.md`. **1212 → 843
  líneas**; el archivo pasa de 617 a 987. Cuatro comprobaciones en verde: la partición reconstruye el
  original byte a byte, el bloque entra intacto, el cuerpo previo no cambia, la parte conservada es
  idéntica. **La primera ejecución abortó sola** —la partición no reconstruía, faltaba el separador
  entre trozos— antes de escribir nada. Ni una línea reescrita.
- **El objetivo de 300 líneas no se alcanza archivando**, y ahora está medido: History 241, TODO 353,
  Build 177. Archivando también s94-s96 quedarían ~600.
- **Inventario de avisos hecho, y las cifras que s96 dejó escritas eran falsas**: 10 `setNotice` y no
  17, 3 `setConfirm` y no 5. Ver el TODO para el detalle y el orden de ataque. **Hallazgo nuevo**: el
  Browse del inspector es un botón muerto y mudo en el panel de LAN, el mismo defecto que s96 arregló
  para Open/Save/Save As. **El hueco de fondo son los 8 fallos de cue `obs`** que mueren en el log de
  OBS teniendo el canal `cue_error` disponible.

### 2026-08-13 — Sesión 96: cinco defectos del backlog arreglados, y dos entradas del TODO que eran falsas

Commits `54eb4a2`, `a7ba316`, `139a689`, `22a07db`, `43fb048`, `2602248`. Cada arreglo con su
comprobación en negativo.

- **Media de cue *owned*** (`54eb4a2`, core): eran cuatro bucles y no tres — `relink_missing_media`
  tenía el mismo agujero que `save_show`/`load_show`/`autosave_show`. Recorrido único
  `for_each_cue_deep`. Tres tests vistos fallar antes del arreglo.
- **`copyUrl` mentía** (`a7ba316`): `clipboard.mjs` con fallback a `execCommand`, que es la única vía
  sobre HTTP plano, y el panel dice cuando no pudo copiar.
- **Token caducado** (`139a689`): una petición distingue bridge muerto de token viejo. Se pregunta en
  el arranque además de al caer el stream, porque **una pestaña caducada nunca llega al stream**:
  `refreshPlugins` revienta antes y el panel se queda en el "Reconnecting…" del estado inicial. Eso
  no estaba previsto y lo destapó la sonda.
- **Open/Save/Save As eran botones muertos en LAN** (`43fb048`), defecto **nuevo**, encontrado
  verificando la entrada del TODO de `open_show`: el host los rechaza off-loopback y el panel
  ignoraba la respuesta. Ahora salen deshabilitados diciendo por qué, como ya hacía Plugins.
- **Una IP en Network** (`2602248`): el host pregunta al SO por la ruta de salida (`QUdpSocket` que no
  envía nada) y ordena la lista; el panel enseña la primera y pliega el resto. No se descarta ninguna:
  la lista es también la allow-list de `Host`.
- **Dos entradas del TODO eran falsas y se corrigieron con lo medido**: `open_show` no lo puede
  disparar un cliente no-loopback (es loopback-only) y su `QMessageBox` no puede quedar detrás de OBS (lleva la
  ventana principal como padre); y el agujero del media eran cuatro sitios, no tres.
- **El sustituto offline arrastraba dos huecos**, arreglados en `dev_server` en vez de esquivarlos:
  no sustituía `__SPECTRA_LAN_URLS__` (dejaba un error de sintaxis en la página y Settings → Network
  vacío) y no rechazaba nunca un token, así que el 403 no se podía ejercitar.
- **Baselines**: core **962 assertions en 259 test cases** (era 951/256); host **2460/515** (era
  2320/506, cifra desfasada en state); UI **286 tests en 34 archivos** (era 277/32).
- **Desplegado dll + UI**; lo sustituido en `.archive/deploy-backups/2026-08-13-defect-fixes/`.
  **Smoke en vivo PENDIENTE** (ver TODO).

### 2026-08-12 — Sesión 95: smoke de las fases 3 y 4 arrancado; dos defectos del panel encontrados, arreglados y verificados en vivo con negativo

Commits `37c2646` (numeración) y `2084833` (mensaje de error). Solo panel, sin C++.

- **Pegar y duplicar fallaban siempre con un Action Button en la obra.** `maxCueNumber`
  (`cue_clone.mjs:42`) recorría solo `show.lists`, mientras `Show::for_each_cue` (`show.cpp:54`)
  cuenta además las cues *owned* de los botones. El panel acuñaba un número que el bridge ya tenía y
  `add_cues` lo rechazaba. La referencia correcta estaba al lado: `next_auto_number`
  (`bridge_commands.cpp:62`) usa `for_each_cue` y su comentario dice "across the WHOLE show".
  Verificado en el producto con la colisión montada a propósito (lista hasta 4, cue *owned* en 5):
  sin arreglo `ok:false` en pegar y duplicar, con arreglo `ok:true` acuñando 6 y 7.
- **El síntoma llegó disfrazado**: `insertClone` (`app.js:381`) contestaba `clip_too_big` —"That is
  too much to paste at once."— ante **cualquier** `ok:false`, así que un choque de numeración se leía
  como un problema de tamaño. Ahora reporta el error del bridge. Sin ese arreglo el informe del
  usuario habría seguido apuntando al sitio equivocado.
- **La primera verificación pasó sin recrear el fallo**: usé `add_cue` con `location:{button:true}`,
  que mete la cue en la lista y deja `owned` vacío. La sonda lleva ahora una guarda que se niega a
  concluir si no hay cue *owned* y si su número no choca con el siguiente. La cue *owned* la crea
  `set_button` con `action:"create"`.
- **Una sonda que muta la página tiene que deshacerlo.** La del mensaje de error reescribe el id de
  cada `add_cues` saliente para forzar un rechazo real, y no recargaba al terminar: el dock se quedó
  con el sabotaje puesto y las pulsaciones del usuario lo heredaron. Produjo un síntoma falso muy
  convincente —"en Chrome funciona, en OBS no"— que costó una ronda de diagnóstico. Corregido: recarga
  y comprueba que `fetch` vuelve a ser nativo.
- **`open_show` bloquea el bridge entero.** `begin_open_show` (`bridge_server.cpp:434`) abre un
  `QMessageBox` modal en el hilo Qt cuando hay un autosave más reciente, y el comando no contesta
  hasta que alguien lo pulsa: la sonda se cuelga en vez de fallar. Las sondas apartan ahora el
  `.autosave` antes de abrir. Ver TODO.
- **Fases 3 y 4, lo comprobado por el usuario**: edición en bloque con dos paneles, undo único e
  inspector con un Action Button seleccionado, OK. Los dos campos que "no aparecían" (volume, speed)
  eran una selección de tipos mixtos, que la **decisión 7 del spec** deja fuera a propósito
  (`desc.properties` es por tipo) y que el host además rechaza. Fallo de mi guion de smoke, no del
  producto. Medido: 2 y 3 cues de audio muestran Volume y Speed; audio+vídeo y audio+grupo quitan la
  sección de tipo entera.
- **`navigator.clipboard` no existe en el panel de LAN** (`isSecureContext:false` sobre HTTP plano),
  medido contra `192.168.1.34:4470`. El portapapeles de cues no lo usa —vive en `uiState.clipboard`—
  así que copiar y pegar funcionan igual por LAN. Cierra el punto que la sonda de s94 no podía
  responder.
- **El panel de LAN no mostraba la obra en Firefox, y la causa era del bridge** (commit aparte, ver
  abajo). Reportado por el usuario: con una obra ya abierta en OBS, el panel en Firefox decía
  "No show loaded"; recargar no cambiaba nada; en ventana privada tampoco; y **solo** aparecía si la
  obra se cargaba con la página ya abierta. En Chrome funcionaba.
  **Cadena completa**: `bridge_server.cpp:181` escribía las cabeceras del SSE y **ni un byte más**
  hasta el primer evento real; Firefox no dispara `EventSource.open` hasta que el cuerpo empieza a
  producir datos, mientras Chrome lo dispara con las cabeceras; y el panel pide su primer snapshot
  **desde `onOpen`** (`app.js:1279`). Resultado: `/api/snapshot` **no se pedía nunca**.
  **Probado, no deducido**: dos servidores SSE mínimos idénticos salvo por una línea de comentario
  tras las cabeceras — el mudo dejó a Firefox en `readyState=0` sin `open` (y solo lo disparó a los
  60 s, al cerrar el servidor), el cebado lo disparó en **20 ms**. Y un proxy registrador delante del
  bridge enseñó que Firefox pedía `descriptors`, `obs_environment`, `plugins`, `midi_ports` y
  `events`, y ningún `snapshot`.
  **Arreglo**: `sse_open_preamble()` en `bridge_events.cpp`, junto a `sse_frame`, con las cabeceras
  más `": ok\\n\\n"`. Verificado en vivo: Firefox pide ahora el snapshot **57 ms** después de abrir el
  SSE y lo recibe con 200. **Lo medido fue Firefox**, único navegador probado; afecta a cualquier
  cliente cuyo `EventSource` no dispare `open` con solo las cabeceras. *[corregido s97: la versión
  anterior especulaba con Safari en iPad y lo llamaba "el caso de uso real del panel de LAN"; ni se
  midió ni hay tal caso de uso declarado]*
- **Baselines**: UI **277 tests en 32 archivos** (medido; s94 anotó 275/33); host **2320 assertions
  en 506 test cases** (era 2314/505) tras el test del preámbulo SSE. Core sin tocar.

### 2026-08-12 — Sesión 95 (cont.): shows de ejemplo en el repo, generados y no escritos a mano

Spec `docs/superpowers/specs/2026-08-12-spectra-example-shows-design.md` (v3, dos pasadas de
huecos: 12 y 10, tres de la segunda afirmaciones falsas de la propia v2). Plan
`docs/superpowers/plans/2026-08-12-spectra-example-shows.md`, 7 tasks, commits
`f2a963e`…`a5752cc`.

- **Entregable**: `examples/shows/` con `01-tour.spectra` (26 cues, el nombre de cada una dice
  qué hace), `02-integrations.spectra`, `media/` con su copia de los cuatro archivos, y README.
- **Los shows se generan**, no se escriben: `host/tools/make_example_shows.cpp` construye los
  `Show` con las structs tipadas y llama a `save_show`. El motivo es del mismo día: escribiendo
  un fixture a mano puse `group_mode: "all_together"`, que no existe, el parser lo degradó a
  `none` en silencio y la cue apareció como `unknown cue-type: group`. Con structs eso no compila.
- **Guardas**: `host/tests/test_example_shows.cpp`, 5 tests. La de cobertura de tipos **se vio
  fallar** metiéndole un tipo inventado antes de darla por buena, y su límite está escrito en el
  propio test: el registro se construye con el backend de OBS, así que la lista va a mano y un
  tipo nuevo que no toque ninguno de los dos sitios se le escapa.
- **El generador producía rutas dependientes del cwd.** Con el directorio en relativo, los
  targets salían `examples/shows/media/…` y `relativize_media` no los toca, porque solo reescribe
  absolutas: el show habría resuelto **solo** abriéndolo desde la raíz del repo, y el test habría
  dado verde por accidente. Canoniza el directorio; comprobado ejecutándolo desde `/tmp` con
  salida byte a byte idéntica.
- **Tres trampas de `params` que ningún test podía cazar**, encontradas leyendo el consumidor
  antes de ejecutar: los puntos de automatización son `[ms, valor]` en milisegundos absolutos y no
  objetos (`audio_params.cpp:70-72`); la duración del fade de una cue `control` es
  `duration_override` y **no** un param `fade_time` (`engine.cpp:431`), con `stop_target` por
  defecto en `false` (`:435`); y trigger y feedback de transporte se llaman `op`, no `command` ni
  `what` (`trigger_dispatch.cpp:21`, `feedback.cpp:28`). Escritas del modo obvio, la cue 15 habría
  cortado en seco mientras su nombre prometía tres segundos.
- **Recorrido medible automatizado**: `tools/debug/walk_tour.py`, **6/6**. Mide lo que el motor
  puede afirmar: el fade tarda **2,6 s** (era el riesgo principal), el choke corta, `new_instance`
  apila dos voces, `ignore` descarta la segunda, la desarmada no suena y el Action Button *owned*
  para su objetivo. Dos comprobaciones fallaron primero **por la sonda**: medían al segundo, con
  `beep.wav` (400 ms) y `loop.wav` (1000 ms) ya terminados.
- **Un defecto real del fixture salió de ahí**: la cue 12 prometía "apila una segunda voz" con un
  audio de 400 ms, imposible de percibir. Pasa a `loop.wav`.
- **Pendiente**: el recorrido sensorial (fades, barrido de pan, geometría del warp y las
  diferencias entre los cuatro modos de grupo). Eso no lo puede afirmar ninguna máquina.
- Ambos shows cargan en OBS con **cero cues rotas**.

### 2026-08-12 — Sesión 94 (cont.): FASE 4 (portapapeles) EJECUTADA (7 tasks, 7 commits), sonda 25/25 con 15 de 25 en negativo. MULTI-SELECCIÓN COMPLETA salvo smokes

Plan `docs/superpowers/plans/2026-08-12-spectra-multiselect-phase4.md`, commits `ab41fb9`…`6578949`.

- **Gap-hunt en dos pasadas, 14 huecos; tres eran hechos falsos del propio plan** (`for_each_cue` es
  método de `Show` y no función libre; `EngineSnapshot::broken` es un `vector` y no un set, así que
  `.count()` no existe; `collect_cue_ids` está en otra línea con otra firma). Encontrarlos leyendo
  costó minutos; encontrarlos compilando habría costado tres ciclos.
- **`add_cues` no validaba números.** Validaba ids desde la fase 1, pero no que `number` fuera único,
  mientras `edit_cue` y `edit_cues` sí lo exigen: **pegar era la única puerta que dejaba entrar un
  duplicado, en silencio**. La comprobación recorre los hijos que trae el cuerpo y hace crecer su
  conjunto sobre la marcha, con lo que también caza dos cues del mismo envío pidiendo el mismo número.
- **Nada revalidaba lo insertado**, así que una cue pegada cuyo target no viajó con ella no se marcaba
  rota hasta la siguiente edición. `add_cues` revalida ahora, descendencia incluida.
- **La decisión 20 del spec no era entregable como estaba escrita.** Decía conservar el id muerto de un
  destino y marcar la cue rota, pero `revalidate_cue` solo consulta el show para el tipo `control`; para
  osc/midi/http llama a `type->validate(cue)`, que **no ve el show** y solo exige destino **no vacío**
  (`osc_cue.cpp:59`, `midi_cue.cpp:64`): un id muerto habría pasado por bueno y la cue nunca se habría
  marcado. **Corrección: el destino irresoluble se vacía**, con lo que `validate` falla solo y la cue
  queda rota con el icono y el Log que ya existen — y un destino vacío no puede alcanzar el aparato
  equivocado, que es lo que la decisión protege.
- **Me había saltado el paso central de la decisión 20: emparejar por nombre.** La regla es id → nombre
  → roto, y es **pegar en otra obra** lo que ese paso resuelve, porque allí el bus "FX" existe con otro
  id. Obligó a cambiar el formato del portapapeles: la cue solo guarda ids, así que los **nombres** de
  lo referenciado se capturan **al copiar** (`collectRefNames`). Las cues **no** se emparejan por
  nombre: los nombres de cue no son únicos y acertar por casualidad es peor que quedar roto.
- **`crypto.randomUUID` no existe en el panel de LAN** (API de contexto seguro, y la LAN va por HTTP
  plano). Los ids se acuñan con `getRandomValues`, que no lo está y que `api.js:11` ya usa en
  producción. El test del acuñador es el único que lo ejercita de verdad: los demás inyectan `newId`.
- **Los hijos de un grupo pegado se renumeran desde el número nuevo del padre**, con el esquema de
  `child_suffix` (`cue_number.cpp:96`) espejado en JS y con los strings exactos fijados en un test. Sin
  eso, pegar un grupo junto al original repetía `3.1` y `3.2`.
- **Ordenar la copia por `visibleIds` perdía las cues de un grupo plegado**: `indexOf` devuelve −1. Se
  usa `allCueIds`, que recorre en orden de documento. Hay comprobación propia en la sonda.
- **`"warning"` no es una severidad**: `setNotice` solo distingue `error` —que espera a ser
  descartada— del resto, que se borra a los 3 s. El aviso de referencia perdida es `error`, o se
  evaporaba (trampa de s84).
- **`dev_server` no implementaba `remove_cue` singular**, que el bridge tiene desde siempre. Una sonda
  que borrara una sola cue medía que no pasaba nada, y eso **ya costó un diagnóstico en s93**. Cerrado
  en el sustituto en vez de esquivarlo en la sonda.
- **Mi sonda repitió el defecto de s84**: la comprobación en negativo murió con `IndexError` en la
  comprobación 5 y no llegó a listar los FAIL. Toda lectura lleva ahora valor por defecto.
- **Y dos comprobaciones pasaban en vacío en el negativo** (comparaban vacío contra vacío). Endurecidas:
  exigen que exista primero lo que dicen comprobar. Tras endurecerlas, **caen 15 de 25**.
- **Lo que la sonda no puede medir, y está en su cabecera**: el portapapeles del sistema (decisión 18)
  es **inalcanzable offline**, porque `127.0.0.1` es un origen confiable por definición y allí
  `navigator.clipboard` existe; medirlo daría un verde que no dice nada del panel de LAN. Va al smoke.
- **Baselines**: host **2314 assertions en 505 test cases** (era 2304/501); core **951/256** sin
  cambio; UI **275 tests en 33 archivos** (era 260/32).
- **Desplegado dll + panel de la misma tanda**; lo sustituido en
  `.archive/deploy-backups/2026-08-12-clipboard-phase4/`.

### 2026-08-12 — Sesión 94: FASE 3 de multi-selección (inspector multi-cue) EJECUTADA (9 tasks, 9 commits), sonda 23/23 con 15 de 23 en negativo, y un bug preexistente de la fase 2 encontrado y arreglado

Plan `docs/superpowers/plans/2026-08-12-spectra-multiselect-phase3.md`, commits `979e713`…`d499f8c`.

- **El spec pedía algo que el backend no podía expresar, y se vio antes de escribir código.** El spec
  lista "buses y crosspoints" como editables en bloque, pero `sends` vive dentro de `params`, y
  `edit_cues` sólo sabía sustituir `params` **entero**: tocar un crosspoint en cinco cues de vídeo les
  habría copiado el `file` y el `media_in_ms` del ancla. Decisión del usuario tras exponerlo:
  `params_patch` / `params_unset`, fusión por clave dentro de `params` — lo que `commitParam` ya hacía
  en singular. Sin eso, la sección de tipo entera se quedaba fuera del multi-edit, que es donde está
  el multi-edit cotidiano.
- **Gap-hunt del plan antes de ejecutar: 8 huecos, cinco de ellos capaces de costar una sesión.**
  (a) El conjunto se buscaba sólo en la lista activa, y la cue *owned* de un Action Button no está en
  ninguna lista: el inspector se habría pintado **entero en blanco** con un botón seleccionado.
  (b) `ColorField` recibía `selectedIds` sin condicionar — **bug preexistente de la fase 2**.
  (c) `EditCuesCommand::label()` daba `"Edit 1 cues"`, y ese texto es el `title` del botón Undo.
  (d) `showFades` se decidía con el ancla, así que un conjunto con un grupo o una cue `control` habría
  ofrecido fades que no les tocan. (e) El negcheck retrocedía sólo `host/data/ui`, **repitiendo el
  defecto de s89**: `dev_server.py` es el sustituto offline del producto y llevaba la mitad de la
  Task 1. (f) Tres comprobaciones habrían pasado midiendo nada, porque las tres cues de audio del
  fixture comparten `target`, `volume` y `armed`. (g) `edit_cues` es todo o nada y `commit` ignoraba
  la respuesta: fallo total y silencioso. (h) El límite de que un campo mixto no se puede vaciar en
  bloque no estaba escrito.
- **El bug preexistente se reprodujo antes de arreglarlo** (`979e713`): con el inspector mostrando
  `9 · Blip` —la cue *owned* del botón— el swatch posteaba `cue_ids: ['c1']`, la cue de la lista.
  Arreglado y verificado en las dos mitades: con botón va la del botón, sin botón van las de la lista.
  Viene de s92 y está en `master` desde `a7030c6`.
- **`file` no es un param.** La propiedad de descriptor con clave `file` edita `cue.target`, no
  `params.file` (`inspector.js`, `isTarget`). La sonda lo dice en su cabecera: la clave por cue que
  vigila es `media_in_ms` y la compartida que edita es `rate`.
- **El undo se dejó fuera de la sonda a propósito**: el `undo` de `dev_server` está **enlatado**
  (contesta una etiqueta y no toca el snapshot), así que una comprobación allí mediría el fixture y no
  el producto — la trampa de s86. La afirmación "una edición plural = un undo" la tiene el test de
  host `edit_cues applies the same patch to every cue`. En su lugar la sonda afirma que una cue
  **fuera** de la selección queda intacta.
- **Una comprobación mía pasaba en vacío y la cacé prediciendo el negativo, no ejecutándolo**: la 13
  buscaba una sección titulada `audio`, y con el código viejo el ancla de un conjunto mixto es la cue
  de vídeo, así que la sección existía con otro nombre y la comprobación pasaba. Ahora afirma la lista
  entera de secciones y cae con `['Identity', 'video', 'Timing', 'Behavior']`.
- **La predicción del negativo se acertó aserción por aserción**: caen 15 de 23 y sobreviven las 8
  predichas (las dos guardas del fixture, la cabecera de una cue, el valor compartido, la cue fuera
  del conjunto, el `media_in_ms` que sólo significa algo junto a su pareja, y las dos del número).
- **La sonda de la fase 2 falló una vez y pasó las siguientes** en el realce del playhead. No se dio
  por ruido: se comprobó que ningún clic —cue suelta, grupo, multi— lanza excepción en la página y que
  el fondo medido es el valor exacto. Era reloj.
- **Documentación**: el manual **no documentaba la selección múltiple en absoluto** (la fase 2 la
  entregó sin documentar), así que documentar el multi-edit sin su prerrequisito habría sido
  incoherente; entran las dos. `control-api.md` **no tenía ninguno** de los comandos plurales, que son
  de la fase 1: entran los cuatro más `color_cue` con `cue_ids`.
- **Baselines**: host **2304 assertions en 501 test cases** (era 2290/497); core **951/256** (era
  949/255); UI **260 tests en 32 archivos** (era 248/31).
- **Desplegado dll + panel de la misma tanda**, con la fecha del dll comprobada contra el build (la
  lección de s93). Lo que sustituyó está en `.archive/deploy-backups/2026-08-12-multiselect-phase3/`.
