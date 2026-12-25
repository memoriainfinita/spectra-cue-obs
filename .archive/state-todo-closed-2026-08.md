# plugin spectra v0 — TODO cerrado y plan de trabajo (agosto 2026)

Movido desde `state.md` el 2026-08-14 (sesión 100) por rangos de línea, sin reescribir una sola:
el plan de trabajo de la sesión 62 (sus 7 puntos terminados), las 24 entradas de TODO ya cerradas
que seguían dentro de la sección "Abierto", y la lista de hitos "Cerrado".

De las 24, veintidós estaban marcadas `[x]`; las otras dos —el sistema de plugins y las
integraciones MIDI/OSC— seguían marcadas `[ ]` mientras su propio texto declaraba el trabajo
completo (fase 6 en s90 y punto 7 en s75).

El detalle de cada sesión está en `state-history-2026-07.md` y `state-history-2026-08.md`.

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

- [x] **Punto 5 del plan (s62) CERRADO s70**: pan/estéreo automatizado + abstracción de automation
  lanes (smoke OK). Varispeed-en-envelope descartado (ver Plan de trabajo punto 5 e History s70)
- [x] **Documentación para usuarios + API de control del plugin — HECHO s76** (ver History): (1) manual
  de usuario en `documentation/manual/` (índice + 10 páginas); (2) referencia de la API de control del
  bridge en `documentation/control-api.md`. Carpeta nueva `documentation/` en la raíz, tracked (separada
  del `docs/` privado gitignored). En inglés. Todo verificado contra el código y auditado (2 pasadas por
  documento). `docs/backend.md` corregido (token en descriptors) + puntero a `control-api.md` (s76,
  gitignored, no entra en git). La doc del nivel 1 de plugins (bridge + host de extensión del panel) queda
  ligada al TODO "Sistema de plugins v1", a documentar cuando se construya
- [x] **Slices de audio (feature QLab) — DESCARTADO s77** (decisión del usuario): la región de loop
  (s59) con cuenta finita + devamp ya cubre la necesidad; no se generaliza a N secciones con marcadores
  (tecla M). Referencia histórica en `docs/archive/investigacion-hallazgos-2.md:30` y `diseno.md` §1b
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
- [x] **13 "booth" en `documentation/` — HECHO s99**: `plugin-api.md` (7), `control-api.md` (3),
  `manual/03-interface.md` y `manual/11-plugins.md`, y `examples/shot-log/README.md`. Sustituido por
  lo que el código distingue: `loopback` en la documentación técnica, "the machine running OBS" en
  el manual, que no usa vocabulario de red en ninguna otra página. Cero restantes en texto fuente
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
- [x] **`copyUrl` dice "Copied" en el panel de LAN sin copiar nada — ARREGLADO s96** (`a7ba316`).
  `clipboard.mjs` (puro, 5 tests) intenta la API asíncrona, cae al `textarea` + `execCommand` —la única
  vía que funciona sobre HTTP plano— y **devuelve si copió algo**; el panel lo dice cuando no. Sonda
  `probe_copy_url.py` 5/5 (quita las dos vías a mano: eso es del navegador, no del panel), caen 3 en
  negativo. **La rama de LAN no se puede medir offline**: `127.0.0.1` es contexto seguro y allí la API
  existe siempre
- [x] **El media de una cue *owned* de Action Button no se relativiza ni se resuelve — ARREGLADO s96**
  (`54eb4a2`). Eran **cuatro** bucles, no los tres que decía esta entrada: `relink_missing_media` tenía
  el mismo agujero. Las tres funciones pasan a operar sobre una `Cue&` y un recorrido único
  (`for_each_cue_deep`) que incluye las cues *owned* y sus hijos. Tres tests de core **vistos fallar**
  antes (ruta absoluta guardada, relink que no llegaba, autosave igual). Los shows de ejemplo
  regenerados salen byte a byte idénticos, así que el cambio no altera lo commiteado
