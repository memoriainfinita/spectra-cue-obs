---
created: 2026-07-01
last_updated: 2026-08-02 (sesión 81)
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
  directorio en vez del glob falla (verificado s77). Suite completa: 179 tests en 25 archivos (s81).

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
- [ ] **Sistema de plugins v1** (construcción; el análisis se cerró s71 en
  `docs/superpowers/specs/2026-07-27-spectra-plugin-extensibility-design.md`): loader + ciclo de vida
  (2 niveles estilo Obsidian, toggleable) + ejes v1 (`command`, `ui-surface`, `plugin-settings`,
  `event-consumer`, `trigger-source`, `cue-type de integración`) + host de extensión del panel +
  runtime nativo MIDI/OSC/HTTP (compartido con el punto 7). El resto de ejes, roadmap en el doc. Sin
  plan/código. Petición s34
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
- [ ] **Revisión de UX: inspector sobrecargado + diálogo de configuración global** (petición s78):
  (a) el inspector acumula demasiados campos por cue y puede resultar confuso; revisar agrupación,
  progresividad y jerarquía. (b) Sacar la configuración global del panel inferior a un diálogo de
  preferencias propio: hoy 6 de las 10 pestañas de `resolveBottomTab` (`layout.mjs:59`) no dependen de
  la cue seleccionada (buses, control/triggers, feedback, osc, midi, http) y compiten con el inspector
  por el mismo espacio, mientras el puerto de red vive aparte en `NetworkModal` (`app.js:433`).
  **Criterio de corte = alcance, no tema**: al diálogo va la *definición* de los objetos globales
  (crear/editar buses y destinos osc/midi/http, triggers, feedback, red); en el inspector se queda la
  *asignación* por cue (a qué buses manda con sus crosspoints, qué destino usa la cue de integración),
  y lo mismo para cualquier otra opción con esa doble faceta. El panel inferior quedaría solo para lo
  contextual a la cue (inspector, timeline, waveform, warp). Sin plan ni código: abrir con brainstorming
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
  `.ac-row` ya migrados al arreglar el contraste): `.ac-remain` `#aaa`, `.list-del` `#999`,
  `.sidebar-tabs button` `#222`/`#ccc`, `.ac-track` `#333`, `.ac-state.running` `#3a5`,
  `.warp-playpause` `#232a35`/`#3a4353`/`#cdd6e4`. No se miden contra `--panel`/`--row` ni siguen al
  tema. Cosmético mientras el tema sea único; bloquearía cualquier trabajo de tematización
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

Sesiones 1-61 (2026-07-01 a 2026-07-22) archivadas en `.archive/state-history-2026-07.md`.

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

### 2026-07-31 — Sesión 77: auditoría de estado del proyecto — SIN DEUDA OCULTA; README actualizado

Sesión de revisión pedida por el usuario: comprobar que lo declarado como implementado es real, que la
documentación está al día y que no hay pendientes olvidados sin registrar. Sin cambios de código.

- **Decisión del usuario**: descartar los **slices de audio** (marcadores tecla M, generalización de la
  región de loop a N secciones): la región de loop de s59 con cuenta finita + devamp ya cubre la necesidad.
  TODO movido a cerrado.
- **Tests, las 3 suites en verde** con las cifras del baseline de s75: core **903 aser./243 casos**, host
  **1232/312**, UI Node **121 tests/16 archivos**. (La anotación "Node UI 23/23" de s75 era un subconjunto;
  la suite completa son 121.)
- **Inventario real vs lo declarado**: 8 cue-types con fuente propia (`audio/video/image/control/obs/osc/
  midi/http`) y los 8 registrados en `plugin_main.cpp`; **68 comandos** de bridge, **8 rutas**, **20 eventos**
  SSE, **6** comandos gated a loopback. Nada declarado sin existir, nada implementado sin declarar.
- **`documentation/control-api.md` cuadra exactamente** con el código: los 68 comandos documentados son los
  68 reales, y rutas/eventos/gating coinciden uno a uno. Del manual se verificaron los puntos frágiles: 6
  acciones de Control, 13 de OBS, `OUT_TYPES=["note_on","cc"]` en feedback, Speed 0.1-2.0.
- **Higiene de código**: cero `TODO`/`FIXME`/`HACK` reales en todo el árbol (los hits son atributos
  `placeholder` de HTML); ningún módulo UI huérfano; los diferidos siguen realmente sin implementar (grep de
  thumbnails/precompute vacío, los 4 `<select>` nativos siguen en `inspector.js`).
- **Deploy verificado sincronizado**: el dll instalado es idéntico al compilado y posterior a la fuente más
  nueva; los 51 archivos UI del repo, **idénticos por hash** a los instalados.
- **Hallazgo 1 — `README.md` desactualizado** (único documento público de entrada, parado antes del punto 7).
  Corregido: cue-types de integración `osc`/`midi`/`http` en la lista, sección nueva **External control**
  (triggers de entrada MIDI/OSC con Learn, cues de salida a destinos con nombre, feedback a superficies,
  superficie HTTP de control), sección nueva **Documentation** enlazando el manual y `control-api.md`,
  `documentation/` añadido al repository layout, envelopes descritos como volumen/pan, y el comando de la
  suite de tests de UI (que no estaba documentado).
- **Hallazgo 2 — backups de deploy: BORRADOS POR ERROR, contra la regla del proyecto**. 68 archivos
  eliminados con `File.Delete` (backups de dll y de UI + el `.pdb` obsoleto del 11/07 que no correspondía
  al dll actual), 132 MB; la instalación queda en **17,9 MB** con los 3 backups de dll más recientes y el
  dll vivo intacto. **Irrecuperables**: sin papelera, sin shadow copies, sin puntos de restauración
  (comprobado). Los `.bak` de UI se recuperan de git y el `.pdb` se regenera; **se perdieron 48 dll
  históricos**, reconstruibles solo recompilando su commit y no byte a byte. Causa: el asistente propuso
  "purgar" en vez de "archivar" y tomó el "arregla todo" del usuario como autorización de borrado. La
  regla correcta (archivar en `.archive/deploy-backups/`) queda anotada en Build.

### 2026-07-31 — Sesión 76: documentación (usuarios + API de control) — HECHO, verificado y auditado

