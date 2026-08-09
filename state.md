---
created: 2026-07-01
last_updated: 2026-08-09 (sesión 91)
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
- Baselines s91: host **2250 assertions en 484 test cases** (era 2228/480 en s90); core **916/246**;
  UI **220 tests en 29 archivos** (sin cambio: `plugin_api.js` no es importable en Node, ver abajo).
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
- [ ] **Selección múltiple en la lista de cues** (dejado fuera del slice de UX en s78; el spec decía
  "queda como TODO propio" y nunca llegó aquí, detectado al auditar el spec en s81). Hoy la selección
  *es* el playhead, una sola cue (`app.js:581`). Shift/ctrl-click toca el modelo de selección entero y
  todo lo que lee el playhead; su valor va más allá del color y merece diseñarse por sí misma. Sin plan
  ni código: abrir con brainstorming
- [ ] **El `Dropdown` no tiene búsqueda por escritura** (teclear "n" para saltar a la primera opción que
  empiece por n), única capacidad del `<select>` nativo que la migración de s81 no replica. Afecta sobre
  todo a las listas largas: cues (`cueOptions`) y objetos de OBS. Límite conocido y aceptado al migrar;
  retomar si estorba en uso real
- [x] **Migrar los selects nativos a `dropdown.js` — HECHO s81** (TODO abierto desde s33). Fueron **9**,
  no los 5 que inventarió el spec: los 4 de `feedback.js` no estaban en la auditoría de s78. Cero
  `<select>` en toda la UI, verificado por grep y por la sonda
- [ ] **Smoke en vivo de `serial` (fase 5b) — PENDIENTE desde s89**, la única cobertura prevista de
  `real_serial_port.cpp`, que hoy está **construido y sin ejecutar ni una vez** (~300 líneas de Win32:
  `CreateFile` overlapped, DCB, `COMMTIMEOUTS`, hilo lector, enumeración por registro + SetupAPI).
  El usuario estaba en remoto en s89 y no podía instalar drivers ni enchufar hardware. Plan:
  **com0com** (par de puertos virtuales enlazados, el papel que hizo loopMIDI en s75) para datos reales
  en las dos direcciones, y el **COM3 real de la máquina** (`Intel(R) Active Management Technology -
  SOL (COM3)`, presente y OK) para `list` y para provocar `busy` al segundo `open`. Comprobar también:
  el `timeout` de escritura con control de flujo, el cierre al desactivar el plugin, y el 403 de LAN
  (`serial` es solo-cabina por la allow-list de `bridge_routes.cpp:127`)
- [ ] **Mantenimiento de `state.md`: ~1270 líneas, objetivo 300** (s90). Todo agosto (s78-s90) sigue
  en History sin archivar; julio ya está en `.archive/state-history-2026-07.md`. Mover s78-s86 a
  `.archive/state-history-2026-08.md` cuando estorbe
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
- [ ] **Familia action/integration restante de QLab** (`investigacion-hallazgos-3.md` §E/F, solapa
  §7/Plan 4): Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo. Paraguas, sin priorizar
- [ ] **Multi-surface — IDEA PARADA** (`investigacion-hallazgos-3.md` §D): mismo vídeo en N geometrías
  independientes. Viable pero rompe "1 cue = 1 geometría" y es de nicho. Retomar solo ante necesidad
  real (decisión s62). **Multi-device DESCARTADO** (OBS ya es la capa de salida)

### Cerrado (detalle en History / `.archive/state-history-2026-07.md`)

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

### 2026-08-05 — Sesión 86: FASE 4 del sistema de plugins EJECUTADA (14 tasks, 15 commits), sonda 16/16 y smoke en vivo 20/20

Plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase4.md`, commits `cab5cf7`…`17b3c52`.
Registro de capacidades, `plugin_call`, `push_plugin_event` por cliente, y `store`/`obs`/`midi`/`http`.

- **El gap-check previo al plan cambió el tamaño de la fase en dos puntos, y los decidió el usuario.**
  (a) **`midi.listen` no existía ni a medias**: `real_trigger_input.cpp:82` hacía
  `ignoreTypes(true,true,true)` y todo pasaba por `parse_midi` a un `InboundMessage`, o sea **cero
  bytes crudos en el camino**; el catálogo del spec lo daba por hecho. Entra en la fase (tap nuevo en
  el seam). (b) **`http` no cabía en el seam**: `send(dest_id, HttpCall, cue_id)` resuelve un destino
  del show y es fire-and-forget, sin status ni cuerpo. Se amplía el seam existente en vez de montar un
  QNAM aparte, que dejaría dos rutas HTTP en el host.
- **La segunda pasada de auditoría — la pidió el usuario, "busca huecos en el plan" — encontró dos
  fallos que habrían pasado los tests Y el smoke.** Ambos se manifestarían como un plugin que deja de
  recibir sin decir nada:
  1. **La reconexión del `EventSource` habría cerrado todo lo del panel.** El plan ataba el `release`
     al `disconnected` del socket, y el stream se reconecta solo (`app.js:1032` trata `onOpen` como
     "initial connect AND reconnect"). Un corte de un segundo cerraba los recursos de todos sus
     plugins con los `ref` aún vivos en el JS y nada que los reabriera.
  2. **Un recurso podía nacer sin desconexión que lo liberase.** `app.js:1027-1031` activa los plugins
     **antes** de `connectEvents`, deliberadamente: un `midi.listen` en `activate` se registra para un
     cliente sin socket, y sin gracia nunca habría tenido una desconexión que lo cerrara.
  Los dos los tapa `ClientPresence` (módulo puro, reloj inyectado, 6 tests): la presencia se mide por
  **tiempo**, no por flanco, con 15 s de gracia. Verificado en vivo: `__smokeEarlyRef` = `smoke-plugin#1`.
- **Tercer hueco: la ruta de errores tenía un agujero y mi propio comentario mentía sobre él.**
  `createEventRouter` capturaba el throw del manejador con un `catch` que decía "reported by the
  caller", y ningún llamante lo reportaba; y una llamada fallida sólo lanzaba al plugin, de modo que
  un plugin que no capture dejaba una promesa rechazada invisible. Ahora `onHandlerError` es
  obligatorio y sin defecto, e `invoke` reporta al Log **y** lanza.
- **La sonda destapó un bug real que la revisión no vio**: `capability.close({ref})` mete el ref en
  `args`, pero el host lo lee del sobre (`body["ref"]`), así que **`close` no cerraba nada**. Arreglado
  en el punto donde nace el sobre (`existingRef`, `plugin_calls.mjs`), con la regla escrita: una
  llamada o **abre** un recurso (pasa manejador, ref nuevo) o **direcciona** uno suyo (`{ref}`).
- **La comprobación en negativo destapó una sonda que medía el fixture**: "the plugin has
  ctx.capability" comprobaba `typeof window.__probeRun`, que lo define el propio fixture, así que
  pasaba con el código viejo. Reescrita contra estado del producto. Ahora caen **12 de 16** y las 4 que
  pasan son trivialmente ciertas sin plugins.
- **Trampa nueva del arnés: una coma dentro del nombre de un `TEST_CASE` parte el filtro de Catch2**,
  que contesta "No test cases matched" por cada mitad — el mismo falso verde que los tags. Hay que
  escaparla (`\,`) o correr la suite entera. Anotada en Tests.
- **Dato que corrige una nota general del proyecto**: `test_midi_parse.cpp` **sí** lleva tags
  (`"[trigger][osc]"`), así que "los TEST_CASE del proyecto no llevan tags" es cierto en general pero
  no universal.
- **Tres fallos del smoke que eran del arnés, no del producto**: dos por aritmética (el fixture abre un
  listener en `activate` **además** del explícito, así que una nota son dos entregas por panel, que es
  el producto siendo correcto) y uno por una espera fija de 2 s frente a QNAM, que tarda más en
  rendirse contra un puerto cerrado. Ahora se sondea con tope en vez de dormir.