### Cerrado (detalle en History / `.archive/state-history-2026-07.md` / `.archive/state-history-2026-08.md`)

- [x] Hitos base: investigación, PoC (`docs/archive/poc-resultados.md`), diseño (`docs/diseno.md`), planes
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


### Cerrada en la sesion 100, el mismo dia de esta particion

- [ ] **Mantenimiento de `state.md`: 843 líneas, objetivo 300** (s97; eran 1212 al empezar la sesión y
  1324 antes de s91). s78-s86 movidas en s91 y **s87-s93 en s97**, las dos tandas a
  `.archive/state-history-2026-08.md` **por concatenación, sin reescribir una línea**, con cuatro
  comprobaciones: la partición reconstruye el original, el bloque entra intacto, el cuerpo previo del
  archivo no cambia, y la parte conservada es idéntica al original. **El objetivo de 300 no se alcanza
  archivando History**: medido hoy, History son 241 líneas y el resto es TODO (353), Build (177) y 72
  entre la cabecera, Goal, Origin, System y el plan de s62. Archivando también las sesiones vivas
  (s94-s96) quedarían ~600. Bajar a 300 exige decidir sobre TODO y Build, que no es archivar sino
  reescribir

### Texto anterior de siete entradas abiertas, reescritas en la sesion 100

Cuatro smokes en vivo fusionados en una sola entrada (pedian el mismo montaje) y tres
entradas acortadas: su inventario o su historial de correcciones ya estaba contado en
History. Se copia aqui tal cual antes de sustituirlo.

- [ ] Diferidos del editor de audio pendientes (grupo C, tras el A+B cerrado en s56/57/58/59):
  (4) thumbnails de vídeo; (6) precomputar peaks al importar. Resueltos: (1) zoom+scroll s58,
  (2) loop points+devamp s59, (3) keypoints de automatización volumen s66 + estéreo/pan s70 (el
  varispeed ligado se descartó s70), (5) onda estéreo/N-canales s57, (7) fade curves s56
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
- [ ] **Smoke en vivo de los arreglos de avisos (s98) — PENDIENTE**. Lo que ninguna sonda offline
  puede afirmar: (1) una cue `obs` que apunta a una escena, un source, un filtro o un hotkey que ya
  no existe, y una `transition` con Studio Mode apagado — que salga el toast y la línea del Log con
  el nombre exacto, y que el mismo fallo desde un plugin (capacidad `obs`) salga **sin** marcar
  ninguna fila; (2) la entrada OSC caída de verdad: ocupar el 9000 con otro programa antes de
  arrancar OBS y ver el aviso en Settings → Control con el puerto; (3) el Browse deshabilitado en el
  panel de LAN y vivo en el dock; (4) un rechazo real de un editor de Settings (el de la sonda es
  `fetch` saboteado, no el bridge)
- [ ] **Smoke en vivo de los arreglos de s96 — PENDIENTE**. Lo que ninguna sonda offline puede afirmar:
  (1) en el panel de LAN, que **Copy copia de verdad** (el fallback de `execCommand`) y que dice que no
  cuando no puede; (2) que la IP que Network enseña la primera es la de la LAN (`192.168.1.20`) y no la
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
- [ ] **Recorrido sensorial del tour de ejemplo — PENDIENTE desde s95**, lo único que le falta al
  entregable. Lo medible ya está automatizado y en verde (`tools/debug/walk_tour.py`, 6/6: duración
  real del fade, choke, los dos retriggers, la desarmada y el Action Button). Queda lo que exige
  ojos y oídos: los fades de la cue 2, el barrido de pan de la 3, la geometría deformada de la 4, y
  que los cuatro modos de grupo (6-9) se comporten distinto entre sí. **Si una cue no hace lo que
  promete su nombre, se arregla la cue y se regenera**: pasó una vez en s95, la 12 prometía apilar
  una segunda voz con un audio de 400 ms y se cambió a `loop.wav`. De las 26 cues, **hoy no se sabe**
  si alguna miente: eso es lo que mide este recorrido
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
