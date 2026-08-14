# spectra — MIDI/OSC input triggers (design)

Fecha: 2026-07-28 (sesión 73)
Punto del plan: 7 (control externo), mitad de **entrada**. Ambos protocolos (OSC + MIDI) en un slice.

## Alcance

Un mensaje entrante (MIDI u OSC) dispara **acciones del sistema**. El usuario mapea su superficie de
control (pad, mesa, tablet con TouchOSC, otro software) a lo que spectra sabe hacer. Se implementan los
**dos protocolos a la vez** porque el andamiaje (abstracción de binding, learn, dispatch, UI) es común;
solo cambian el listener concreto y la forma del identificador. Cierra la mitad de entrada del punto 7;
salida MIDI/HTTP y el feedback a superficies son slices posteriores.

Decisiones de encuadre (usuario, esta sesión):
- Slice = **entrada completa OSC + MIDI**, aceptando RtMidi como dependencia nueva. Diseñar la
  abstracción viendo los dos protocolos evita que quede sesgada hacia uno (MIDI trae note-on/off,
  velocity, CC que OSC no tiene).
- **Modelo unificado `TriggerBinding { source, action }`** con catálogo de acciones **abierto**
  (punto de extensión), no targets hardcodeados. Generaliza el "enfoque A" de s72 (que colgaba el
  binding del `ButtonSlot`): los bindings son una colección propia; "pulsar el Action Button N" es
  **una** acción posible entre otras.
- Alcance de acciones (opción A, no la API cruda como modelo aparte): Action Button, transporte,
  cue directa, y **`command`** (comando de bridge parametrizado) — este último **es** la API OSC cruda
  tipo QLab (`/cue/3/start`), dentro del mismo modelo, sin un segundo mecanismo solo-OSC.
- Semántica de disparo: eventos discretos on/off. El **valor** del mensaje (velocity / valor de CC /
  args OSC) **se propaga** al dispatcher aunque las acciones de hoy lo ignoren, para no reconstruir el
  camino de datos cuando exista una acción continua.
- Asignación: **Learn** como vía principal (captura el último mensaje entrante) + edición manual.
- Persistencia: los **bindings van en el `Show`** (viajan con el espectáculo); el **puerto OSC de
  escucha** en app settings (de la máquina). Los dispositivos MIDI no se configuran: se abren todos.
- **Varias acciones por mismo source** permitido (un pad dispara N cosas); duplicados = función, no error.
- Runtime nativo diseñado **bidireccional-ready**; solo se implementa la recepción. Feedback a la
  superficie (LEDs) = con la salida MIDI, slice posterior.

Filosofía sin-MVP (memoria `spectra-no-mvp-philosophy`, reforzada esta sesión): sin lenguaje "v1/v2";
el extension-point se diseña completo desde el principio. Lo que se aplaza son variantes que se pueblan
sobre el mismo andamiaje, nunca la abstracción.

## Fuera de alcance (este slice)

- **Salida** MIDI-out / HTTP-out (cue-types de integración, hermanos de la cue OSC de s72).
- **Feedback a superficies** (encender LEDs de la mesa): es salida; depende del runtime de envío.
- Filtrado por dispositivo MIDI (se abren todos; el modelo no lo impide).
- Acciones **continuas** (mapear fader→volumen de bus): el camino del valor queda tendido, la acción
  se añade cuando exista un target continuo.
- **Aftertouch** queda declarado en el enum de mensaje pero no se puebla (casi nadie lo usa para
  triggers). Note-On, CC y **Program Change** sí se implementan y prueban en este slice.

## Protocolos — referencia

### OSC 1.0 (entrada)

Fuente: OSC 1.0 spec (ccrma.stanford.edu/groups/osc); el decoder inverso del encoder de s72.

- Datagrama UDP = OSC-string de address + OSC-string de type-tag + argumentos, cada uno padded a
  múltiplo de 4 bytes, big-endian.