- **Lo que sólo se ve en vivo, y se vio**: `store` escribiendo `data.json` **de verdad** en la carpeta
  del plugin (offline vive en memoria del `dev_server`); `obs.enumerate` devolviendo las escenas reales
  de la sesión; una **nota MIDI real** por loopMIDI llegando al plugin con sus bytes exactos;
  `http.request` contra un receptor local (200 con cuerpo) y contra un puerto cerrado
  (`status 0` + `Connection refused`); la puerta de loopback contra el bridge real (**`store` 200 desde
  la LAN, `fs` 403**); y **dos paneles** con ids distintos recibiendo cada uno lo suyo y sólo lo suyo,
  con el del dock intacto tras cerrarse el otro y agotarse la gracia.
- **Límite honesto anotado en el propio smoke**: `obs.set_scene` sólo se afirma como **aceptado**. No
  hay lectura de vuelta — `enumerate` no devuelve la escena de programa — y el setter va encolado al
  hilo UI de OBS (`obs_queue_task(..., false)`), así que afirmar el cambio en el mismo instante mediría
  el reloj.
- **Baselines**: host **1521 assertions en 374 test cases** (1362/341), UI **220 tests en 29 archivos**
  (211/28), core 916/246 intacto.
- **Verificación extra al cierre, y no era ceremonia: los tres archivos `real_*` que la fase tocó
  (`real_http_sender`, `real_midi_sender`, `real_trigger_input`) NO entran en el target de tests ni los
  alcanza una sonda offline** (el `dev_server` usa los fakes), y el smoke no cubría lo que ya existía
  en ellos. `tools/debug/smoke_phase4_regressions.py`, **11/11**: `midi.send` da la vuelta completa por
  loopMIDI (salida real → entrada real → plugin), una nota real **sigue disparando su trigger** tras
  reescribir el callback y su puntero `user`, y una cue `http` contra un puerto cerrado **sigue
  reportando su error con el texto exacto de s75** (`http GET http://127.0.0.1:1/ -> Connection
  refused`). Ninguna de las tres estaba verificada al dar la fase por hecha.
- **Y esa verificación destapó una comprobación que pasaba en vacío, en el smoke de la fase**: contar
  `.log-row` **sin abrir la pestaña Log** da 0 pase lo que pase, porque esas filas no existen si la
  pestaña no está renderizada. Ahora se abre la pestaña, se afirma que el Log **está pintando filas** y
  que ninguna es un evento de capacidad. Smoke de la fase reejecutado: **21/21**. Misma familia que la
  trampa de s81 (afirmar presencia en vez de valor).
- **Nota de cierre**: OBS cerrado limpio, plugin de prueba archivado en
  `.archive/deploy-backups/2026-08-05-plugins-phase4/` junto a los archivos que sustituyó el despliegue,
  `enabled_plugins` en `[]`.

### 2026-08-04 — Sesión 85: FASE 3 del sistema de plugins EJECUTADA (12 tasks, 13 commits), smoke en vivo 15/15 con dos paneles

Plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase3.md`, commits `3b08a34`…`d7e5e9f` más el
smoke. Huecos de UI, pantalla de plugins, modo seguro y `plugins_changed`.

- **La auditoría del propio plan (tras escribirlo) evitó dejar el panel muerto cuatro tasks.** Al mudar
  `resolveBottomTab` a `panel_tabs.mjs`, `app.js:21` seguía importándolo de `layout.mjs`, y un import
  que no resuelve tira el módulo entero: de la task 3 a la 8 no habría panel que sondear, y las
  verificaciones intermedias (`node --test`, `node --check`) no lo habrían destapado porque ninguna
  resuelve imports. Otros cuatro: **no existe la variable CSS `--error`** que el plan daba por buena
  (la paleta tiene `--broken`); los dos componentes nuevos tenían `setStrings` y **nadie lo llamaba**,
  o sea el aviso de vista rota saldría vacío; el `git stash` de la comprobación en negativo sobraba y
  habría fallado por archivo sin trackear; y el `draw()` tras `plugins_changed` **no es redundante**
  porque `applyEvent` acaba en `default: return` y nunca llama a `notify()`.
- **Dos defectos reales los destaparon las sondas, no la revisión de código.**
  (a) **`activate` no era reentrante**: la guarda `active.has(id)` está antes del `await import(...)`,
  así que la llamada directa de `setPluginEnabled` y la que dispara `plugins_changed` pasaban las dos y
  activaban el plugin **dos veces**. Lo vio `probe_plugin_host` en cuanto el evento empezó a circular.
  Arreglado serializando por id, con la recarga como unidad: una sincronización entre su desactivar y
  su activar arrancaría una segunda instancia.
  (b) **El boundary colgaba la página** en el camino de `componentDidCatch` — el repintado que programa
  la propia captura corría antes de que `setState` fuera visible, se volvía a renderizar el hijo que
  revienta y se reentraba en la misma captura. El fallo se anota ahora en un campo llano y el reporte
  al Log se difiere: repintar el panel entero mientras Preact desenreda un árbol con error es
  renderizado reentrante.
- **Caí en el riesgo que el propio plan advertía**: hice la comprobación en negativo con el arreglo del
  boundary **sin commitear**, y `git checkout HEAD -- host/data/ui` se lo llevó. Recuperado a mano. La
  regla que el plan ya traía escrita —verificar `git status` limpio en esa ruta antes de retroceder— es
  exactamente lo que no apliqué.
- **`probe_inspector_bottom.py`: mi diagnóstico inicial era erróneo y se corrigió en la misma sesión.**
  Dije "caduca desde s78, verificado que falla igual contra el código anterior". Esa verificación **no
  probaba nada**: la sonda no arranca su propio `dev_server` —lo espera ya corriendo, sin decirlo— así
  que corrió sin servidor en los dos lados y por eso daba todo en falso. Arreglado en el cierre de la
  sesión: arranca el suyo. Caduca sí estaba, además, pero por otra cosa: usaba la pestaña **Buses**,
  que s78 se llevó del panel inferior. Ahora usa una pestaña de plugin, incondicional como lo era
  aquella, y de paso cubre que un panel de plugin no se cierre al seleccionar otra cue. **PASS true.**
- **Sonda nueva `probe_plugins_screen.py`: 24/24.** Comprobación en negativo contra `37ebc8e`
  retrocediendo solo `host/data/ui`: **caen 17 de 24**, y las 7 que pasan son las que deben (el panel
  sigue vivo, y las de "la pestaña ya no está" se cumplen trivialmente cuando nunca hubo pestaña).
- **Smoke en vivo `smoke_plugins_phase3.py`: 15/15, cero excepciones a nivel de protocolo.** Lo que solo
  se ve ahí: la recarga en caliente contra el caché del CEF (editado el `main.mjs` **instalado**), la
  reactivación sola al recargar el panel desde `enabled_plugins`, y **el escenario de dos paneles** —
  un Chrome headless contra la URL de LAN del mismo bridge ve aparecer y desaparecer la pestaña sin que
  nadie toque nada en él, y su interruptor sale deshabilitado con el texto de cabina.
- **Dos fallos del smoke que eran del arnés, no del producto**: `SERVER` apuntaba a `:9333`, que es el
  puerto CDP y no el del `dev_server` (`:8765`); y esperar `tr.cue` como señal de arranque cuelga contra
  una instalación real con la obra vacía — la señal buena es el transporte.
- **Baselines**: UI **211 tests en 28 archivos** (201/27), host **1362 assertions en 341 casos**
  (1359/339), core 916/246 intacto.
- **Cierre de la sesión: tres arreglos de arnés, no de producto.** (1) `negcheck.py`, que hace la
  comprobación en negativo y se niega a empezar con la ruta sucia — la regla estaba escrita en el plan
  y aun así la incumplí, así que ahora es una guarda y no un recordatorio. (2) Watchdog en las
  evaluaciones CDP: el bucle del boundary se manifestaba como **cuelgue**, que es peor que un FAIL
  porque no dice nada. (3) `probe_inspector_bottom.py` reparado.
- **Una comprobación explícita de la reentrancia se intentó y se descartó**: pasaba con y sin el
  arreglo, o sea no medía nada. Validado quitando la serialización a mano: lo que se pone rojo,
  determinista, es la comprobación 2 de `probe_plugin_host` ("activate ran once"), porque la carrera
  ocurre ya en el primer enable. Anotado ahí mismo para que nadie la "mejore" quitándola.
- **Nota de cierre**: OBS cerrado limpio, plugins de prueba borrados, `enabled_plugins` de vuelta a `[]`.
  Backups del despliegue en `.archive/deploy-backups/2026-08-04-plugins-phase3/` (13 archivos; los tres
  nuevos no generan `.bak` y hay que copiarlos a mano o el panel instalado no arranca).

### 2026-08-04 — Sesión 84: auditoría del spec de plugins (7 correcciones) y FASE 2 EJECUTADA (11 tasks, 10 commits)

Plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase2.md`, commits `9910132`…`5282d1f`.

