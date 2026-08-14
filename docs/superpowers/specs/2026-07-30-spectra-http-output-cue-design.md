# spectra — HTTP output cue (design)

Fecha: 2026-07-30 (sesión 75)
Punto del plan: 7 (control externo), mitad de **salida**. Tercer slice de salida (tras OSC s72, MIDI s74).

## Alcance

Cue-type de integración `http` que, al dispararse, **emite una petición HTTP** hacia un destino con
nombre. Vive en una lista/grupo como cualquier cue (GO, auto-follow, choke). Hereda el patrón de
cue-type de integración asentado por OSC (s72) y MIDI (s74): cue params-opaca + destinos con nombre a
nivel de show + seam de red con fake/real. Cierra el HTTP-out pendiente del punto 7.

Decisiones de encuadre (usuario, esta sesión):
- Modelo de destino = **destino con nombre = base URL + headers por defecto** (opción C de las tres
  presentadas). La cue añade path + método + headers (que sobreescriben) + body. Consistente con los
  destinos con nombre de OSC/MIDI; configura servidor y auth (Authorization) en un sitio.
- Respuesta = **fire-and-forget + error si falla** (opción A). Semántica instantánea (duration 0) igual
  que OSC/MIDI; fallo de red o status no-2xx → error visible en la UI. No se captura el cuerpo.
- "Recomienda lo mejor y que tenga sentido con lo ya implementado" (usuario): el diseño calca el molde
  de integración existente salvo donde HTTP obliga a divergir (respuesta asíncrona).

## Fuera de alcance (este slice)

- Capturar/exponer el cuerpo o el status de la respuesta como dato (para triggers/feedback sobre
  respuestas): descartado explícitamente. La cue no espera la respuesta.
- Streaming, multipart / file-upload, formularios codificados por el motor (el body es texto crudo que
  el usuario compone; puede pegar JSON o form-urlencoded a mano).
- OAuth-flows / helpers de auth dedicados: el header `Authorization` (en el destino por defecto o en la
  cue) cubre bearer y basic sin campos especiales.
- Reintentos, timeouts configurables por cue, cookies/sesión persistente: follow-up si surge necesidad.

## 1. Modelo de datos (core)

Molde: `struct OscDestination` / `struct MidiDestination` (`core/include/spectra/show.h`), lista con
nombre referenciada por id. Verificado el molde en show.h (structs leídos esta sesión).

- `struct HttpHeader { std::string name; std::string value; };`
- `struct HttpDestination { std::string id; std::string name; std::string base_url;
  std::vector<HttpHeader> headers; };`
  - `base_url` = `scheme://host[:port]` (p.ej. `https://api.example.com:8443`). A diferencia de OSC
    (`QHostAddress`, IP literal), HTTP acepta **hostname**: `QNetworkAccessManager` resuelve DNS de
    forma asíncrona sin bloquear (ver §2, threading).
  - `headers` = headers por defecto que toda cue contra este destino hereda (p.ej. `Authorization`,
    `Content-Type`). La cue puede añadir o sobreescribir por nombre.
- `Show` gana `std::vector<HttpDestination> http_destinations;` y `find_http_destination(id)`.
- La cue `http` es **params-opaca** (contrato de `Cue::params`, igual que OSC/MIDI/OBS): el core no
  aprende qué es HTTP. Forma de los params:
  ```json
  {
    "destination": "<dest_id>",
    "method": "POST",
    "path": "/v1/lights/3?fade=0.5",
    "headers": [ {"name": "Content-Type", "value": "application/json"} ],
    "body": "{\"on\": true}"
  }
  ```
  `method` ∈ `GET` / `POST` / `PUT` / `PATCH` / `DELETE`. `path` puede incluir query-string (no hay
  campo query aparte). `headers`/`body` opcionales.
- Cambio en core = **solo la lista de destinos** (+ `HttpHeader`). La cue no añade cue-type al core.

## 2. Cue-type + ejecución (host)

