---
created: 2026-07-01
last_updated: 2026-08-12 (sesión 95)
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
- Baselines s92: host **2290 assertions en 497 test cases** (era 2250/484 en s91); core **949/255**
  (era 916/246); UI **243 tests en 30 archivos** (era 220/29; `plugin_api.js` sigue sin ser
  importable en Node, ver abajo).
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
  en la máquina de cabina — es allow-list y falla cerrado, verificado en vivo en s86 (`store` 200,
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
  promete su nombre, se corrige el nombre o la cue y se regenera**: un tour que miente es peor que
  no tenerlo
- [ ] **Auditoría de avisos: toasts, modales y fallos silenciosos** (petición del usuario, s96). Lo
  medido hoy: **17** sitios que llaman a `setNotice` (`app.js`, `inspector.js`, `store.js`), **5**
  `setConfirm` y **3** usos de `Modal`, frente a decenas de `postCmd` cuyo `{ok:false}` no se mira.
  Los dos defectos de s96 son de esa familia (los tres botones de fichero que se comían un 403 en
  silencio; y antes, en s95, `insertClone` contestando `clip_too_big` a cualquier error). Qué hacer:
  (a) inventariar los tres conjuntos y **todo `postCmd` cuyo resultado se descarta**, decidiendo caso
  por caso si el fallo puede pasar de verdad y qué debería decir; (b) clasificar cada aviso por
  **alcance**, que es el criterio acordado — *motor/obra* → evento y lo ven todos los paneles (ya pasa
  con `cue_error`), *panel* → local (copiado, token de esa pestaña, portapapeles de cues), *pregunta*
  → se queda con quien preguntó; (c) buscar lo que ocurre en el **host** y no llega a ser evento (hoy
  acaba solo en `obs_log`), que es el hueco de fondo; (d) comprobar que nada del catálogo se evapora:
  `setNotice` solo espera a ser descartado con severidad `error`, el resto se borra a los 3 s
  (`store.js:54`), trampa ya vista en s84 y s94
- [ ] **Smoke en vivo de los arreglos de s96 — PENDIENTE**. Lo que ninguna sonda offline puede afirmar:
  (1) en el panel de LAN, que **Copy copia de verdad** (el fallback de `execCommand`) y que dice que no
  cuando no puede; (2) que la IP que Network enseña la primera es la de la LAN (`192.168.1.34`) y no la
  de Tailscale — mirar además la línea `spectra: panel on …` del log de OBS, que ahora sale ordenada;
  (3) que Open/Save/Save As salen deshabilitados en LAN y **siguen vivos en el dock**; (4) el token
  caducado end-to-end: abrir el panel en la tablet, reiniciar OBS, y ver "This tab is from an earlier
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
  (`serial` es solo-cabina por la allow-list de `bridge_routes.cpp:127`)
- [ ] **Mantenimiento de `state.md`: 714 líneas, objetivo 300** (s91; eran 1324). s78-s86 movidas a
  `.archive/state-history-2026-08.md` en s91, copiadas tal cual y verificadas byte a byte contra el
  original antes de retirarlas. **El objetivo de 300 no se alcanza archivando History**: quedan
  s87-s91 (250 líneas) y el resto es Build (145) y TODO (240). Bajar más exige decidir sobre esas dos
  secciones, que no es archivar sino reescribir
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
- [ ] **`open_show` se queda colgado tras un modal de Qt que el operador puede no ver** (s95).
  `begin_open_show` (`bridge_server.cpp:434`) abre un `QMessageBox` en el hilo Qt cuando hay un
  autosave más reciente, y el comando no contesta hasta que alguien pulsa. **Medido: 36,9 s colgado,
  exactamente lo que el diálogo estuvo en pantalla, y `200 ok` al pulsar No.** El resto del bridge
  **sí** sigue atendiendo mientras tanto —`QMessageBox::exec` corre un bucle de eventos anidado, y
  tres snapshots seguidos con el diálogo abierto contestaron en 0,01 s—; una versión anterior de esta
  entrada afirmaba lo contrario y era falsa. **Corregido en s96 el resto de la entrada, que también era
  falso**: `open_show` está en `command_needs_loopback` (`bridge_routes.cpp:120`) y el bridge contesta
  403 "local only" a un peer no-loopback (`bridge_server.cpp:247`), así que **una tablet no puede
  disparar ese modal**, y el `QMessageBox` lleva la ventana principal de OBS como padre, o sea que no
  puede quedar detrás de ella. Lo que queda afectado son los clientes de loopback que no son la persona
  sentada delante: sondas, scripts en la máquina, un segundo panel local. **Decisión: no desactivar el
  autosave** (es lo que salva una función caída); si se retoma, que `open_show` conteste al momento que
  hay un autosave más reciente y que el panel pregunte y reemita con `from_autosave`. Mientras tanto las
  sondas apartan el `.autosave` antes de abrir. **Prioridad baja**: el Open desde cabina ya bloquea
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
  `sends` y `media_in_ms`, y "bajar el volumen a estas cinco cues" es operación de cabina normal.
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
Sesiones 78-86 (2026-08-01 a 2026-08-05) archivadas en `.archive/state-history-2026-08.md`.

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
  disparar una tablet (es loopback-only) y su `QMessageBox` no puede quedar detrás de OBS (lleva la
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
  SSE y lo recibe con 200. **Muy probablemente afectaba igual a Safari en iPad**, que es el caso de
  uso real del panel de LAN.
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

### 2026-08-11 — Sesión 93: fase 2 de multi-selección terminada (tasks 4-10, 7 commits), con tres correcciones al plan y un defecto de CSS que solo destapó el smoke

Plan `docs/superpowers/plans/2026-08-10-spectra-multiselect-phase2.md`, commits `c6a9ee5`…`a7030c6`.

- **Tres correcciones al plan, las tres comprobadas rompiéndolas.** (a) El reset de `pointerdown`
  que evita arrastrar una fila no seleccionada disparaba también con Ctrl o Shift pulsados: Ctrl+click
  sobre una fila no marcada la habría dejado sola (el reset la selecciona y el `toggleOne` posterior
  la quita, salvo por la guarda de "nunca vaciar"), y Shift habría tirado el ancla desde la que el
  rango se dibuja. Guardado por modificadores. (b) Shift+flecha no crecía más de un paso: `cur` salía
  del playhead, que con Shift no se mueve por diseño, así que redibujaba el mismo rango de dos cues en
  cada pulsación. El paso arranca ahora del extremo libre, `movingEnd(sel)`, puro y con 5 tests vistos
  fallar. (c) La regla `tr.cue.selected` va **antes** que `tr.cue.playhead`, no junto a ella: misma
  especificidad, y detrás le habría robado a una fila que es las dos cosas el realce fuerte.
- **La regla de cebra ganaba a los dos realces, y lo encontró el smoke, no la sonda.**
  `tr.cue:not(.colored):nth-child(odd)` lleva una pseudo-clase, o sea especificidad 0,3,1 contra los
  0,2,1 de `tr.cue.selected` y `tr.cue.playhead`: en las filas impares ganaba la cebra y la selección
  se veía **una fila sí y otra no**. El realce del playhead perdía igual, y eso desde s79. Arreglado
  excluyendo los dos estados por nombre en vez de fiarlo al orden del archivo. **Mi comprobación 6
  midió una sola fila, `c2`, que es par, y pasó por encima**; ahora mide las dos paridades y se niega
  a correr si las dos filas que elige no son una par y una impar.
- **El dll instalado era del 9 de agosto, anterior a toda la fase 1.** No entendía `cue_ids`, así que
  colorear no hacía nada y el borrado y el arrastre de bloques habrían fallado igual. Detectado
  comparando la fecha del dll instalado con la de los commits de la fase 1, después de que el usuario
  reportara que el color no funcionaba. Desplegar los archivos del panel y dar por hecho que el dll
  está al día es el fallo de método: la fase 1 tocó el bridge.
- **Shift+click arrastraba también una selección de texto**, reportado por el usuario tras el smoke:
  es a la vez el gesto de rango y el gesto nativo del navegador para extender la selección de texto, y
  competían. La lista pasa a `user-select: none` con los `input` volviendo a activarlo, para que editar
  una celda siga dejando seleccionar dentro. La comprobación afirma la **propiedad computada** y no
  `document.getSelection()`: un click sintético nunca crea una selección real, así que esa lectura
  habría dado vacío con y sin la regla. Vista fallar contra el CSS anterior (`auto` en las dos mitades).
- **Sonda `tools/debug/probe_multiselect.py`**, 15 comprobaciones en 21 aserciones, 21/21. En negativo
  contra `63dab12` caen **20 de 21**; la que no es la guarda de paridad de la propia sonda, que no
  afirma nada del producto y está documentada como tal en su cabecera.
- **Dos trampas del fixture**, ninguna del producto: `dev_server` no implementa `remove_cue` singular
  (solo el plural), así que el POST que simulaba al otro panel no borraba nada y la comprobación 12
  fallaba; y Chrome serializa un `color-mix` como `color(srgb ...)`, no como `rgb()`.
- **Límites conocidos de la fase**: subir/bajar/indentar/sacar de la toolbar siguen operando sobre el
  ancla (solo el arrastre mueve el bloque), y el inspector sigue editando una sola cue — eso es la
  fase 3.
- **Baselines**: UI **248 tests en 31 archivos** (era 243/30); core 949/255 y host 2290/497 sin
  cambio, porque la fase no toca C++.
- **Smoke en vivo del usuario OK** ("todo perfecto"): color de una y de cinco, borrado de bloque con
  un solo Ctrl+Z, arrastre de bloque, borrado con una cue sonando, y los dos casos de dos paneles.
- Dos TODO nuevos salidos del smoke, ambos de red: ver la sección TODO.

### 2026-08-09/10 — Sesión 92: multi-selección diseñada (spec v3 tras dos gap-hunts) y FASE 1 EJECUTADA (14 tasks, 9 commits), con dos bugs preexistentes encontrados leyendo y confirmados en ejecución

Spec `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md`, plan
`docs/superpowers/plans/2026-08-10-spectra-multiselect-phase1.md`, commits `a607823`…`eab496b`.

- **Borrar un grupo dejaba sonando a sus hijos.** `cues_removed_on_apply()` devolvía solo la raíz
  (`commands.h:52`) mientras `take_cue` se lleva el subárbol, así que `Engine::stop` nunca llegaba a
  los hijos. Preexistente, encontrado leyendo el código para diseñar otra cosa. Visto fallar
  (`stops == 0`) antes de arreglarlo. Mismo agujero por el otro lado en
  `AddCueCommand::cues_removed_on_revert`, inofensivo hoy porque una cue nueva no tiene hijos, fatal
  en cuanto pegar exista.
- **El constructor `RemoveCueCommand(id)` se eliminó en vez de conservarse.** El plan decía dejarlo
  delegando; al ejecutarlo se vio que es justo el que subnotifica, porque sin el show no puede
  conocer el subárbol. Tres llamantes, así que exigir el show salió gratis.
- **La Task 3 no tenía nada que arreglar, y se descubrió porque el test pasó.** El plan afirmaba que
  arreglar la descendencia hacía alcanzable el fallo de orden del playhead. Falso:
  `collect_subtree_ids` devuelve orden de documento y el bucle se cura solo. El arreglo se trasladó a
  la Task 5, donde `RemoveCuesCommand` con los ids **al revés** sí lo provoca — y allí se vio fallar.
  El test que pasó en vacío se conserva con su límite escrito en el propio test.
- **El `revert` de los comandos plurales va hacia atrás, no ordenando por índice.** Cada localización
  se anota mientras se toma, o sea contra un árbol ya encogido. Detectado revisando el plan antes de
  ejecutarlo y **comprobado rompiéndolo**: en orden hacia delante, `[a,b,c,d,e]` menos `a` y `c`
  vuelve como `[a,c,b,d,e]`.
- **Un test mío pasaba sin la característica que decía probar.** La poda de descendientes en
  `need_cue_ids` no tiene efecto observable al borrar (el comando se salta los ids que ya no
  encuentra). Donde sí se ve es en el **color**: colorear un grupo junto a su propio hijo registra el
  color viejo del hijo dos veces, la segunda ya pisada, y **deshacer dejaba el hijo coloreado**. Ese
  es el test que ahora pina la poda; al débil se le cambió el nombre para que no afirme lo que no mide.
- **Dos tests de rechazo pasaban en vacío**: `ok == false` es también lo que contesta un comando
  desconocido. Ahora afirman el motivo exacto.
- **`cause` en `Event`** (`select` / `advance`), puesto en `Engine::go` y `Engine::select`, y en el
  `sse_frame`, que construye un objeto plano sin rama por tipo. Es lo que permite que el click de un
  operador **no** colapse la selección del otro panel mientras un GO sí lo hace.
- **El `dev_server` deadlockeaba en cada POST** al añadirle los eventos de playhead: `do_POST` ya
  tiene `LOCK` tomado y `threading.Lock` no es reentrante. Encontrado ejecutándolo, no leyéndolo.
  Verificado en vivo contra el SSE real: `select` → `select`, `go` → `advance`.
- **Baselines tras la fase 1**: core **949 assertions en 255 test cases** (era 916/246); host
  **2290 en 497** (era 2250/484); UI **220/29** sin cambio, porque esa fase no toca el panel.
  `spectra-obs.dll` compila con el campo nuevo.

**Fase 2 (selección en el panel): plan escrito y tasks 1-3 de 10 ejecutadas.** Plan
`docs/superpowers/plans/2026-08-10-spectra-multiselect-phase2.md`, gap-hunt propio de 5 huecos antes
de ejecutar, commits `6d36802` y `7538f90` más el del modelo.

- **Cinco huecos en el plan de la fase 2, dos de lógica.** (a) La detección de no-op de
  `computeMultiMove` comparaba el índice de inserción con el índice actual de la primera cue, y eso
  miente con una selección **no contigua**: mover `c1` y `g1` a la cabeza da índice 0 y `c1` ya
  estaba en 0, pero el resultado es otro orden. Arrastrar una selección así no habría hecho nada, sin
  error. (b) La reconciliación iba a alimentarse con `visibleIds`, y `currentFlatCues` no baja a los
  hijos de un grupo **plegado**: seleccionar dos hijos y plegar el grupo habría evaporado la selección
  en el siguiente resync. Se añadió `allCueIds` y una comprobación 13 a la sonda para ese escenario.
- **Tres hechos inventados en el plan, corregidos contra el código**: `dnd_drop.test.mjs` no tiene
  constructores de show sino un `const show` a nivel de módulo; la prop del color cruza
  `IdentityFields` entre `Inspector` y `ColorField`; y una edición mía había metido dos bytes NUL en
  el archivo del plan, que git veía como binario.
- **Las dos correcciones de lógica se verificaron rompiéndolas**, no razonándolas: con la detección de
  no-op ingenua cae exactamente un test, el del bloque no contiguo. Los índices esperados de los tests
  se calcularon a mano sobre el fixture real antes de escribir las aserciones.
- **Hecho**: `selection.mjs` (gestos, normalización, reconciliación, colapso por `advance`) y
  `computeMultiMove`. Ambos puros, sin navegador. **UI 243 tests en 30 archivos** (era 220/29).
- **Pendiente de la fase 2**: cableado en `app.js` (tasks 4-8), sonda de 13 comprobaciones (9), y
  cierre con comprobación en negativo y smoke de **dos paneles** (10). **Nada de la fase 2 se ha visto
  en la UI real todavía**: hasta la sonda, la selección no existe fuera de los módulos puros.

### 2026-08-09 — Sesión 91: los tres huecos MIDI de la fase 6 cerrados; el silencio de `send_raw` arreglado con tests vistos fallar y verificación en OBS real

- **`midi.listen` no era una regresión.** El código de las cuatro capas (tap → `MidiCapability` →
  `push_plugin_event` → `write_to`) no ha cambiado desde la fase 4: `git log` de esos ficheros para
  en `3d86267`. Dos aislamientos lo confirmaron en vivo con el dll de s90:
  `diag_midi_listen.py` (cliente SSE propio por HTTP, **sin panel ni plugin**) y
  `diag_midi_listen_panel.py` (panel y fixture reales). El instrumento que hace del segundo un
  diagnóstico y no un reintento es un **SSE sombra abierto con el client id del propio panel**:
  `write_to` reparte a todo socket con ese id, así que separa "el host no emitió" de "el panel no
  enrutó". Ambos entregaron.
- **La observación de s90 midió su instrumento, no el producto.** El smoke commiteado **nunca llama a
  `__s6Listen`** (grep): fue un intento manual, y tanto `window.__s6Heard` como el listener (que
  pertenece al cliente del panel) mueren en los `Page.navigate` a `about:blank` de sus comprobaciones
  5 y 6, mientras que lo que se comparaba —el dispatch de triggers— vive en el host y sobrevive.
  Instrumento de vida más corta que el sujeto.
- **El feedback declarado sale por un puerto real.** `diag_declared_feedback.py` cierra el bucle
  físicamente: la declaración escribe en el puerto de salida, loopMIDI lo devuelve al de entrada, el
  tap lo recoge y un `midi.listen` lo reporta. Oído `[144, 40, 127]`, exactamente lo declarado. Era el
  último hueco de verificación de la fase 6.
- **Dos nombres, un cacharro**: RtMidiIn llama al dispositivo `loopMIDI Port 0` y RtMidiOut
  `loopMIDI Port 1`. Enviar al nombre de entrada no llega a ninguna parte.
- **`midi.send` contesta `not_found`** cuando el nombre no está en la enumeración de salida, **antes
  de encolar**: `send_raw` corre en el hilo del motor con la respuesta ya escrita, así que allí el
  `false` no tiene a quién contestar. `kErrNotFound` ya existía y su comentario decía "path, **port**
  or ref"; el vocabulario estaba, la capacidad no lo usaba.
- **El feedback que no llega se reporta por `Engine::report_error`** (→ `cue_error` → toast + Log,
  la misma superficie que los errores HTTP async de s75), en los **dos** caminos: el declarado y el
  del show, que callaban igual.
- **La dedupe se corrigió a mitad, y por leer el mensaje que salía en real**: la primera versión
  reportaba por binding y decía `feedback "cue-9175…-4": MIDI destination "cue-9175…-3"`, dos ids
  internos sobre los que nadie puede actuar, y cinco lámparas en una superficie muerta habrían dado
  cinco líneas idénticas. Ahora la clave es el **dispositivo** (`dest:<id>` / `port:<nombre>`) y el
  mensaje lleva el nombre y el puerto que muestra Settings. Una racha = una línea; un envío que
  funciona la rearma.
- **Tres tests nuevos vistos fallar contra el código anterior** (`git stash push` solo de la
  implementación, s81): `!true`, `0 == 1` y `0 == 1`. La del feedback declarado **lleva coma en el
  nombre** y el filtro de Catch2 la partió en dos (trampa de s86): hubo que escaparla para verla
  fallar de verdad.
- **El riesgo de orden que crea el arreglo, comprobado en real y no solo razonado**: si el feedback se
  reevaluara antes de `sync_midi`, cada binding sano lloraría al abrir la obra. `load_show` emite
  `show_loaded`, cuyo listener **encola** el reevaluate, y `sync_midi` corre inline justo después.
  `diag_show_feedback_error.py` guarda una copia en `%TEMP%`, la reabre y afirma **cero** errores.
- **Verificación en vivo**: `diag_midi_not_found.py` 7/7 (incluido "no repite en las transiciones
  siguientes") y `diag_show_feedback_error.py` 12/12, con el dll recompilado e instalado.
- **Baselines**: host **2250 assertions en 484 test cases** (era 2228/480); core **916/246** y UI
  **220/29** sin cambio.
- **Cierre**: `smoke6` retirado de la carpeta de plugins (sigue en `.archive`), `enabled_plugins` en
  `[]`, declaración fantasma retirada, copia temporal borrada, OBS cerrado limpio.
- **Mantenimiento de `state.md` (1324 → 716)**: s78-s86 movidas a `.archive/state-history-2026-08.md`
  por concatenación de ficheros, nunca reescribiendo el texto a mano. Tres comprobaciones, las tres
  con `diff` vacío: la partición reconstruye el original, el cuerpo archivado es idéntico al bloque
  retirado, y la mitad conservada no cambió. La cabecera del smoke de la fase 6 se corrigió aparte
  (`2e827d4`): seguía acusando a la fase 4 de un fallo que no existía.
- **Preferencia del usuario confirmada**: `state.md` largo antes que corto a costa de la fidelidad —
  no inventar ni resumir para acortar.

### 2026-08-08 — Sesión 90: FASE 6 EJECUTADA, SISTEMA DE PLUGINS COMPLETO (12 tasks, 11 commits), sonda 18/18 con 18 de 18 en negativo y smoke en vivo 28/28

Spec revisado `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md` (701→921 líneas,
22 marcas `[s90]`), plan `docs/superpowers/plans/2026-08-08-spectra-plugins-phase6.md`,
commits `b80de14`…`c2fab35`.

- **Auditoría del spec en dos pasadas, 22 huecos.** El más caro de la segunda: "reutiliza
  `FeedbackBinding`" no funciona. Su `output.destination` es un id de `MidiDestination` que resuelve el
  mapa que el host sincroniza desde el show, y un feedback declarado direcciona **por nombre de
  puerto**; ampliar el struct del core habría arrastrado `show_io` y `format_version` por un dato que
  nunca se persiste. Sin verlo antes, el descubrimiento habría llegado con el esquema del show delante.
- **`declareDestination` se cayó, y no por alcance.** `sync_osc`/`sync_http`/`sync_midi`
  (`bridge_commands.cpp:91-101`) **reasignan** el mapa del sender desde el show en cada comando, así
  que un destino declarado se borra solo; y la fase 4 ya había resuelto el problema real añadiendo
  `MidiSender::send_raw`. Entró `declareFeedback` en su lugar (decisión del usuario).
- **El contrato de la fase 4 ya sabía distinguir una declaración de un recurso, leído al revés.**
  `Capability::release(client, plugin)` documenta que una cadena vacía en un eje significa todos, y los
  dos únicos llamantes usan ejes opuestos: `release(cid,"")` al expirar un panel, `release("",id)` al
  desactivar. `DeclareCapability` **ignora el eje de cliente**. Sin mecanismo nuevo.
- **El tope no se puede cobrar contra la tabla** (apareció escribiendo los tests): `count_for` se lee
  en el hilo Qt y la tabla se muta en el del motor, así que la cuenta va desfasada exactamente en las
  llamadas en cola y un plugin que dispare su presupuesto en un turno pasaría entero. La capacidad
  lleva su propio índice de ids, solo del hilo Qt, que además es lo que `undeclare` necesita para
  contestar `not_found` sin ida y vuelta.
- **Que el kind esté en el catálogo no basta.** `command` sin `params.command` renderiza un `cmd`
  vacío que `dispatch_trigger` descarta en silencio. La validación **le pregunta a
  `action_to_command`** si ese cuerpo concreto produce algo, y a `midi_message::encode` si el tipo
  produce bytes, en vez de copiar sus reglas.
- **`capabilities` en el manifiesto** responde la pregunta que el spec aplazó a esta fase, por el lado
  de declarar y no el de consultar: un plugin sigue sin poder preguntar qué existe. No es un permiso —
  el despacho no lo consulta— sino compatibilidad, como `api` y `min_spectra`. Lista vacía de nombres
  conocidos = comprobación apagada, para no dejar sin cargar toda la máquina a un llamante sin registro.
- **Cinco defectos del plan corregidos antes de ejecutarlo.** El grave: la comprobación 7 de la sonda
  confundía dos comportamientos opuestos — el `dispose()` del panel debe **dejar** las declaraciones y
  `disable_plugin` debe **borrarlas** — y habría fallado contra código correcto o pasado contra código
  roto según la ruta. Su consecuencia: el `dev_server` no tiene `release`, así que la mitad del borrado
  medía un sustituto que nunca borra.
- **La sonda pasaba en vacío y lo vi prediciendo el negativo, no ejecutándolo.** Las tres
  comprobaciones del punto 9 comparaban un recuento consigo mismo, o sea `0 == 0` contra un árbol sin
  fase 6: la comprobación que da sentido a la fase habría salido verde. Emparejadas con "había
  alguna", **caen 18 de 18** (predije 15 antes de blindarlas; el blindaje movió exactamente esas tres).
- **El smoke en vivo pasó 21/21 sin demostrar nada, y lo rehíce.** Las comprobaciones 4, 5 y 6
  afirmaban que **la nota salió**, no que el trigger disparara, con el log en 0. Rehechas con estado
  observable: dos triggers declarados (`pause` en la 60, `resume` en la 62) y el flag leído de
  `/api/snapshot` **por HTTP directo, sin panel**, que es la única forma honesta de medir la
  afirmación central. Resultado 28/28, incluida **la declaración disparando con el panel cerrado**
  (`Page.navigate` a `about:blank`, cero targets Spectra, nota real → `transport_paused: true`) y el
  contrario: tras `disable_plugin`, la misma nota **no** hace nada.
- **`/api/cmd` va con token y `/api/plugins` también**: el primer smoke daba `enable_plugin ok:false`
  porque mi helper solo se lo ponía al segundo.
- **Dos nombres para un puerto**: winmm lo llama `loopMIDI Port` y RtMidi `loopMIDI Port 1`. Una
  declaración usa el de RtMidi, que es el que devuelve `/api/midi_ports`.
- **Límite honesto, y es el único**: el **feedback declarado se declara y se acepta, pero nadie lo ha
  visto salir por un puerto real**. `RealMidiSender::send_raw` movido por una declaración está
  construido y sin observar. El instrumento elegido —`midi.listen` del propio plugin sobre el loopback—
  no entregó nada, **ni una nota externa sin filtro**, mientras el MIDI de entrada sí llegaba al
  dispatch tres comprobaciones más abajo. Son caminos distintos (`parse_midi` vs. tap crudo →
  `push_plugin_event`) y el segundo es fase 4: TODO propio.
- **Baselines**: host **2228 assertions en 480 test cases** (era 1818/447); core **916/246** sin
  cambio; UI **220 tests en 29 archivos** sin cambio (`plugin_api.js` no es importable en Node);
  **nuevo: `examples/shot-log` 6 tests en 1 archivo**, con `cd examples/shot-log && node --test *.test.mjs`.
- **Cierre**: OBS cerrado limpio, plugins de prueba archivados en
  `.archive/deploy-backups/2026-08-08-plugins-phase6/`, `enabled_plugins` en `[]`.

### 2026-08-08 — Sesión 89: FASE 5b (`serial`) EJECUTADA (7 tasks, 7 commits), sonda 8/8 y 7 de 8 en negativo; sin smoke en vivo

Spec `docs/superpowers/specs/2026-08-08-spectra-serial-capability-design.md`, plan
`docs/superpowers/plans/2026-08-08-spectra-plugins-phase5b.md`, commits `c51b63c`…`ffa7dc6`.

- **El usuario estaba en remoto, así que la verificación en vivo se decidió como TODO desde el
  principio**, no como un descubrimiento a mitad de camino. La consecuencia se afirmó antes de escribir
  código: `real_serial_port.cpp` entero, unas 300 líneas, queda **construido y sin ejecutar ni una vez**.
  Es más superficie a ciegas que ninguna fase anterior.
- **Base elegida: Win32 crudo.** Las obs-deps de Qt6 no traen Qt6SerialPort (verificado en
  `poc/.deps/obs-deps-qt6-2025-07-11-x64/lib/cmake/`) y el plugin enlaza solo `Widgets Core Gui
  Network`. Añadir el módulo a las deps se descartó por cambiar la base sobre la que compila todo el
  plugin **sin poder verificar el resultado hoy**, que es lo peor de las dos opciones.
- **Dos pasadas de huecos sobre el spec, 23 en total.** Los que habrían costado una sesión: `list`
  dentro de la capacidad **rompe el target de tests**, que no enlaza Win32; `open` asíncrono **no puede
  devolver** lo que dice el driver, así que `busy` va por evento y no por retorno; `write` síncrono
  **congela la UI de OBS** si el aparato baja RTS (s87 aprobó `tcp.write` síncrono y esto se le parece
  solo en el nombre: `QTcpSocket::write` encola y vuelve, un `HANDLE` de COM no); y el hilo lector **al
  `QThreadPool` global** —que está tres líneas más arriba, sirviendo a `fs`— habría dejado sin hilos al
  pool con unos pocos puertos abiertos.
- **Nueve defectos más en el plan, antes de ejecutarlo.** El grave: **la comprobación en negativo, tal
  como estaba escrita, no podía fallar**. Retrocedía `host/data/ui`, y esta fase no cambia una sola
  línea del panel. Offline el sustituto del producto es `host/tools/dev_server.py`; `host/tools/
  fixtures/` es instrumento y no se retrocede (s81). El segundo: una comprobación afirmaba que
  `deactivate()` borra los hooks del fixture, y **no los borra** (`main.mjs:103` solo cuenta la
  llamada), así que habría fallado por el instrumento.
- **`path` se normaliza a mayúsculas al validar.** Para Windows `com3` y `COM3` son un dispositivo; sin
  normalizar eran dos filas en la tabla y el `busy` se escapaba, o sea dos plugins convencidos de tener
  el mismo aparato en exclusiva. Hay test.
- **Lo que la sonda no puede decir, dicho en su cabecera**: mide el envoltorio, el `ref` acuñado por el
  panel, el enrutado al handler y el camino de error para el nombre `serial`. No mide
  `serial_capability.cpp` —eso son los tests de host— ni toca un puerto COM.
- **La sonda falló una comprobación en su primer intento y el producto tenía razón**: el panel acuña un
  `ref` por invoke, así que el `open` rechazado de la comprobación 3 gastó uno y la segunda apertura
  buena es la `#3`, no la `#2`. Corregida la sonda, no el producto.
- **`negcheck` se negó a arrancar** con el cambio sin commitear, que es la salvaguarda de s85
  funcionando. Tras commitear: **7 de 8 caen**. La que pasa en los dos árboles (plugin desactivado →
  `capability called after deactivate`) mide el ciclo de vida de la fase 4, no esta fase.
- **Baselines**: host **1818 assertions en 447 test cases** (era 1731/424). `spectra-obs.dll` compila
  con el Win32 dentro.

### 2026-08-07 — Sesión 88: FASE 5 del sistema de plugins EJECUTADA (16 tasks, 12 commits), sonda 19/19 y smoke en vivo 35/35

Plan `docs/superpowers/plans/2026-08-06-spectra-plugins-phase5.md`, commits `3e7b9b9`…`8b785a6`.
Capacidades `udp`, `tcp`, `fs`, `process`, más la cola de eventos y `ctx.local`.

- **El gap-hunt del plan, antes de ejecutar nada, encontró 11 huecos.** Los tres que habrían costado
  una sesión: (a) el aviso de descarte que yo había diseñado como tipo nuevo `plugin_dropped` habría
  **inundado el Log con un repintado por evento**, porque `onEvent` (`app.js:975`) enruta al host de
  plugins sólo `plugin_event` y hace `appendLog` con todo lo demás — la inundación que la cola existe
  para evitar, por la puerta de atrás; (b) la comprobación en negativo de la sonda era **inganable**
  tal como estaba escrita; (c) `set_broadcast` ponía `MulticastLoopbackOption`, que **no activa
  broadcast**, así que el caso Art-Net habría fallado en el smoke. Los otros ocho: la regla `busy`
  bloqueaba sACN, doble evento `closed` en TCP al resetear, `fs.read` de 4 MB como trama única de
  ~16 MB en el hilo Qt, `still_wanted` truncando el fichero en silencio al trocear, job de `fs`
  sobreviviendo a la capacidad al descargar el módulo, latch del flag de flush por orden de operandos,
  mutex sostenido mientras se mata un hijo, y `bytes_from_json` copiado cuatro veces.
- **La tasa de `plugin_event` está gobernada**: cola acotada por (cliente, ref) drenada en un tick de
  20 ms, un invoke por ráfaga y **una escritura y un flush por cliente y tick**. Descartar es último
  recurso, cae el más viejo y se le dice al plugin cuántos perdió. Medido en vivo: **500 datagramas de
  golpe, 256 entregados y 244 descartados y reportados**, con el panel contestando durante la ráfaga.
- **El smoke en vivo encontró un hueco del producto que el plan no tenía**: un `plugin_call` demasiado
  grande **no se podía contestar legiblemente**. El buffer del bridge salta a mitad de la subida, el
  host escribe 413 y cierra mientras el navegador aún envía, y `fetch` reporta conexión rota sin llegar
  a leer el estado. El `400 bad request` → `413 too_large` de la task 1 es correcto y no suficiente: el
  error con nombre lo da ahora el panel, midiendo el cuerpo antes de enviarlo. **`fs.write` topa cerca
  de 250 KB de bytes reales** (un byte cuesta ~4 caracteres como entero JSON).
- **Bloqueo real y pequeño**: el test node de `ctx.local` que el plan pedía no puede existir —
  `plugin_api.js` no es importable fuera del navegador. Lo cubre la sonda, comprobación 1.
- **La comprobación en negativo salió mejor de lo previsto y destapó una trampa mía.** El plan
  predecía que sólo 2 de 19 podían fallar contra el código viejo (razonando que `ctx.capability` es un
  Proxy genérico); cayeron **16**, porque con el `dev_server` viejo las llamadas se rechazan de verdad.
  Y enseñó una comprobación que pasaba en vacío: "el ref es distinto del primero" es cierto también
  cuando no se acuñó ninguno. Ahora afirma el ref exacto. También: retroceder `host/tools/fixtures`
  **es la trampa de s81** — el fixture es instrumento de la sonda, no producto.
- **Lo que sólo se ve en vivo, y se vio** (35/35): un datagrama real entrando y saliendo por sockets
  reales; `busy` al segundo bind unicast y multicast compartido; TCP contra un servidor local con los
  bytes afirmados **en el lado lejano**; un puerto cerrado dando `closed` con motivo; ficheros escritos
  y releídos byte a byte, incluido uno de 200 KB que llega en 4 trozos numerados sin hueco y
  **reensambla exacto**; `too_large` a los 5 MB; `cmd /c echo` con su vida entera y un programa
  inexistente que aun así reporta salida; **un hijo `cmd /c pause` vivo y muerto al desactivar el
  plugin**; la puerta de loopback (`udp` 200, `fs` y `process` 403 desde la LAN); y **dos paneles**, con
  el de LAN sabiendo que no está en cabina y sin oír los datagramas del dock.
- **Límite honesto anotado en el smoke**: el camino de la gracia de presencia comparte el mismo
  `release` que desactivar, pero **no se ejercita por separado** — el dock no se puede cerrar desde CDP
  y `process` es solo-cabina, así que el panel de LAN no puede lanzar nada.
- **Nota de cierre**: OBS cerrado limpio, plugin de prueba archivado en
  `.archive/deploy-backups/2026-08-07-plugins-phase5/` junto a los archivos que sustituyó el despliegue,
  `enabled_plugins` en `[]`.

### 2026-08-06 — Sesión 87: auditoría de la fase 5 del sistema de plugins (10 huecos), spec revisado, y un crash vivo arreglado

Sin ejecución de fase: la sesión fue gap-check del spec contra el código de la fase 4 (`ae9a2eb`),
tres decisiones del usuario, un arreglo fuera de fase (`a39e42b`) y la revisión `[s87]` del spec.

- **El hueco más grave no era de la fase 5: era un crash vivo, y se probó antes de arreglarlo.**
  `dump()` de nlohmann viene en `error_handler_t::strict` y lanza `type_error 316` ante UTF-8
  inválido; los tres bordes que salen del proceso (eventos del core `bridge_events.cpp`,
  `push_plugin_event` y la respuesta de `plugin_call`) corren en el hilo Qt dentro de un lambda
  encolado, **sin nadie que capture**, o sea `std::terminate`. Test `REQUIRE_THROWS` escrito primero y
  **visto pasar contra el código anterior**. El camino más fácil de alcanzar no era ninguna capacidad
  nueva sino un `cue_error` con un nombre de fichero en la codificación local; la segunda, una
  respuesta HTTP binaria por la capacidad `http` de s86. Arreglado con `dump_for_wire`
  (`error_handler_t::replace`) y los tres sitios pasando por él.
- **`serial` no tiene con qué construirse**: las obs-deps de Qt6 no traen Qt6SerialPort y el plugin
  enlaza solo `Widgets Core Gui Network` (`host/CMakeLists.txt:110,176`). Queda Win32 crudo o
  dependencia nueva en las deps. **Decisión del usuario: sale a una fase 5b propia.**
- **El despacho de capacidades corre en el hilo Qt** (`bridge_server.cpp:258`), no solo la entrega. Las
  cuatro de la fase 4 lo cumplen por construcción; `tcp.connect`, `fs.read`, `serial.open` y
  `process.spawn` congelarían la UI de OBS. **Decisión del usuario**: síncronas solo `fs.list`,
  `udp.send`, `tcp.write` y `process.kill`; el resto devuelve manejador y contesta por evento.
- **"El socket UDP existe en OSC, falta exponerlo" era falso en las dos mitades**: `OscSender::send`
  resuelve un `dest_id` del show, que un plugin no tiene (mismo problema que obligó a `send_raw` en
  `http`), y `RealOscSender` crea el `QUdpSocket` en la pila por envío y **sin bind**, así que no puede
  escuchar. `udp` cuesta como `tcp`.
- **`push_plugin_event` no pasa por el throttle** que sí tienen los eventos del core
  (`bridge_server.cpp:502` vs `:532`). La corrección s84 lo sacó del Log, que era necesario y no
  suficiente: cada evento es invoke encolado + write + flush en el hilo Qt. Política `[PENDIENTE]`.
- **Otros cinco huecos anotados**: sin vocabulario de errores ni regla para un recurso exclusivo con
  dos dueños; `ctx` no puede saber si está en cabina (`IS_LOCAL` existe solo para la UI, `app.js:76`),
  así que el mismo plugin funciona o no según dónde se abrió el panel; el tope de 1 MB de petición da
  400 + desconexión en vez de error de capacidad y no hay tope de bajada; la gracia de presencia mata
  los procesos hijos al cerrar el dock; y los caminos reales caen fuera del target de tests, igual que
  los `real_*` de s86.
- **Decisión del usuario sobre payload binario**: array de enteros, como ya hace
  `midi_capability.cpp:58`. `dump_for_wire` es la red por debajo, no el transporte.
- **Dato para no volver a leerlo mal**: `plugin_capability_needs_loopback` **ya nombra `udp` y `tcp`**
  desde la fase 4 (`bridge_routes.cpp:131-132`), o sea que la fase 5 no toca esa lista; la decisión de
  seguridad estaba tomada. Consecuencia afirmada a conciencia en el spec: cualquiera en la LAN con el
  token puede hacer que la máquina de cabina emita UDP arbitrario.
- **Baselines**: host **1526 assertions en 376 test cases** (era 1521/374 en s86); core y UI intactos.
  `spectra-obs.dll` compila con el cambio; las dos líneas de `bridge_server.cpp` que ningún test
  alcanza quedan construidas pero **no ejercitadas en vivo** — se engancha al smoke de la fase 5.
- **Spec revisado**: `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`, de 512 a 662
  líneas, 18 marcas `[s87]`, tabla de revisión con los 10 huecos y tabla de las 3 decisiones. Cuatro
  `[PENDIENTE]` explícitos en vez de rellenar: forma de la consulta de alcance desde `ctx`, política de
  tasa de `plugin_event`, qué hace `reload_plugin` con un proceso vivo, y los huérfanos si OBS cae.