- **La auditoría del spec destapó cuatro huecos de diseño, no solo citas envejecidas.** El de más
  alcance: **el spec entero estaba escrito como si hubiera un solo panel abierto**. El bridge sirve a
  la LAN desde s69 y mantiene una lista de clientes SSE (`bridge_server.h:98`), así que el dock y una
  tablet pueden convivir; con los recursos nativos etiquetados solo por id de plugin, desactivar desde
  un panel cerraría el socket que usa el otro, y `plugin_event` difundido llevaría el flujo UDP de un
  plugin a paneles que no lo activaron. Corregido a (cliente, plugin) + evento `plugins_changed`.
- **Los Action Buttons no podían ser la superficie de invocación que el spec daba por hecha.**
  `ButtonSlot` (`show.h:129-136`) solo tiene `cue_ref` y una cue desligada: no hay destino de tipo
  comando, y añadirlo es cambiar el esquema del show file. Y **contradecía la regla de persistencia
  del propio spec** —un botón guardado apuntando a `<plugin>:<comando>` mete en la obra una
  dependencia del software instalado—, que es el argumento que ese mismo documento usa dos secciones
  antes para no escribir los bindings declarados en el show. Retirados.
- **`plugin_event` por el store habría inundado el Log**: `logEntry` registra todo tipo no filtrado y
  `appendLog` hace `notify()`, o sea repintado. Un `udp.listen` a 100 datagramas/s daría 100
  repintados por segundo y vaciaría el buffer de 200 en dos segundos. Mismo problema que obligó a
  filtrar `cue_progress` en s80. Ahora no pasa por el store; en el Log solo entra `plugin_error`.
- **Modo seguro con dos mecanismos para una cosa** (parámetro de URL y marca en `settings.json`):
  todo el JS de plugin corre en el panel, así que el host no tiene nada que evitar al escanear. Queda
  solo el parámetro de URL, que además no deja la pregunta de quién limpia la marca si el panel muere.
- **Defecto vivo de la fase 1 encontrado al planificar: `entrypoint` no se validaba como ruta.**
  `parse_plugin_manifest` aceptaba cualquier cadena y el escaneo solo comprobaba que el fichero
  existiera, así que `"entrypoint": "../../settings.json"` daba `loadable: true`; el panel habría
  pedido una ruta que **el navegador normaliza antes de enviarla**, de modo que la guarda de
  confinamiento del servidor nunca vería el `..`. Es exactamente el límite honesto que se anotó en la
  verificación de s83. Cerrado en el manifiesto (task 1) y **verificado en vivo**: el bridge lo lista
  con el motivo.
- **Fase 2 ejecutada inline**: 11 tasks, cada test visto fallar antes de implementar. UI **201 tests
  en 27 archivos** (baseline 179/25), host **1359 assertions en 339 casos** (1348/337), core 916/246
  intacto.
- **Sonda nueva `probe_plugin_host.py`, PROBE OK 11/11 a la primera.** Acciona el ciclo de vida por
  `import('/app.js')`, que devuelve la instancia ya cargada del panel. **Comprobación en negativo**
  contra `db564ab` retrocediendo solo `host/data/ui`: caen 8 de 11 y las 3 que pasan son las que deben
  pasar sin plugins. `probe_log.py` sigue en verde: el cableado de `onEvent` no rompió nada.
- **Smoke en vivo 9/9 + 6/6, cero excepciones a nivel de protocolo.** Lo que solo se ve en vivo: la
  **recarga en caliente contra el caché del CEF** (editado el `main.mjs` instalado, `reloadPlugin`, y
  el toast dijo el texto nuevo) y la **reactivación sola al recargar el panel** desde
  `enabled_plugins`, que offline no se ve porque el `dev_server` reinicia su estado.
- **Dos fallos del smoke que eran de la sonda, no del producto**: afirmar el texto de un toast tras
  una recarga mide el reloj, porque un aviso `info` se autolimpia a los 3 s (`store.js:54`); y leer
  `window.__x` sin `|| 0` hace que la comprobación en negativo reviente con `TypeError` en vez de
  listar los FAIL. Ambas anotadas en la sección de sondas.
- **Nota de cierre**: OBS cerrado limpiamente, plugins de prueba borrados, `enabled_plugins` de vuelta
  a `[]`. Backups del despliegue en `.archive/deploy-backups/2026-08-04-plugin-host/`; respaldo del
  spec previo a la auditoría en `.backups/`.

### 2026-08-03/04 — Sesión 83: sistema de plugins — spec, plan y FASE 1 EJECUTADA (7 tasks, 7 commits)

Tres entregas: auditoría del análisis de s71, spec nuevo, y la fase 1 construida y verificada en vivo.

- **El análisis de extensibilidad de s71 había envejecido en el punto que más manda: el alcance.**
  Auditado contra el código en `26da3a4`, 7 correcciones marcadas `[s83]` en el propio documento, con
  tabla de revisión al principio. La de fondo: el spec cerraba diciendo que el runtime bidireccional
  MIDI/OSC/HTTP era "la única pieza nativa del v1", y **se construyó entero entre s72 y s75**. Otras:
  `control-surface` ya está hecho host-side (feedback s74) y sube de diferido a candidato; el MIDI
  learn (`bridge_commands.cpp:563-571`) no estaba contemplado; no existe un cue-type genérico de
  integración (son tres, registrados a mano); `AppSettings` descartaba claves desconocidas; los tres
  huecos de `ui-surface` identificados y el slice de UX imponiendo reglas de estilo que el análisis no
  conocía; `media`/`theme`/`language-pack` recolocados; la mitad "bridge" de la documentación ya
  escrita (s76).
- **Corrección de marco del usuario a mitad del brainstorming**: mis dos primeras decisiones estaban
  argumentadas por coste ("menos trabajo", "cubre el caso común"), que es razonamiento de MVP. Se
  retiraron y se reinició. Recortar exige argumento técnico, nunca esfuerzo.
- **Obsidian consultado en su documentación oficial, a petición del usuario.** Todo JS, sin ABI;
  `manifest.json` + entrypoint por carpeta; `onload`/`onunload` con **registro auto-revertible**;
  `data.json` por plugin; sin sandbox; y su techo alto viene de Electron, porque un plugin puede
  `require` módulos de Node. **La asimetría que decidió el diseño**: el panel de spectra es CEF sin
  Node, así que copiar el modelo tal cual daría un sistema más pobre que el suyo. De ahí las
  **capacidades del host**. Y eso desmontó mi propio argumento anterior: Art-Net desde JS no necesita
  C++ por protocolo, necesita una primitiva UDP.