Molde: `OscCueType` / `OscCueInstance` (`host/src/osc_cue.cpp`, leído) y `MidiCueType`
(`host/include/spectra_host/midi_cue.h`, leído) — cue-type de integración host-side, instantáneo.

### Módulo puro `http_request`

Molde: `osc_message` (encoder puro con tests, patrón del proyecto). HTTP no tiene "encoding a bytes",
pero **sí tiene lógica de resolución que merece ser pura y testeable**: unir base_url + path y fusionar
headers por defecto + de la cue.

- `struct HttpCall { std::string method; std::string path;
  std::vector<HttpHeader> headers; std::string body; };` — la parte per-cue.
- `struct ResolvedRequest { std::string url; std::string method;
  std::vector<HttpHeader> headers; std::string body; };` — el resultado listo para disparar.
- `ResolvedRequest resolve(const HttpDestination& dest, const HttpCall& call);`
  - **URL**: `base_url` sin `/` final + `path` con `/` inicial garantizado (normaliza barras: exactamente
    una junta entre base y path; `path` vacío deja la base tal cual).
  - **Headers**: parte de los `dest.headers`; cada header de `call.headers` **sobreescribe por nombre**
    (case-insensitive, como HTTP) o añade. La cue gana.
  - **method/body**: passthrough de `call`.
- Sin Qt ni red: unit-testeable a strings. Se compila en el target del host y en su target de tests.

### Seam de red `HttpSender`

Molde: `OscSender` (`host/include/spectra_host/osc_sender.h`, leído) — interfaz + real + fake, posee el
mapa vivo de destinos.

- `virtual void set_destinations(const std::vector<HttpDestination>& dests) = 0;` — refresca el mapa
  `id → HttpDestination`.
- `virtual bool send(const std::string& dest_id, const HttpCall& call,
  const std::string& cue_id) = 0;` — resuelve el destino, compone con `http_request::resolve`, dispara.
  **La firma DIVERGE de `OscSender::send`**: lleva el `cue_id` de origen (gap-check 1) porque el fallo
  HTTP es asíncrono y, cuando llega, la `HttpCueInstance` ya no existe — el `cue_id` es lo único que
  permite atribuir el error a su cue al emitir `cue_error`. **Retorno síncrono**: `false` solo si el
  `dest_id` es desconocido. El éxito/fallo de la petición HTTP en sí es **asíncrono** y NO se refleja en
  este bool.
- **Fake** (tests): usa el mismo `http_request::resolve` y registra el `ResolvedRequest` (+ `cue_id`) en
  un vector inspeccionable → los tests asertan el merge de URL/headers. `false` si el id no existe.
- **Real** (plugin): ver §2 threading + error sink.

### Threading + respuesta asíncrona (LA PIEZA NUEVA — gap-check 1 cerrado)

Diferencia de fondo con OSC/MIDI: `QUdpSocket::writeDatagram` y `RtMidiOut::sendMessage` son envíos
**síncronos, no bloqueantes**, ejecutables en el hilo del engine (así lo hacen `RealOscSender`, leído, y
`RealMidiSender`). `QNetworkAccessManager` (QNAM) es **asíncrono y requiere un event loop**: debe vivir
en el hilo GUI de OBS, no en el `std::thread` sin event loop del engine.

Consecuencia de diseño para `RealHttpSender` (`QObject` que **vive en el hilo GUI**, gap-check 1):
1. `send()` corre en el hilo del engine (igual que `OscCueInstance::start`, verificado en osc_cue.cpp
   que `start` solo llama a `sender_.send` y retorna). Resuelve el destino y **marshala** la petición al
   hilo GUI (`QMetaObject::invokeMethod(this, ..., Qt::QueuedConnection)` con la `ResolvedRequest`+`cue_id`
   por valor), y **retorna ya** (fire-and-forget desde la vista del engine). El QNAM se crea y se usa solo
   en el hilo GUI.