- El decoder de entrada extrae el **address** (para el match) y, si se piden, los args (para propagar
  el valor). El disparo es el hecho de recibir el address; los args viajan al dispatcher.
- Reusa el conocimiento del receptor `tools/debug/osc_listen.py` (s72, decodifica OSC 1.0).

### MIDI (entrada)

Fuente: MIDI 1.0 (bytes de estatus de canal). RtMidi entrega mensajes ya troceados.

- **Note-On** (status `0x9n`, n=canal 0-15): nota 0-127 + velocity. Velocity 0 = note-off por convención
  (no dispara).
- **Control Change** (status `0xBn`): nº de CC 0-127 + valor 0-127. Dispara al **cruzar al alza** un
  umbral (valor ≥ 64, "botón pulsado"); el valor se propaga.
- **Program Change** (status `0xCn`): nº de programa 0-127. Evento puntual, sin umbral.
- **Note-Off** (`0x8n` o note-on con velocity 0) no dispara (no hay acción de "soltar").

## 1. Modelo de datos (core)

Molde: `struct Bus` / `struct OscDestination` (`core/include/spectra/show.h`) — lista con nombre e id,
referenciada, serializada en show_io. El core es agnóstico a OBS **y a MIDI/OSC como plataforma**: los
identificadores de protocolo (canal, nota, address) son **datos genéricos** que el core puede guardar
sin ejecutarlos; el host es quien abre sockets/RtMidi y ejecuta la acción.

- `struct TriggerSource` — el mensaje que activa el binding:
  - `kind`: `midi_note` / `midi_cc` / `midi_pc` / `osc`.
  - MIDI: `int channel` (1-16), `int number` (nota o nº de CC/programa).
  - OSC: `std::string address`.
- `struct TriggerAction` — qué ejecutar; catálogo **abierto**:
  - `kind`: `action_button` / `transport` / `cue` / `command`.
  - Forma: **`{ std::string kind; nlohmann::json params; }`** — params **opaco por kind**, no un struct
    con campos por acción. Mantiene el core agnóstico al catálogo y hace el eje extensible sin tocar el
    tipo (añadir una acción = un kind nuevo que el host sabe ejecutar, cero cambios en core). Coherente
    con `Cue::params`. Formas de `params` por kind:
    `action_button` → `{page,row,col}`; `transport` → `{op:"go"|"stop"|"panic"|"next"|"prev"|"pause"|"resume"}`;
    `cue` → `{cue_id, mode:"select"|"go"}`; `command` → `{command, args:{...}}` (la API cruda).
- `struct TriggerBinding { std::string id; TriggerSource source; TriggerAction action; bool enabled{true}; };`
- `Show` gana `std::vector<TriggerBinding> triggers;` + `find_trigger(id)`. Aditivo, sin bump de
  `format_version`.
- El core **no interpreta** el catálogo de acciones ni ejecuta nada: solo guarda, edita y serializa.

## 2. Runtime de recepción + dispatch (host)

### Threading — el listener produce, el engine casa y ejecuta (gap-check 1)

Modelo verificado contra el código, distinto del que asumía el borrador (que copiaba los bindings a un
router estilo `OscSender::set_destinations`): **no hay copia de bindings ni sync**. La recepción y el
matching viven en hilos distintos, y el punto de unión es la cola del engine:

- **Salida** (s72, `real_osc_sender.h`): crea un `QUdpSocket` local por envío porque el `EngineThread`
  es un `std::thread` **sin event loop de Qt**. La **recepción** no puede: un socket a la escucha
  necesita event loop (`QUdpSocket::readyRead`, hilo Qt) y RtMidi trae **su propio hilo de callbacks**.
- El **listener** (Qt/RtMidi) solo **produce** un `InboundMessage` y lo **postea al engine**:
  `g_engine->post([msg](Engine& e){ dispatch_trigger(...); })`. `EngineThread::post` es **thread-safe
  desde cualquier hilo** (mutex + `std::deque` + condvar, `engine_thread.h:30-32`), así que el callback
  de RtMidi postea directo sin salto intermedio a Qt. Molde exacto: los hotkeys (`plugin_main.cpp:68`,
  también engine-agnósticos del hilo) y el autosave timer (`plugin_main.cpp:224-230`).