- **Gap-check del spec antes de planificar: 5 huecos.** Los tres que habrían roto la ejecución:
  (a) los eventos de capacidad **no pueden ir por el `EventBus`**, que dispara en el hilo del motor
  (`bridge_server.cpp:91-93`) y cuyo `sse_frame` toma un `spectra::Event` — se añadió un
  `push_plugin_event` host-side; (b) la capacidad `media` era **redundante y su justificación falsa**
  (el panel ya decodifica con WebAudio, `waveform_data.js:29-38`), eliminada; (c) **el agujero de LAN**:
  sin tocar `command_needs_loopback`, cualquiera en la red podría pedir `plugin_call` con
  `process.spawn`. Más: la guarda de path traversal ya existía (`bridge_routes.cpp:55-65`) y se
  reutiliza, y los plugins deben importar Preact de `/vendor/` o habría dos instancias.
- **Dos gap-checks del plan: 4 + 4 huecos.** Bloqueantes: añadir el `.cpp` a CMake antes de que exista
  falla en configuración, no en compilación, así que el RED nunca llegaría; el filtro `[plugin]` de
  Catch2 **no casa con nada** porque ningún `TEST_CASE` del proyecto lleva tags, y Catch2 responde "No
  test cases matched", que se lee como verde. Y me había inventado la forma de `BridgeServer`: no tiene
  settings **por diseño** (`bridge_server.h:48-49`), todo entra por `std::function` inyectadas.
  El hallazgo de fondo: **la puerta por capacidad estaba escrita como deny-list y falla abierta** —
  invertida a allow-list, con tres casos de test (vacío, typo, mayúscula).
- **Fase 1 ejecutada inline**: 7 tasks TDD, 7 commits, cada test visto fallar antes de implementar.
  Host **1348 assertions en 337 test cases** (baseline 1243/314). Core 916/246 intacto.
- **Verificación en vivo contra OBS real** (la Task 6 no tiene cobertura automática: `bridge_server.cpp`
  solo entra en el target con Qt): carpeta creada al cargar; plugin válido listado; `enable_plugin`
  persiste en `settings.json`; manifiesto roto **sigue listado con su motivo**; asset servido; tres
  intentos de escape a 404. Y **la puerta probada desde la IP de LAN de la propia máquina**:
  `enable_plugin` 403, `plugin_call`+`process` 403, `plugin_call`+`udp` pasa y llega al despacho (que
  es de la fase 4), `go` sigue funcionando.
- **Límite honesto de esa verificación**: el 404 de los `../` en vivo **no prueba que actuara la
  guarda**, porque el cliente HTTP puede normalizar la ruta antes de enviarla. Lo que sí lo prueba es
  el test unitario de `resolve_plugin_asset`, que recibe la ruta sin normalizar.
- **Nota de cierre**: OBS cerrado limpiamente; plugin de prueba desactivado y su carpeta borrada;
  `enabled_plugins` de vuelta a vacío.

### 2026-08-02 — Sesión 82: auditoría de `state.md` contra el código — 2 desviaciones corregidas

Sin código tocado. Comprobación de los TODOs abiertos contra el árbol en `c59bab8`.

- **Un TODO llevaba abierto cuatro sesiones estando hecho**: "inspector sobrecargado + diálogo de
  configuración global" (petición s78) lo cerraron los planes 2 y 3 del propio slice de UX, en la
  misma s78. `layout.mjs:13` tiene las 5 secciones del inspector y `resolveBottomTab`
  (`layout.mjs:77`) solo devuelve inspector/timeline/waveform/warp. La cita del TODO apuntaba a
  `layout.mjs:59`, línea que ya no existe: la referencia envejeció con el archivo y nadie la releyó.
- **El TODO de hex fijos subestimaba el alcance**, tercera vez en dos sesiones que pasa lo mismo (5
  `<select>` que eran 9 y 4 glifos que eran 17, ambos en s81): inventariaba 7 sitios y hay al menos 15
  reglas en 8 zonas. Ampliado, y anotado que **el recuento sigue sin ser definitivo** porque el grep de
  s82 solo buscaba los hexes ya listados.
- **Verificado que sí se sostiene**: UI **179/179 en 25 archivos**; **cero `<select>` reales** (los 7
  hits del grep son comentarios "never a native `<select>`", incluido el de `styles.css:327`);
  `.ac-num` en `var(--dim)` y `.ac-row:hover` en `var(--row)`, como afirma el arreglo de contraste de
  s81; thumbnails de vídeo y peaks precomputados sin una sola aparición fuera de `state.md`, así que
  ese TODO es correcto.
- **Mantenimiento hecho en la misma sesión**: `state.md` estaba en ~1500 líneas contra el objetivo de
  <300 de su propia regla. Las 18 entradas de julio (s77 a s62, incluidas las tres de la s62) se
  movieron a `.archive/state-history-2026-07.md`; quedan en History las s78-s82. **708 líneas**, y las
  cabeceras cuadran: 65 + 18 = 83 en el archivo. Respaldo previo de ambos archivos en `.backups/`.
- **El propio archivo llevaba el título mal**: decía "sesiones 1-33" cuando ya contenía hasta la 61,
  y no registraba el movimiento de las s39-61 del 2026-07-26. Corregido, y anotado allí que **el
  archivo no está en orden cronológico**: las s1-38 ascendentes y cada bloque posterior añadido al
  final tal cual venía de state.md, o sea descendente (61→39, luego 77→62).

### 2026-08-02 — Sesión 81 (cont.): capa de consistencia (plan 7 de 7) — EJECUTADO, smoke en vivo 8/8. SLICE DE UX CERRADO

Plan `docs/superpowers/plans/2026-08-02-spectra-ux-consistency.md`, 10 tasks, 9 commits
(`165464a`…`7c61e74`). Secciones 6, 10, 11 y 12 del spec. Solo cliente, sin recompilar el dll.

- **Auditoría del spec antes de escribir el plan, a petición del usuario: 8 huecos.** Los dos de
  fondo eran subestimaciones de alcance del mismo tipo que el recuento de `<select>` de la fase
  anterior: §10 listaba **4 sitios de glifos y hay 17 solo para "eliminar"**, con **tres grafías**
  (`✕` en 9, ASCII `x` en 6, `×` en 2). La auditoría de origen (s78) recorrió la lista de cues y el
  inspector, nunca los seis paneles globales. **Decisión del usuario: entra el inventario completo**,
  porque migrar 4 de 17 dejaría conviviendo SVG con tres grafías, peor que el punto de partida.
  Otros: el playhead de contorno y los valores de §11 seguían marcados como pendientes cuando ya
  estaban resueltos; la sección de Verificación predecía tocar `action_buttons.test.mjs` y
  `cue_icons.test.mjs`, y no hizo falta ninguna; §7 decía que `dropdown.js` "no tiene `tabIndex`",
  cierto e irrelevante porque `.dd-btn` ya es un `<button>`. El spec lleva ahora una tabla de Estado
  de ejecución y las correcciones marcadas.
- **Contradicción interna resuelta**: §4 crea la columna de estado y §10 manda quitar los glifos.
  Como la 4 se ejecutó antes, sus marcadores nacieron como texto con un comentario que lo justificaba
  (un estado no es un tipo de cue). **Decisión del usuario: también a SVG**; el argumento sigue siendo
  válido y `ui_icons.mjs` es justo el catálogo hermano que faltaba.
- **`ui_icons.mjs`** (5 casos): expone `icon(key, size)` en vez de cadenas fijas como `cue_icons.mjs`,
  porque hacen falta tres tamaños reales (12 en la columna de estado, 14 en botones, 16 con texto). Un
  test afirma que **todo marcador de `rowMarkers` tiene icono**: uno sin él dejaría la celda vacía y la
  fila diría que no pasa nada mientras una cue suena.
- **17 sitios migrados**, más el caret del desplegable y el play/pausa del warp. El `●` de "sin
  guardar" **no** entra: es un indicador, no un control, y está escrito para que no se "arregle" de más.