2. En el hilo GUI, un único camino para todos los verbos: `QNetworkAccessManager::sendCustomRequest(req,
   verb.toUtf8(), body)` (soporta body en cualquier método, evita ramificar GET/POST/PUT/...). QNAM pone
   `Content-Length` solo; **no** hay `Content-Type` automático — lo pone el usuario (header por defecto del
   destino o de la cue).
3. La respuesta llega **async en el hilo GUI** (señal `finished` del `QNetworkReply`). Si hay error de
   red (`reply->error() != NoError`) o status HTTP no-2xx, se llama al **error sink**; si es 2xx, se
   descarta el cuerpo. El reply se libera (`deleteLater`).
4. El `on_error` de la cue (`CueTypeCallbacks`) NO sirve para el fallo async: la `HttpCueInstance` ya
   terminó (duration 0, `on_finished` llamado en `start`). El error async sale por el error sink, con el
   `cue_id` capturado al enviar.

**Error sink** (mecanismo verificado, gap-check 1): `std::function<void(const std::string& cue_id,
const std::string& message)>` inyectado en `RealHttpSender`. En `plugin_main` se cablea a
`g_engine->post([cue_id,msg](Engine& e){ e.report_error(cue_id, msg); })` — el post lleva la emisión al
**hilo del engine** (emisor único del bus, `events.h:81-84`), molde del post-al-engine del
`FeedbackDriver` (s74, `plugin_main.cpp:157-159`). `Engine::report_error(cue_id, message)` es un **método
público nuevo** que emite **solo** `EventType::cue_error` (NO se reutiliza `mark_broken`, que además
emite `cue_broken` y marcaría la cue como rota permanentemente por un fallo de red transitorio —
`engine.cpp:993-997`). El mensaje lleva método+URL+causa (`http POST https://.../x -> 500` /
`-> connection refused`). El sink debe ser seguro durante el teardown (ver §6: el guard es que
`g_engine->post` tras el join es no-op / el reset del sender cancela replies antes).

**Visibilidad en la UI (hueco real, gap-check 1)**: hoy `store.applyEvent` (`store.js:82-126`) **no tiene
`case "cue_error"`** — el evento cae al vacío y ni el error síncrono de OSC/MIDI se ve. Este slice
**añade** `case "cue_error": store.setNotice(ev.message); return;` (toast transitorio de 3 s ya existente,
`store.js:45-48`, renderizado por `.notice` en `app.js:663-664`). Con ello el fallo HTTP (y de paso los
de OSC/MIDI) se hacen visibles sin superficie nueva.

### `HttpCueType` / `HttpCueInstance`

- `class HttpCueType : public spectra::CueType`, construido con `(HttpSender& sender)`:
  - `id() == "http"`.
  - `duration_of() == Ms{0}` (instantánea, como OSC/MIDI).
  - `descriptor()`, `validate()`, `default_params()`, `create_instance()`.
- `HttpCueInstance` captura `cue.id` en `create_instance` (`create_instance(const Cue& cue, ...)` da
  acceso al id; molde osc_cue.cpp que pasa `cue.params`) para atribuir el fallo async.
- `HttpCueInstance::start()` (molde `OscCueInstance::start`, leído):
  1. Lee `destination`, `method`, `path`, `headers`, `body` de los params → construye `HttpCall`.
  2. `if (!sender_.send(dest, call, cue_id_) && cb_.on_error) cb_.on_error("http: unknown destination '"+dest+"'");`
  3. `if (cb_.on_finished) cb_.on_finished();` — fire-and-forget.
  - `stop()/pause()/resume()/fade_to()` no-op; `duration()==Ms{0}` (pure virtual, molde osc_cue.cpp).
- `validate()`: params objeto con `destination` no vacío y `method` en el conjunto permitido. `path`
  vacío es válido (pega en la base). `headers` (si está) array de objetos con `name`/`value`. Un destino
  que ya no existe **no** invalida (falla en el envío, se reporta) — coherente con la degradación OSC.