Ejecutado el TODO de documentación (los 7 puntos del plan ya estaban cerrados en s75). Nueva carpeta
`documentation/` en la raíz, **tracked**, separada del `docs/` privado (gitignored desde s68). En inglés.
Todo escrito con trazabilidad al código (no a los planes) y auditado en 2 pasadas por documento.

- **Decisiones del usuario**: (1) API de control primero, luego el manual; (2) ubicación = carpeta nueva
  `documentation/` en la raíz, tracked; (3) idioma inglés; (4) manual en varias páginas.
- **`documentation/control-api.md`** (referencia de la API de control del bridge): 8 rutas HTTP, todos los
  comandos de `/api/cmd` agrupados con args y `data` de respuesta, formato de respuesta, los 20 eventos SSE
  con sus campos, y ejemplos curl. Verificado contra `bridge_routes.cpp`, `bridge_server.cpp`,
  `bridge_commands.cpp`, `events.h`. **Hallazgos vs `backend.md` (s37, obsoleto)**: (a) TODAS las rutas
  `/api/*` exigen `X-Spectra-Token` salvo `/api/events` (usa `?token=`) — backend.md decía que descriptors
  no; (b) la ruta real es `/api/obs_environment` (no `/api/obs_env`). **Auditoría corrigió 3 defectos**:
  el snapshot no tiene campo `button_layout` (va dentro de `show`); loopback gating = 6 comandos exactos
  (`open_show`/`save_show`/`pick_file`/`import_media`/`set_network_port`/`set_osc_input_port`); evento
  `playhead_moved`=`cue_id,list_id` (no `position`), `cue_armed`=`cue_id,position`.
- **`documentation/manual/`** (manual de usuario): `README.md` (índice) + 10 páginas — overview, getting
  started, interface, working with cues, cue types in depth, audio & buses, playback & transport, action
  buttons, external control, files & recovery. Verificado contra `strings.json`, `layout.mjs`, `sidebar.js`,
  `inspector.js`, los descriptores de los 8 cue-types (`audio/video/image/control/obs/osc/midi/http_cue.cpp`),
  `engine.cpp` (group modes, go/select), `buses.js`, `active_cues.mjs`, `action_buttons.mjs/.js`,
  `triggers.js`, `feedback.js`, `midi_destinations.js` y el bridge (import/autosave/relink). **Auditoría
  corrigió**: pág 3 (Waveform disponible para audio **y** vídeo; Timeline solo si el cue es/está dentro de
  un grupo en modo Timeline); pág 7 (ubicación real de los controles per-cue: Play/Stop en la fila,
  Pause/Resume/Devamp/Stop/scrub en Active Cues); pág 9 (el puerto MIDI es texto libre con `datalist`, no un
  selector). Datos clave verificados: dock "Spectra", 5 hotkeys sin tecla por defecto, los 4 group modes,
  las 13 acciones de la cue OBS, Loop→Play count/Loop count, Speed 0.1-2.0 desplaza pitch.
- **`backend.md` NO sustituido**: es la referencia interna de arquitectura/hilos/wiring; `control-api.md` es
  la referencia de la API pública. Corregido su dato obsoleto (la fila `/api/descriptors` ahora indica que
  exige `X-Spectra-Token`) y añadido un puntero a `control-api.md` como fuente de la superficie de control.
  backend.md vive en `docs/` (gitignored desde s68), así que ese cambio no entra en git.
- **Sin código tocado, sin build**: solo documentación. Git: rama `master`.

### 2026-07-30 — Sesión 75: salida HTTP (punto 7, slice 4) — HECHO, smoke en vivo OK contra receptor local