- **`warp.js` no tenía cadenas ni estaba en el reparto de `setStrings`**, descubierto al añadirle un
  `title`: `S` no existía y habría lanzado `ReferenceError` en cuanto se abriera la pestaña Warp. Se le
  añadió el cableado en vez de quitar el `title`, porque un `title` es texto visible y la regla del
  proyecto es que salga de `strings.json`. También desaparece `title="Remove send"`
  (`inspector.js:355`), que era el único literal de interfaz escrito en un `.js`.
- **§11 medido, no estimado**: `.transport .view-toggle.off` al 45% daba un efectivo `#72757c` =
  **3.41:1** y `.ab-cell.empty` al 50% dejaba el texto en `#50545b` = **2.33:1**, ambos bajo el mínimo
  AA de 4.5. `--dim`, que ya existía, mide 4.61:1 y 5.47:1: **sin variable nueva**.
- **Dos sondas anteriores quedaban invalidadas y se arreglaron en la misma fase**, detectado leyéndolas
  antes de tocar nada: `probe_active_cues.py:122` afirmaba `textContent === '▶'` y
  `probe_corner_pin.py:196-197` los glifos del warp. Ahora identifican el botón por su `title` y por la
  presencia de un `<svg>`.
- **Verificación offline**: UI **179/179 en 25 archivos** (baseline 174/24) más `node --check` sobre los
  22 `.js` de componente, que no entran en la suite. `probe_consistency.py` **PROBE OK a la primera** y
  **verificado que falla** contra el código anterior (`row actions still hidden: hidden/true`). Las
  otras cinco sondas en verde, corridas de una en una.
- **Smoke en vivo 8/8 a la primera, cero excepciones** — el primero del slice que no falló por su
  propio fixture. El punto que importaba: sobre fila coloreada los botones de acción toman `#cba1aa`,
  derivado del color de la cue, en vez del `#8a8f99` global.
- **Despliegue**: 15 archivos de UI, los 15 con hash idéntico; 14 backups **archivados** en
  `.archive/deploy-backups/2026-08-02-consistency/`.
- **Nota de proceso**: la regla CSS de la task 7 acabó dentro del commit de la task 6, por editar
  `styles.css` para las dos antes de commitear. Sin efecto en el resultado; el reparto no es limpio.
- **Nota de cierre**: OBS **cerrado limpiamente**. Las cues de prueba se deshicieron con undo; el show
  quedó vacío y sin marca de modificado.
- **Arreglo posterior, ya cerrando la sesión** (`93e7903`): la auditoría de los propios hallazgos —"¿has
  anotado todo lo que requiere arreglo?"— destapó un defecto que el slice no cubría, el contraste de
  Active Cues en pausa (ver el TODO cerrado). Se arregló, se desplegó y se verificó en el CEF vivo:
  `opacity: 1`, barra `rgb(204,204,51)` y número en `rgb(138,143,153)`. **No se logró una fila pausada
  real** (la cue de prueba nunca llegó a sonar pese a apuntarla al `beep.wav` instalado), así que se
  inyectó la fila para leer los valores computados: eso verifica la hoja desplegada, no la interacción,
  que queda cubierta por `probe_active_cues.py`. **La comprobación en negativo se engañó primero**:
  `git stash` sin ruta guardó la sonda junto al arreglo y pasó por vacío; con
  `git stash push host/data/ui/styles.css` falló como debía. Variante nueva de la trampa ya conocida.

### 2026-08-02 — Sesión 81: foco, teclado del Dropdown y migración de los `<select>` (plan 6 de 7 del slice de UX) — EJECUTADO, smoke en vivo 10/10

Plan `docs/superpowers/plans/2026-08-02-spectra-ux-focus-dropdown.md`, 9 tasks, 8 commits
(`c78086c`…`16b931f`). Solo cliente: sin C++, sin ruta nueva, sin recompilar el dll.

- **El slice pasa de 6 planes a 7.** Decisión del usuario al abrir la fase: las secciones 7-12 del spec
  se parten en dos planes en vez de uno, siguiendo las fases 7 y 8 del orden de implementación. Un plan
  único habrían sido ~20 tasks escritas contra un árbol que la primera mitad ya habría movido, que es
  justo lo que la regla just-in-time del proyecto evita. La sección 9 (cadenas) sí se plegó aquí: son
  literalmente las etiquetas de los arrays de opciones que la migración reescribe.
- **Gap-check del plan a petición del usuario, comprobando cada supuesto contra el código: 4 huecos,
  3 habrían roto la ejecución.**
  (a) **La trampa de foco del diálogo habría envuelto sobre una opción del desplegable**: `modal.js:12`
  empieza el selector por `button`, y un `<button tabindex="-1">` casa con `button`, así que las
  opciones nuevas entrarían en el ciclo de Tab de cualquier diálogo — y `buses.js` y `triggers.js` ya
  pintan desplegables ahí. Resuelto filtrando por `el.tabIndex >= 0`.
  (b) **La sonda apuntaba a un control que no está operable**: Behavior arranca plegada (`layout.mjs:13`)
  y `Section` usa `<details open=...>`, que deja los hijos en el DOM — `querySelector` los encuentra,
  `focus()` no hace nada y `dispatchEvent` funciona igual. Resuelto desplegando la sección y afirmando
  `document.activeElement` tras cada `focus()`.
  (c) **Y al desplegable equivocado**: las cues del fixture de `dev_server` no traen `retrigger`, al
  revés que el bridge real (`show_io.cpp:308`), así que `currentIdx` sería −1 y la comprobación del
  movimiento fallaría. Se apunta a Continue, y el selector deja de ser posicional para buscarse por su
  etiqueta.
  (d) **La migración perdía el valor visible de los campos sin correspondencia**: un `<select>` nativo
  cuyo `value` no casa muestra la primera opción, el `Dropdown` muestra el placeholder. `retrigger` y
  `enum` se defaultan explícitamente.
- **`dropdown_keys.mjs` puro** (9 casos): devuelve `{action, index, preventDefault}`. **`preventDefault`
  se devuelve en vez de deducirse de la acción** porque `Tab` es el único caso que cierra la lista sin
  consumir la tecla — deducirlo habría atrapado el foco dentro del control.
- **El punto que decide si la fase funciona: `stopPropagation`.** `classifyKey` (`key_gate.mjs:11-17`)
  clasifica una flecha sobre un `BUTTON` como `"global"`, y el manejador de `app.js:863` mueve el
  playhead: sin detener la propagación, abrir un desplegable con el teclado habría arrastrado el
  playhead por la lista de cues mientras el usuario recorre las opciones.
- **Patrón combobox**: el foco se queda en el botón y la opción activa se nombra con
  `aria-activedescendant`. Mover el foco a la lista habría peleado con el `pointerdown` de documento que
  cierra al pulsar fuera, y habría debido restituirlo al cerrar.
- **9 `<select>` migrados**, no los 5 del spec: los 4 de `feedback.js` no estaban en la auditoría de
  s78. Cierra el TODO abierto desde s33.
- **La comprobación en negativo destapó un falso positivo de la sonda misma.** Contra el código
  anterior falló en la aserción 2, no en la 1: **Chrome pinta su propio anillo `:focus-visible`**
  (`1px rgb(16,16,16)`), así que "existe un outline" pasaba con y sin la regla nueva. Corregida para
  afirmar el ancho y color exactos (`2px rgb(122, 167, 255)`); entonces sí falla en la aserción 1.
- **Verificación offline**: UI **174/174 en 24 archivos** (baseline 165/23). `probe_focus_dropdown.py`
  **PROBE OK a la primera**, y verificado que falla contra el código anterior. `probe_modal_keys.py`,
  `probe_settings.py` y `probe_inspector_groups.py` siguen en `PROBE OK` (la de inspector falló una vez
  por carrera de puerto al encadenar sondas, no por el producto).