- `default_params()`: `{ "method": "GET", "path": "/", "headers": [], "body": "" }` (sin destino → la
  cue queda "broken" por `validate` hasta que el usuario asigna destino).

## 3. Persistencia (show_io, core)

- Serializar/deserializar `http_destinations` (con sus `headers`) en `core/src/show_io.cpp`
  (`show_to_json` / `show_from_json`), calcando `osc_destinations`. Ausente = lista vacía, sin migración,
  sin bump de `format_version` (aditivo).
- Los params de la cue `http` hacen round-trip genérico (JSON opaco); sin trabajo extra.

## 4. Bridge + snapshot

Molde: los comandos y el sync de OSC (`add/edit/remove_osc_destination`, `sync_osc`, `BridgeContext.osc`)
— verificados por grep en `bridge_commands.cpp` / `bridge_server.h` (esta sesión).

- El **snapshot** serializa el show entero vía `show_to_json`, así que `http_destinations` **viaja solo**
  al añadirlo a show_io; sin campo de snapshot aparte (patrón confirmado para OSC/MIDI en History s72/s74).
- Comandos **undoable** de destinos (molde `add/edit/remove_osc_destination`):
  - `add_http_destination` (name/base_url/headers) → `AddHttpDestinationCommand`.
  - `edit_http_destination` → `EditHttpDestinationCommand`.
  - `remove_http_destination` → `RemoveHttpDestinationCommand`. **No calca `RemoveBusCommand`** (HTTP no
    tiene destino por defecto, como OSC): quita+restaura, refs colgadas degradan a broken, el undo
    re-inserta con el mismo id y las refs resuelven.
  - **Validación** en el bridge: `base_url` no vacío y con esquema `http://` o `https://`; `method` de la
    cue lo valida el cue-type. Inválido → `{false, mensaje}`.
- Tras `open_show` y tras cada comando de destino: `sync_http(ctx)` →
  `ctx.http->set_destinations(engine.show().http_destinations)` (molde exacto de `sync_osc`,
  `bridge_commands.cpp:90-91`, invocado tras `open_show` en `:713` y tras cada comando de destino en
  `:386/407/415`). `BridgeContext` (`bridge_commands.h:38-44`, aditivo: sus punteros ya default a
  `nullptr`) gana `HttpSender* http{nullptr}`; `BridgeServer` lo recibe en el constructor y lo pasa al
  `BridgeContext` (molde de `OscSender*`/`MidiSender*`, `bridge_server.h:40`). El `BridgeContext` de
  autosave (`plugin_main.cpp:239`) lo deja en `nullptr` por default — no toca HTTP.
- **Sin ruta `/api/*`**: HTTP no enumera nada (a diferencia de `/api/midi_ports`). El destino es
  free-text (base_url), no un puerto del sistema.
- La cue `http` se crea/edita con `add_cue` / `edit_cue` genéricos (params opaco), sin comando nuevo.
- `descriptor()` expone (kinds confirmados en `inspector.js`): `destination` (kind **`http_destination`**,
  nuevo, molde `osc_destination`), `method` (kind **`enum`** ya existente y **probado en CEF** — lo usan
  `image`/`video`/`obs`/`control`, p.ej. `image_cue.cpp:130`; `inspector.js:210-214`, opciones vía
  `extra.values={GET,POST,PUT,PATCH,DELETE}` — `PropertySpec.extra`, `cue_type.h:25`), `path` (kind
  `string`, ya existe), `headers` (kind **`http_headers`**, nuevo, widget lista name/value), `body` (kind
  **`text`**, nuevo — multilínea; hoy solo hay `string` monolínea, `inspector.js:207`).

## 5. UI (panel)

Moldes: `osc_destinations.js` (gestor de destinos) e `inspector.js` (casos `osc_destination`/`osc_args`).
Kinds nuevos = convención **solo-UI** (el core no interpreta `kind`).

- **Módulo puro `http_headers.mjs`** (molde `osc_args.mjs`): parse/format de la lista de headers
  (filas name/value, add/remove, serialización del array). Test node.