- El **matching contra `e.show().triggers` vivo, el dispatch y el learn ocurren en el engine thread**,
  leyendo el show directamente (molde `begin_serve_media`, `bridge_server.cpp:244`, que lee
  `e.show().find_cue` en el engine thread). **Sin copia, sin `set_bindings`, sin mutex.** Esto también
  hace los comandos add/edit/remove_trigger más simples que los de destino OSC: **no** necesitan un
  `sync` (no hay estado externo que refrescar; el dispatch relee el show).

### Seam de entrada `TriggerInput` (solo listeners)

Molde: `OscSender` (`host/include/spectra_host/osc_sender.h`) — interfaz + real (plugin) + fake (tests).

- `virtual void start() / stop();` — abre/cierra listeners.
- `on_message(std::function<void(InboundMessage)>)` — el plugin conecta este callback a un
  `g_engine->post(...)` que construye el `BridgeContext` y llama `dispatch_trigger` (igual que el
  autosave timer conecta su tick).
- `struct InboundMessage { TriggerSource source; int value; std::vector<...> osc_args; bool from_loopback; };`
  — normaliza MIDI y OSC. `value` = velocity / valor de CC (para acciones continuas futuras);
  `from_loopback` = MIDI siempre true, OSC según la IP del datagrama (`readDatagram`).
- **Real** (plugin): `QUdpSocket` **bind a `QHostAddress::AnyIPv4`** en `osc_input_port` (recibe de la
  LAN, coherente con el acceso de red de s69; `from_loopback` se deriva de la IP de origen del datagrama
  en `readDatagram`). Puerto ocupado → log de error y OSC-in deshabilitado (sin puerto efímero: un
  emisor externo necesita un puerto conocido; MIDI sigue funcionando). Más RtMidi (§Build). Ambos
  producen bytes → parseo puro → `InboundMessage`.
- **Fake** (tests): método `inject(InboundMessage)` que invoca el callback → el dispatch se ejercita
  **sin red ni hardware**, como `fake_osc_sender`.

### `dispatch_trigger` (engine thread)

Función host `dispatch_trigger(BridgeContext& ctx, const InboundMessage& msg)`:

- Si `ctx.session->learning`: **guarda** `msg` en `ctx.session->last_captured` y **no** despacha
  (modo Learn). Si no, procede al matching.
- Casa `msg.source` contra **todos** los `binding.enabled` de `ctx.engine.show().triggers` cuyo `source`
  coincida y ejecuta **cada** acción que case (varias por source permitido). MIDI CC casa al **cruzar al
  alza** el umbral; el valor viaja adjunto.
- Ejecuta la acción según su `kind` (ver §4 la ejecución real de cada una); una acción `command` de red
  (`!from_loopback`) que sea `command_needs_loopback` se **rechaza** (gate de s69 replicado aquí, porque
  vive en la capa HTTP, no en `apply_command`).
- Referencia ausente (cue borrada, slot vacío, comando desconocido) → **no-op logueado**, no crashea.

### Modo Learn (gap-check 1)

Estado efímero en `SessionState` (`bridge_commands.h:19`, engine-thread-owned, ya se pasa `&g_session`),
**no** en un router: `bool learning; std::optional<InboundMessage> last_captured;`. `learn_start`/`stop`
(comandos de `apply_command`) mueven el flag; el mensaje entrante, en `dispatch_trigger`, rellena
`last_captured` cuando `learning`; `learn_poll` lo lee y lo devuelve como `source`. Todo engine thread,
monohilo. La UI pultea (molde `preview_state` de s65).

### Ciclo de vida (gap-check 1)

