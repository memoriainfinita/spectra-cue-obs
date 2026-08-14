# spectra — OSC output cue (design)

Fecha: 2026-07-27 (sesión 72)
Punto del plan: 7 (control externo), mitad de **salida**. Primer slice.

## Alcance

Cue-type de integración `osc` que, al dispararse, **emite un mensaje OSC por UDP** hacia un
destino con nombre. Vive en una lista/grupo como cualquier cue (GO, auto-follow, choke). Es la
mitad de salida del punto 7; la entrada (triggers) y los hermanos MIDI-out/HTTP-out son slices
aparte que heredan este patrón.

Decisiones de encuadre (usuario, esta sesión):
- Orden del punto 7: elegido el asistente. Slice 1 = salida OSC por ser el de menor riesgo (encoding
  OSC + UDP por Qt, cero dependencias nuevas) y el que asienta el patrón de cue-type de integración.
- Destinos de red = destinos con nombre a nivel de show (opción A), no host:puerto embebido por cue.
- Encoding OSC = **encoder propio puro** con el juego de tipos completo (`i`/`f`/`s`/`T`/`F`), testeado
  a nivel de bytes contra los ejemplos de la spec OSC 1.0. Se descartó **oscpp** (la vía "usar lib
  vetada") al verificar que su cliente excluye los tipos opcionales `T`/`F` (solo `i`/`f`/`s`/`b`) y
  construye el type-tag de forma atómica en `openMessage`, sin permitir inyectar tags: usarla obligaría
  a **cortar los booleanos**, un recorte por limitación de herramienta que la filosofía sin-MVP rechaza.
  El encoder propio es además el idiomático del proyecto (módulos puros con tests de bytes exactos:
  `envelope`, `fadeout`, `corner_pin`) y da **cero dependencias externas**. Transporte = `QUdpSocket`
  tras un seam.
- "Robustos y precisos": argumentos OSC tipados explícitos.

## Fuera de alcance (este slice)

- MIDI-out, HTTP-out (cue-types de integración hermanos, mismo patrón, después).
- OSC bundles / timetags (v1 = un mensaje por cue; los grupos componen varias cues).
- Tipos de argumento más allá de `i` / `f` / `s` / `T` / `F` (blob `b`, arrays, timetags: el encoder
  propio los hace triviales de añadir cuando surja la necesidad).
- Toda la entrada / triggers (enfoque A sobre la superficie de botones, slice posterior).

## OSC 1.0 — referencia de encoding

Fuente: OSC 1.0 spec (ccrma.stanford.edu/groups/osc). Es lo que implementa el encoder propio.

- Mensaje = OSC-string de dirección + OSC-string de type-tag + argumentos.
- OSC-string: bytes ASCII + null, rellenada con nulls hasta **múltiplo de 4 bytes**.
- Type-tag string: empieza por `,`, un carácter por argumento (ej. `,ifs`), también padded a 4.
- `i` = int32 big-endian (4 bytes). `f` = float32 big-endian (4 bytes). `s` = OSC-string padded.
- `T` / `F` (true/false): van **solo en el type-tag**, sin bytes de payload.
- Todo argumento queda alineado a 32 bits.

## 1. Modelo de datos (core)

Molde: `struct Bus` (`core/include/spectra/show.h`), lista con nombre referenciada por id.

- `struct OscDestination { std::string id; std::string name; std::string host; int port; };`
- `Show` gana `std::vector<OscDestination> osc_destinations;` y `find_osc_destination(id)`.
- La cue `osc` es **params-opaca** (contrato de `Cue::params`, igual que la OBS cue): el core no
  aprende qué es OSC. Forma de los params:
  ```json
  {
    "destination": "<dest_id>",
    "address": "/scene/3/go",
    "args": [ {"type": "i", "value": 3}, {"type": "f", "value": 0.5}, {"type": "T"} ]
  }
  ```
  `type` ∈ `i` (int32) / `f` (float32) / `s` (string) / `T` / `F`. `T`/`F` sin `value`.
- Cambio en core = **solo la lista de destinos**. La cue no añade cue-type al core.

## 2. Cue-type + ejecución (host)

Molde exacto: `ObsCueType` / `ObsCueInstance` (`host/src/obs_cue.cpp`) — cue-type de integración
host-side, acción instantánea, fire-and-forget.

### Resolución del destino (gap-check 1)

Verificado en `plugin_main.cpp`: los cue-types se registran (`g_registry.register_type(...)`, líneas
131-136) **antes** de crear el engine (línea 138) y reciben sus dependencias vía objetos-manager
creados antes (`BusManager`, `ChannelPool`), **no** vía el engine/show. Por eso el destino no se
resuelve leyendo el show desde el cue-type.

Patrón adoptado (calcando `BusManager`): un objeto **`OscSender`** creado antes del registry, al que
`OscCueType` guarda por referencia. `OscSender` **posee el mapa vivo de destinos** (`id → {host,port}`)
y hace el envío. Como los destinos son **datos puros** (sin objeto OBS nativo que sincronizar, a
diferencia de los buses), el sync es una simple asignación: tras `open_show` y tras cada comando de
destino se hace `osc->set_destinations(engine.show().osc_destinations)` — el análogo de
`BusManager::sync_native_to_show` (`bridge_commands.cpp:527,540`).

### `OscCueType` / `OscCueInstance`

- `class OscCueType : public spectra::CueType`:
  - `id() == "osc"`.
  - `duration_of() == Ms{0}` (acción instantánea, como la OBS cue).
  - `descriptor()`, `validate()`, `default_params()`, `create_instance()`.
  - Construido con `(OscSender& sender)`.
- `OscCueInstance` implementa `start()` con la acción; `stop()`/`pause()`/`resume()`/`fade_to()` como
  **no-ops** y `duration() == Ms{0}` (son pure virtual en `CueInstance`, `cue_type.h:48-52,80`; la OBS
  cue las deja igual, `obs_cue.cpp:65-69`).
- `OscCueInstance::start()`:
  1. `bytes = osc_message::encode(address, args)`.
  2. `sender_.send(destination_id, bytes)` — el sender resuelve `id → {host,port}` en su mapa; id
     ausente → no envía, log al `EventLogger` (patrón de errores de la OBS cue, `obs_cue.cpp:59-61`).
  3. `if (cb_.on_finished) cb_.on_finished();` — fire-and-forget (patrón de la OBS cue).
- `validate()`: params objeto con `destination` no vacío y `address` que empieza por `/`; cada arg con
  `type` válido y (salvo `T`/`F`) con `value` presente. `args` vacío es válido (un `/go/5` sin
  argumentos es legítimo). Un destino que ya no existe en el show **no** invalida (la cue es válida;
  falla en el envío y se loguea) — coherente con la degradación §3.
- `default_params()`: `{ "address": "/", "args": [] }` (sin destino hasta que el usuario elija; la cue
  queda "broken" por `validate` hasta que se asigna destino).

### Threading del envío (gap-check 1)

Verificado en `bridge_server.cpp:203-205`: `apply_command` corre dentro de `engine_.post(...)`, es
decir **en el hilo del engine**. `OscCueInstance::start()` también corre en el hilo del engine (el
engine crea y arranca instancias en su tick). Por tanto el `set_destinations` (tras comando) y el
`send` (en start) ocurren **ambos en el hilo del engine**: acceso monohilo al mapa, **sin mutex**.

El envío es un `sendto` UDP no bloqueante: **no** necesita el hilo UI de OBS (a diferencia de los
setters de libobs, que `RealObsBackend` marshalea con `obs_queue_task`, `real_obs_backend.h:69-70`).
El `OscSender` real posee un `QUdpSocket` usado solo desde el hilo del engine para `writeDatagram`
(enviar no requiere `bind` ni event loop). Marshalear al hilo UI se descarta: innecesario y añade
latencia al disparo.

### Encoder puro propio `osc_message`

- Módulo host puro (patrón de `envelope` / `fadeout` / `corner_pin`), **sin librería externa**.
- API: `std::vector<std::byte> encode(const std::string& address, const Args& args);` — construye el
  datagrama directamente en el `vector` (crece solo; sin buffer fijo ni overflow que gestionar).
- Implementa OSC 1.0 (ver referencia arriba): OSC-string de address padded a 4, type-tag `,` + un
  carácter por arg padded a 4, luego los payloads. Helpers internos: `put_string` (con padding),
  `put_i32_be` / `put_f32_be` (big-endian). `T`/`F` añaden su carácter al type-tag y **cero** payload.
- **Precisión de tipos**: un arg `f` cuyo `value` JSON sea entero (nlohmann `is_number_integer`) se
  codifica igualmente como **float32**; un `i` como **int32**. El tipo lo manda el `type` declarado,
  no la forma del JSON.
- **Verificado a bytes** contra vectores conocidos de la spec OSC 1.0 (ver §6): el modo de blindar un
  encoder propio contra los errores sutiles (padding, endianness, type-tag, `T`/`F` sin payload).

### Seam de red `OscSender`

Molde: `ObsBackend` (interfaz + real + fake). Además del envío, posee el mapa de destinos (arriba).

- `virtual void set_destinations(const std::vector<OscDestination>&) = 0;` — refresca el mapa.
- `virtual bool send(const std::string& dest_id, std::span<const std::byte> datagram) = 0;` —
  resuelve id→endpoint y envía; `false` si el id no existe.
- **Real** (plugin): `QUdpSocket::writeDatagram` a `host:port`.
- **Fake** (tests): mapa en memoria; registra `(dest_id, endpoint, bytes)` en un vector inspeccionable.

### Host: IP literal en v1 (gap-check 2)

`QUdpSocket::writeDatagram` necesita un `QHostAddress`. Un `host` que sea **hostname** exigiría un DNS
que, síncrono en el hilo del engine (tick ~5 ms), lo bloquearía. **v1 acepta solo IP literal**: la
validación del destino comprueba que `QHostAddress` la parsea (IPv4 unicast); `set_destinations`
guarda la `QHostAddress` ya parseada en el mapa (ninguna resolución en el camino de envío). Hostname +
DNS asíncrono, broadcast/multicast e IPv6 quedan como follow-up.

### Ciclo de vida del `OscSender` (gap-check 2)

Global como `g_buses`, debe **sobrevivir al engine** (envíos en vuelo durante el join). Se declara
junto a `g_buses` y en `obs_module_unload` se libera **después** del join del engine (molde del orden
de apagado `plugin_main.cpp:242-245`: bridge shutdown → engine join → destruir buses/sender).

### Build

- `osc_message.{h,cpp}` es un módulo host-side sin dependencias externas (solo la STL y nlohmann para
  leer los args), compilado en el target del host y en su target de tests. Sin cambios en el core ni en
  `third_party`.

## 3. Persistencia (show_io, core)

- Serializar/deserializar `osc_destinations` en `core/src/show_io.cpp` (`show_to_json` /
  `show_from_json`), calcando los buses. Ausente = lista vacía, sin migración.
- Los params de la cue `osc` ya hacen round-trip genérico (JSON opaco); sin trabajo extra.

## 4. Bridge + snapshot (gap-check 1)

- El **snapshot** serializa el show entero vía `show_to_json` (`bridge_snapshot.cpp:47`, `j["show"]`),
  así que `osc_destinations` **viaja solo** al añadirlo a show_io — **no** hay campo de snapshot aparte.
  El panel lee `show.osc_destinations` para el selector y el gestor.
- Comandos **undoable** de destinos (molde de `add_bus`, `bridge_commands.cpp:283-321`):
  - `add_osc_destination` (name/host/port) → `AddOscDestinationCommand`, id nuevo por `new_id()`.
  - `edit_osc_destination` → `EditOscDestinationCommand`.
  - `remove_osc_destination` → `RemoveOscDestinationCommand`. **NO calca del todo a `RemoveBusCommand`
    (gap-check 2)**: los buses reasignan las cues al bus `main`, pero OSC **no tiene destino por
    defecto**. El comando solo **quita y restaura** el destino (guarda destino+índice para el revert,
    como `AddBusCommand` a la inversa); **no muta los params de las cues ni recolecta/para instancias**
    (una cue instantánea no deja instancia viva, no hay `cues_removed_on_apply`). Las cues que lo
    referencian conservan su `destination` id colgado → "broken" en el envío; el undo re-inserta el
    destino con el **mismo id** y las refs vuelven a resolver solas. La lista de cues afectadas es
    opcional, solo para un aviso del panel.
  - **Validación** en el bridge (molde de `set_network_port`, s69): `port` en 1..65535, `host` que
    `QHostAddress` parse como IP (ver §2, IP literal v1). Inválido → `{false, mensaje}`.
- Tras `open_show` y tras cada comando de destino, sincronizar el `OscSender`:
  `ctx.osc->set_destinations(engine.show().osc_destinations)`. Requiere que `BridgeContext` lleve
  `OscSender*` (hoy es `{engine, buses, session}`, `bridge_commands.cpp:204`) y que `BridgeServer`
  reciba el sender en el constructor (molde de cómo recibe `g_buses.get()`, `plugin_main.cpp:182`).
- La cue `osc` se crea/edita con los `add_cue` / `edit_cue` **genéricos** existentes (params opaco),
  sin comando nuevo — igual que la OBS cue.
- `descriptor()` de la cue expone: `destination` (kind `osc_destination`), `address` (kind `string`),
  `args` (**tipo de campo nuevo**: lista de valores tipados).

## 5. UI (panel) (gap-check 1 y 2)

Moldes verificados en `inspector.js`: el `switch (prop.kind)` ya tiene el caso `bus` (selector desde la
lista del show, línea 254) y el caso `sends` (editor compuesto multifila con add/remove y commit del
array entero, línea 259). Son los moldes exactos. El core no interpreta `kind` (`cue_type.h:24`): los
kinds nuevos `osc_destination`/`args` son **convención solo-UI**.

- **Gestor de destinos** (gap-check 2): calca **`buses.js`** (el panel, no la clase C++ `BusManager`),
  pero con campos **name + host + port** (los buses solo tienen name/routing). Va en una **pestaña
  nueva del panel inferior** ("OSC"/"Destinations"), molde de la pestaña `buses`/`BusPanel`
  (`app.js:672`), siempre disponible (no gateada por tipo de cue). Postea
  `add/edit/remove_osc_destination`.
- **Inspector — kind `osc_destination`**: calca el caso `bus`, poblado desde `show.osc_destinations`.
  Usa el componente **`Dropdown`** (no `<select>` nativo): regla s33 (el select nativo corrompe el
  commit de Preact en CEF) — como ya hacen los campos nuevos `sends`/`obs_*`.
- **Inspector — kind `args`** (widget nuevo): calca `sends` — una fila por argumento con `Dropdown` de
  tipo (`i`/`f`/`s`/`T`/`F`) + input de value (numérico para `i`/`f`, texto para `s`, sin value para
  `T`/`F`), botón quitar, botón "+ arg"; el array entero commitea por `set`.
- **Paleta de creación (gap-check 2)**: es `Object.keys(st.descriptors)` (`app.js:275`), dirigida por el
  registry — registrar `OscCueType` hace aparecer la cue `osc` en la paleta **sin tocar UI**. Solo falta
  el icono `osc` en `cue_icons.mjs` (sin él cae en `ICONS.unknown`, no rompe).
- Strings nuevas en `strings.json` (destino/address/args/tipos/añadir-quitar/pestaña OSC) y, si son de
  plugin, en `locale/en-US.ini`.

## 6. Testing

- **Core**: round-trip de `OscDestination` en show_io; `find_osc_destination`.
- **Host — `osc_message`** (precisión): encode contra vectores de bytes conocidos — padding de
  address, type-tag con `,`, int32/float32 big-endian, string padded, `T`/`F` sin payload, y el caso
  `f` con value JSON entero → float32.
- **Host — `OscCueType`**: `validate` (ok / destino vacío / address sin `/` / arg sin type),
  `default_params`, `start()` llama al **fake sender** con `dest_id`+bytes correctos; destino ausente
  en el mapa → `send` devuelve `false`, se loguea, no crashea, `on_finished` igualmente.
- **Host — comandos de destino**: add/edit/remove round-trip en el show; **undo de remove restaura el
  destino con el mismo id** y una cue que lo referenciaba vuelve a resolver; puerto/host inválido rechaza.
- **UI**: módulo puro del editor de args (add/remove/cambio de tipo/serialización) — test node; sonda
  CDP offline contra `dev_server` (crear cue `osc`, añadir destino, fijar destino/address/args,
  round-trip `edit_cue`).
- **dev_server** (necesario para la sonda; comando nuevo exige extender el server, patrón del proyecto):
  servir `osc_destinations` en el `show` de su snapshot y manejar `add/edit/remove_osc_destination`
  (`edit_cue` ya es genérico allí).
- Sin dependencias nuevas (encoder propio, cero librerías externas).

## Invariantes respetados

- §5 (lo que afecta a la salida del show corre host-side): la emisión OSC ocurre en el host; el core
  solo guarda datos. Coherente con s71 (cue-type de integración = host-executed).
- Contrato `Cue::params` opaco: el core no aprende OSC; la cue no añade cue-type al core.
- Patrón seams+fakes para todo lo que toca el mundo real (red), como el resto del host.

## Gaps cerrados (gap-check 1, contra código)

1. Resolución del destino: los cue-types se registran antes que el engine y reciben deps vía managers,
   no vía el show (`plugin_main.cpp:131-138`) → `OscSender` con mapa vivo sincronizado, no un resolver
   que lee el show.
2. Threading del envío: `apply_command` y `start()` corren en el hilo del engine
   (`bridge_server.cpp:203`) → mapa monohilo sin mutex; `sendto` UDP sin hilo UI de OBS.
3. Snapshot: el show entero viaja en `j["show"]` vía `show_to_json` (`bridge_snapshot.cpp:47`) → sin
   campo de snapshot aparte.
4. Tipos de campo del inspector fundamentados en `bus`/`sends` de `inspector.js`; `Dropdown` (no
   `<select>`) por la regla CEF s33.
5. Sincronización del sender vía `BridgeContext` (hay que ampliarlo con `OscSender*`) tras `open_show`
   y comandos, molde de `sync_native_to_show` (`bridge_commands.cpp:527,540`).
6. `dev_server` debe extenderse (destinos en snapshot + comandos) para la sonda offline.
7. Detalles de precisión/robustez: `f` con value JSON entero → float32; validación de puerto 1..65535;
   borrado de destino referenciado degrada a broken (no bloquea); fallos de envío al `EventLogger`;
   encoder OSC propio (sin librería externa), módulo host-side.

## Gaps cerrados (gap-check 2, contra código)

1. `RemoveOscDestinationCommand` **no** puede calcar `RemoveBusCommand`: los buses reasignan a `main`,
   OSC no tiene destino por defecto (`commands.h:207-226`) → borrar = quitar+restaurar, sin mutar cues
   ni parar instancias; undo re-inserta con el mismo id y las refs colgadas resuelven.
2. `OscCueInstance` debe implementar `stop/pause/resume/fade_to` no-op y `duration()==0` (pure virtual,
   `cue_type.h:48-52,80`; molde `obs_cue.cpp:65-69`).
3. `osc_destination`/`args` son kinds **solo-UI** (el core no interpreta `kind`, `cue_type.h:24`).
4. Paleta de creación = `Object.keys(st.descriptors)` (`app.js:275`), registry-driven → el cue-type
   aparece solo; solo falta el icono `osc` (fallback `ICONS.unknown`, no rompe).
5. Gestor UI calca **`buses.js`** (no la clase C++), con campos host+port, en una **pestaña nueva** del
   panel inferior (molde `BusPanel`, `app.js:672`).
6. Envío requiere `QHostAddress`: **IP literal en v1** (un DNS síncrono bloquearía el hilo del engine);
   `set_destinations` cachea la `QHostAddress`. Hostname/broadcast/IPv6 diferidos.
7. (Obsoleto tras el cambio a encoder propio) El encoder construye el datagrama en un `std::vector`
   que crece solo; no hay buffer fijo ni overflow que gestionar.
8. Ciclo de vida del `OscSender` global: liberar **después** del join del engine
   (`plugin_main.cpp:242-245`).