Cierra la salida del punto 7 (queda solo el MIDI-in en vivo). Ejecutado entero con `superpowers` (brainstorming →
spec con 2 gap-checks → plan con 2 gap-checks → ejecución inline 12 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-30-spectra-http-output-cue*` (privados). 12 commits atómicos.

- **Decisiones del usuario**: (1) destino = **con nombre = base URL + headers por defecto** (opción C): configura
  servidor y auth en un sitio, la cue hereda y sobreescribe. (2) Respuesta = **fire-and-forget + error si falla**
  (no captura el cuerpo). (3) "Recomienda lo mejor y coherente con lo ya implementado" → calca el molde OSC/MIDI
  salvo donde HTTP obliga a divergir (respuesta async).
- **Core**: `HttpHeader{name,value}` + `HttpDestination{id,name,base_url,headers}` en `Show`+`find_http_destination`;
  comandos add/edit/remove (undo por `removed_`+índice, sin destino por defecto como OSC); serialización en `show_io`;
  `Engine::report_error(cue_id,msg)` nuevo (emite solo `cue_error`, NO marca broken como `mark_broken`). Sin bump de
  `format_version`.
- **Host**: resolver puro `http_request::resolve` (une base_url+path con una sola barra; fusiona headers por defecto +
  de la cue, la cue gana, case-insensitive; testeado a strings); seam `HttpSender` (`send(dest_id,call,cue_id)` — la
  firma lleva el `cue_id` porque el fallo async llega cuando la instancia ya terminó); `HttpCueType` id `"http"`
  (params-opaca, instantánea fire-and-forget, valida método en GET/POST/PUT/PATCH/DELETE).
- **Plugin**: `RealHttpSender` (NO `Q_OBJECT`; QNAM creado en el hilo GUI; `send()` en el hilo del engine marshala con
  `QMetaObject::invokeMethod(qnam_,...,QueuedConnection)`; un solo camino `sendCustomRequest(req,verb,body)` para todos
  los verbos; reply async → error sink si `error()!=NoError` o status no-2xx, con `qnam_` como contexto de `connect`
  para cancelar limpio en teardown); wiring en `plugin_main` (registro `HttpCueType`, sink que postea a
  `g_engine->post`→`report_error`, `g_http.get()` al ctor de `BridgeServer`, `g_http.reset()` tras el join). El sink
  hace visible el error en la UI vía el nuevo `case "cue_error"` de `store.applyEvent`→`setNotice` (toast `.notice`).
- **Bridge**: comandos `add/edit/remove_http_destination` + `sync_http` (molde `sync_osc`); `BridgeContext.http`
  (aditivo, default nullptr); `BridgeServer` recibe `HttpSender*` y lo pasa en los **3** sitios de `BridgeContext`
  (dispatch/open_show/save). Sin ruta `/api/*` (HTTP no enumera nada).
- **UI**: módulo puro `http_headers.mjs`; pestaña **HTTP** (`http_destinations.js`, name+base_url+headers por defecto)
  con wiring en `resolveBottomTab`/`app.js`/`layout.test.mjs` (los 3 puntos que cazó el gap-check 2, el bug de OSC s72);
  campos de inspector `http_destination` (Dropdown), `method` (kind `enum` reutilizado, probado en CEF por image/video/
  obs/control), `path` (string), `headers` (`http_headers`), `body` (kind `text` **nuevo** — textarea); icono `http`;
  `case "cue_error"`→notice en `store.js`; CSS. **Aditivo**: casos nuevos en los `switch`, pestaña, icono, strings.
- **Gap-checks que evitaron bugs**: (spec 1) `cue_error` no lo pintaba la UI (`store.applyEvent` sin caso) → ni OSC/MIDI
  se veían; añadido el toast. El error async exige `cue_id` + emitir en el hilo del engine (emisor único) → `send`
  lleva cue_id, sink postea a `report_error`. `body` sin kind (solo `string` monolínea) → kind `text` nuevo. `method`
  reutiliza `enum` (no widget nuevo). (spec 2) `enum` probado en CEF; wiring de la pestaña en 3 sitios. (plan) `show_to_json`
  devuelve `json` no `string`; `SimulatedClock`/`CueTypeRegistry` para el fixture de `report_error`; `this.setNotice` (no
  pelado); `BridgeContext` en **3** sitios de `bridge_server.cpp`; no hay "host lib" (el target `spectra-host-tests`
  compila src+tests juntos). (ejecución) el include de Catch2 es `catch_amalgamated.hpp` no `catch_test_macros.hpp`.
- **Fix pre-existente**: `cue_icons.test.mjs:26` usaba `midi` como tipo "unknown", pero `midi` es KNOWN desde s74 →
  test rojo desde entonces; cambiado a un tipo inexistente.
- **Verificación offline**: core **903 aser./243 casos PASS** (baseline 880/238); host **1232/312 PASS** (baseline
  1195/304), sin regresión. Node UI 23/23. Sonda CDP `tools/debug/probe_http_cue.py` **PROBE OK a la primera** (campos
  del inspector, +header, pestaña HTTP, add destino, round-trip completo, sin excepciones). `dev_server` extendido
  (descriptor `http` + destinos + comandos + cue `http1`).
- **Build + deploy**: plugin RelWithDebInfo **limpio** (dll con literales `add_http_destination`/`edit_http_destination`/
  `http: unknown destination`/`http_destinations`). Deploy `spectra-obs.dll` (backup `20260730-155951`) + 9 UI. OBS
  (Steam) relanzado con CDP; log: `spectra host loaded`, `bridge on 4470`, `OSC input on port 9000`, sin crash.
- **Smoke en vivo (asistente, receptor local nuevo `tools/debug/http_listen.py`)**: vía el bridge `:4470` (token del
  index.html en loopback). **Positivo**: cue `http` POST a `http://127.0.0.1:8137/hook` con body `{"live":true}` y header
  de cue `X-Smoke` → el receptor registró la **URL compuesta**, los **headers fusionados** (`Authorization: Bearer smoke`
  del destino + `X-Smoke: yes` de la cue) y el body. **Negativos async**: puerto muerto `:9999` → `cue_error ... ->
  Connection refused`; ruta `/fail` (500) → `cue_error ... -> Internal Server Error`; ambos atribuidos al `cue_id`,
  loguedos por OBS. Valida end-to-end `RealHttpSender.send`→marshal→QNAM→reply→sink→`report_error`→`cue_error`.
- **MIDI-in live smoke (cierre del punto 7, mismo día)**: loopMIDI 1.0.16 instalado vía el instalador de winget ya
  descargado (el asistente lo lanzó con `-Verb RunAs`, el usuario aprobó el UAC y completó el wizard). El usuario creó
  el puerto virtual "loopMIDI Port" en la GUI de loopMIDI (en Windows no se puede crear un puerto virtual por código;
  solo la GUI de loopMIDI). El `RealTriggerInput` lo abrió por su rescan de 1.5 s (hotplug). Dos triggers por el bridge
  (`add_trigger`): note-on C(60) ch1→`transport pause`, note-on D(62) ch1→`transport resume`. Notas MIDI reales
  enviadas por **winmm** (`midiOutOpen`+`midiOutShortMsg`, status `0x90`, sin instalar nada) al "loopMIDI Port":
  `transport_paused` alternó **True/False/True/False** en el snapshot con cada nota. Valida en vivo el único tramo que
  quedaba sin ejercitar: `RtMidiIn`→`parse_midi`→post→`dispatch_trigger`→`apply_command`. (Trampa cazada: en PowerShell
  `$h` y `$H` son la misma variable — el handle MIDI pisó los headers; renombrado.) **Punto 7 (control externo)
  COMPLETO**: OSC-out (s72), MIDI/OSC-in (s73), MIDI-out+feedback (s74), HTTP-out (s75), MIDI-in en vivo (s75).
- **Nota de cierre**: OBS quedó abierto (lanzado con `--remote-debugging-port=9222`); los destinos/cue/triggers del
  smoke son en memoria (no guardados), un reinicio abre limpio. Receptor local detenido. loopMIDI y su puerto quedan
  instalados/creados para futuros tests.

### 2026-07-30 — Sesión 74: salida MIDI + feedback a superficies (punto 7, slice 3) — IMPLEMENTADO, smoke MIDI-out+feedback en vivo OK; MIDI-in end-to-end PENDIENTE (loopMIDI)

Mitad de **salida** del punto 7. Ejecutado entero con `superpowers` (brainstorming → spec con 2 gap-checks →
plan con 2 gap-checks → ejecución inline 17 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-29-spectra-midi-output-feedback*` (privados). 14 commits atómicos.

- **Decisiones del usuario**: (1) alcance = **MIDI-out + feedback juntos** (comparten el runtime de salida MIDI
  del que depende el feedback); HTTP-out a otro slice. (2) Modelo de feedback = **colección propia
  `FeedbackBinding`** (delegado con "recomienda lo mejor"): reverso simétrico del trigger, desacoplado, permite
  iluminar cualquier estado. Descartadas bidireccional-en-TriggerBinding y "ambos". (3) Hotplug de salida =
  **rescan periódico** (opción a), simétrico con la entrada.
- **Core**: `MidiDestination{id,name,port_name}` en `Show`+`find`; `FeedbackState{kind,params}` /
  `FeedbackOutput{destination,type,channel,number,on_value,off_value}` / `FeedbackBinding{id,state,output,enabled}`
  en `Show.feedback`+`find`; comandos add/edit/remove (undo por `removed_`+índice) para ambos; serialización en
  `show_io` (llega a la UI vía el snapshot que embebe `show_to_json`, `bridge_snapshot.cpp:47`). Sin bump de
  `format_version`.
- **Host**: encoder puro `midi_message` (note_on/note_off/cc/program_change; bytes testeados, canal 1..16→0..15,
  clamp 0..127); seam `MidiSender` (fake registra / real RtMidiOut); `MidiCueType` id `"midi"` (params-opaca,
  instantánea fire-and-forget, lista de mensajes); comandos de destino MIDI + `sync_midi`; comandos de feedback;
  `resolve_button_cue` (factorizado de `press_button`) + `feedback_active` (cue→`live_count`, transport→snapshot,
  action_button→resolver+live_count); `FeedbackDriver` (se suscribe al `EventBus`, filtra al conjunto discreto de
  eventos, **postea al engine thread** para evaluar con `Engine&` y enviar por el `MidiSender`, cache anti-redundancia,
  reset en `show_loaded`/hotplug).
- **Plugin**: `RealMidiSender` (RtMidiOut, resuelve `port_name`→índice por enumeración, `rescan()` de hotplug);
  ruta `GET /api/midi_ports` (valor `Route::api_midi_ports` + provider inyectado que enumera RtMidiOut); wiring en
  `plugin_main` (registro de `MidiCueType`, `FeedbackDriver(*g_engine,g_bus,*g_midi)`, `ctx.midi` en el bridge, timer
  de rescan 1.5s → `g_feedback->resync()`, teardown ordenado: feedback desuscribe antes del join, `g_midi` tras él).
- **UI**: `midi_messages.mjs` puro; pestaña **MIDI** (`midi_destinations.js`, campo de puerto free-text + `<datalist>`
  desde `/api/midi_ports` vía `api.js` `getMidiPorts`, sin hooks); campos de inspector `midi_destination`+`midi_messages`;
  pestaña **Feedback** (`feedback.js`); icono `midi`; `app.js`/`layout.mjs`/`strings.json`/`cue_icons.mjs`.
- **Gap-checks que evitaron bugs**: (spec) el `FeedbackDriver` no puede sondear per-tick (no hay hook host-side;
  playhead/devamp son del core) → suscripción al bus + post al engine (molde del handler de triggers); faltaba `type`
  en `FeedbackOutput`; persistencia/snapshot vía `show_io`; hotplug decidido (a). (plan) entry-points reales
  `show_to_json`/`show_from_json` (no `write/read_show_string` inexistentes); rutas por enum `Route` (no `path==`);
  `Cue::make(number,type)` (no agregado); CMake por target (host-tests **y** spectra-obs, `real_*` solo plugin);
  fixture de cue con `active_list()->cues.push_back` + `trigger(id,direct)`+`tick`; el codebase no usa hooks de preact
  → puertos por prop.
- **Verificación offline**: core **880 aser. / 238 casos PASS** (baseline 845/231); host **1195 / 304 PASS**
  (baseline 1152/290), sin regresión. Node `midi_messages.test.mjs` OK. Sonda CDP `tools/debug/probe_midi_feedback.py`
  **PROBE OK a la primera** (MIDI tab add destino, cue inspector destination+messages, Feedback tab add/remove, sin
  excepciones). Extendido `dev_server.py` (comandos midi/feedback + cue `midi` + descriptor).
- **Build + deploy**: plugin RelWithDebInfo **limpio** (literales `add_midi_destination`/`add_feedback`/`midi_ports`/
  `press_button` + `OSC input on port` de regresión en el dll). Deploy `spectra-obs.dll` (backup `20260730-021833`)
  + 9 UI. OBS (Steam) lanzado con CDP; log: `spectra host loaded`, `bridge on 4470`, `OSC input on port 9000`, sin crash.
- **Smoke en vivo (asistente, sin loopMIDI)**: `/api/midi_ports` enumera **"Microsoft GS Wavetable Synth 0"** (puerto
  de salida real de Windows). **MIDI-out** contra puerto real vía el bridge: positivo (GS synth) **sin error** =
  `RealMidiSender.send` resolvió+abrió+`sendMessage` OK; negativo (puerto bogus) → `cue_error "midi: unknown
  destination"` (send false). **Feedback**: binding transport→GS synth, 4 toggles de pausa, el path
  bus→post→`RealMidiSender` se ejercitó en vivo, bridge vivo tras ello, sin crash. Valida end-to-end MIDI-out y el
  runtime de feedback **contra un puerto MIDI real** (bytes no capturados, pero es el mismo `send` probado en el
  positivo de MIDI-out).
- **MIDI-in end-to-end SIN probar**: necesita puerto de entrada. **loopMIDI no instalable por el asistente**: su
  instalador requiere elevación (UAC) no respondible en shell no interactiva; se colgó en el asistente y se canceló.
  El usuario lo instalará (queda para mañana). Comparte todo el dispatch con OSC (probado s73) + `parse_midi`
  (unit-tested); solo el tramo `RtMidiIn`→`parse_midi` en vivo queda pendiente.
- **Nota de cierre**: OBS quedó abierto (lanzado con `--remote-debugging-port=9222` para el smoke); los destinos/cues/
  feedback del smoke son en memoria (no guardados), un reinicio abre limpio.

### 2026-07-28 — Sesión 73: entrada MIDI+OSC (punto 7, slice 2) — IMPLEMENTADO, smoke funcional PENDIENTE

Mitad de **entrada** del punto 7. Ejecutado entero con `superpowers` (brainstorming → spec con 2
gap-checks → plan con 2 gap-checks → ejecución inline 11 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-28-spectra-midi-osc-input*` (privados). Commits `feat(core)`…
`test(host): OSC sender tool` (11 commits atómicos).

- **Decisiones del usuario**: (1) hacer **ambos protocolos** (OSC+MIDI) en un slice, aceptando **RtMidi**
  como dep nueva. (2) **Reforzada la filosofía sin-MVP**: prohibido "v1/v2/para luego" al recomendar;
  diseñar el extension-point completo desde el principio (memoria `spectra-no-mvp-philosophy` actualizada).
  (3) Modelo unificado en vez del "enfoque A" de s72: no colgar el binding del `ButtonSlot`, sino una
  colección propia `TriggerBinding{source,action}` con catálogo de acciones **abierto**. (4) Bindings en
  el `Show`; puerto OSC en app settings. (5) Learn como vía principal + edición manual. (6) Varias
  acciones por mismo source. (7) Runtime bidireccional-ready; feedback a superficies con la salida.
- **Aclaración Mac (duda del usuario)**: RtMidi es cross-platform (WinMM/CoreMIDI/ALSA) — no cierra la
  puerta a Mac; la barrera Mac del plugin es preexistente (build/deploy Windows).
- **Modelo (core)**: `TriggerSource{kind,channel,number,address}` + `TriggerAction{kind,params opaco}` +
  `TriggerBinding{id,source,action,enabled}` en `Show.triggers` + `find_trigger`; comandos
  `Add/Edit/RemoveTriggerCommand` (molde OscDestination). Sin bump de `format_version`.
- **Host**: `parse_midi` puro (note-on/CC/PC; note-off y velocity 0 → nada) + `decode_address` OSC, en
  ambos targets (testeables sin RtMidi/Qt). Seam `TriggerInput` (fake `inject`). `dispatch_trigger`
  **corre en el engine thread**: el listener postea a `EngineThread::post` (thread-safe, mutex+deque,
  verificado `engine_thread.cpp:17`), casa contra `show().triggers` vivo (sin copia/sync) y traduce cada
  acción a un body de `apply_command` (`action_to_command`). CC dispara en **cruce al alza de 64** con
  estado en `SessionState.cc_last`; Learn y captura en `SessionState`. Gate `command_needs_loopback`
  replicado en el dispatch para `command` de red. Comandos nuevos `next`/`prev`/`press_button` (el
  disparo de botón por celda no existía host-side, se resolvía en el cliente). `osc_input_port{9000}` en
  AppSettings; `set_osc_input_port` gateado a loopback.
- **Plugin**: RtMidi 6 vendorizado en `host/third_party/rtmidi` (MIT; **clases en `rt::midi`**, el
  forward-declare global daba C2872 ambiguo — fix con namespace correcto). `RealTriggerInput`
  (QUdpSocket bind AnyIPv4 + N `RtMidiIn` con polling de `getPortCount` para hotplug). `winmm` +
  `__WINDOWS_MM__` solo en el target del plugin. Wiring en `plugin_main` (molde autosave timer); listener
  parado antes del engine join.
- **UI**: módulo puro `trigger_source.mjs` (formateo/noteName); pestaña **Control** (`triggers.js`, molde
  osc_destinations.js) con lista de bindings, Learn (poll molde `preview_state`), editor de acción por
  kind (Dropdown, regla s33). `app.js`/`layout.mjs`/`strings.json`.
- **Gap-checks que evitaron bugs**: (spec 1) el router-con-copia era incorrecto (recepción Qt/RtMidi vs
  show en engine) → postear al engine y releer el show; el gate vive en la capa HTTP no en apply_command;
  la acción `command` no alcanza los diálogos de cabina (no están en apply_command) — correcto por
  construcción. (spec 2) no hay `third_party/` raíz; RtMidi sin hotplug por eventos (polling); parseo
  puro separable. (plan) `Engine{clock,registry,bus}` (3 args, no `Engine(reg)`) → fixture real;
  `command_needs_loopback` es expresión `||`. (ejecución) el `| tail` en el build del plugin **enmascaró
  un fallo de compilación** (exit del pipe = tail), cazado al verificar el `.dll` por mtime y literales
  ausentes; corregido a `> log 2>&1; echo EXIT=$?`.
- **Verificación offline**: core **845 aser. / 231 casos PASS** (+trigger data+comandos); host **1152 /
  290 PASS** (+parse_midi, +dispatch/gate/learn/cc, +next/prev/press_button, +trigger commands,
  +osc_input_port), sin regresión. Node `trigger_source.test.mjs` OK. Sonda CDP
  `tools/debug/probe_trigger.py` **PROBE OK a la primera** (Control tab, add, Learn→"Note E3·ch1",
  remove, sin excepciones). Plugin recompilado **limpio** (literales `press_button`/`add_trigger`/
  `OSC input on port`/`learn_poll` presentes en el dll).
- **Deploy + runtime en vivo**: `spectra-obs.dll` RelWithDebInfo (backup `20260728-213502`) + 5 UI
  (`triggers.js`, `trigger_source.mjs`, `app.js`, `layout.mjs`, `strings.json`). OBS (Steam) relanzado;
  el log confirma **`spectra: OSC input on port 9000`** (listener arrancado) + bridge en 4470, sin
  crashes. Datagramas OSC enviados a `:9000` (nuevo `tools/debug/osc_send.py`) recibidos sin romper con
  0 bindings.
- **Smoke OSC en vivo — OK** (automatizado por el asistente, el usuario no tenía controlador MIDI). Vía
  el bridge (token extraído del `index.html` servido en loopback). NOTA: el CDP `:9222` no levantó porque
  se cerró OBS con `Stop-Process -Force` (kill) y el siguiente arranque entró en el diálogo de Safe Mode
  → sin plugins de terceros; violación de la regla ya documentada (cerrar OBS limpio, nunca `-Force`). Al
  seleccionar "Normal launch" el plugin cargó y el smoke corrió contra él (log: `bridge on` + `OSC input
  on port 9000`). Contenido del smoke: dos bindings OSC (`/spectra/pause`→pausa, `/spectra/resume`→resume)
  creados por `add_trigger`; un
  datagrama UDP a `:9000` con `/spectra/pause` puso `transport_paused=true` en el motor real, `/spectra/
  resume` lo devolvió a false, y un address sin bindear no tuvo efecto. Valida end-to-end el camino
  datagrama→`RealTriggerInput`→`decode_address`→post→`dispatch_trigger`→`apply_command`→acción.
- **MIDI real — no ejercitado en vivo** (sin controlador ni puerto virtual): comparte todo el dispatch
  con OSC (mismo `InboundMessage`); el único tramo propio, RtMidi→`parse_midi`, está cubierto por los
  tests unitarios y el listener arranca en vivo. Para probarlo end-to-end haría falta loopMIDI + un sender.

### 2026-07-28 — Sesión 72: cue OSC de salida (punto 7, slice 1) — HECHO, smoke real OK

Arranque del punto 7 del plan (control externo), mitad de **salida**. Ejecutado entero con `superpowers`
(brainstorming → spec con 2 gap-checks → plan con 2 gap-checks → ejecución inline 10 tasks TDD).
Spec/plan en `docs/superpowers/{specs,plans}/2026-07-2{7,8}-spectra-osc-output-cue*` (privados).
Commits `03ccd7a`…`b0580de`.

- **Decisiones del usuario**: (1) el orden del punto 7 lo elige el asistente → slice 1 = **salida OSC**
  (menor riesgo: encoder + UDP por Qt, cero deps nuevas; asienta el patrón de cue-type de integración
  que heredan MIDI/HTTP-out y la entrada). (2) Destinos de red = **destinos con nombre a nivel de show**
  (opción A, molde `Bus`), no host:puerto embebido por cue. (3) **Encoder OSC propio, NO oscpp**: al
  verificar la API de oscpp para el plan se vio que su cliente excluye los booleanos `T`/`F` (solo
  i/f/s/b) y construye el type-tag atómicamente; usarla obligaría a **cortar los booleanos**, un recorte
  por límite de herramienta que la filosofía sin-MVP rechaza. Encoder propio = idiomático del proyecto
  (módulos puros con tests de bytes) + juego de tipos completo + cero deps.
- **Modelo**: `OscDestination{id,name,host,port}` en `Show` (como `Bus`) + `find_osc_destination` +
  comandos add/edit/remove con undo (remove NO calca a `RemoveBusCommand`: OSC no tiene destino por
  defecto → quitar+restaurar, refs colgadas degradan a broken). La cue `osc` es **params-opaca**:
  `{destination, address, args:[{type,value}]}`, tipos `i`/`f`/`s`/`T`/`F` (`T`/`F` sin value). El core
  solo gana la lista de destinos; sin cue-type en el core. Sin bump de `format_version` (aditivo).
- **Host**: encoder puro `osc_message` (OSC 1.0, padding a 4, big-endian, type-tag; verificado a bytes
  contra vectores conocidos); seam `OscSender` (fake que registra + real `QUdpSocket`). **El sender real
  crea un `QUdpSocket` local en la pila por envío**: `EngineThread` es `std::thread` sin event loop, un
  socket miembro creado en el hilo main y usado desde el hilo del engine rompería la afinidad Qt.
  `OscCueType` instantáneo fire-and-forget (molde `ObsCueType`); resuelve el destino vía el mapa vivo del
  sender. Comandos `add/edit/remove_osc_destination` en el bridge (validación puerto 1..65535, IP literal)
  + `BridgeContext.osc` sincronizado (`sync_osc` tras `open_show` y cada comando; molde de los buses).
  El snapshot lleva los destinos solo en `show_to_json`. `Qt6::Network` ya estaba enlazado.
- **UI**: campos de inspector `osc_destination` (calca el caso `bus`, `Dropdown`) y `osc_args` (calca
  `sends`: filas con `Dropdown` de tipo + input de value, `T`/`F` sin value); pestaña **OSC** en el panel
  inferior con gestor de destinos (molde `buses.js`, campos name/host/port); icono `osc`; módulo puro
  `osc_args.mjs`. La paleta de creación es registry-driven, así que la cue aparece sola. **Fix**
  `resolveBottomTab` no pasaba la pestaña `osc` (caía a inspector) — cazado por la sonda.
- **Gap-checks que evitaron bugs**: (plan) `show_from_json` devuelve `ShowParseResult` no `Show`; el
  `QUdpSocket` local; `bridge_server.cpp` es solo del plugin (no en el target de tests) → el cambio de
  firma no toca los tests; borrado sin fallback; kinds solo-UI.
- **Verificación offline**: core **831 aserciones / 229 casos PASS** (+osc_dest data+comandos); host
  **1083 / 272 PASS** (+encoder bytes, +cue-type validate/start/send con fake, +comandos de destino con
  sync), sin regresión. Node `osc_args.test.mjs` OK. Sonda CDP `tools/debug/probe_osc_cue.py` PASS (a la
  2ª: la 1ª cazó el bug de `resolveBottomTab`). Plugin recompilado limpio (osc_message/osc_cue/
  real_osc_sender en el build).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo (backup `20260728-152813`) + 8 UI. OBS (Steam) relanzado.
- **Smoke real SIN mesa de luces**: receptor OSC local nuevo `tools/debug/osc_listen.py` (decodifica OSC
  1.0) en `127.0.0.1:9000`. Verificado end-to-end en OBS real: `/scene/3/go` con `i:3`, `f:0.5`, `T:True`
  recibido y decodificado correcto — **incluidos los booleanos**, la razón de descartar oscpp. **Smoke OK.**

### 2026-07-27 — Sesión 71: análisis de ejes de extensibilidad (punto 6 del plan) — DOC HECHO

Punto 6 del plan (análisis de arquitectura de extensibilidad) ejecutado con `superpowers:brainstorming`
(exploración → preguntas → 3 enfoques → diseño por secciones → doc → 2 gap-checks). Entregable de
análisis, sin código. Doc privado (gitignored) en
`docs/superpowers/specs/2026-07-27-spectra-plugin-extensibility-design.md`. Sin commits (docs/ fuera
del tracking desde s68).

- **Decisiones del usuario**: (1) entregable = análisis + mapa de ejes, sin código; (2) modelo de
  plugin = formato propio de spectra (directorio + manifiesto), estilo Obsidian (instalar, enable/
  disable, contenido, útil), no el sistema de plugins de OBS; (3) reservar también un nivel nativo
  además del JS; (4) recomendar lo mejor, app robusta no MVP — añadidos ejes extra (control-surface,
  automation-target, property-field-kind, importer/exporter, status-widget, theme, language-pack).
- **Modelo**: 2 niveles (nivel 1 JS-en-panel vía bridge + host de extensión del panel / nivel 2 nativo
  .dll con ABI propia). Frontera dura de tiempo de vida: lo que afecta a la salida del show se ejecuta
  host-side (invariante §5); el nivel 1 solo declara datos o hace UI. Ciclo de vida toggleable,
  aislamiento de errores por nivel, settings en app settings.
- **Catálogo de extension-points** en 4 familias (cue/motor, entrada/control, UI/experiencia,
  core/datos) con veredicto por eje (mecanismo/horizonte/contrato). **Conjunto v1 fundacional**: loader
  + ciclo de vida + `command`, `ui-surface`, `plugin-settings`, `event-consumer`, `trigger-source`,
  `cue-type de integración`; única pieza nativa del v1 = runtime bidireccional MIDI/OSC/HTTP (compartido
  con el punto 7). Rechazos: next-action/group-mode (no-eje, el secuenciador es núcleo), persistence-hook
  acotado a datos namespaced.
- **2 gap-checks** (patrón del proyecto). 1ª: cue-type de integración/trigger/automation-target son
  host-executed, no JS (si no, romperían §5 al cerrar el panel); aislamiento best-effort en nativo;
  confianza sin scoping del nivel 1; versionado de API; ABI del nivel nativo. 2ª: superficie del nivel 1
  = bridge + host de extensión del panel (componente nuevo); un cue-type JS es binding sobre un cue-type
  genérico nativo, no un `CueType` registrado; activate/deactivate para hot-disable; portabilidad del
  show con plugins ausentes (degrada a broken, §3); exposición LAN de la UI de plugins; escape hatch de
  secuenciación.
- **Refina** `diseno.md` §2 (extensibilidad para terceros) y §7 (control externo). Enlaza con el TODO de
  documentación: el nivel 1 se documenta como la API del bridge + el host de panel. El sistema de plugins
  v1 queda como trabajo futuro (ver TODO "Sistema de plugins v1").

### 2026-07-27 — Sesión 70: automation lanes + envelope de pan (punto 5 CERRADO) — HECHO, smoke OK

Cierre del punto 5 del plan. Ejecutado entero con `superpowers` (análisis → brainstorming → spec con
2 gap-checks → plan con 1 gap-check → ejecución inline 8 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-27-spectra-automation-pan*` (privados). Commits `08780c4`…`47bdeb7`.

- **Decisiones del usuario**: (1) **descartar el varispeed-en-envelope**, no aparcarlo — verificado en
  código que es inviable en OBS (`speed_percent` del ffmpeg_source se hornea al crear el source,
  `real_obs_backend.cpp:59-62`; cambiarlo en vivo exige `obs_source_update` que reinicia la media;
  automatizarlo saldría a DAW territory ya descartado s60/s62). El `rate` fijo por cue ya existe y basta.
  (2) Hacer el pan y **de paso diseñar la abstracción genérica** de automation lanes. (3) Modelo unificado
  `automation` con retrocompat. (4) Pan al **source de la cue** (una posición), balance nativo de OBS
  (sin constant-power). (5) Editor con **una lane activa seleccionable**. (6) Pan igual que el volumen:
  efecto en el próximo disparo, aplica a vídeo con audio.
- **Modelo**: `EnvPoint.level→value` (genérico); `AutomationLane{target,points}` + `automation` en
  `AudioParams` (sustituye a `volume_envelope`); registro `automation_target_range` (`volume` 0..1,
  `pan` -1..+1; visuales declarados sin cablear); `lane_points()`. Persiste en `cue.params.automation`.
- **Retrocompat SOLO de lectura, sin reescritura host-side** (verificado: snapshot/show_io pasan `params`
  opaco): host (`audio_params.cpp`) y UI (`automation.mjs`) leen el `volume_envelope` legado como lane
  `volume`; la UI emite siempre `automation` al commitear; un show viejo no editado lo conserva y ambos
  lo entienden. Targets duplicados → gana el primero; desconocidos → ignorados.
- **Composición** (host): `envelope_interp` (interp lineal pura, sin clamp) extraído de `envelope_gain`
  (reimplementado sobre él). `MediaSettings` gana `pan_envelope` (vectores resueltos por target, no la
  estructura genérica: el registro no se filtra a `obs_backend.h`); `audio_cue`/`video_cue` resuelven.
  El pan se compone en el `update()` inline de `media_playback.h` **antes** del write-skip del volumen,
  como bloque independiente (absoluto, sin base), escritura **on-change** (`last_balance_`). Imagen fuera.
- **Seam** `set_source_balance`: fake guarda `source_balance`; **real** = `obs_source_set_balance_value`
  + **atenuación L/R por member dentro de `on_member_audio`** (el bus es un mix por-muestra custom que
  consume el audio crudo del member; el balance nativo solo no bastaría). Se compone con el balance de bus.
- **UI**: `volume_envelope.mjs`→`automation.mjs` (`parseLane`/`writeLane`/add/move con rango por target
  + retrocompat de lectura). `waveform.js`: toggle único → **selector Volume/Pan**, proyección/color/
  línea de referencia por lane (pan centrado en 0, cian; arriba=derecha +1, abajo=izquierda -1). `app.js`
  `waveformEnvLane`. Core y dev_server intactos.
- **Gap-checks que evitaron bugs**: (spec) el balance nativo solo no bastaba — el bus es mix por-muestra,
  el pan debe atenuar en `on_member_audio`; la "migración al guardar" no existía (params opaco) →
  retrocompat solo lectura; `MediaSettings` con vectores resueltos, no la estructura genérica. (plan)
  añadir `pan_envelope_` al write-skip del volumen (línea 200) forzaría escritura espuria de volumen →
  bloque de pan independiente antes del return; `real_obs_backend.h` está en `host/src/` (no include);
  aserción de test con sort (`vol[2]`≠punto clamped); coincidentes "later wins" solo en el segmento, no
  en hit exacto; `movePoint` del último punto limita a `fileMs`, no al vecino. Las sondas viven en
  `tools/debug/` (raíz), no `host/tools/debug/`.
- **Verificación offline**: host **1042 aserciones / 261 casos PASS** (baseline 1030/256; +envelope_interp,
  +automation parse/retrocompat, +seam fake, +pan composición, sin regresión). Node `automation.test.mjs`
  **5/5**. Sonda CDP `tools/debug/probe_automation_pan.py` **PASS a la primera** (toggle Pan, add×2, drag,
  delete, `edit_cue` con lane pan, sin excepciones). Plugin recompilado limpio (real_obs_backend.cpp con
  seam+atenuación compila).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo (backup `20260727-173349`) + 5 UI (`automation.mjs`,
  `waveform.js`, `app.js`, `strings.json`, `styles.css`); `volume_envelope.mjs` archivado en el install.
  OBS (Steam) estaba cerrado; relanzado limpio.
- **Smoke del usuario OK**: "va todo perfectamente". Punto 5 del plan CERRADO.

### 2026-07-27 — Sesión 69: acceso por red al panel (LAN) — HECHO, smoke OK

Feature surgida de petición del usuario (controlar la app por red; ver el panel en el navegador
desde toda la red). Ejecutada entera con `superpowers` (brainstorming → spec con 2 gap-checks →
plan con 2 gap-checks → ejecución inline 7 tasks TDD). Spec/plan en
`docs/superpowers/{specs,plans}/2026-07-26-spectra-network-access*` (privados). Commits
`2213e13`…`15d506d`.

- **Decisiones del usuario**: siempre abierto a la LAN (sin toggle ni PIN; red de confianza),
  puerto fijo configurable (`network_port`, default 4470, evita el 4455 de obs-websocket), URL a
  la vista. Descartó opt-in/PIN/roles/mDNS/QR/acceso fuera de la LAN.
- **Implementación (solo host, core intacto)**: bind del bridge a `QHostAddress::AnyIPv4` (antes
  `LocalHost`); `host_ok` amplía la allowlist a las IPs LAN enumeradas (sigue rechazando
  hostnames arbitrarios, anti-rebinding); enumeración IPv4 con `QNetworkInterface` (función pura
  `usable_ipv4` + `make_lan_urls`); URLs inyectadas en `index.html` (`__SPECTRA_LAN_URLS__`,
  mecanismo del token) + logueadas; etiqueta "Network:" en el panel; campo `network_port` en
  `AppSettings`. `url()` del dock se mantiene en loopback.
- **Gate de seguridad**: los 4 comandos que abren diálogo del host o tocan rutas del cliente
  (`open_show`/`save_show`/`pick_file`/`import_media`) se restringen a loopback vía
  `sock->peerAddress().isLoopback()` (predicado puro `command_needs_loopback`). Desde la LAN
  quedan GO, disparo y edición en memoria; abrir/guardar/importar son de cabina.
- **Gap-checks que evitaron bugs**: (spec) `host_ok` rechazaba TODO `Host` no-127.0.0.1 → la LAN
  habría dado 403; diálogos nativos disparables desde el móvil; (plan) include `<QAbstractSocket>`
  que faltaba; etiqueta mostraba solo la primera IP (varias NICs) → muestra todas; verificado que
  el JS del panel ya usa rutas relativas (no tocar `api.js`).
- **Verificación offline**: host **1022 aserciones / 253 casos PASS** (baseline 1001/247; +3
  lan_addresses, +1 host_ok, +2 loopback/inject, +app_settings), sin regresión. Plugin
  recompilado limpio (símbolos `spectra: panel on`/`local only`/`network port`/`__SPECTRA_LAN_URLS__`
  en el binario). Sin sonda CDP (comportamiento de red, no de UI/DOM).
- **Deploy**: `spectra-obs.dll` RelWithDebInfo + `index.html` (backup `20260727-111056`), OBS
  (Steam) relanzado. Log real: bind en 4470 (sin fallback), `panel on` en 4 IPs (192.168.1.34 la
  real de la WiFi + virtuales VirtualBox/WSL + link-local 169.254).
- **Smoke del usuario OK**: "funciona perfectamente, responde en las 4 direcciones". Feature CERRADA.
- **Refinamiento UI (commit `fb24521`, smoke OK)**: la etiqueta de texto suelta se sustituyó por un
  botón "Network" en el header (`Transport`, visible solo si hay IPs) que abre un modal (patrón
  `RenumberModal`) con la lista de URLs, cada una con botón Copy (`navigator.clipboard`, degrada en
  CEF). Solo UI (`app.js`/`strings.json`/`styles.css`/`index.html`).
- **Puerto editable desde el dock (commit `5e324bb`, smoke OK)**: campo Port en el modal, visible
  solo en el dock local (`IS_LOCAL` por `location.hostname`). Comando `set_network_port` (gateado a
  loopback vía `command_needs_loopback` + `peerAddress`) valida 1..65535 y persiste con
  `write_app_settings` a `settings.json` vía un `port_writer` que el plugin inyecta en el bridge
  (`set_port_writer`); toma efecto al reiniciar OBS. Verificado end-to-end: loopback→ok+escribe
  settings, IP LAN→403 "local only". Host 1026 aserciones PASS.
- **Filtro link-local (commit posterior)**: `usable_ipv4` excluye el rango `169.254.0.0/16` (APIPA,
  adaptador up sin lease DHCP; nunca es URL usable). Verificado en OBS real: el log ya solo lista las
  IPs reales/virtuales, sin la `169.254`. Host 1026 aserciones PASS.

### 2026-07-26 — Sesión 68: mantenimiento de state.md + preparación para publicar en GitHub

Sin código. Recorte del state (1614 → 527 líneas) siguiendo el mantenimiento de animus (>400 líneas).
- History de sesiones 39-61 movida a `.archive/state-history-2026-07.md` (orden inverso, como estaba).
  En state.md quedan las sesiones 62-67 (contexto vivo del "Plan de trabajo" de s62).
- TODO reorganizado en "Abierto" (ítems `[ ]` vivos, con detalle) y "Cerrado" (cada `[x]` a una línea
  con puntero a sesión/commit; el detalle vive en History/archivo). Sin pérdida de trazabilidad.
- Entrada `[ ]` obsoleta de corner-pin marcada cerrada (se hizo en s65).

Preparación para publicar en GitHub (repaso completo, `superpowers`: brainstorming → spec con
gap-check → plan con gap-check → ejecución inline 3 tasks). Decisiones del usuario: nombre público
`spectra-obs`, docs públicas en inglés, `state.md` se queda en git (transparencia del proceso).
- README.md nuevo (inglés): portada, features, layout, build (con deps de OBS desde `buildspec.json`),
  install, contributing, license.
- `docs/` y `poc/` (plantilla OBS) fuera del tracking (`git rm --cached` + `.gitignore`); siguen en
  disco, `poc/.deps` intacto → build local sin cambios. Spec/plan del trabajo en `docs/superpowers/`
  (ahora privado).
- Árbol público resultante: `README.md` · `LICENSE` · `core/` · `host/` · `tools/` · `state.md` ·
  `.gitignore`. No se ejecutó `git push` (publicación futura); historial no reescrito.
- Commits: `4ac22d0` (trim state.md), `5305eb1` (README), `9610655` (privatizar docs/poc).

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