- **Pestaña HTTP** (gestor de destinos, molde `osc_destinations.js`): campos **name + base_url + editor
  de headers por defecto** (reusa `http_headers.mjs`). Pestaña nueva del panel inferior, siempre
  disponible. Postea `add/edit/remove_http_destination`.
  - **Wiring de la pestaña (gap-check 2 — el bug que cazó OSC en s72)**: no basta con crear el componente.
    Hay TRES puntos de enganche, molde exacto de las pestañas `osc`/`midi`:
    1. `resolveBottomTab` (`layout.mjs:59-68`): añadir `if (chosen === "http") return "http";` — sin esto
       la pestaña cae a `inspector`.
    2. `app.js:700-725`: botón `setBottomTab("http")` + rama `: tab === "http"` que renderiza el panel.
    3. `layout.test.mjs`: caso `resolveBottomTab("http", ...) === "http"`.
- **Inspector** (casos nuevos añadidos al `switch (prop.kind)` de `inspector.js`, sin tocar los
  existentes):
  - `http_destination` (**nuevo**): dropdown poblado desde `show.http_destinations` (molde
    `osc_destination`; componente `Dropdown`, regla CEF s33, no `<select>` nativo).
  - `method`: **reutiliza el kind `enum` existente** (`inspector.js:210`), sin código nuevo. Usa
    `<select>` nativo pero está **probado en producción** por las cues `image`/`video`/`obs`/`control`
    (kind `enum`), así que no es el escenario de la regla CEF s33.
  - `path`: kind `string` existente.
  - `headers` (kind **`http_headers`**, nuevo): editor de lista name/value (reusa `http_headers.mjs`,
    molde del widget `osc_args`/`sends`).
  - `body` (kind **`text`**, nuevo): textarea multilínea. Caso nuevo en el `switch` (hoy `string` es
    monolínea, `inspector.js:207`).
- **Aviso de error en la UI (hueco nº1)**: añadir `case "cue_error": store.setNotice(ev.message); return;`
  en `store.applyEvent` (`store.js:82-126`), reusando el toast `.notice` existente. Único cambio en un
  archivo de UI que no es aditivo-por-caso-nuevo, y beneficia también a OSC/MIDI.
- **Paleta de creación**: registry-driven (`Object.keys(descriptors)`); registrar `HttpCueType` hace
  aparecer la cue `http` sola. Falta el icono `http` en `cue_icons.mjs` (sin él, `ICONS.unknown`, no
  rompe).
- Strings nuevas en `strings.json` (destino/método/path/headers/body/pestaña HTTP) y, si aplica, en
  `locale/en-US.ini`.

Todo lo anterior es **aditivo sobre el HTML/UI existente**: casos nuevos en los `switch`, una pestaña
nueva, icono y strings. No se reescribe ni elimina nada de lo que ya hay (`osc_destinations.js`, widget
`osc_args`, toast `.notice`, kind `enum`, `Dropdown` se reutilizan).

## 6. Plugin (wiring)

Molde: el wiring de OSC/MIDI en `plugin_main.cpp` (registro del cue-type + sender + BridgeContext +
teardown), verificado por grep esta sesión; líneas exactas → gap-check del plan.

- Crear `RealHttpSender` (`QObject` con QNAM, ambos en el hilo GUI — `plugin_main` corre en el hilo GUI
  de OBS, `plugin_main.cpp:149-152` crea ahí `g_osc`/`g_midi`) **antes** del registry; inyectar el error
  sink `[](cue_id,msg){ g_engine->post([cue_id,msg](Engine& e){ e.report_error(cue_id,msg); }); }`.
- Registrar `HttpCueType(*g_http)` en el registry (molde del registro de `OscCueType`/`MidiCueType`,
  `plugin_main.cpp:150-152`).