- **Smoke en vivo en el CEF de OBS, 10/10**, cero excepciones a nivel protocolo: anillo de foco en el
  transporte y en el desplegable, flechas que recorren la lista **sin mover el playhead**, End que salta
  al final y desplaza la opción a la vista, Escape que cierra **sin disparar PANIC**, Enter que commitea,
  las etiquetas nuevas ("Restart", "Timeline") y, dentro del diálogo, **cero opciones en el ciclo de Tab**
  (0/3), que es la prueba del arreglo de `focusables`. **El primer intento falló por el fixture del
  smoke, no por el producto**, igual que en s78, s79 y s80: el show estaba vacío y el respaldo de buscar
  un botón "+" no encontró nada; se pasó a crear las cues por `add_cue` del bridge.
- **Despliegue**: 7 archivos de UI, los 7 con hash repo/instalado idéntico. Sin recompilar. Backups de
  lo reemplazado **archivados** en `.archive/deploy-backups/2026-08-02-focus/`.
- **Nota de cierre**: OBS **cerrado limpiamente** (`CloseMainWindow` + `WaitForExit`). Las cues de
  prueba se deshicieron con undo; el show quedó vacío y sin marca de modificado.

### 2026-08-02 — Sesión 80: errores con severidad + pestaña Log (plan 5 de 6 del slice de UX) — EJECUTADO, smoke en vivo 16/16

Plan `docs/superpowers/plans/2026-08-02-spectra-ux-errors-log.md`, 7 tasks, 6 commits
(`fae17f8`…`51dd19b`). Solo cliente: sin C++, sin ruta nueva, sin recompilar el dll.

- **Tres gap-checks del plan antes de ejecutar, a petición del usuario: 11 huecos.** Los dos que
  habrían dolido: (a) la comprobación en negativo de la sonda usaba `git stash`, pero llegado ese
  paso todo está commiteado, así que no habría guardado nada y la sonda habría pasado, leyéndose
  como "detecta la regresión"; (b) faltaba **toda la documentación** — el manual describía el
  sidebar como "two tabs" y el fallo HTTP como "a notice". El tercero, real pero silencioso:
  `probe_sidebar_lists.py` afirma la lista exacta de pestañas y la tercera la rompía, dejando roja
  una sonda que nadie iba a correr hasta la fase siguiente. Otros: `findCue` sin guarda sobre
  `show.lists` (un throw en render desmonta la raíz por el error boundary), `.log-what` sin
  `min-width: 0` (el `text-overflow: ellipsis` no actúa y la línea desborda el sidebar), tres
  pestañas donde cabían dos, `HEAD~4` frágil ante un commit intercalado, y el baseline de tests de
  `state.md` que se quedaba viejo.
- **Módulo puro `log_buffer.mjs`** (9 casos): `logEntry` filtra `cue_progress` y `bus_level` —los dos
  que llegan a decenas por segundo—, marca `cue_error`/`cue_broken` como `error`, y el llamante sella
  la hora, así que los tests son deterministas. `pushLog` recorta a 200 por la izquierda.
- **Toast con severidad**: `notice` pasa de string a `{message, severity}`; `info` se autodestruye a
  los 3 s, `error` espera un descarte manual. El fallo de importación pasa a `error`; el aviso de
  copiado sigue siendo `info`.
- **Pestaña Log**, tercera del sidebar, más reciente arriba y sin autoscroll. La `key` de fila la
  asigna el store con un contador propio, no el módulo puro, para que este siga sin estado.
  **Enganchado en `onEvent`, no en `applyEvent`**: `applyEvent` nunca ve `show_loaded`/`show_edited`
  y recibe desordenados los encolados durante un resync.
- **`_emit_event` en `dev_server`** (dev-only, sin tocar `GENERATION`): inyecta un evento arbitrario
  en el stream SSE. Sin él no se puede ejercitar offline ni el toast de error ni el log.
- **Verificación offline**: UI **165/165 en 23 archivos** (baseline 156/22). `probe_log.py`
  **PROBE OK a la primera**, y verificado que **falla** contra el código anterior
  (`no Log tab: Lists & Sets|Active Cues`), retrocediendo la UI al SHA anotado antes de la task 1.
  `probe_sidebar_lists.py` de nuevo en `PASS` con la pestaña añadida.
- **Smoke en vivo en el CEF de OBS, 16/16**, cero excepciones a nivel protocolo (`obs_listen.py`).
  **Los dos primeros intentos fallaron por el fixture del smoke, no por el producto**, igual que en
  s78 y s79: (a) el `stop_cue` caía sobre una cue que ya había terminado —el beep es corto— así que
  nunca hubo `cue_stopped`; (b) el parámetro de la cue HTTP se llama `destination`, no
  `http_destination` (ese es el *kind* del campo, `http_cue.cpp:53`), de modo que el toast saltaba
  por "unknown destination" y **no** por el fallo de red, que es el caso interesante. Corregidos,
  el error real llegó **a los 4 s** (`http GET http://127.0.0.1:9/nope -> Connection refused`), con
  la cue ya terminada: exactamente lo que justifica que el toast no se autodestruya.
- **Despliegue**: 7 archivos de UI, los 7 con hash repo/instalado idéntico. Sin recompilar. Backups
  de lo reemplazado **archivados** en `.archive/deploy-backups/2026-08-02-log/`.
- **Revisión completa del manual, en la misma sesión** (el hallazgo se anotó como TODO aparte y el
  usuario pidió hacerlo ya): el manual se había quedado atrás en los planes 2, 3 y 4, no solo en el 5.
  6 de las 11 páginas corregidas — el diálogo de configuración no aparecía en ninguna parte y el panel
  inferior seguía documentado con las 6 pestañas globales. Ver el TODO cerrado para el detalle.
- **Atajos de teclado del panel documentados** (`423d10c`), hueco preexistente que salió al revisar: el
  manual solo documentaba los 5 hotkeys de OBS. Los 6 atajos leídos de `app.js:828-870` y, sobre todo,
  **las tres condiciones en que NO se disparan** (campo de texto, diálogo abierto, control activable
  enfocado), que es lo que decide si un operador puede fiarse de la barra espaciadora en directo.
- **Nota de cierre**: OBS **cerrado limpiamente** (`CloseMainWindow` + `WaitForExit`). El show de
  pruebas (cues Smoke Beep / Smoke HTTP y el destino "Smoke Dead") era en memoria y no se guardó.

### 2026-08-01 — Sesión 79: color de cue y estados (plan 4 de 6 del slice de UX) — EJECUTADO, smoke en vivo 9/9

Plan `docs/superpowers/plans/2026-08-01-spectra-ux-cue-color.md`, 11 tasks TDD, 9 commits
(`9c4edec`…`e6509b9`). Única fase del slice que toca C++.

- **Gap-check del plan a petición del usuario, antes de ejecutar: 9 huecos**. Los tres que habrían roto
  la ejecución: (a) el test de la task 2 estaba escrito contra un fixture inexistente (`Fixture f` +
  `f.dispatch`) cuando el idioma real es `EngineFixture` + la función libre `apply_command`; (b) abría un
  segundo `namespace {}` anónimo en `commands.cpp`, que ya tiene uno; (c) la zebra condicionada con
  `[style*="--cue-bg"]`, que deja de casar en silencio si cambia el orden de las propiedades — sustituido
  por una clase `colored`. Dos contradicciones del spec resueltas a favor del código: la regla del número
  en verde **se borra** en vez de renumerarse (es uno de los tres mecanismos de estado que el slice saca
  de la fila, y borrarla elimina el único acoplamiento de orden entre dos tasks), y el desplegable de
  next action no necesita nada porque `.dd-cell .dd-btn` ya declara `color: inherit`. Faltaba
  `td.cue-icon` (fijaba `--dim`) y faltaba **documentar el comando nuevo**: `control-api.md` lista los
  comandos del bridge y la auditoría de s77 verificó que cuadraban exactamente, así que pasan a 69.