Nuevo global Qt-side (`g_trigger_input`), creado en `obs_module_post_load` **tras** `g_engine`; su
`on_message` se conecta a un `g_engine->post` que arma `BridgeContext{e, g_buses.get(), &g_session,
g_osc.get()}` (el ctx **completo con osc**, porque una acción `command` puede necesitarlo) y llama
`dispatch_trigger`. En `obs_module_unload`, siguiendo el orden documentado (`plugin_main.cpp:241-252`):
**parar el listener primero** (`g_trigger_input->stop()`, deja de postear), **luego** el engine join,
**luego** destruir. Así ningún mensaje llega a un engine en apagado.

### Parseo puro vs listener (dónde vive cada cosa)

- **Módulos puros, en AMBOS targets** (molde `osc_message.cpp`, que ya está en tests y plugin,
  `CMakeLists.txt:31,106`): `parse_midi(bytes) -> std::optional<InboundMessage>` (status byte → note-on/
  cc/pc/canal/número/valor; note-off y note-on velocity 0 → `nullopt`, no disparable) y el **decode OSC**
  de entrada (añadido a `osc_message` junto al encode de s72). Testeables **sin** RtMidi ni Qt.
- **Real listener** (`real_trigger_input.{h,cpp}`, plugin-only, molde `real_osc_sender` que solo entra
  en el target del plugin, `CMakeLists.txt:94`): QUdpSocket + RtMidi producen bytes → llaman al parseo
  puro → emiten `InboundMessage`. El seam `trigger_input.h` (interfaz) y el **fake** (tests) no tocan
  RtMidi/Qt.

### Build — RtMidi (gap-check 2)

- **RtMidi** es cross-platform (WinMM/WinRT en Windows, CoreMIDI en macOS, ALSA/JACK en Linux). No cierra
  la puerta a Mac; la barrera Mac del plugin es preexistente (build/deploy Windows).
- **No existe `third_party/` en la raíz** (verificado); el core tiene `core/third_party` (catch2,
  nlohmann). RtMidi (`RtMidi.cpp`/`RtMidi.h`, amalgama) va en un dir nuevo (p.ej. `host/third_party/rtmidi`)
  añadido **solo** al `add_library(spectra-obs MODULE ...)`, **nunca** a `spectra-host-tests`.
- **Windows**: definir `__WINDOWS_MM__` y **enlazar `winmm`** (target_link_libraries del plugin).
  `Qt6::Network` ya está enlazado (`CMakeLists.txt:80,127`) → QUdpSocket de recepción sin cambio.
- **Adquisición**: RtMidi es MIT (compatible con GPL-3.0 del proyecto); los 2 archivos hay que **traerlos
  de thestk/rtmidi** (requiere red; paso de logística del plan, como los deps prebuilt de OBS).
- **RtMidi no tiene hotplug por eventos**: se abre **un `RtMidiIn` por puerto** de entrada (no hay
  "abrir todos" en una llamada) y se **pollea `getPortCount()`** (QTimer ~1-2 s en el hilo Qt) para
  abrir/cerrar objetos al conectar/desconectar dispositivos. "Todos los puertos" = N objetos `RtMidiIn`
  con callback cada uno.

## 3. Persistencia (show_io, core)

- Serializar/deserializar `triggers` en `core/src/show_io.cpp` (`show_to_json` / `show_from_json`),
  calcando buses/osc_destinations. Ausente = lista vacía, sin migración.
- Un binding cuya acción referencia algo ausente (cue borrada, slot inexistente) **degrada a broken** en
  el dispatch (no bloquea la carga), coherente con la degradación de refs del proyecto (§3).

## 4. Bridge + comandos + ejecución de acciones

### Snapshot y comandos de binding

- El **snapshot** serializa el show entero vía `show_to_json` (patrón citado s72
  `bridge_snapshot.cpp:47`), así que `triggers` **viaja solo** al añadirlo a show_io; el panel lo lee
  para el gestor de bindings.