- `ctx.http = g_http.get()` en el `BridgeContext` de dispatch (el que construye `BridgeServer`).
- Teardown ordenado (`plugin_main.cpp:299-306`): `g_http.reset()` **después** del join del engine, como
  `g_osc`/`g_midi`. `reset()` destruye el QObject/QNAM en el hilo GUI y cancela replies en vuelo; como el
  engine ya hizo join, `g_engine->post` de un sink tardío es no-op (guard). Orden: feedback desuscribe →
  engine join → `g_http`/`g_osc`/`g_midi` reset.

## 7. Testing

- **Core**: round-trip de `HttpDestination` (con headers) en show_io; `find_http_destination`.
- **Host — `http_request::resolve`** (pureza): URL join (base con/sin `/` final, path con/sin `/`
  inicial, path vacío); merge de headers (default solo, override por nombre case-insensitive, add);
  passthrough de method/body.
- **Host — `HttpCueType`**: `validate` (ok / destino vacío / método inválido / headers mal formados);
  `default_params`; `start()` llama al **fake sender** con el `dest_id`, un `HttpCall` correcto y el
  `cue_id` de la cue, y el fake (vía `resolve`) registra el `ResolvedRequest` esperado; destino ausente →
  `send` `false`, `on_error` disparado, `on_finished` igualmente, sin crash.
- **Host — `Engine::report_error`**: emite exactamente un `cue_error` con el `cue_id`/mensaje dados y
  **no** marca la cue como broken (no toca `broken_`), a diferencia de `mark_broken`.
- **Host — comandos de destino**: add/edit/remove round-trip; **undo de remove restaura con el mismo id**
  y una cue que lo referenciaba vuelve a resolver; base_url inválida (sin esquema) rechaza.
- **UI**: `http_headers.mjs` (add/remove/serialización) test node; sonda CDP offline contra `dev_server`
  (crear cue `http`, añadir destino con headers, fijar destino/método/path/headers/body, round-trip
  `edit_cue`; pestaña HTTP add/remove).
- **dev_server**: servir `http_destinations` en el snapshot y manejar `add/edit/remove_http_destination`.
- **Smoke en vivo**: receptor HTTP local (servidor mínimo que loguea método/URL/headers/body) — nuevo
  `tools/debug/http_listen.py`. Verificar en OBS real: una cue `http` POST con body y header custom
  llega al receptor con la URL compuesta (base+path), headers fusionados y body correctos; un destino
  con base_url a un puerto muerto → el error sink emite el fallo visible; un 500 del receptor → error
  no-2xx visible. El asistente puede lanzar el receptor local (no requiere hardware, a diferencia de MIDI).

## Invariantes respetados

- §5 (lo que afecta a la salida del show corre host-side): la petición HTTP se dispara en el host; el
  core solo guarda datos. Coherente con s71/s72/s74 (cue-type de integración = host-executed).
- Contrato `Cue::params` opaco: el core no aprende HTTP; la cue no añade cue-type al core.
- Seams+fakes para todo lo que toca el mundo real (red), como OSC/MIDI.

## Gaps cerrados (gap-check 1, contra código)

1. **`cue_error` invisible en la UI (hueco real)**: `store.applyEvent` (`store.js:82-126`) no tiene
   `case "cue_error"`; hoy ni el error síncrono de OSC/MIDI se ve. → Este slice añade el caso →
   `store.setNotice` (toast `.notice` existente, `store.js:45-48`, `app.js:663-664`). Ver §5.
2. **Error async sin cue de origen**: emitir `cue_error` exige `cue_id` (`events.h:63-79`) y debe salir en
   el hilo del engine (emisor único, `events.h:81-84`). → `HttpSender::send` lleva `cue_id`; el sink
   postea a `g_engine->post` + `Engine::report_error` nuevo (solo `cue_error`, NO `mark_broken` que además
   marca broken, `engine.cpp:993-997`). Ver §2.
3. **`body` sin kind**: solo existe `string` monolínea (`inspector.js:207`). → kind `text` (textarea)
   nuevo. Ver §4/§5.