- **Core**: `ColorCuesCommand(cue_id, color)` colorea la cue y toda su descendencia guardando el color
  previo de cada una, molde de `RenumberCommand`. Con `edit_cue` habrían sido N comandos y por tanto N
  entradas de deshacer. `Engine::execute_command` ya emite `show_edited` para todo comando: sin trabajo
  de eventos.
- **Bridge**: `color_cue` (`cue_id`, `color`), reutilizando el helper `need_cue()`.
- **UI, dos módulos puros**: `cue_color.mjs` (paleta de 6, mezcla en sRGB al 70% sobre `--row`, luminancia
  WCAG) y `cue_status.mjs` (marcadores ordenados de la fila). **El color de texto no sale de un umbral de
  luminancia sino de comparar el ratio de contraste de los dos candidatos**: con umbral fijo, el amarillo
  mezclado (luminancia ≈0.29) recibiría texto claro a 2.7:1 cuando el oscuro da 5.9:1.
- **Render**: la fila declara `--cue-bg`/`--cue-fg`/`--cue-fg-dim` y la hoja compone; desaparecen el
  `background` en línea y la banda lateral. Columna de estado nueva (playhead, sonando/pausado, rota,
  desarmada) que se lleva los tres mecanismos que competían con el color: fondo azul de playhead, número
  en verde y badges rojas. Zebra solo en filas sin color. Playhead = contorno de acento 2 px + realce
  sobre su propio fondo. `td.target`, `td.actions button`, `td.cue-icon` y `.group-toggle` derivan de
  `--cue-fg-dim`; `.drop-into` pasa de lavado a contorno. Action Buttons bajo la misma regla
  (`--ab-fg`/`--ab-fg-dim`).
- **Dos comprobaciones de la sonda se estaban engañando y se corrigieron**: la cue `c1` del fixture de
  `dev_server` **ya trae color** (`0xFF8800`), así que "una fila sin color no lleva estilo en línea"
  estaba mirando una fila coloreada; y la comprobación del swatch habría pasado sin que el clic llegara,
  porque solo miraba si existía `--cue-bg`. Ahora afirma el valor exacto que produce el rojo (`#9d3f4e`)
  y el invariante correcto (ninguna fila lleva `background` en línea).
- **Verificación offline**: core **916 aser./246 casos** (baseline 903/243), host **1243/314** (baseline
  1232/312), UI **156/156 en 22 archivos** (baseline 145/20). `probe_cue_color.py` **PROBE OK**, y
  verificado que **falla** contra el código anterior (`first cell is not the status column: cue-icon`).
- **Smoke en vivo en el CEF de OBS, 9/9**: la fila viste el color exacto calculado (`#a29242` para el
  amarillo, no un lavado oscuro), texto oscuro sobre el amarillo y claro sobre el violeta, el playhead
  conserva el color de la cue, la columna de estado muestra el marcador, cero badges junto al nombre,
  colorear un grupo pinta sus 3 filas y **un solo undo las devuelve todas** al color anterior, sin
  excepciones in-page. **Los dos primeros intentos fallaron por el fixture del propio smoke, no por el
  producto**: creó 1 fila en vez de 3, y contar filas coloreadas no probaba nada porque la primera fila
  *es* el grupo y ya estaba pintada por los pasos anteriores; se pasó a comparar los valores de
  `--cue-bg` antes y después.
- **Decisión del usuario sobre el punto que el spec dejaba abierto**: el playhead **se queda con el
  contorno**, sin plan B. Sobre fila sin color se lee muy claro; sobre fila de color es más sutil pero
  visible y el triángulo de la columna de estado refuerza. La cue seleccionada conserva su color.
- **Despliegue**: dll RelWithDebInfo (literal `color_cue` verificado en el binario) + 7 archivos de UI,
  los 8 con hash repo/instalado idéntico. Backups de lo reemplazado **archivados** en
  `.archive/deploy-backups/2026-08-01-color/`.
- **Nota de cierre**: OBS **cerrado limpiamente** al final de la sesión (`CloseMainWindow` +
  `WaitForExit`, nunca `-Force`: un kill forzado lo hace arrancar en modo seguro y deshabilitar el
  plugin). El show de pruebas (un grupo con 2 hijos + 3 cues coloreadas) era en memoria y no se guardó.

### 2026-08-01 — Sesión 78: auditoría de UX + slice de UX (spec único, plan 1 de 6 EJECUTADO)

Auditoría de UI pedida por el usuario, decisión de arreglarlo todo en un slice, y ejecución del primer
plan. Spec y planes en `docs/superpowers/` (gitignored).

- **Auditoría (solo lectura sobre `host/data/ui`)**: 10 hallazgos en 3 grupos. A1 atajos globales activos
  con modal abierto; A2 controles de fila ocultos hasta el hover; A3 errores en el mismo toast efímero
  que los avisos; B1 cero estilos de foco y cero ARIA; B2 dos sistemas de desplegable conviviendo; B3
  jerga sin traducir en `retrigger`/`group_mode`; B4 glifos de texto donde el resto usa SVG; B5
  atenuación por opacidad sin medir; C1 edición en línea sin pista visual; C2 `choke_group` como entero
  desnudo; C3 inspector plano de ~15 campos.
- **Decisiones del usuario**: (1) arreglarlo todo, incluido C3, unificado con los dos TODO de UX abiertos
  ese mismo día, en **un solo slice**; (2) diálogo de configuración = **modal con nav lateral**, con la
  navegación partida en bloques **Show** (se guarda en el `.spectra`) y **Application** (`AppSettings`);
  (3) el **Log NO va en el modal** (propuesta suya, retirada tras exponer que el modal es bloqueante y
  con A1 además desarma el teclado): queda como pestaña del sidebar; (4) inspector en **5 grupos**
  (Identity, ‹tipo›, Timing, Behavior, Buttons) con la sección del tipo en segundo lugar; (5) paleta de
  **6 colores** + None + Custom, sin subir a 8 por accesibilidad porque Custom ya cubre el caso; (6) el
  color pinta **la fila entera** (referencia Reaper), no un velo; (7) selección múltiple **fuera** del
  slice.
- **Regla de superficies fijada**: sidebar = qué está pasando (Lists, Active Cues, Log); panel inferior =
  la cue seleccionada (inspector, timeline, waveform, warp); modal = ajustes que persisten.
- **Consultado en la doc de QLab 5** (no de memoria): el estado no vive en el fondo de la fila — playhead
  = triángulo en el borde, reproducción = barra de progreso (verde/amarillo), problemas = columna de
  estado con iconos; 20 colores (8+12) ampliados por deficiencia de visión del color; segundo color al
  arrancar (descartado aquí). Se adopta la separación: fondo para el usuario, estados a una **columna de
  estado** nueva.
- **Spec único** `2026-08-01-spectra-ux-slice-design.md`, 12 secciones, 8 fases, con **dos gap-checks**
  que añadieron: comando de color de grupo en core/host (colorear N hijos con `edit_cue` daría N
  entradas de undo); el teclado del `Dropdown` como **requisito previo** a migrar los `<select>` (si no,
  se sustituyen controles accesibles por otros que no lo son); filtrado de `cue_progress`/`bus_level` en
  el Log; enganche del Log en `onEvent` (no en `applyEvent`); sello de hora en cliente; contraste también
  en Action Buttons; zebra solo para cues sin color; `Application` vacío visto desde LAN; y **aplicar el
  color por propiedad `--cue-color`, no por `background` en línea** (un estilo en línea gana a las clases:
  es la razón por la que hoy el playhead descarta el color).