- Comandos **undoable** de bindings (molde `add/edit/remove_osc_destination`, `bridge_commands.cpp:328`):
  `add_trigger` (id por `new_id()`), `edit_trigger`, `remove_trigger` (quita+restaura, undo re-inserta
  con el mismo id). **Sin `sync`** (a diferencia de los de destino OSC, que llaman `sync_osc`): el
  dispatch relee el show vivo, no hay estado externo. Requieren comandos de core nuevos
  `Add/Edit/RemoveTriggerCommand` (molde `AddOscDestinationCommand`, `commands.h`).
- **Learn** (poll, molde `preview_state`): `learn_start` / `learn_stop` (mueven `ctx.session->learning`)
  + `learn_poll` (devuelve `ctx.session->last_captured` como `source`, o vacío).
- `AppSettings` gana `int osc_input_port{9000};` (molde `network_port{4470}`, `app_settings.h:17`) +
  su round-trip en `app_settings_{from,to}_json` + test. Default 9000 (libre; el 4470 es el panel HTTP).
- `set_osc_input_port` (gateado a loopback vía `command_needs_loopback` — añadir el cmd a
  `bridge_routes.cpp:89`; molde `set_network_port` de s69; valida 1..65535; persiste con
  `write_app_settings` vía el `port_writer` inyectado, `plugin_main.cpp:189`; toma efecto al reiniciar
  el listener).
- `BridgeContext` **no cambia de forma** para los triggers (learn usa `ctx.session`, ya presente; el
  dispatch de `command` usa `ctx` completo). No hace falta añadirle un router.

### Ejecución de cada acción (gap-check 1 — lo que existe y lo que falta)

- **`transport`**: `go`/`panic`/`pause`/`resume` ya están en `apply_command` (`bridge_commands.cpp:104`).
  **`next`/`prev` NO están expuestos** aunque el engine tiene `select_next()`/`select_prev()` (los usan
  los hotkeys, `plugin_main.cpp:94,97`) → **añadir comandos `next`/`prev`** a `apply_command` (2 líneas
  c/u). **No existe un "stop" global** separado de `panic`; el set de transporte es
  `go`/`panic`/`pause`/`resume`/`next`/`prev` (nada de "stop" global — para parar una cue concreta está
  `stop_cue`).
- **`cue`**: `select(cue_id)` (standby) o `play_cue(cue_id)` (disparo directo), ambos en `apply_command`.
- **`action_button`**: **camino host nuevo**. Hoy el disparo de un botón se resuelve en el **cliente**
  (`resolveButtonCue`/`activeSet`, `action_buttons.mjs`): slot→cue (cue_ref→`find_cue`, o cue propia
  del slot) y postea `play_cue`. **No hay comando host que dispare un botón por celda** → añadir
  `press_button {page,row,col}` a `apply_command` que resuelva el slot del set activo a su cue y llame
  `engine.trigger` (portando la resolución del cliente). `action_button` despacha este comando.
- **`command`**: ejecuta `apply_command(ctx, {cmd, ...params})`. Hereda **exactamente** la superficie de
  `apply_command` — que es la que la LAN ya tiene hoy (s69: GO, disparo, edición en memoria). Los
  diálogos de cabina **no son alcanzables**: `open_show`/`pick_file`/`import_media` **no están en
  `apply_command`** (se manejan en `handle`/`begin_*`, `bridge_server.cpp:198-201`); `save_show` sí está
  pero gateado. Para un trigger de red, `dispatch_trigger` aplica `command_needs_loopback` antes de
  llamar (§2 Seguridad).

## 5. UI (panel)