4. **`method` no necesita widget nuevo**: el kind `enum` ya existe (`inspector.js:210-214`, opciones por
   `extra.values`, `cue_type.h:25`) → se reutiliza. Simplificación. Ver §4/§5.
5. **`BridgeContext` aditivo**: sus punteros ya default a `nullptr` (`bridge_commands.h:38-44`) → añadir
   `HttpSender* http{nullptr}` no rompe los sitios de construcción (autosave `plugin_main.cpp:239` lo deja
   nullptr). `sync_http` calca `sync_osc` (`bridge_commands.cpp:90-91`, llamado en `:386/407/415/713`).
6. **QNAM en hilo GUI**: `plugin_main` corre en el hilo GUI (crea `g_osc`/`g_midi` ahí, `:149-152`);
   `RealHttpSender` es `QObject` en ese hilo, `send()` (hilo engine) marshala con `invokeMethod`/
   `Qt::QueuedConnection`; `sendCustomRequest` cubre todos los verbos; teardown `reset()` tras el join
   cancela replies y el `g_engine->post` tardío es no-op (`plugin_main.cpp:299-306`). Ver §2/§6.
7. **Sin Content-Type automático**: QNAM pone solo Content-Length → el usuario aporta Content-Type (header
   por defecto del destino o de la cue). Ver §2.

## Gaps cerrados (gap-check 2, contra código)

1. **Kind `enum` para `method` PROBADO en CEF (no es riesgo)**: lo usan cues en producción —
   `image_cue.cpp:130` (`fill`), `video_cue.cpp:195`, `obs_cue.cpp:81` (`action`), `control_cue.cpp:12/22`
   (`action`/`curve`). El hedge previo "riesgo CEF s33" era injustificado; se reutiliza con confianza.
2. **Wiring de la pestaña HTTP (el bug de OSC s72)**: `resolveBottomTab` (`layout.mjs:59-68`) enumera cada
   pestaña por nombre; crear el componente no basta. → Añadir la rama en `resolveBottomTab` + botón/panel
   en `app.js:700-725` + caso en `layout.test.mjs`. Documentado en §5. Sin esto la pestaña caería a
   `inspector` (idéntico al fallo cazado por la sonda en s72).
3. **`create_instance` da acceso a `cue.id`**: confirmado en `osc_cue.cpp:75-78`
   (`create_instance(const Cue& cue, ...)`) → `HttpCueInstance` puede capturar `cue.id` para el sink async.
4. **`Engine::report_error` mirando `mark_broken`**: `emit(EventType,cue_id,msg)` y `mark_broken` están en
   `engine.h:210-212`; `mark_broken` llama `emit` directo (sin `marshal_`, `engine.cpp:996`). →
   `report_error` público que llama `emit(cue_error,...)` directo, invocado en el hilo del engine vía
   `g_engine->post`. No necesita `marshal_` (igual que `mark_broken`).

## Gaps a cerrar en el plan (verificación de líneas/firmas exactas)

1. **Entry-points reales**: `show_to_json`/`show_from_json` en show_io (nombres/firmas); el trío de
   comandos y su registro en `apply_command`; el constructor de `BridgeServer` y todos los sitios que lo
   invocan con senders. Verificar como en los planes de OSC/MIDI (no asumir).
2. **CMake por target**: `http_request.{h,cpp}` en el target del host **y** su target de tests;
   `RealHttpSender` solo en el target del plugin (necesita `Qt6::Network`, ya enlazado por OSC).
3. **Fixture de cue** para los tests del cue-type: molde de los tests de `osc_cue`/`midi_cue`.
4. **UI sin hooks de preact** (regla del codebase): `http_headers.mjs` y los campos por prop, no hooks.
5. **`sendCustomRequest` con body por `QByteArray`**: confirmar la sobrecarga en la versión de Qt6 de
   `poc/.deps` (existe desde Qt 5.14; el prebuilt qt6 2025-07-11 la incluye — verificar en el header).