- **Bugs preexistentes encontrados por los gap-checks**: (a) **cerrar un desplegable con Escape disparaba
  `panic`** — `dropdown.js` escuchaba en captura sin detener la propagación y el manejador global lo
  recibía después; (b) Espacio nunca podía activar un botón enfocado (`preventDefault` + `go`
  incondicional); (c) `RenumberModal` reinicializa `start`/`step` en cada render mientras los inputs no
  controlados conservan lo tecleado → renumerado desde 1 en silencio si el panel repinta (anotado en TODO,
  no arreglado).
- **Ejecución troceada en 6 planes**, uno por fase, escritos **just-in-time**: un plan lleva rutas con
  número de línea y código exacto, y escribir cinco contra un árbol que van a modificar los anteriores
  fabrica referencias muertas. Dependencias reales: 2 depende de 1, 6 depende de 3.
- **PLAN 1 (teclado y modales) EJECUTADO**, 9 tasks TDD, 8 commits (`86c0ad8`…`f19ef6c`): módulos puros
  `key_gate.mjs` (5 casos) y `modal_stack.mjs` (4 casos); componente `modal.js` compartido con backdrop,
  trampa de foco, Escape y restitución; los 3 diálogos migrados (ya no queda ningún `modal-backdrop` en
  `app.js`); el manejador global consulta en vez de decidir.
- **El gap-check del plan cazó un bug antes de escribirlo**: el `ref` inline de `Modal` se reinvoca en
  cada repintado (preact llama al viejo con null y al nuevo con el elemento cuando cambia la identidad),
  lo que habría desregistrado el diálogo y devuelto el foco al primer control en cada evento del motor.
  Resuelto con callbacks estables cacheados por `id`.
- **La sonda CDP pasaba por vacío y se corrigió**: los `KeyboardEvent` sintéticos no llevaban `code`, y
  `app.js` decide con `e.code` — ni `panic` ni `go` se habrían disparado nunca. Verificado que la sonda
  **falla** contra el código sin arreglar (`Escape on a dropdown fired panic: ["panic"]`) y pasa con él.
- **Verificación**: suite UI **130/130 en 18 archivos** (baseline 121/16). Sonda offline `PROBE OK`.
  **Smoke en vivo en el CEF de OBS, 5/5 concluyentes**: Escape sobre desplegable abierto cierra sin
  postear nada; el foco entra en el diálogo; **el foco se mantiene en el último campo tras un repintado
  real del motor** (índice 1 → 1, la prueba del `ref` estable); Escape cierra y devuelve el foco al botón
  que abrió; Espacio sin diálogo sigue disparando `go`. Las dos primeras versiones del smoke daban falsos
  verdes (show vacío sin desplegables; inputs con HTML idéntico que no distinguían primero de último).
- **Despliegue**: 7 archivos de UI copiados, hashes repo/instalado verificados; backups de `app.js` y
  `dropdown.js` **archivados** en `.archive/deploy-backups/2026-08-01-ui/`. Sin recompilar: el plan no
  toca C++.
- **PLAN 2 (diálogo de configuración) EJECUTADO**, 8 tasks TDD, 8 commits (`f538afe`…`676bc15`):
  `settings_nav.mjs` puro (5 casos) con el reparto Show/Application; `settings.js` con navegación
  lateral que **reutiliza los seis paneles sin tocarlos**; `Modal` gana `className` para el diálogo
  ancho; `resolveBottomTab` pierde las seis ramas globales; `NetworkModal` eliminado y su contenido
  convertido en la sección Network del bloque Application; botón Settings en el transporte.
- **El gap-check del plan 2 cazó dos cosas**: (a) cerrar el diálogo dejaba el **Learn corriendo** —
  `startLearn` (`app.js`) mantiene un poll de 120 ms que solo para al capturar, así que un Learn
  abandonado habría reescrito un binding con el diálogo cerrado; resuelto desarmando en
  `setSettingsOpen(false)`. (b) `.set-body` debe ser contenedor flex en columna: los paneles fueron
  escritos como hijos de `.bottom-panel` y `.bus-panel` es `flex:1; min-height:0; overflow-y:auto`.
- **Trampa de caché en las sondas, corregida en las dos**: Chrome se lanza con la URL, así que la
  primera carga ocurre **antes** de que `setCacheDisabled` tenga efecto, y `cdp_profile` se comparte
  entre ejecuciones. La sonda del plan 2 falló por eso con un mensaje engañoso ("no Settings button")
  cuando en realidad servía un `strings.json` cacheado. Ambas sondas hacen ahora
  `Page.reload{ignoreCache:true}` tras conectar.
- **Verificación plan 2**: suite UI **135/135 en 19 archivos**. `probe_settings.py` y
  `probe_modal_keys.py` en `PROBE OK`. **Smoke en vivo 7/7**: panel inferior solo con lo contextual;
  diálogo con ambos bloques y 7 secciones; las 6 secciones de Show pintan; alta real de un bus desde el
  diálogo (1→2 filas); sección Network con URLs y puerto; Escape cierra y devuelve el foco; Espacio no
  dispara GO con el diálogo abierto; y **el `learn_poll` se congela en 8 al cerrar** (armado→8, tras
  cerrar→8, 2 s después→8), que es la prueba del desarmado.
- **PLAN 3 (inspector agrupado + choke group) EJECUTADO**, 7 tasks TDD, 8 commits (`7f79b38`…`dbe77be`):
  `choke_groups.mjs` puro (6 casos); `inspectorSections` en `layout.mjs` con `clampInspectorSections`
  (4 casos); `inspector.js` repartido en `IdentityFields`/`TimingFields`/`BehaviorFields` + componente
  `Section`; orden **Identity → ‹tipo› → Timing → Behavior → Buttons** (la sección del tipo sube al
  segundo puesto y Buttons baja al último); `ChokeField` con desplegable None + grupos usados + "New
  group (n)"; `tab_basics` borrado de `strings.json`.
- **El gap-check del plan 3 cazó tres cosas antes de escribir código**: (a) `Section` definido dentro de
  `Inspector` habría tenido identidad nueva en cada dibujo y preact habría remontado el subárbol
  `<details>` entero **perdiendo el foco mientras escribes** — va a ámbito de módulo; (b) el plan ponía
  Buttons la primera, contra la tabla del spec; (c) el evento `toggle` de `<details>` no tiene
  precedente en el codebase y un fallo silencioso ahí significaría que el plegado nunca se guarda — se
  usa `onClick` en el `summary` con `preventDefault` y estado controlado por props.
- **Fallo de proceso propio**: se commiteó `eadca3f` sin comprobar la suite (verificación y commit en el
  mismo comando). Había un caso rojo real — el round-trip preexistente de `layout.test.mjs` comparaba
  contra un literal sin el campo nuevo. Corregido en `c55b297`.
- **Verificación plan 3**: suite UI **145/145 en 20 archivos**. `probe_inspector_groups.py` **PROBE OK a
  la primera**, con la comprobación de orden en positivo (`["identity","audio","timing","behavior"]`,
  posible porque la primera cue del fixture es `c1` tipo audio y no grupo). **Smoke en vivo 4/4**: orden
  y estado inicial correctos; **el foco se mantiene tras un repintado del motor dentro de una sección**
  (prueba del `Section` a ámbito de módulo); el plegado de Behavior llega a `localStorage`; choke
  ofrece `None, New group (1)`.
- **Bug de `RenumberModal` ARREGLADO** (fuera de plan, a petición del usuario): los valores se leen de
  los inputs al pulsar OK en vez de rastrearse en variables de la función. **Reproducido primero contra
  el código anterior** desplegando el `.bak`: teclear 50 + un repintado del motor →
  `{"cmd":"renumber","start":1,"step":1}`; con el arreglo → `start:50`. Desaparecen los dos `onChange`.
- **Nota de cierre**: OBS quedó abierto (lanzado con `--remote-debugging-port=9222`); show vacío, solo
  el bus `Main`, cero triggers: las cues, el bus y el trigger de las pruebas se deshicieron.