- **Pestaña nueva "Control"** en el panel inferior (molde `buses.js` / `osc_destinations.js`, pestaña
  siempre disponible, no gateada por tipo de cue). Lista de bindings; cada fila:
  - **Source legible**: nota MIDI como nombre (`C3`, canal), CC como `CC#n ch m`, OSC como su address.
    Módulo puro de formateo con test node.
  - **Editor de acción**: `Dropdown` de tipo de acción (regla s33: `Dropdown`, no `<select>` nativo) +
    los campos del kind: `transport`→`Dropdown` de op; `cue`→`Dropdown` de cue del show + modo
    select/go; `action_button`→page/row/col del set activo; `command`→campo de comando + params (JSON,
    uso avanzado = la API cruda).
  - Botón **Learn** (arma la captura; al llegar un mensaje disparable, rellena el source), botón borrar.
  - Botón "+ binding".
- **Catálogo de acciones**: la UI conoce los 4 kinds de este slice. El eje es extensible **host-side**
  (añadir un kind = un case en `dispatch_trigger`); un descriptor de acciones **servido** (molde
  `descriptors_json` de cue-types) para que la UI descubra kinds de plugins llega con el **sistema de
  plugins v1** (comparte este runtime, ver TODO s71) — no rehace la UI, que ya es editor-por-kind.
- **Puerto OSC de escucha** editable desde el **dock local** (visible solo en local, patrón `IS_LOCAL`
  de s69), en el modal de red o en la propia pestaña Control. Postea `set_osc_input_port`.
- **Módulos puros** (formateo de source legible, edición de binding) con tests node, estilo del proyecto
  (`osc_args.mjs`, `automation.mjs`).
- Strings nuevas en `strings.json` y, si son de plugin, `locale/en-US.ini`.

## 6. Testing

- **Core**: round-trip de `TriggerBinding`/`triggers` en show_io; `find_trigger`.
- **Host — parseo**: bytes MIDI → `InboundMessage` (note-on, note-on velocity 0 = off, CC con umbral,
  program change); decode OSC entrante → address + args + `from_loopback`, contra datagramas conocidos.
- **Host — `dispatch_trigger`** (con **fake** `TriggerInput`): `inject` de un mensaje casa el binding y
  ejecuta la acción; **varias acciones por mismo source** disparan todas; `enabled=false` no dispara;
  CC por debajo del umbral no dispara; el valor se propaga; Learn (`session.learning`) captura y **no**
  despacha; referencia ausente degrada sin crashear; acción `command` de red (`!from_loopback`) que es
  `command_needs_loopback` se rechaza; MIDI (local) la ejecuta.
- **Host — comandos**: add/edit/remove trigger round-trip + undo restaura con mismo id; `next`/`prev`
  mueven el playhead; `press_button` resuelve el slot activo y dispara su cue; `set_osc_input_port`
  valida y gatea a loopback.
- **UI**: módulos puros (formateo de source, edición de binding) — tests node; sonda CDP offline contra
  `dev_server` (crear binding, Learn simulado, fijar acción, round-trip de comandos).
- **dev_server**: servir `triggers` en el snapshot y manejar los comandos nuevos (+ un `inject`/`learn`
  simulado para la sonda, patrón del proyecto de extender el server para la sonda).
- RtMidi **fuera** del target de tests (aislado por el seam).

## Invariantes respetados

- §5 (lo que afecta a la salida del show corre host-side): el listener, el dispatch y la ejecución de
  acciones viven en el host (el matching en el engine thread); el core solo guarda datos. Coherente con
  s71 (`trigger-source` = eje v1, host-executed; runtime nativo MIDI/OSC/HTTP la única pieza nativa).
- Contrato de datos opacos: el core no interpreta el catálogo de acciones; el eje es extensible.
- Patrón seams+fakes para todo lo que toca el mundo real (red, hardware MIDI).
- Gate de seguridad de red de s69 reutilizado, no reinventado.

## Gaps cerrados (gap-check 1, contra código)

1. **Threading**: NO copiar bindings a un router (el borrador lo asumía, molde `OscSender`); la
   recepción es Qt/RtMidi y el show vive en el engine → el listener **postea** al engine y el matching
   relee `e.show().triggers` (molde `begin_serve_media`, `bridge_server.cpp:244`). `EngineThread::post`
   es thread-safe (`engine_thread.h:30-32`) → el hilo de RtMidi postea directo.
2. **Gate de red**: vive en la capa HTTP (`bridge_server.cpp:186`), **no** en `apply_command` → hay que
   replicar `command_needs_loopback` en `dispatch_trigger` con `from_loopback` (IP del datagrama).
3. **Superficie de `command`**: los diálogos de cabina no están en `apply_command` (`begin_*` en
   `handle`) → inalcanzables por construcción; `command` hereda la superficie LAN de s69.
4. **Transporte**: `next`/`prev` no expuestos (existen en el engine, `plugin_main.cpp:94,97`) → añadir 2
   comandos; no hay "stop" global (es `panic`).
5. **`action_button`**: no hay comando host de disparo por celda (hoy en el cliente `resolveButtonCue`)
   → añadir `press_button {page,row,col}` que resuelva el slot activo y llame `engine.trigger`.
6. **Comandos de binding sin `sync`** (a diferencia de destino OSC): el dispatch relee el show vivo.
7. **Learn efímero en `SessionState`** (`bridge_commands.h:19`, ya se pasa `&g_session`), no en router.
8. **Ciclo de vida**: molde autosave timer (`plugin_main.cpp:224-230`) para conectar `on_message`→post;
   parar el listener antes del engine join (orden `plugin_main.cpp:241-252`).

## Gaps cerrados (gap-check 2, contra código)

1. **RtMidi/build**: no hay `third_party/` raíz (el core tiene el suyo); RtMidi va en un dir nuevo
   añadido **solo** al `add_library(spectra-obs ...)`, nunca a `spectra-host-tests` (molde
   `real_osc_sender.cpp`, `CMakeLists.txt:94`). Windows: `__WINDOWS_MM__` + enlazar `winmm`.
   `Qt6::Network` ya enlazado (`CMakeLists.txt:80,127`).
2. **Parseo puro separable**: `parse_midi` y el decode OSC son módulos puros (molde `osc_message.cpp`,
   en ambos targets, `CMakeLists.txt:31,106`) → testeables sin RtMidi/Qt; el listener real solo produce
   bytes.
3. **RtMidi sin hotplug por eventos**: un `RtMidiIn` por puerto + polling de `getPortCount()` (QTimer);
   "todos los puertos" = N objetos.
4. **`AppSettings.osc_input_port{9000}`** (molde `network_port`, `app_settings.h:17`) + round-trip + test.
5. **OSC bind a `AnyIPv4`** (recibe LAN, s69); `from_loopback` por IP de origen; puerto ocupado → OSC-in
   off (sin efímero), MIDI sigue.
6. **Comandos de core** `Add/Edit/RemoveTriggerCommand` calcan **exactamente** los de OscDestination
   (`commands.h:228-274`: Add push+erase, Edit before/after con `find_trigger`, Remove con
   `removed_`+`index_` en el `.cpp`). Show gana `std::vector<TriggerBinding> triggers` + `find_trigger`.
7. **show_io**: `trigger_to_json`/`from_json` + bucles, molde `osc_destinations` (`show_io.cpp:309,379`);
   ausente = lista vacía.
8. **Learn solo captura disparables**: `parse_midi` devuelve `nullopt` para note-off / velocity 0, así
   que el learn nunca captura un "soltar".
9. **Catálogo de acciones**: UI con los 4 kinds; extensible host-side (case en `dispatch_trigger`); el
   descriptor servido para kinds de plugins llega con el sistema de plugins v1.

## Pendiente (logística del plan, no bloqueante)

1. **Adquisición de RtMidi** (2 archivos MIT de thestk/rtmidi; requiere red) — paso del plan, como los
   deps prebuilt de OBS.
2. Confirmar en el `.cpp` de `EngineThread` que `post` toma el mutex antes de encolar (la cabecera lo
   sugiere `engine_thread.h:30-32`; el diseño depende de ello para el hilo de RtMidi).
