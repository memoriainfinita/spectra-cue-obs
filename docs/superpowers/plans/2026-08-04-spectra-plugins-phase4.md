# Sistema de plugins — Fase 4: registro de capacidades, `push_plugin_event` y las capacidades que ya existen

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** un plugin JS puede pedirle al host cosas que el navegador no le deja hacer —controlar OBS, mandar y escuchar MIDI crudo, lanzar peticiones HTTP a cualquier URL y guardar sus datos— por un solo comando de bridge con sobre RPC, con cada recurso abierto etiquetado por (cliente, plugin) y cerrado cuando ese panel se va o el plugin se desactiva.

**Architecture:** una tabla nombre → capacidad en C++ (`capability_registry`, pura y testeable sin OBS ni Qt) que despacha `plugin_call`; cuatro capacidades sobre seams que ya existen (`ObsBackend`, `MidiSender`, `HttpSender`) más `store`, que estrena la escritura a disco de plugin; el canal de vuelta es `push_plugin_event`, que escribe una trama SSE **solo al cliente dueño del recurso**, sin pasar por el `EventBus` del core ni por el store del panel. En el panel, `ctx.capability(name)` devuelve un proxy cuyos métodos postean el sobre, y los eventos asíncronos se enrutan por un `ref` que **acuña el panel antes de llamar**.

**Tech Stack:** C++17 con Catch2 (target de tests sin OBS ni Qt), Qt sólo en el dll, ES modules en CEF sin cadena de build, `node --test` para los módulos puros, sondas CDP en Python.

**Spec:** `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md` (secciones Capacidades, Propiedad de recursos, Puerta de loopback, Entrada de eventos de capacidad)
**Fase anterior:** `docs/superpowers/plans/2026-08-04-spectra-plugins-phase3.md` (ejecutada, `3b08a34`…`d7e5e9f`)
**Árbol de partida:** `5fb6c4d`

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo (`# SPDX…` en los `.py`).
- Comentarios y código en inglés. Sin nombres de producto de terceros en comentarios de código.
- Todo texto visible sale de `strings.json`, nunca literal en un `.js`.
- Los módulos `.mjs` son puros: sin DOM, sin Preact, sin reloj propio, sin `fetch`. Los `.js` pueden ser impuros y **no** entran en la suite de node.
- Tests de UI: `cd host/data/ui` + `node --test *.test.mjs`. Pasarle el directorio en vez del glob falla. Baseline verificada ejecutando al escribir este plan: **211 tests en 28 archivos, 211 pass**.
- Tests del host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, ejecutar `host\build\Debug\spectra-host-tests.exe`. CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`. Baseline (s85): **1362 assertions en 341 test cases**.
- Los `TEST_CASE` del proyecto **no llevan tags**: filtrar por nombre entre comillas, nunca por `[tag]` (Catch2 responde "No test cases matched" y se lee como verde).
- **Una coma dentro del nombre parte el filtro** (verificado en la task 1): Catch2 la lee como separador de filtros y contesta "No test cases matched" por cada mitad, el mismo falso verde. Escaparla —`"… el panel\, used to tag …"`— o correr la suite entera y leer el recuento.
- **Un `.cpp` nuevo se añade a `host/CMakeLists.txt` en la misma task que lo crea, pero DESPUÉS de que el archivo exista**: añadirlo antes falla en configuración, no en compilación, y el RED del TDD nunca llega a verse.
- El target de tests (`spectra-host-tests`) **no linka Qt ni libobs**: ningún archivo que entre en él puede incluir Qt, RtMidi ni `obs-module.h`. Las capacidades van en archivos puros; lo que toca Qt vive en los `real_*` y en `bridge_server.cpp`, que están fuera.
- `plugin_main.cpp` incluye los headers de core/host **antes** que Qt: la macro `emit` de Qt choca con `Engine::emit`.
- Las sondas se corren **de una en una**: encadenarlas provoca carrera por el puerto `:9333` y falla con `URLError … 10061`, que no tiene nada que ver con el producto.
- Comprobación en negativo: usar `tools/debug/negcheck.py <sha> <sonda> [rutas]`, que se niega a empezar si la ruta a retroceder tiene cambios sin commitear. Nunca `git checkout` a mano, nunca `git stash` a secas.
- Puerto del `dev_server`: `:8765`. `:9333` es el puerto CDP. Confundirlos da un `ConnectionReset` que parece del producto.
- **Trampa de nlohmann en los tests**: una lista de inicialización anidada como `{{"bytes", {256}}}` es ambigua entre array y objeto, y un test que pase por la razón equivocada es peor que uno que falle. Escribir `nlohmann::json::array({256})` explícitamente en cuanto la lista tenga uno o dos elementos, y comprobar el tipo (`REQUIRE(j.is_array())`) la primera vez que se ejecute cada test nuevo de argumentos.

## Huecos detectados al planificar (gap-check contra `5fb6c4d`)

Cinco. Los dos primeros cambian el tamaño de la fase y se resolvieron con decisión del usuario.

1. **`midi.listen` no existe, ni siquiera a medias.** El catálogo del spec da `midi` como "existe (`real_midi_sender`, `real_trigger_input`)". Es cierto para la salida y falso para la escucha: `real_trigger_input.cpp:82` hace `ignoreTypes(true, true, true)` —descarta SysEx, timing y active sensing— y `midi_callback` (`:69`) pasa todo por `parse_midi`, que devuelve un `InboundMessage{source, value, from_loopback}` (`inbound_message.h:11`). **En ningún punto del camino hay bytes crudos.** Decisión del usuario: entra en esta fase (tasks 8 y 9), porque entregar `send` y `ports` sin `listen` dejaría el catálogo mintiendo y la fase 5 es para capacidades nuevas, no para completar las viejas.
2. **`http` no cabe en el seam actual.** `HttpSender::send(dest_id, HttpCall, cue_id)` (`http_sender.h:19`) resuelve un **destino con nombre guardado en el show** y es fire-and-forget: el único camino de vuelta es `error_sink_` en fallo (`real_http_sender.h:23`), sin status ni cuerpo. Un plugin necesita URL arbitraria y la respuesta. Decisión del usuario: **extender el seam existente** (task 10), no montar un QNAM aparte, que dejaría dos rutas HTTP en el host — justo lo que el spec rechaza en "No se exponen".
3. **No existe id de cliente en ninguna parte.** `sse_clients_` es un `std::vector<QPointer<QTcpSocket>>` (`bridge_server.h:105`) y `/api/events` sólo lleva `token` (`bridge_routes.cpp:34-38`). El etiquetado por (cliente, plugin) que la revisión s84 asignó explícitamente a esta fase empieza aquí, y por eso es la task 1: nace con el registro, no se añade después.
4. **`plugin_call` tiene puerta pero no tiene manejador.** `bridge_server.cpp:214-221` ya lo rechaza desde la LAN cuando la capacidad lo pide, y `plugin_capability_needs_loopback` (`bridge_routes.cpp:127`) ya está escrita como allow-list. Pero el comando cae luego al camino genérico del motor: hoy `plugin_call` es un comando desconocido. La puerta existe, la puerta no protege nada todavía.
5. **`store` estrena la escritura a disco de un plugin.** El spec la llama "trivial sobre `fs`", pero `fs` es de la fase 5, así que su E/S nace aquí y con su propio confinamiento: la ruta es `<plugins_root>/<id>/data.json` y el `<id>` se valida con `plugin_id_valid` (`plugin_manifest.h:31`) **antes** de tocar el sistema de archivos.

Se resuelven con lo que ya existe:

6. **El transporte de JSON crudo por SSE ya está montado**: `sse_frame_json` (`bridge_events.cpp:8`) y `broadcast_json` (`bridge_server.cpp:455`) los dejó la fase 3 para `plugins_changed`, compartiendo `next_event_id_` para que dos contadores no den el mismo id a un cliente. `push_plugin_event` es ese mismo camino con un destinatario en vez de todos.
7. **`parse_midi` ignora el SysEx por sí sola**: `midi_parse.cpp` sólo reconoce 0x90/0xB0/0xC0 y cae a `return std::nullopt` para todo lo demás (`:33`). Dejar de ignorar el SysEx en RtMidi **no puede meter basura en el camino de triggers**; aun así la task 8 lo afirma con un test, porque es una suposición sobre la que se apoya un cambio de configuración de hardware.
8. **La guarda de confinamiento y el catálogo de loopback están hechos**: `confine` (`bridge_routes.cpp:60`) y el allow-list `udp/tcp/http/midi/obs/store`. Esta fase no los reescribe; los ejercita.

## Decisiones de diseño de esta fase

**El `ref` lo acuña el panel, no el host.** La alternativa —el host devuelve un manejador y el panel se suscribe con él— tiene una carrera imposible de cerrar: entre que `listen` responde y el plugin registra su manejador, los primeros datagramas ya han llegado y no tienen a dónde ir. Acuñando el `ref` en el panel, el manejador queda registrado **antes** de que salga la llamada, y el host se limita a devolver el mismo `ref` en cada evento. Efecto secundario bueno: la identidad del recurso no depende de que la respuesta llegue.

**Propiedad por triple (cliente, plugin, ref).** El cliente es el panel abierto, no la máquina. Un id vacío en cualquier eje de `release` significa "todos los valores de ese eje", y son los dos únicos casos reales: cerrar un panel libera `(ese cliente, todos sus plugins)`; desactivar un plugin libera `(todos los clientes, ese plugin)`, porque `enabled_plugins` es de la máquina.

**`dispatch` rechaza una llamada sin cliente o sin plugin.** Un recurso sin etiqueta no se puede cerrar nunca; es una fuga garantizada. Falla cerrado con `bad_call` antes de llegar a la capacidad.

**`close` es un método del registro, no de cada capacidad.** Cualquier `ref` se cierra con `capability.close({ref})` y el registro lo traduce a `close_ref(client, plugin, ref)`. Una capacidad sin recursos hereda el no-op. Así el plugin aprende un solo verbo.

**`push_plugin_event` es seguro desde cualquier hilo.** Marshala él mismo a Qt con `QMetaObject::invokeMethod`, en vez de exigir que cada llamante lo recuerde. El tap de MIDI llega desde el hilo de RtMidi y es exactamente el llamante que lo olvidaría.

**`midi.send` se responde "encolado", no "enviado".** `MidiSender` documenta que todas sus llamadas ocurren en el hilo del motor (`midi_sender.h:14`) y `RealMidiSender` guarda un `RtMidiOut` abierto por destino; llamarlo desde el hilo Qt mientras el motor envía es una carrera de datos. La capacidad postea al motor y contesta `{ok:true}` a la encolada. Es una diferencia real y va documentada en la fase 6.

## File Structure

**Nuevos (C++, dentro del target de tests):**
- `host/include/spectra_host/capability_registry.h` — tipos del sobre RPC, interfaz `Capability`, el registro.
- `host/src/capability_registry.cpp` — alta, despacho, validación, `release` en abanico.
- `host/include/spectra_host/store_capability.h` + `host/src/store_capability.cpp` — `get`/`set` sobre `<root>/<id>/data.json`.
- `host/include/spectra_host/obs_capability.h` + `host/src/obs_capability.cpp` — envoltorio de `ObsBackend`.
- `host/include/spectra_host/midi_capability.h` + `host/src/midi_capability.cpp` — `send`/`ports`/`listen`.
- `host/include/spectra_host/http_capability.h` + `host/src/http_capability.cpp` — `request`.
- `host/tests/test_capability_registry.cpp`, `test_store_capability.cpp`, `test_obs_capability.cpp`, `test_midi_capability.cpp`, `test_http_capability.cpp`.
- `host/tests/fake_trigger_input.h` ya existe: se le añade el tap.

**Modificados (C++):** `bridge_routes.{h,cpp}` (`client_id_valid`), `bridge_server.{h,cpp}` (tabla de clientes, `push_plugin_event`, manejador de `plugin_call`, liberación al desconectar), `midi_sender.h` + `real_midi_sender.{h,cpp}` + `fake_midi_sender.h` (`send_raw`), `http_sender.h` + `real_http_sender.{h,cpp}` + `fake_http_sender.h` (`send_raw` + callback), `trigger_input.h` + `real_trigger_input.{h,cpp}` + `fake_trigger_input.h` (tap crudo), `plugin_main.cpp` (alta de las cuatro capacidades), `host/CMakeLists.txt`.

**Nuevos (JS):** `host/data/ui/plugin_calls.mjs` (puro) + `plugin_calls.test.mjs`.
**Modificados (JS):** `api.js` (id de cliente), `plugin_api.js` (`ctx.capability`), `plugin_host.js` (entrega de `plugin_event`), `app.js` (intercepción antes del store).

**Nuevos (Python):** `tools/debug/probe_capabilities.py`, `tools/debug/smoke_plugins_phase4.py`. **Modificado:** `host/tools/dev_server.py` (`plugin_call` + eventos por cliente), `host/tools/fixtures/plugins/probe-plugin/main.mjs`.

---

### Task 1: Identidad de cliente en el stream SSE y `push_plugin_event`

**Files:**
- Modify: `host/include/spectra_host/bridge_routes.h`, `host/src/bridge_routes.cpp`
- Modify: `host/src/bridge_server.h`, `host/src/bridge_server.cpp`
- Test: `host/tests/test_bridge_routes.cpp`

**Interfaces:**
- Produces: `bool spectra::host::client_id_valid(const std::string&)`; `void BridgeServer::push_plugin_event(const std::string& client_id, const nlohmann::json& payload)`; el struct interno `SseClient{QPointer<QTcpSocket> sock; std::string client_id;}`.
- Consumes: `sse_frame_json` (`bridge_events.h:16`), `broadcast_json` / `write_frame` (`bridge_server.cpp:455,460`).

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_bridge_routes.cpp`, al final:

```cpp
TEST_CASE("client id shape: minted by the panel, used to tag native resources") {
    REQUIRE(client_id_valid("a1b2c3d4"));
    REQUIRE(client_id_valid("panel-2026-08-04-7f3a"));
    REQUIRE_FALSE(client_id_valid(""));                       // untaggable resource
    REQUIRE_FALSE(client_id_valid("has space"));
    REQUIRE_FALSE(client_id_valid("has/slash"));              // it reaches a log line
    REQUIRE_FALSE(client_id_valid("has:colon"));
    REQUIRE_FALSE(client_id_valid(std::string(65, 'a')));     // 64 is the ceiling
    REQUIRE(client_id_valid(std::string(64, 'a')));
}
```

- [ ] **Step 2: Ejecutar y verlo fallar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
```
Esperado: FAIL de compilación, `client_id_valid` no declarada.

- [ ] **Step 3: Implementar**

En `bridge_routes.h`, junto a las otras guardas:

```cpp
// One open panel. The panel mints it and sends it on the SSE query and on every
// plugin_call, so a native resource can be tagged with its owner. Same alphabet
// as a plugin id plus uppercase: it ends up in log lines and in map keys, and it
// must never be able to carry a path separator.
bool client_id_valid(const std::string& id);
```

En `bridge_routes.cpp`, dentro del namespace:

```cpp
bool client_id_valid(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-';
        if (!ok) return false;
    }
    return true;
}
```

- [ ] **Step 4: Ejecutar y verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "client id shape: minted by the panel, used to tag native resources"
```
Esperado: PASS, 8 assertions.

- [ ] **Step 5: Tabla de clientes en el transporte**

En `bridge_server.h`, sustituir `std::vector<QPointer<QTcpSocket>> sse_clients_;` por:

```cpp
    // The panel's id travels with its stream socket: it is what tags every
    // native resource that panel opens, and the socket dying is the only
    // reliable signal that the panel is gone.
    struct SseClient {
        QPointer<QTcpSocket> sock;
        std::string client_id;   // empty when the panel sent none (older client)
    };
    std::vector<SseClient> sse_clients_;
```

y declarar en la sección pública, junto a `url()`:

```cpp
    // Writes one frame to a single client. Safe from any thread: it marshals to
    // the Qt thread itself, because the caller that would forget is the MIDI
    // tap, which arrives on the RtMidi thread.
    void push_plugin_event(const std::string& client_id, const nlohmann::json& payload);
```

y en la privada:

```cpp
    void write_to(const std::string& client_id, const std::string& frame);
    std::string client_id_of(QTcpSocket* sock) const;
```

- [ ] **Step 6: Implementar el transporte**

En `bridge_server.cpp`, en `handle`, caso `Route::api_events` (`:144`), sustituir el `sse_clients_.push_back(sock);` por:

```cpp
        std::string cid;
        if (auto it = req.query.find("client"); it != req.query.end() && client_id_valid(it->second))
            cid = it->second;
        sse_clients_.push_back(SseClient{QPointer<QTcpSocket>(sock), cid});
```

Adaptar `write_frame` al nuevo tipo (`c.sock` en vez de `c`) y añadir:

```cpp
void BridgeServer::push_plugin_event(const std::string& client_id, const nlohmann::json& payload) {
    // Any thread in, Qt thread out. Queued invoke on `this` is the same hop the
    // EventBus subscription already uses (see start()).
    QMetaObject::invokeMethod(this, [this, client_id, payload] {
        if (client_id.empty()) return;
        write_to(client_id, sse_frame_json(payload.dump(), next_event_id_++));
    }, Qt::QueuedConnection);
}

void BridgeServer::write_to(const std::string& client_id, const std::string& frame) {
    QByteArray bytes = QByteArray::fromStdString(frame);
    for (auto& c : sse_clients_) {
        if (c.client_id != client_id) continue;
        if (c.sock && c.sock->state() == QAbstractSocket::ConnectedState) {
            c.sock->write(bytes);
            c.sock->flush();
        }
    }
}

std::string BridgeServer::client_id_of(QTcpSocket* sock) const {
    for (const auto& c : sse_clients_)
        if (c.sock == sock) return c.client_id;
    return {};
}
```

Un cliente desconocido consume un id de evento y no escribe nada: es lo correcto, porque el id lo comparten todos los streams y saltárselo desincronizaría la numeración entre paneles.

- [ ] **Step 7: Compilar el dll**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Esperado: compila. (El target de tests no incluye `bridge_server.cpp`; esta mitad sólo se verifica compilando y, más tarde, con el smoke en vivo.)

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/src/bridge_server.h host/src/bridge_server.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(plugins): tag each SSE client with the id its panel minted"
```

---

### Task 2: El panel acuña su id de cliente

**Files:**
- Modify: `host/data/ui/api.js`

**Interfaces:**
- Produces: `export const CLIENT_ID` (string) desde `/api.js`; la URL del SSE pasa a `/api/events?token=…&client=<CLIENT_ID>`.
- Consumes: `client_id_valid` del host (task 1) — el alfabeto tiene que coincidir.

- [ ] **Step 1: Implementar**

En `host/data/ui/api.js`, tras la línea del token:

```js
// One id per open panel, minted here and never persisted: two tabs are two
// clients, and a reload is a new one. It tags every native resource this panel
// opens through a capability, so the host can close exactly what this panel
// owns when the stream dies. Alphabet kept to [A-Za-z0-9-]: the host validates
// it with the same rule (client_id_valid).
export const CLIENT_ID = (() => {
  const rnd = new Uint8Array(16);
  crypto.getRandomValues(rnd);
  return Array.from(rnd, (b) => b.toString(16).padStart(2, "0")).join("");
})();
```

y en `connectEvents`:

```js
  const es = new EventSource("/api/events?token=" + encodeURIComponent(TOKEN) +
                             "&client=" + encodeURIComponent(CLIENT_ID));
```

- [ ] **Step 2: Verificar la sintaxis**

```
cd host/data/ui && node --check api.js
```
Esperado: sin salida.

`crypto.getRandomValues` existe en CEF y en Chrome headless; no se usa `crypto.randomUUID`, que necesita contexto seguro y el panel se sirve por http en la LAN.

- [ ] **Step 3: Suite de UI intacta**

```
cd host/data/ui && node --test *.test.mjs
```
Esperado: 211 pass (ningún test toca `api.js`; se corre para descartar un import roto).

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/api.js
git commit -m "feat(plugins): mint a client id per open panel and send it with the stream"
```

---

### Task 3: Registro de capacidades

**Files:**
- Create: `host/include/spectra_host/capability_registry.h`, `host/src/capability_registry.cpp`
- Test: `host/tests/test_capability_registry.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces: `CapabilityCall`, `CapabilityResult`, `Capability`, `CapabilityRegistry`, y las constantes de error `kErrUnknownCapability`, `kErrUnknownMethod`, `kErrBadCall`, `kErrBadArgs`.
- Consumes: `plugin_id_valid` (`plugin_manifest.h:31`).

- [ ] **Step 1: Escribir el header**

`host/include/spectra_host/capability_registry.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// The RPC envelope a panel sends: one command for every capability, so adding
// one never touches the 64-branch chain in bridge_commands.
struct CapabilityCall {
    std::string client;      // the open panel, from its SSE query
    std::string plugin;      // plugin id
    std::string capability;  // registered name
    std::string method;
    std::string ref;         // panel-minted handle; empty for one-shot calls
    nlohmann::json args = nlohmann::json::object();
};

struct CapabilityResult {
    bool ok{false};
    nlohmann::json result;   // null unless the method returns something
    std::string error;       // set when !ok

    static CapabilityResult good(nlohmann::json v = nlohmann::json()) {
        return CapabilityResult{true, std::move(v), {}};
    }
    static CapabilityResult bad(std::string e) {
        return CapabilityResult{false, nlohmann::json(), std::move(e)};
    }
};

inline constexpr const char* kErrUnknownCapability = "unknown_capability";
inline constexpr const char* kErrUnknownMethod = "unknown_method";
inline constexpr const char* kErrBadCall = "bad_call";
inline constexpr const char* kErrBadArgs = "bad_args";

// A resource a plugin opened, always owned by the pair (client, plugin) and
// named by the ref the panel minted. Nothing here knows about Qt or OBS: the
// impure half lives behind the seams each capability is handed.
class Capability {
public:
    virtual ~Capability() = default;
    virtual CapabilityResult call(const CapabilityCall& c) = 0;
    // Close what (client, plugin) opened. An empty string on an axis means every
    // value of that axis: closing a panel is (that client, all plugins) and
    // disabling a plugin is (all clients, that plugin), because the enabled list
    // belongs to the machine. A capability that owns nothing keeps the no-op.
    virtual void release(const std::string& client, const std::string& plugin) {
        (void)client; (void)plugin;
    }
    // One resource by name. Reached through the registry's universal "close"
    // method, so a plugin learns a single verb for every capability.
    virtual void close_ref(const std::string& client, const std::string& plugin,
                           const std::string& ref) {
        (void)client; (void)plugin; (void)ref;
    }
};

class CapabilityRegistry {
public:
    void add(const std::string& name, std::unique_ptr<Capability> cap);
    bool has(const std::string& name) const;
    std::vector<std::string> names() const;
    CapabilityResult dispatch(const CapabilityCall& c);
    void release(const std::string& client, const std::string& plugin);

private:
    std::map<std::string, std::unique_ptr<Capability>> caps_;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Escribir el test que falla**

`host/tests/test_capability_registry.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/capability_registry.h>

using namespace spectra::host;

namespace {
struct RecordingCapability : Capability {
    std::vector<CapabilityCall> calls;
    std::vector<std::pair<std::string, std::string>> released;
    std::vector<std::string> closed;

    CapabilityResult call(const CapabilityCall& c) override {
        calls.push_back(c);
        if (c.method != "ping") return CapabilityResult::bad(kErrUnknownMethod);
        return CapabilityResult::good(nlohmann::json{{"echo", c.args.value("v", 0)}});
    }
    void release(const std::string& client, const std::string& plugin) override {
        released.push_back({client, plugin});
    }
    void close_ref(const std::string&, const std::string&, const std::string& ref) override {
        closed.push_back(ref);
    }
};

CapabilityCall make_call(std::string cap, std::string method) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = std::move(cap);
    c.method = std::move(method);
    return c;
}
}  // namespace

TEST_CASE("dispatch reaches the named capability and carries its args back") {
    CapabilityRegistry reg;
    auto owned = std::make_unique<RecordingCapability>();
    auto* rec = owned.get();
    reg.add("demo", std::move(owned));

    REQUIRE(reg.has("demo"));
    auto c = make_call("demo", "ping");
    c.args = {{"v", 7}};
    CapabilityResult r = reg.dispatch(c);
    REQUIRE(r.ok);
    REQUIRE(r.result["echo"] == 7);
    REQUIRE(rec->calls.size() == 1);
    REQUIRE(rec->calls[0].client == "cli1");
}

TEST_CASE("an unknown capability or method is named, not swallowed") {
    CapabilityRegistry reg;
    reg.add("demo", std::make_unique<RecordingCapability>());

    CapabilityResult unknown = reg.dispatch(make_call("nope", "ping"));
    REQUIRE_FALSE(unknown.ok);
    REQUIRE(unknown.error == std::string(kErrUnknownCapability));

    CapabilityResult method = reg.dispatch(make_call("demo", "wat"));
    REQUIRE_FALSE(method.ok);
    REQUIRE(method.error == std::string(kErrUnknownMethod));
}

TEST_CASE("a call with no owner is refused before it reaches the capability") {
    CapabilityRegistry reg;
    auto owned = std::make_unique<RecordingCapability>();
    auto* rec = owned.get();
    reg.add("demo", std::move(owned));

    auto no_client = make_call("demo", "ping");
    no_client.client = "";
    REQUIRE(reg.dispatch(no_client).error == std::string(kErrBadCall));

    auto no_plugin = make_call("demo", "ping");
    no_plugin.plugin = "";
    REQUIRE(reg.dispatch(no_plugin).error == std::string(kErrBadCall));

    auto bad_plugin = make_call("demo", "ping");
    bad_plugin.plugin = "../escape";
    REQUIRE(reg.dispatch(bad_plugin).error == std::string(kErrBadCall));

    // An untaggable resource can never be closed: none of these may run.
    REQUIRE(rec->calls.empty());
}

TEST_CASE("close is a registry verb, translated to the owner triple") {
    CapabilityRegistry reg;
    auto owned = std::make_unique<RecordingCapability>();
    auto* rec = owned.get();
    reg.add("demo", std::move(owned));

    auto c = make_call("demo", "close");
    c.ref = "probe-plugin#3";
    REQUIRE(reg.dispatch(c).ok);
    REQUIRE(rec->closed.size() == 1);
    REQUIRE(rec->closed[0] == "probe-plugin#3");
    REQUIRE(rec->calls.empty());   // never seen by the capability's own dispatch

    auto no_ref = make_call("demo", "close");
    REQUIRE(reg.dispatch(no_ref).error == std::string(kErrBadArgs));
}

TEST_CASE("release fans out to every capability, wildcards included") {
    CapabilityRegistry reg;
    auto a = std::make_unique<RecordingCapability>();
    auto b = std::make_unique<RecordingCapability>();
    auto* ra = a.get();
    auto* rb = b.get();
    reg.add("one", std::move(a));
    reg.add("two", std::move(b));

    reg.release("cli1", "");            // a panel went away
    reg.release("", "probe-plugin");    // a plugin was disabled machine-wide

    REQUIRE(ra->released.size() == 2);
    REQUIRE(rb->released.size() == 2);
    REQUIRE(ra->released[0] == std::make_pair(std::string("cli1"), std::string("")));
    REQUIRE(ra->released[1] == std::make_pair(std::string(""), std::string("probe-plugin")));
}
```

- [ ] **Step 3: Ejecutar y verlo fallar**

Añadir a `host/CMakeLists.txt`, en la lista de `spectra-host-tests`, tras `src/plugin_registry.cpp`:

```cmake
    src/capability_registry.cpp
```
y tras `tests/test_plugin_registry.cpp`:

```cmake
    tests/test_capability_registry.cpp
```

```
"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build && "C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
```
Esperado: FAIL — `capability_registry.cpp` no existe todavía (error de CMake al no encontrar el fuente). Crear el archivo vacío con sólo la cabecera SPDX y el `#include`, reconstruir, y ver entonces el FAIL de enlazado de `CapabilityRegistry::add`.

- [ ] **Step 4: Implementar**

`host/src/capability_registry.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/capability_registry.h>

#include <spectra_host/plugin_manifest.h>   // plugin_id_valid

namespace spectra::host {

void CapabilityRegistry::add(const std::string& name, std::unique_ptr<Capability> cap) {
    caps_[name] = std::move(cap);
}

bool CapabilityRegistry::has(const std::string& name) const {
    return caps_.find(name) != caps_.end();
}

std::vector<std::string> CapabilityRegistry::names() const {
    std::vector<std::string> out;
    for (const auto& [k, _] : caps_) out.push_back(k);
    return out;
}

CapabilityResult CapabilityRegistry::dispatch(const CapabilityCall& c) {
    // Owner first: a resource opened without a (client, plugin) pair could never
    // be closed, so this fails closed before any capability code runs.
    if (c.client.empty() || c.plugin.empty() || !plugin_id_valid(c.plugin))
        return CapabilityResult::bad(kErrBadCall);
    auto it = caps_.find(c.capability);
    if (it == caps_.end()) return CapabilityResult::bad(kErrUnknownCapability);
    if (c.method == "close") {
        if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
        it->second->close_ref(c.client, c.plugin, c.ref);
        return CapabilityResult::good();
    }
    return it->second->call(c);
}

void CapabilityRegistry::release(const std::string& client, const std::string& plugin) {
    for (auto& [name, cap] : caps_) cap->release(client, plugin);
}

}  // namespace spectra::host
```

- [ ] **Step 5: Ejecutar y verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "dispatch reaches the named capability and carries its args back" "an unknown capability or method is named, not swallowed" "a call with no owner is refused before it reaches the capability" "close is a registry verb, translated to the owner triple" "release fans out to every capability, wildcards included"
```
Esperado: 5 test cases, PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/capability_registry.h host/src/capability_registry.cpp host/tests/test_capability_registry.cpp host/CMakeLists.txt
git commit -m "feat(plugins): capability registry with owner-tagged dispatch"
```

---

### Task 4: `plugin_call` en el bridge y liberación con periodo de gracia

**Files:**
- Create: `host/include/spectra_host/client_presence.h`, `host/src/client_presence.cpp`
- Test: `host/tests/test_client_presence.cpp`
- Modify: `host/src/bridge_server.h`, `host/src/bridge_server.cpp`
- Modify: `host/CMakeLists.txt` (los `.cpp` nuevos entran en los dos targets)

**Interfaces:**
- Produces: `CapabilityRegistry& BridgeServer::capabilities()`, para que `plugin_main` dé de alta las capacidades tras construir el bridge; `class ClientPresence` con `stream_opened(id)`, `stream_closed(id, now)`, `seen(id, now)`, `expired(now) -> std::vector<std::string>`.
- Consumes: `CapabilityRegistry::dispatch` / `release` (task 3), `client_id_of` (task 1), `plugin_capability_needs_loopback` (`bridge_routes.cpp:127`).

**Por qué hay un periodo de gracia y no una liberación en el flanco.** Dos hechos del código lo imponen:

- **El `EventSource` se reconecta solo.** `api.js` lo dice en su comentario y `app.js:1032` trata `onOpen` como "initial connect AND reconnect". Liberar en el `disconnected` del socket significa que un corte de un segundo cierra todos los recursos de todos los plugins de ese panel, y **nadie los vuelve a abrir**: el `ref` sigue vivo en el panel, el manejador sigue registrado, y no llega nada nunca más. Un fallo mudo, que es la peor clase.
- **Un plugin puede abrir recursos antes de que exista el stream.** `app.js:1027-1031` activa los plugins **antes** de `connectEvents`, y el comentario dice que es deliberado (un manejador registrado en `activate` no debe perderse los primeros eventos). Un `midi.listen` en `activate` se registra para un cliente que todavía no tiene socket. Sin gracia, ese recurso no tendría jamás una desconexión que lo liberara: fuga permanente.

Así que la presencia se mide por tiempo, no por flanco: un cliente sin stream vivo durante más de `kClientGrace` se considera ido y se libera lo suyo. La política es pura y se testea con un reloj inyectado; el temporizador que la despierta vive en el transporte, que no entra en el target de tests.

**Consecuencia asumida y explícita:** los eventos empujados a un cliente que aún no tiene socket **se pierden** (ventana entre `activate` y `connectEvents`, del orden de milisegundos). No se encolan: un búfer por cliente sin límite es una fuga con otro nombre, y el caso real —un plugin que escucha MIDI— no tiene nada que perder en esa ventana. Va documentado en la fase 6.

- [ ] **Step 0a: Escribir el test de presencia que falla**

`host/tests/test_client_presence.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/client_presence.h>

using namespace spectra::host;
using ms = std::chrono::milliseconds;

TEST_CASE("a client with a live stream never expires") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    REQUIRE(p.expired(ms{999999}).empty());
}

TEST_CASE("a reconnect inside the grace window keeps the client's resources") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.stream_closed("cli1", ms{1000});
    REQUIRE(p.expired(ms{5000}).empty());     // still within grace: a blip, not a departure
    p.stream_opened("cli1");                  // EventSource reconnected on its own
    REQUIRE(p.expired(ms{100000}).empty());   // and the pending expiry is cancelled
}

TEST_CASE("a client that stays gone past the grace window expires once") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.stream_closed("cli1", ms{1000});
    REQUIRE(p.expired(ms{16001}) == std::vector<std::string>{"cli1"});
    REQUIRE(p.expired(ms{99999}).empty());    // reported once, then forgotten
}

TEST_CASE("a client seen only through calls expires too") {
    // A plugin can open a resource in activate(), which runs before the panel
    // connects its stream (app.js). Without this, that resource would have no
    // disconnect to be freed by, ever.
    ClientPresence p{ms{15000}};
    p.seen("cli1", ms{0});
    REQUIRE(p.expired(ms{1000}).empty());
    REQUIRE(p.expired(ms{16000}) == std::vector<std::string>{"cli1"});
}

TEST_CASE("two clients expire independently") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.stream_opened("cli2");
    p.stream_closed("cli2", ms{0});
    REQUIRE(p.expired(ms{20000}) == std::vector<std::string>{"cli2"});
    REQUIRE(p.expired(ms{40000}).empty());
}
```

- [ ] **Step 0b: Ejecutar, verlo fallar, implementar**

Alta en CMake de `src/client_presence.cpp` (los **dos** targets) y `tests/test_client_presence.cpp`, con el `.cpp` creado vacío primero, para que el RED sea de enlazado y no de configuración.

`host/include/spectra_host/client_presence.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace spectra::host {

// Which panels are still here. Presence is measured in time, not on the socket
// edge: the panel's EventSource reconnects by itself, so a dropped stream is
// usually a blip, and freeing a plugin's sockets on it would leave the plugin
// silent forever with nothing to reopen them. Pure: the clock comes in as an
// argument, so the policy is testable without Qt.
class ClientPresence {
public:
    explicit ClientPresence(std::chrono::milliseconds grace) : grace_(grace) {}

    void stream_opened(const std::string& client);
    void stream_closed(const std::string& client, std::chrono::milliseconds now);
    // A call from a client with no stream yet (a plugin opening a resource in
    // activate, which runs before the panel connects). Starts the same clock.
    void seen(const std::string& client, std::chrono::milliseconds now);
    // Clients whose grace ran out. Each is reported once and then forgotten:
    // the caller releases their resources, and repeating that would be work
    // done on every tick forever.
    std::vector<std::string> expired(std::chrono::milliseconds now);

private:
    struct Entry {
        int streams{0};
        std::optional<std::chrono::milliseconds> gone_since;
    };
    std::chrono::milliseconds grace_;
    std::map<std::string, Entry> clients_;
};

}  // namespace spectra::host
```

`host/src/client_presence.cpp` implementa: `stream_opened` incrementa `streams` y borra `gone_since`; `stream_closed` decrementa (con suelo en 0) y, si queda en 0, fija `gone_since = now`; `seen` crea la entrada con `gone_since = now` **sólo si no existe** (un cliente con stream vivo no se toca); `expired` recorre y devuelve los que tienen `gone_since` con `now - *gone_since > grace_`, borrándolos del mapa.

- [ ] **Step 0c: Verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "a client with a live stream never expires" "a reconnect inside the grace window keeps the client's resources" "a client that stays gone past the grace window expires once" "a client seen only through calls expires too" "two clients expire independently"
```
Esperado: 5 test cases, PASS.

- [ ] **Step 1: Añadir el registro al transporte**

En `bridge_server.h`: `#include <spectra_host/capability_registry.h>` y `#include <spectra_host/client_presence.h>`, en la sección pública

```cpp
    // Capabilities are registered by the module after construction: the bridge
    // owns no seams of its own, everything comes in injected (see the ctor).
    CapabilityRegistry& capabilities() { return caps_; }
```

y en la privada:

```cpp
    CapabilityRegistry caps_;
    // 15 s: long enough for an EventSource retry (it backs off from ~3 s), short
    // enough that a closed panel's serial port is free before anyone tries to
    // reopen it.
    ClientPresence presence_{std::chrono::milliseconds{15000}};
    QTimer* presence_timer_{nullptr};
    QElapsedTimer uptime_;   // monotonic; wall clock jumps would expire clients early
```

- [ ] **Step 2: Manejar el comando**

En `bridge_server.cpp`, en `Route::api_cmd`, inmediatamente después de la guarda de loopback de `plugin_call` (`:214-221`):

```cpp
        if (cmd == "plugin_call") {
            CapabilityCall call;
            call.client = body.value("client", std::string());
            call.plugin = body.value("plugin", std::string());
            call.capability = body.value("capability", std::string());
            call.method = body.value("method", std::string());
            call.ref = body.value("ref", std::string());
            if (body.contains("args") && body["args"].is_object()) call.args = body["args"];
            // Starts the grace clock for a client whose stream is not up yet:
            // plugins are activated before connectEvents (app.js), so a resource
            // can exist before any socket does, and it still has to be freeable.
            if (client_id_valid(call.client))
                presence_.seen(call.client, std::chrono::milliseconds{uptime_.elapsed()});
            CapabilityResult r = caps_.dispatch(call);
            nlohmann::json out{{"ok", r.ok}};
            if (r.ok) out["result"] = r.result;
            else out["error"] = r.error;
            sock->write(QByteArray::fromStdString(
                http_response(200, "application/json", out.dump())));
            sock->disconnectFromHost();
            return;
        }
```

Se responde a mano y no por `respond()` porque `CommandResult` sólo lleva `{ok, error}` y aquí hay que devolver el `result`.

- [ ] **Step 3: Liberar lo del panel que se va, con gracia**

En `start()`, junto al resto del arranque:

```cpp
    uptime_.start();
    presence_timer_ = new QTimer(this);
    QObject::connect(presence_timer_, &QTimer::timeout, this, [this] {
        for (const auto& cid : presence_.expired(std::chrono::milliseconds{uptime_.elapsed()}))
            caps_.release(cid, "");
    });
    presence_timer_->start(5000);   // resolution, not deadline: the grace is 15 s
```

En el caso `Route::api_events`, tras registrar el cliente: `if (!cid.empty()) presence_.stream_opened(cid);`

En `on_new_connection` (`:105`), dentro del lambda de `disconnected`, **antes** del `deleteLater`:

```cpp
            // NOT a release: the panel's EventSource reconnects by itself, and
            // freeing a plugin's listeners on a one-second blip would leave it
            // silent with nothing to reopen them. The grace timer decides.
            const std::string cid = client_id_of(sock);
            if (!cid.empty())
                presence_.stream_closed(cid, std::chrono::milliseconds{uptime_.elapsed()});
            sse_clients_.erase(std::remove_if(sse_clients_.begin(), sse_clients_.end(),
                                              [sock](const SseClient& c) { return c.sock == sock; }),
                               sse_clients_.end());
```

- [ ] **Step 4: Liberar lo del plugin que se desactiva**

En el bloque de ciclo de vida (`:222-232`), tras comprobar `ok` y antes del `broadcast_json`:

```cpp
            // Machine-wide: enabled_plugins is not per client, so every panel's
            // resources for this plugin go. reload closes them too -- the fresh
            // instance opens its own.
            if (ok && (cmd == "disable_plugin" || cmd == "reload_plugin"))
                caps_.release("", id);
```

- [ ] **Step 5: Compilar las dos mitades**

Añadir `src/capability_registry.cpp` y `src/client_presence.cpp` a la lista de `spectra-obs` en `host/CMakeLists.txt` (junto a `src/plugin_registry.cpp`). `bridge_server.h` necesita además `#include <QElapsedTimer>` y `<QTimer>`.

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Esperado: tests en verde (1362 + los 5 casos nuevos de la task 3), dll compilado.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/client_presence.h host/src/client_presence.cpp host/tests/test_client_presence.cpp host/src/bridge_server.h host/src/bridge_server.cpp host/CMakeLists.txt
git commit -m "feat(plugins): serve plugin_call and free a panel's resources after a grace period"
```

---

### Task 5: Capacidad `store`

**Files:**
- Create: `host/include/spectra_host/store_capability.h`, `host/src/store_capability.cpp`
- Test: `host/tests/test_store_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces: `class StoreCapability : public Capability`, construida con la raíz de plugins (`std::filesystem::path`). Métodos `get` → el objeto guardado (`{}` si no hay), `set` con `args.data` → `{ok:true}`.
- Consumes: `Capability`, `plugin_id_valid`.

- [ ] **Step 1: Escribir el test que falla**

`host/tests/test_store_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/store_capability.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;

namespace {
std::filesystem::path temp_root(const char* name) {
    auto p = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p / "probe-plugin");
    return p;
}
CapabilityCall store_call(const std::string& method) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "store";
    c.method = method;
    return c;
}
}  // namespace

TEST_CASE("store round-trips a plugin's data and starts empty") {
    auto root = temp_root("spectra-store-a");
    StoreCapability cap(root);

    CapabilityResult empty = cap.call(store_call("get"));
    REQUIRE(empty.ok);
    REQUIRE(empty.result.is_object());
    REQUIRE(empty.result.empty());

    auto set = store_call("set");
    set.args = {{"data", {{"seen", 3}, {"label", "x"}}}};
    REQUIRE(cap.call(set).ok);

    CapabilityResult back = cap.call(store_call("get"));
    REQUIRE(back.result["seen"] == 3);
    REQUIRE(back.result["label"] == "x");
    REQUIRE(std::filesystem::exists(root / "probe-plugin" / "data.json"));
}

TEST_CASE("store refuses a set with no object and an unknown method") {
    auto root = temp_root("spectra-store-b");
    StoreCapability cap(root);

    auto bad = store_call("set");
    bad.args = {{"data", 7}};
    REQUIRE(cap.call(bad).error == std::string(kErrBadArgs));

    REQUIRE(cap.call(store_call("wipe")).error == std::string(kErrUnknownMethod));
}

TEST_CASE("store never writes outside the plugin's own folder") {
    auto root = temp_root("spectra-store-c");
    StoreCapability cap(root);

    auto escape = store_call("set");
    escape.plugin = "../..";          // dispatch would refuse it; the capability does too
    escape.args = {{"data", nlohmann::json::object()}};
    REQUIRE_FALSE(cap.call(escape).ok);
    REQUIRE_FALSE(std::filesystem::exists(root.parent_path() / "data.json"));
}

TEST_CASE("store survives a corrupt data.json instead of failing the plugin") {
    auto root = temp_root("spectra-store-d");
    { std::ofstream f(root / "probe-plugin" / "data.json"); f << "{not json"; }
    StoreCapability cap(root);

    CapabilityResult r = cap.call(store_call("get"));
    REQUIRE(r.ok);
    REQUIRE(r.result.empty());   // an unreadable store reads as empty, and set overwrites it
}
```

- [ ] **Step 2: Ejecutar y verlo fallar**

Crear el `.h` y un `.cpp` con sólo la cabecera y el include, añadir ambos a `host/CMakeLists.txt` (fuentes del test target **y** del dll) más `tests/test_store_capability.cpp`, reconstruir.
Esperado: FAIL de enlazado — `StoreCapability::call` no definida.

- [ ] **Step 3: Implementar**

`host/include/spectra_host/store_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>

#include <spectra_host/capability_registry.h>

namespace spectra::host {

// Per-plugin data.json inside the plugin's own folder. Convenience for the
// common case, not a barrier: fs (phase 5) can write anywhere. Owned by the
// plugin, not by the client -- two panels running the same plugin share it,
// like every other file on the machine.
class StoreCapability : public Capability {
public:
    explicit StoreCapability(std::filesystem::path plugins_root)
        : root_(std::move(plugins_root)) {}
    CapabilityResult call(const CapabilityCall& c) override;

private:
    std::filesystem::path path_for(const std::string& plugin) const;
    std::filesystem::path root_;
};

}  // namespace spectra::host
```

`host/src/store_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/store_capability.h>

#include <fstream>

#include <spectra_host/plugin_manifest.h>   // plugin_id_valid

namespace spectra::host {

std::filesystem::path StoreCapability::path_for(const std::string& plugin) const {
    // The id is validated here as well as in dispatch: this is the call that
    // turns it into a path, and a second guard on the same rule is cheap next
    // to writing outside the plugins root.
    if (!plugin_id_valid(plugin)) return {};
    return root_ / plugin / "data.json";
}

CapabilityResult StoreCapability::call(const CapabilityCall& c) {
    auto path = path_for(c.plugin);
    if (path.empty()) return CapabilityResult::bad(kErrBadCall);

    if (c.method == "get") {
        std::ifstream f(path);
        if (!f) return CapabilityResult::good(nlohmann::json::object());
        nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
        // Unreadable reads as empty: a plugin that cannot start because its own
        // store got truncated is worse than one that starts fresh, and the next
        // set overwrites it anyway.
        if (j.is_discarded() || !j.is_object()) return CapabilityResult::good(nlohmann::json::object());
        return CapabilityResult::good(std::move(j));
    }
    if (c.method == "set") {
        if (!c.args.contains("data") || !c.args["data"].is_object())
            return CapabilityResult::bad(kErrBadArgs);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream f(path, std::ios::trunc);
        if (!f) return CapabilityResult::bad("write_failed");
        f << c.args["data"].dump(2);
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host
```

- [ ] **Step 4: Ejecutar y verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "store round-trips a plugin's data and starts empty" "store refuses a set with no object and an unknown method" "store never writes outside the plugin's own folder" "store survives a corrupt data.json instead of failing the plugin"
```
Esperado: 4 test cases, PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/store_capability.h host/src/store_capability.cpp host/tests/test_store_capability.cpp host/CMakeLists.txt
git commit -m "feat(plugins): store capability over the plugin's own data.json"
```

---

### Task 6: Capacidad `obs`

**Files:**
- Create: `host/include/spectra_host/obs_capability.h`, `host/src/obs_capability.cpp`
- Test: `host/tests/test_obs_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces: `class ObsCapability : public Capability`, construida con `ObsBackend&`. Métodos: `enumerate`, `set_scene{scene}`, `set_source_visible{scene,source,visible}`, `set_muted{source,muted}`, `set_filter_enabled{source,filter,enabled}`, `trigger_transition{scene}`, `set_recording{active}`, `set_streaming{active}`, `trigger_hotkey{hotkey}`.
- Consumes: `ObsBackend` (`obs_backend.h:186`), `FakeObsBackend` (`host/tests/fake_obs_backend.h`).

- [ ] **Step 1: Escribir el test que falla**

`host/tests/test_obs_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/obs_capability.h>

#include "fake_obs_backend.h"

using namespace spectra::host;

namespace {
CapabilityCall obs_call(const std::string& method, nlohmann::json args = nlohmann::json::object()) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "obs";
    c.method = method;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("obs capability reaches the same backend the obs cue-type uses") {
    FakeObsBackend backend;
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("set_scene", {{"scene", "Main"}})).ok);
    REQUIRE(cap.call(obs_call("set_source_visible",
                              {{"scene", "Main"}, {"source", "Cam"}, {"visible", false}})).ok);
    REQUIRE(cap.call(obs_call("set_muted", {{"source", "Mic"}, {"muted", true}})).ok);
    REQUIRE(cap.call(obs_call("set_recording", {{"active", true}})).ok);
    REQUIRE(cap.call(obs_call("trigger_hotkey", {{"hotkey", "OBSBasic.StartRecording"}})).ok);

    REQUIRE(backend.obs_calls.size() == 5);
    REQUIRE(backend.obs_calls[0]["op"] == "set_program_scene");
    REQUIRE(backend.obs_calls[0]["scene"] == "Main");
    REQUIRE(backend.obs_calls[1]["op"] == "set_source_visible");
    REQUIRE(backend.obs_calls[1]["visible"] == false);
    REQUIRE(backend.obs_calls[2]["muted"] == true);
    REQUIRE(backend.obs_calls[3]["active"] == true);
    REQUIRE(backend.obs_calls[4]["hotkey"] == "OBSBasic.StartRecording");
}

TEST_CASE("obs enumerate hands the plugin the same lists the inspector shows") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main", "Interval"};
    backend.env.audio_sources = {"Mic"};
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call("enumerate"));
    REQUIRE(r.ok);
    REQUIRE(r.result["scenes"].size() == 2);
    REQUIRE(r.result["scenes"][1] == "Interval");
    REQUIRE(r.result["audio_sources"][0] == "Mic");
}

TEST_CASE("obs refuses a missing or wrongly typed argument instead of guessing") {
    FakeObsBackend backend;
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("set_scene")).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("set_scene", {{"scene", 3}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("set_muted", {{"source", "Mic"}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("explode")).error == std::string(kErrUnknownMethod));
    // An empty scene IS valid for set_source_visible: it means the live program
    // scene, resolved at fire time, exactly like the cue-type (obs_backend.h).
    REQUIRE(cap.call(obs_call("set_source_visible",
                              {{"scene", ""}, {"source", "Cam"}, {"visible", true}})).ok);
    REQUIRE(backend.obs_calls.size() == 1);
}
```

- [ ] **Step 2: Ejecutar y verlo fallar**

Crear header y `.cpp` vacíos con SPDX + include, darlos de alta en CMake (test target y dll) junto a `tests/test_obs_capability.cpp`, reconstruir.
Esperado: FAIL de enlazado.

- [ ] **Step 3: Implementar**

`host/include/spectra_host/obs_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/capability_registry.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Already built, and until now only reachable by firing a cue. Owns nothing:
// every method is one call through and back, so release stays the no-op.
//
// The setters answer "queued", not "done": the real backend hands them to the
// OBS UI thread with obs_queue_task(..., false) (real_obs_backend.cpp:687), so
// ok:true means accepted. enumerate is the exception -- it runs inline, which
// is what the bridge already does for /api/obs_environment.
class ObsCapability : public Capability {
public:
    explicit ObsCapability(ObsBackend& backend) : obs_(backend) {}
    CapabilityResult call(const CapabilityCall& c) override;

private:
    ObsBackend& obs_;
};

}  // namespace spectra::host
```

`host/src/obs_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/obs_capability.h>

namespace spectra::host {

namespace {
// Typed reads: a plugin passing 3 where a name goes must hear about it, not
// have it silently become "" and mute the wrong source.
bool str_arg(const nlohmann::json& a, const char* key, std::string& out) {
    if (!a.contains(key) || !a[key].is_string()) return false;
    out = a[key].get<std::string>();
    return true;
}
bool bool_arg(const nlohmann::json& a, const char* key, bool& out) {
    if (!a.contains(key) || !a[key].is_boolean()) return false;
    out = a[key].get<bool>();
    return true;
}
nlohmann::json environment_json(const ObsEnvironment& e) {
    nlohmann::json scene_sources = nlohmann::json::object();
    for (const auto& [scene, sources] : e.scene_sources) scene_sources[scene] = sources;
    nlohmann::json filters = nlohmann::json::object();
    for (const auto& [source, fs] : e.source_filters) filters[source] = fs;
    nlohmann::json hotkeys = nlohmann::json::array();
    for (const auto& h : e.hotkeys)
        hotkeys.push_back({{"name", h.name}, {"description", h.description}});
    return {{"scenes", e.scenes},
            {"scene_sources", scene_sources},
            {"audio_sources", e.audio_sources},
            {"source_filters", filters},
            {"hotkeys", hotkeys}};
}
}  // namespace

CapabilityResult ObsCapability::call(const CapabilityCall& c) {
    const auto& a = c.args;
    std::string s1, s2;
    bool b1 = false;

    if (c.method == "enumerate")
        return CapabilityResult::good(environment_json(obs_.enumerate_environment()));
    if (c.method == "set_scene") {
        if (!str_arg(a, "scene", s1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.set_program_scene(s1);
        return CapabilityResult::good();
    }
    if (c.method == "set_source_visible") {
        std::string scene;
        if (!str_arg(a, "scene", scene) || !str_arg(a, "source", s1) ||
            !bool_arg(a, "visible", b1))
            return CapabilityResult::bad(kErrBadArgs);
        obs_.set_source_visible(scene, s1, b1);
        return CapabilityResult::good();
    }
    if (c.method == "set_muted") {
        if (!str_arg(a, "source", s1) || !bool_arg(a, "muted", b1))
            return CapabilityResult::bad(kErrBadArgs);
        obs_.set_muted(s1, b1);
        return CapabilityResult::good();
    }
    if (c.method == "set_filter_enabled") {
        if (!str_arg(a, "source", s1) || !str_arg(a, "filter", s2) ||
            !bool_arg(a, "enabled", b1))
            return CapabilityResult::bad(kErrBadArgs);
        obs_.set_filter_enabled(s1, s2, b1);
        return CapabilityResult::good();
    }
    if (c.method == "trigger_transition") {
        if (!str_arg(a, "scene", s1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.trigger_transition(s1);
        return CapabilityResult::good();
    }
    if (c.method == "set_recording") {
        if (!bool_arg(a, "active", b1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.set_recording(b1);
        return CapabilityResult::good();
    }
    if (c.method == "set_streaming") {
        if (!bool_arg(a, "active", b1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.set_streaming(b1);
        return CapabilityResult::good();
    }
    if (c.method == "trigger_hotkey") {
        if (!str_arg(a, "hotkey", s1)) return CapabilityResult::bad(kErrBadArgs);
        obs_.trigger_hotkey(s1);
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host
```

- [ ] **Step 4: Ejecutar y verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "obs capability reaches the same backend the obs cue-type uses" "obs enumerate hands the plugin the same lists the inspector shows" "obs refuses a missing or wrongly typed argument instead of guessing"
```
Esperado: 3 test cases, PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/obs_capability.h host/src/obs_capability.cpp host/tests/test_obs_capability.cpp host/CMakeLists.txt
git commit -m "feat(plugins): obs capability over the existing backend seam"
```

---

### Task 7: `MidiSender::send_raw` y la capacidad `midi` (send/ports)

**Files:**
- Modify: `host/include/spectra_host/midi_sender.h`, `host/src/real_midi_sender.h`, `host/src/real_midi_sender.cpp`, `host/tests/fake_midi_sender.h`
- Create: `host/include/spectra_host/midi_capability.h`, `host/src/midi_capability.cpp`
- Test: `host/tests/test_midi_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces: `virtual bool MidiSender::send_raw(const std::string& port_name, const std::vector<std::byte>& bytes)`; `class MidiCapability : public Capability` construida con `MidiSender*`, un proveedor de puertos `std::function<std::vector<std::string>()>` y un poster al motor `std::function<void(std::function<void()>)>`.
- Consumes: `MidiSender` (`midi_sender.h:14`), `FakeMidiSender`.

- [ ] **Step 1: Escribir el test que falla**

`host/tests/test_midi_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/midi_capability.h>

#include "fake_midi_sender.h"

using namespace spectra::host;

namespace {
CapabilityCall midi_call(const std::string& method, nlohmann::json args = nlohmann::json::object()) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "midi";
    c.method = method;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("midi send is queued to the engine thread, not run inline") {
    FakeMidiSender sender;
    std::vector<std::function<void()>> queued;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{"loopMIDI Port"}; },
                       [&queued](std::function<void()> fn) { queued.push_back(std::move(fn)); });

    CapabilityResult r = cap.call(midi_call("send",
        {{"port", "loopMIDI Port"}, {"bytes", {0x90, 0x3C, 0x40}}}));
    REQUIRE(r.ok);
    // The seam documents engine-thread-only calls: running it here would race
    // with the engine's own sends through the same open RtMidiOut.
    REQUIRE(sender.raw.empty());
    REQUIRE(queued.size() == 1);

    queued[0]();
    REQUIRE(sender.raw.size() == 1);
    REQUIRE(sender.raw[0]["port"] == "loopMIDI Port");
    REQUIRE(sender.raw[0]["bytes"] == nlohmann::json({0x90, 0x3C, 0x40}));
}

TEST_CASE("midi ports lists what the machine has right now") {
    FakeMidiSender sender;
    MidiCapability cap(&sender,
                       []() { return std::vector<std::string>{"A", "B"}; },
                       [](std::function<void()> fn) { fn(); });

    CapabilityResult r = cap.call(midi_call("ports"));
    REQUIRE(r.ok);
    REQUIRE(r.result["ports"].size() == 2);
    REQUIRE(r.result["ports"][1] == "B");
}

TEST_CASE("midi send refuses bytes that are not bytes") {
    FakeMidiSender sender;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); });

    REQUIRE(cap.call(midi_call("send", {{"port", "A"}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", "A"}, {"bytes", "90 3C"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", "A"}, {"bytes", {256}}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", "A"}, {"bytes", {-1}}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(sender.raw.empty());
}
```

- [ ] **Step 2: Ejecutar y verlo fallar**

Alta en CMake de `src/midi_capability.cpp` (test target y dll) y `tests/test_midi_capability.cpp`, con los archivos creados vacíos (SPDX + include).
Esperado: FAIL de compilación (`MidiCapability` incompleta, `FakeMidiSender::raw` no existe).

- [ ] **Step 3: Ampliar el seam**

En `host/include/spectra_host/midi_sender.h`, dentro de la clase:

```cpp
    // Send to a port by name, with no show destination in between. A plugin's
    // MIDI is its own: routing it through a named destination would make the
    // plugin depend on show configuration it did not write. false if the port
    // is not open. Engine thread, like send().
    virtual bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) = 0;
```

En `host/tests/fake_midi_sender.h`:

```cpp
    std::vector<nlohmann::json> raw;

    bool send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) override {
        nlohmann::json jb = nlohmann::json::array();
        for (std::byte b : bytes) jb.push_back(static_cast<int>(static_cast<unsigned char>(b)));
        raw.push_back({{"port", port_name}, {"bytes", jb}});
        return true;
    }
```

En `real_midi_sender.h` declarar el override, y en `real_midi_sender.cpp`:

```cpp
bool RealMidiSender::send_raw(const std::string& port_name, const std::vector<std::byte>& bytes) {
    // Reuses the map the destinations already opened when the name matches, and
    // opens a private port otherwise: a plugin must not need a show destination
    // to exist before it can talk to a device.
    for (auto& [id, out] : map_)
        if (out.port_name == port_name && out.out) return write_bytes(*out.out, bytes);
    auto it = raw_.find(port_name);
    if (it == raw_.end()) {
        try {
            auto out = std::make_unique<RtMidiOut>();
            unsigned int n = out->getPortCount();
            for (unsigned int i = 0; i < n; ++i) {
                if (out->getPortName(i) != port_name) continue;
                out->openPort(i);
                it = raw_.emplace(port_name, std::move(out)).first;
                break;
            }
        } catch (const RtMidiError&) { return false; }
        if (it == raw_.end()) return false;
    }
    return write_bytes(*it->second, bytes);
}
```

con `std::map<std::string, std::unique_ptr<RtMidiOut>> raw_;` en la clase y `write_bytes` extraído del `send` existente (el bucle que copia a `std::vector<unsigned char>` y llama `sendMessage`, envuelto en `try/catch(RtMidiError)`). `resolve()` limpia `raw_` cuando cambia el recuento de puertos, igual que hace con `map_`.

- [ ] **Step 4: Implementar la capacidad**

`host/include/spectra_host/midi_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// MIDI for plugins: raw bytes to a port by name, the port list, and (task 9) a
// raw input tap. Output is posted to the engine thread because that is where
// the seam says every send happens; the panel gets "queued", not "sent".
class MidiCapability : public Capability {
public:
    using Ports = std::function<std::vector<std::string>()>;
    using EnginePost = std::function<void(std::function<void()>)>;

    MidiCapability(MidiSender* sender, Ports ports, EnginePost post)
        : sender_(sender), ports_(std::move(ports)), post_(std::move(post)) {}
    CapabilityResult call(const CapabilityCall& c) override;

private:
    MidiSender* sender_;
    Ports ports_;
    EnginePost post_;
};

}  // namespace spectra::host
```

`host/src/midi_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_capability.h>

namespace spectra::host {

namespace {
// 0..255 only. A value outside that is a bug in the plugin, and truncating it
// would put a byte on the wire that nobody wrote.
bool byte_array(const nlohmann::json& a, std::vector<std::byte>& out) {
    if (!a.contains("bytes") || !a["bytes"].is_array()) return false;
    for (const auto& v : a["bytes"]) {
        if (!v.is_number_integer()) return false;
        const long long n = v.get<long long>();
        if (n < 0 || n > 255) return false;
        out.push_back(static_cast<std::byte>(n));
    }
    return !out.empty();
}
}  // namespace

CapabilityResult MidiCapability::call(const CapabilityCall& c) {
    if (c.method == "ports")
        return CapabilityResult::good(nlohmann::json{{"ports", ports_ ? ports_() : std::vector<std::string>{}}});

    if (c.method == "send") {
        if (!c.args.contains("port") || !c.args["port"].is_string())
            return CapabilityResult::bad(kErrBadArgs);
        std::vector<std::byte> bytes;
        if (!byte_array(c.args, bytes)) return CapabilityResult::bad(kErrBadArgs);
        if (!sender_ || !post_) return CapabilityResult::bad("no_midi");
        const std::string port = c.args["port"].get<std::string>();
        MidiSender* sender = sender_;
        post_([sender, port, bytes] { sender->send_raw(port, bytes); });
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

}  // namespace spectra::host
```

- [ ] **Step 5: Ejecutar y verlo pasar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "midi send is queued to the engine thread, not run inline" "midi ports lists what the machine has right now" "midi send refuses bytes that are not bytes"
```
Esperado: 3 test cases, PASS. Después la suite entera, para ver que `test_midi_cue.cpp` sigue en verde con el seam ampliado.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/midi_sender.h host/include/spectra_host/midi_capability.h host/src/midi_capability.cpp host/src/real_midi_sender.h host/src/real_midi_sender.cpp host/tests/fake_midi_sender.h host/tests/test_midi_capability.cpp host/CMakeLists.txt
git commit -m "feat(plugins): midi capability with raw send to a port by name"
```

---

### Task 8: Tap de MIDI crudo en la entrada

**Files:**
- Modify: `host/include/spectra_host/trigger_input.h`, `host/src/real_trigger_input.h`, `host/src/real_trigger_input.cpp`, `host/tests/fake_trigger_input.h`
- Test: `host/tests/test_midi_parse.cpp`

**Interfaces:**
- Produces: `using RawMidiTap = std::function<void(const std::string& port, const std::vector<std::byte>&)>;` y `virtual void TriggerInput::set_raw_midi_tap(RawMidiTap)`.
- Consumes: `parse_midi` (`midi_parse.h`), `RtMidiIn`.

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_midi_parse.cpp`, al final:

```cpp
TEST_CASE("sysex never reaches the trigger path, so the raw tap can let it through") {
    // The input stops ignoring sysex in this phase (a plugin needs it). This is
    // the assumption that makes that safe: the trigger parser has no branch for
    // 0xF0 and returns nothing, so nothing new can dispatch a cue.
    REQUIRE_FALSE(parse_midi({0xF0, 0x7E, 0x00, 0x06, 0x01, 0xF7}).has_value());
    REQUIRE_FALSE(parse_midi({0xF7}).has_value());
    REQUIRE_FALSE(parse_midi({0xF8}).has_value());   // timing clock, still ignored by RtMidi
}
```

- [ ] **Step 2: Ejecutar y verlo pasar de primeras**

```
host\build\Debug\spectra-host-tests.exe "sysex never reaches the trigger path, so the raw tap can let it through"
```
Esperado: **PASS sin tocar código**. Es deliberado: no es un test de código nuevo, es la afirmación de la que depende el cambio de configuración de RtMidi del step 4, y su valor está en romperse si alguien amplía `parse_midi` sin darse cuenta. Anotarlo así en el comentario (ya está escrito arriba) y no "arreglarlo" convirtiéndolo en RED artificial.

- [ ] **Step 3: Ampliar el seam**

En `host/include/spectra_host/trigger_input.h`:

```cpp
    // Raw bytes as they arrive from a MIDI input, before any parsing, with the
    // port they came from. Set by the plugin system; the trigger path is
    // unaffected. Called on the RtMidi thread: whatever is installed here must
    // do its own hop.
    using RawMidiTap = std::function<void(const std::string& port,
                                          const std::vector<std::byte>& bytes)>;
    virtual void set_raw_midi_tap(RawMidiTap tap) = 0;
```

En `host/tests/fake_trigger_input.h`, un `RawMidiTap raw_tap;` con su setter y un helper `inject_raw(port, bytes)` que lo llama si está puesto.

- [ ] **Step 4: Implementar en el real**

En `real_trigger_input.h`: el override, el miembro `RawMidiTap raw_tap_;` y, para saber de qué puerto vino cada callback, cambiar `std::vector<std::unique_ptr<RtMidiIn>> midi_` por

```cpp
    struct CallbackCtx { RealTriggerInput* self{nullptr}; std::string port; };
    struct In {
        // Declared FIRST so it is destroyed LAST (members die in reverse order
        // of declaration): the RtMidiIn has to close, and stop calling back,
        // before the context its callback dereferences goes away.
        // Heap, not a value: RtMidi keeps this raw pointer for the life of the
        // callback, and the vector reallocating on the next hotplug rescan would
        // leave it dangling on a thread we do not control.
        std::unique_ptr<CallbackCtx> ctx;
        std::unique_ptr<rt::midi::RtMidiIn> in;
    };
    std::vector<In> midi_;
```

`rescan_midi` construye el `ctx` antes de `setCallback` y lo pasa como `user`. El `midi_.clear()` que ya hace al detectar un cambio de recuento se apoya en ese orden.

En `real_trigger_input.cpp`:

```cpp
            in->ignoreTypes(false, true, true);   // sysex through, timing/sense dropped
```

y el callback:

```cpp
void RealTriggerInput::midi_callback(double, std::vector<unsigned char>* msg, void* user) {
    auto* ctx = static_cast<CallbackCtx*>(user);
    if (!msg || !ctx || !ctx->self) return;
    auto* self = ctx->self;
    if (self->raw_tap_) {
        std::vector<std::byte> bytes;
        bytes.reserve(msg->size());
        for (unsigned char b : *msg) bytes.push_back(static_cast<std::byte>(b));
        self->raw_tap_(ctx->port, bytes);
    }
    // Unchanged: parse_midi has no branch for sysex or realtime, so letting
    // those through above cannot dispatch anything (test_midi_parse).
    if (!self->handler_) return;
    if (auto m = parse_midi(*msg)) self->handler_(*m);
}
```

- [ ] **Step 5: Compilar el dll y correr la suite**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Esperado: suite en verde (incluido `test_trigger_dispatch.cpp`, que usa el fake), dll compilado.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/trigger_input.h host/src/real_trigger_input.h host/src/real_trigger_input.cpp host/tests/fake_trigger_input.h host/tests/test_midi_parse.cpp
git commit -m "feat(plugins): raw MIDI tap on the input seam, sysex included"
```

---

### Task 9: `midi.listen` con propiedad por (cliente, plugin, ref)

**Files:**
- Modify: `host/include/spectra_host/midi_capability.h`, `host/src/midi_capability.cpp`
- Test: `host/tests/test_midi_capability.cpp`

**Interfaces:**
- Produces: `MidiCapability(MidiSender*, Ports, EnginePost, EventSink)` con `using EventSink = std::function<void(const std::string& client, const nlohmann::json& payload)>;`; el método `on_raw_midi(port, bytes)` que el tap llama; `listen{port?}` + `close`.
- Consumes: el tap de la task 8, `Capability::release` / `close_ref` (task 3).

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_midi_capability.cpp`:

```cpp
TEST_CASE("midi listen delivers only to the client that opened it") {
    FakeMidiSender sender;
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&pushed](const std::string& client, const nlohmann::json& p) {
                           pushed.push_back({client, p});
                       });

    auto listen = midi_call("listen");
    listen.ref = "probe-plugin#1";
    REQUIRE(cap.call(listen).ok);

    auto other = midi_call("listen");
    other.client = "cli2";
    other.ref = "probe-plugin#1";       // same ref, different panel: different resource
    other.args = {{"port", "Only This One"}};
    REQUIRE(cap.call(other).ok);

    cap.on_raw_midi("loopMIDI Port", {std::byte{0x90}, std::byte{0x3C}, std::byte{0x40}});
    REQUIRE(pushed.size() == 1);        // cli2 filtered by port, cli1 listens to all
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["capability"] == "midi");
    REQUIRE(pushed[0].second["plugin"] == "probe-plugin");
    REQUIRE(pushed[0].second["ref"] == "probe-plugin#1");
    REQUIRE(pushed[0].second["payload"]["port"] == "loopMIDI Port");
    REQUIRE(pushed[0].second["payload"]["bytes"] == nlohmann::json({0x90, 0x3C, 0x40}));

    cap.on_raw_midi("Only This One", {std::byte{0xF0}, std::byte{0xF7}});
    REQUIRE(pushed.size() == 2);
    REQUIRE(pushed[1].first == "cli2");
}

TEST_CASE("closing one listener leaves the others alone") {
    FakeMidiSender sender;
    std::vector<std::string> clients;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&clients](const std::string& client, const nlohmann::json&) {
                           clients.push_back(client);
                       });

    for (const char* cli : {"cli1", "cli2"}) {
        auto l = midi_call("listen");
        l.client = cli;
        l.ref = "probe-plugin#1";
        REQUIRE(cap.call(l).ok);
    }

    cap.close_ref("cli1", "probe-plugin", "probe-plugin#1");
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(clients.size() == 1);
    REQUIRE(clients[0] == "cli2");      // disabling from one panel must not deafen the other
}

TEST_CASE("release closes by client, by plugin, and refuses a listen with no ref") {
    FakeMidiSender sender;
    int pushes = 0;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });

    auto l = midi_call("listen");
    l.ref = "probe-plugin#1";
    REQUIRE(cap.call(l).ok);
    auto other_plugin = midi_call("listen");
    other_plugin.plugin = "shot-log";
    other_plugin.ref = "shot-log#1";
    REQUIRE(cap.call(other_plugin).ok);

    // A listener with no ref could never be closed.
    auto no_ref = midi_call("listen");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));

    cap.release("", "shot-log");        // that plugin disabled machine-wide
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(pushes == 1);

    cap.release("cli1", "");            // that panel closed
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(pushes == 1);
}
```

- [ ] **Step 2: Ejecutar y verlo fallar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
```
Esperado: FAIL de compilación — el constructor de 4 argumentos y `on_raw_midi` no existen.

- [ ] **Step 3: Implementar**

En el header, `#include <mutex>` y `#include <algorithm>`, y:

```cpp
    using EventSink = std::function<void(const std::string& client,
                                         const nlohmann::json& payload)>;

    // Four arguments, and the sink has NO default on purpose: a capability
    // constructed without one would accept listen() and then drop every event
    // in silence. The task 7 tests are updated to pass an explicit empty sink.
    MidiCapability(MidiSender* sender, Ports ports, EnginePost post, EventSink sink)
        : sender_(sender), ports_(std::move(ports)), post_(std::move(post)),
          sink_(std::move(sink)) {}
```

con `EventSink sink_;` junto a los otros miembros, y:

```cpp
    // Called from the input tap, on the RtMidi thread. The sink is what hops to
    // Qt (BridgeServer::push_plugin_event does it), not this.
    void on_raw_midi(const std::string& port, const std::vector<std::byte>& bytes);
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Listener {
        std::string client;
        std::string plugin;
        std::string ref;
        std::string port;   // empty = every port
    };
    std::vector<Listener> listeners_;
    std::mutex mutex_;      // the tap thread reads while the Qt thread mutates
```

En el `.cpp`:

```cpp
CapabilityResult MidiCapability::call(const CapabilityCall& c) {
    // ... ports / send as before ...
    if (c.method == "listen") {
        if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
        std::string port;
        if (c.args.contains("port")) {
            if (!c.args["port"].is_string()) return CapabilityResult::bad(kErrBadArgs);
            port = c.args["port"].get<std::string>();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& l : listeners_)
            if (l.client == c.client && l.plugin == c.plugin && l.ref == c.ref)
                return CapabilityResult::good();   // idempotent: a retry is not a second listener
        listeners_.push_back(Listener{c.client, c.plugin, c.ref, port});
        return CapabilityResult::good();
    }
    return CapabilityResult::bad(kErrUnknownMethod);
}

void MidiCapability::on_raw_midi(const std::string& port, const std::vector<std::byte>& bytes) {
    nlohmann::json jb = nlohmann::json::array();
    for (std::byte b : bytes) jb.push_back(static_cast<int>(static_cast<unsigned char>(b)));
    std::vector<Listener> targets;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& l : listeners_)
            if (l.port.empty() || l.port == port) targets.push_back(l);
    }
    if (!sink_) return;
    for (const auto& l : targets)
        sink_(l.client, nlohmann::json{{"type", "plugin_event"},
                                       {"plugin", l.plugin},
                                       {"capability", "midi"},
                                       {"ref", l.ref},
                                       {"payload", {{"port", port}, {"bytes", jb}}}});
}

void MidiCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const Listener& l) {
                                        return (client.empty() || l.client == client) &&
                                               (plugin.empty() || l.plugin == plugin);
                                    }),
                     listeners_.end());
}

void MidiCapability::close_ref(const std::string& client, const std::string& plugin,
                               const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const Listener& l) {
                                        return l.client == client && l.plugin == plugin &&
                                               l.ref == ref;
                                    }),
                     listeners_.end());
}
```

El envío se hace fuera del `lock`: el sink acaba en `QMetaObject::invokeMethod`, y sostener el mutex mientras se cruza a otro hilo es cómo se construye un interbloqueo que sólo aparece con dos paneles.

- [ ] **Step 4: Ejecutar y verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "midi listen delivers only to the client that opened it" "closing one listener leaves the others alone" "release closes by client, by plugin, and refuses a listen with no ref"
```
Esperado: 3 test cases, PASS. Luego la suite entera.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/midi_capability.h host/src/midi_capability.cpp host/tests/test_midi_capability.cpp
git commit -m "feat(plugins): midi.listen owned by (client, plugin, ref)"
```

---

### Task 10: `HttpSender::send_raw` y la capacidad `http`

**Files:**
- Modify: `host/include/spectra_host/http_sender.h`, `host/src/real_http_sender.h`, `host/src/real_http_sender.cpp`, `host/tests/fake_http_sender.h`
- Create: `host/include/spectra_host/http_capability.h`, `host/src/http_capability.cpp`
- Test: `host/tests/test_http_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces: `struct HttpReply{int status; std::string body; std::string error;}`, `using HttpDone = std::function<void(const HttpReply&)>;`, `virtual void HttpSender::send_raw(const http_request::ResolvedRequest&, HttpDone)`; `class HttpCapability : public Capability` construida con `HttpSender*` y un `EventSink`.
- Consumes: `http_request::ResolvedRequest` (`http_request.h:19`), `EventSink` (task 9).

- [ ] **Step 1: Escribir el test que falla**

`host/tests/test_http_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/http_capability.h>

#include "fake_http_sender.h"

using namespace spectra::host;

namespace {
CapabilityCall http_call(nlohmann::json args) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "http";
    c.method = "request";
    c.ref = "probe-plugin#1";
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("http request goes to any url and the reply comes back on the ref") {
    FakeHttpSender sender;
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    HttpCapability cap(&sender, [&pushed](const std::string& client, const nlohmann::json& p) {
        pushed.push_back({client, p});
    });

    CapabilityResult r = cap.call(http_call({{"url", "http://127.0.0.1:9999/hook"},
                                             {"method", "POST"},
                                             {"headers", {{"X-Tag", "spectra"}}},
                                             {"body", "hello"}}));
    REQUIRE(r.ok);
    REQUIRE(pushed.empty());   // nothing is known yet: the answer is async

    REQUIRE(sender.raw.size() == 1);
    REQUIRE(sender.raw[0].req.url == "http://127.0.0.1:9999/hook");
    REQUIRE(sender.raw[0].req.method == "POST");
    REQUIRE(sender.raw[0].req.body == "hello");
    REQUIRE(sender.raw[0].req.headers.size() == 1);
    REQUIRE(sender.raw[0].req.headers[0].name == "X-Tag");

    sender.complete(0, HttpReply{200, "{\"ok\":1}", ""});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["ref"] == "probe-plugin#1");
    REQUIRE(pushed[0].second["capability"] == "http");
    REQUIRE(pushed[0].second["payload"]["status"] == 200);
    REQUIRE(pushed[0].second["payload"]["body"] == "{\"ok\":1}");
    REQUIRE(pushed[0].second["payload"]["error"] == "");
}

TEST_CASE("a failed http request reaches the plugin as an event, not as silence") {
    FakeHttpSender sender;
    std::vector<nlohmann::json> pushed;
    HttpCapability cap(&sender, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    REQUIRE(cap.call(http_call({{"url", "http://127.0.0.1:1/nope"}})).ok);
    sender.complete(0, HttpReply{0, "", "Connection refused"});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["status"] == 0);
    REQUIRE(pushed[0]["payload"]["error"] == "Connection refused");
}

TEST_CASE("http refuses a request with no url, no ref or a bad header map") {
    FakeHttpSender sender;
    HttpCapability cap(&sender, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(http_call({{"method", "GET"}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(http_call({{"url", "http://x/"}, {"headers", "X-Tag: 1"}})).error ==
            std::string(kErrBadArgs));

    auto no_ref = http_call({{"url", "http://x/"}});
    no_ref.ref = "";
    REQUIRE(no_ref.ref.empty());
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));   // the reply would have nowhere to go
    REQUIRE(sender.raw.empty());
}

TEST_CASE("a reply for a panel that already left is dropped, not pushed") {
    FakeHttpSender sender;
    int pushes = 0;
    HttpCapability cap(&sender, [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });

    REQUIRE(cap.call(http_call({{"url", "http://x/"}})).ok);
    cap.release("cli1", "");            // the panel closed while the request was in flight
    sender.complete(0, HttpReply{200, "late", ""});
    REQUIRE(pushes == 0);
}
```

- [ ] **Step 2: Ejecutar y verlo fallar**

Alta en CMake y archivos vacíos, como en las tasks anteriores.
Esperado: FAIL de compilación (`HttpReply`, `FakeHttpSender::raw`/`complete`, `HttpCapability`).

- [ ] **Step 3: Ampliar el seam**

En `host/include/spectra_host/http_sender.h`:

```cpp
// What came back. status 0 with a non-empty error means the request never got
// an HTTP answer (DNS, refused, timeout).
struct HttpReply {
    int status{0};
    std::string body;
    std::string error;
};
using HttpDone = std::function<void(const HttpReply&)>;
```

y en la clase:

```cpp
    // A fully formed request with no show destination in between, answered on
    // the callback. The cue path cannot use this: it has no reply to deliver and
    // its errors are attributed to a cue id. done runs on the GUI thread.
    virtual void send_raw(const http_request::ResolvedRequest& req, HttpDone done) = 0;
```

En `host/tests/fake_http_sender.h`:

```cpp
    struct Raw { http_request::ResolvedRequest req; HttpDone done; };
    std::vector<Raw> raw;

    void send_raw(const http_request::ResolvedRequest& req, HttpDone done) override {
        raw.push_back({req, std::move(done)});
    }
    // Tests decide when a request answers: the point of the capability is that
    // the reply arrives later, and a fake that answers inline would never show
    // an ordering bug.
    void complete(std::size_t i, const HttpReply& reply) {
        if (i < raw.size() && raw[i].done) raw[i].done(reply);
    }
```

En `real_http_sender.cpp`, `send_raw` reutiliza el `fire()` existente parametrizándolo con un callback: donde hoy conecta `finished` para llamar a `error_sink_`, ahora lee `QNetworkReply::attribute(QNetworkRequest::HttpStatusCodeAttribute)` y `readAll()` y llama al `done` (con `error` = `reply->errorString()` cuando `reply->error() != NoError`). El camino de las cues se deja intacto pasándole un `done` que sólo reporta el fallo al `error_sink_` con su `cue_id`.

- [ ] **Step 4: Implementar la capacidad**

`host/include/spectra_host/http_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/http_sender.h>

namespace spectra::host {

// HTTP for plugins: any verb, any url, and the reply back on the ref. In-flight
// requests are owned by (client, plugin) so a reply for a panel that already
// left is dropped instead of written to a socket nobody is reading.
class HttpCapability : public Capability {
public:
    using EventSink = std::function<void(const std::string& client, const nlohmann::json& payload)>;

    HttpCapability(HttpSender* sender, EventSink sink)
        : sender_(sender), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct InFlight { std::string client, plugin, ref; };
    bool still_wanted(const InFlight& f);

    HttpSender* sender_;
    EventSink sink_;
    std::vector<InFlight> flights_;
    std::mutex mutex_;
};

}  // namespace spectra::host
```

`host/src/http_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/http_capability.h>

#include <algorithm>

namespace spectra::host {

CapabilityResult HttpCapability::call(const CapabilityCall& c) {
    if (c.method != "request") return CapabilityResult::bad(kErrUnknownMethod);
    // No ref means the reply would have nowhere to go, and a plugin that cannot
    // read the answer is asking for a fire-and-forget it did not say it wanted.
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("url") || !c.args["url"].is_string() ||
        c.args["url"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);

    http_request::ResolvedRequest req;
    req.url = c.args["url"].get<std::string>();
    req.method = "GET";
    if (c.args.contains("method")) {
        if (!c.args["method"].is_string()) return CapabilityResult::bad(kErrBadArgs);
        req.method = c.args["method"].get<std::string>();
    }
    if (c.args.contains("body")) {
        if (!c.args["body"].is_string()) return CapabilityResult::bad(kErrBadArgs);
        req.body = c.args["body"].get<std::string>();
    }
    if (c.args.contains("headers")) {
        if (!c.args["headers"].is_object()) return CapabilityResult::bad(kErrBadArgs);
        for (const auto& [name, value] : c.args["headers"].items()) {
            if (!value.is_string()) return CapabilityResult::bad(kErrBadArgs);
            req.headers.push_back(spectra::HttpHeader{name, value.get<std::string>()});
        }
    }
    // Built here rather than through http_request::resolve, which joins a named
    // show destination with a cue's path: a plugin has neither.
    if (!sender_) return CapabilityResult::bad("no_http");

    const InFlight flight{c.client, c.plugin, c.ref};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        flights_.push_back(flight);
    }
    sender_->send_raw(req, [this, flight](const HttpReply& reply) {
        if (!still_wanted(flight)) return;   // the panel left while it was in flight
        if (sink_)
            sink_(flight.client, nlohmann::json{{"type", "plugin_event"},
                                                {"plugin", flight.plugin},
                                                {"capability", "http"},
                                                {"ref", flight.ref},
                                                {"payload", {{"status", reply.status},
                                                             {"body", reply.body},
                                                             {"error", reply.error}}}});
    });
    return CapabilityResult::good();
}

// Consumes the flight: a reply arrives once, and leaving it in the list would
// grow it for the life of the session.
bool HttpCapability::still_wanted(const InFlight& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(flights_.begin(), flights_.end(), [&](const InFlight& x) {
        return x.client == f.client && x.plugin == f.plugin && x.ref == f.ref;
    });
    if (it == flights_.end()) return false;
    flights_.erase(it);
    return true;
}

void HttpCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return (client.empty() || f.client == client) &&
                                             (plugin.empty() || f.plugin == plugin);
                                  }),
                   flights_.end());
}

void HttpCapability::close_ref(const std::string& client, const std::string& plugin,
                               const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return f.client == client && f.plugin == plugin &&
                                             f.ref == ref;
                                  }),
                   flights_.end());
}

}  // namespace spectra::host
```

Nota: `send_raw` se llama desde el hilo Qt, que **es** el hilo GUI donde vive el `QNetworkAccessManager` de `RealHttpSender`; no hace falta marshal, a diferencia del `send()` de las cues, que entra desde el motor.

- [ ] **Step 5: Ejecutar y verlo pasar**

```
host\build\Debug\spectra-host-tests.exe "http request goes to any url and the reply comes back on the ref" "a failed http request reaches the plugin as an event, not as silence" "http refuses a request with no url, no ref or a bad header map" "a reply for a panel that already left is dropped, not pushed"
```
Esperado: 4 test cases, PASS. Suite entera después: `test_http_cue.cpp` y `test_http_request.cpp` tienen que seguir en verde.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/http_sender.h host/include/spectra_host/http_capability.h host/src/http_capability.cpp host/src/real_http_sender.h host/src/real_http_sender.cpp host/tests/fake_http_sender.h host/tests/test_http_capability.cpp host/CMakeLists.txt
git commit -m "feat(plugins): http capability with arbitrary urls and replies on the ref"
```

---

### Task 11: Alta de las cuatro capacidades en el módulo

**Files:**
- Modify: `host/src/plugin_main.cpp`

**Interfaces:**
- Consumes: `BridgeServer::capabilities()` (task 4), `BridgeServer::push_plugin_event` (task 1), las cuatro capacidades, `g_backend`, `g_midi`, `g_http`, `g_engine`, `g_input`.

- [ ] **Step 1: Implementar**

En `plugin_main.cpp`, tras `set_plugin_enabler` (`:253`) y **antes** de `g_bridge->start(...)`:

```cpp
    // Capabilities. Registered here, not inside the bridge: the bridge owns no
    // seams of its own, every one of them is injected by this module.
    {
        char* pdir = obs_module_config_path("plugins");
        std::filesystem::path plugins_root = pdir ? pdir : "";
        if (pdir) bfree(pdir);
        auto sink = [](const std::string& client, const nlohmann::json& payload) {
            if (g_bridge) g_bridge->push_plugin_event(client, payload);
        };
        auto& caps = g_bridge->capabilities();
        caps.add("store", std::make_unique<spectra::host::StoreCapability>(plugins_root));
        caps.add("obs", std::make_unique<spectra::host::ObsCapability>(g_backend));
        auto midi_cap = std::make_unique<spectra::host::MidiCapability>(
            g_midi.get(),
            []() -> std::vector<std::string> {
                std::vector<std::string> names;
                try {
                    RtMidiOut probe;
                    unsigned int n = probe.getPortCount();
                    for (unsigned int i = 0; i < n; ++i) names.push_back(probe.getPortName(i));
                } catch (const RtMidiError&) {}
                return names;
            },
            [](std::function<void()> fn) {
                if (g_engine) g_engine->post([fn = std::move(fn)](spectra::Engine&) { fn(); });
            },
            sink);
        g_midi_cap = midi_cap.get();   // the input tap needs it; the registry owns it
        caps.add("midi", std::move(midi_cap));
        caps.add("http", std::make_unique<spectra::host::HttpCapability>(g_http.get(), sink));
    }
```

con `spectra::host::MidiCapability* g_midi_cap = nullptr;` junto a los demás globales, y donde se construye `RealTriggerInput` (bloque de "Control input"):

```cpp
    g_input->set_raw_midi_tap([](const std::string& port, const std::vector<std::byte>& bytes) {
        // RtMidi thread. on_raw_midi only reads its listener list under a mutex
        // and hands off to push_plugin_event, which does the hop to Qt.
        if (g_midi_cap) g_midi_cap->on_raw_midi(port, bytes);
    });
```

En `shutdown`, antes de destruir el bridge, `if (g_input) g_input->set_raw_midi_tap(nullptr);` — el tap captura un puntero a algo que el registro va a destruir.

- [ ] **Step 2: Compilar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Esperado: compila. Vigilar el orden de includes: las cabeceras de capacidades van con las de core/host, **antes** que Qt.

- [ ] **Step 3: Commit**

```bash
git add host/src/plugin_main.cpp
git commit -m "feat(plugins): register store, obs, midi and http capabilities"
```

---

### Task 12: `ctx.capability()` en el panel

**Files:**
- Create: `host/data/ui/plugin_calls.mjs`, `host/data/ui/plugin_calls.test.mjs`
- Modify: `host/data/ui/plugin_api.js`, `host/data/ui/plugin_host.js`, `host/data/ui/app.js`

**Interfaces:**
- Produces (puro): `callBody({client, plugin, capability, method, ref, args})`, `createRefMinter(pluginId)`, `createEventRouter(onHandlerError)` con `{on(ref, fn), off(ref), route(ev), refs()}`, donde `route` devuelve `true` si el evento fue consumido.
- Produces (impuro): `ctx.capability(name)`; `pluginHost.dispatchPluginEvent(ev)`.
- Consumes: `CLIENT_ID` (task 2), el sobre de la task 4, `createContext` (`plugin_api.js:19`).

- [ ] **Step 1: Escribir el test que falla**

`host/data/ui/plugin_calls.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { callBody, createRefMinter, createEventRouter } from "./plugin_calls.mjs";

test("callBody: the envelope carries the owner triple and nothing else", () => {
  const b = callBody({ client: "cli1", plugin: "probe-plugin", capability: "midi",
                       method: "send", ref: "", args: { port: "A" } });
  assert.deepEqual(b, { client: "cli1", plugin: "probe-plugin", capability: "midi",
                        method: "send", ref: "", args: { port: "A" } });
});

test("callBody: a missing args becomes an empty object, never undefined", () => {
  const b = callBody({ client: "c", plugin: "p", capability: "obs", method: "enumerate" });
  assert.deepEqual(b.args, {});
  assert.equal(b.ref, "");
});

test("refs are unique per plugin and readable in a log line", () => {
  const mint = createRefMinter("probe-plugin");
  assert.equal(mint(), "probe-plugin#1");
  assert.equal(mint(), "probe-plugin#2");
  assert.notEqual(createRefMinter("other")(), mint());
});

test("router: an event reaches only its ref's handler", () => {
  const router = createEventRouter(() => {});
  const seen = [];
  router.on("a#1", (p) => seen.push(["a", p]));
  router.on("a#2", (p) => seen.push(["b", p]));

  assert.equal(router.route({ type: "plugin_event", ref: "a#1", payload: { v: 1 } }), true);
  assert.deepEqual(seen, [["a", { v: 1 }]]);
});

test("router: an event for an unknown ref is reported unconsumed, not thrown", () => {
  const router = createEventRouter(() => {});
  assert.equal(router.route({ type: "plugin_event", ref: "ghost#9", payload: {} }), false);
});

test("router: off stops delivery, and a handler that throws does not stop the next one", () => {
  const errors = [];
  const router = createEventRouter((ref, e) => errors.push([ref, e.message]));
  const seen = [];
  router.on("a#1", () => { throw new Error("plugin bug"); });
  router.on("a#2", () => seen.push("second"));
  router.route({ type: "plugin_event", ref: "a#1", payload: {} });   // must not escape
  router.route({ type: "plugin_event", ref: "a#2", payload: {} });
  assert.deepEqual(seen, ["second"]);

  router.off("a#2");
  assert.equal(router.route({ type: "plugin_event", ref: "a#2", payload: {} }), false);
});

test("router: a handler that throws is reported, not swallowed", () => {
  const errors = [];
  const router = createEventRouter((ref, e) => errors.push([ref, e.message]));
  router.on("a#1", () => { throw new Error("plugin bug"); });
  router.route({ type: "plugin_event", ref: "a#1", payload: {} });
  assert.deepEqual(errors, [["a#1", "plugin bug"]]);
});
```

- [ ] **Step 2: Ejecutar y verlo fallar**

```
cd host/data/ui && node --test plugin_calls.test.mjs
```
Esperado: FAIL, `Cannot find module './plugin_calls.mjs'`.

- [ ] **Step 3: Implementar el módulo puro**

`host/data/ui/plugin_calls.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// The plugin_call envelope and the routing of what comes back. Pure: no fetch,
// no DOM. The ref is minted HERE, before the call goes out, so a listener's
// handler is registered before the first datagram can arrive -- with a
// host-minted handle there is a window where events have nowhere to go.

export function callBody({ client, plugin, capability, method, ref, args }) {
  return { client, plugin, capability, method, ref: ref || "", args: args || {} };
}

export function createRefMinter(pluginId) {
  let n = 0;
  return () => pluginId + "#" + ++n;
}

// onHandlerError is not optional and has no default: a swallowed throw inside a
// plugin's event handler is invisible, and "someone else reports it" is how it
// ends up reported by nobody.
export function createEventRouter(onHandlerError) {
  const handlers = new Map();
  return {
    on(ref, fn) { handlers.set(ref, fn); },
    off(ref) { handlers.delete(ref); },
    // Returns whether anyone wanted it, so the caller can tell "not mine" from
    // "delivered". A throw inside plugin code stays inside: the next event, and
    // every other plugin, must still be delivered -- but it is reported.
    route(ev) {
      const fn = handlers.get(ev && ev.ref);
      if (!fn) return false;
      try { fn(ev.payload); }
      catch (e) { onHandlerError(ev.ref, e); }
      return true;
    },
    refs() { return Array.from(handlers.keys()); },
  };
}
```

- [ ] **Step 4: Ejecutar y verlo pasar**

```
cd host/data/ui && node --test plugin_calls.test.mjs
```
Esperado: 7 pass. Después `node --test *.test.mjs` → **218 pass en 29 archivos**.

- [ ] **Step 5: Cablear el contexto**

En `plugin_api.js`: importar `{ callBody, createRefMinter, createEventRouter }` y `{ CLIENT_ID }` de `/api.js`; en `createContext`, tras `let disposed = false;`:

```js
  const mintRef = createRefMinter(pluginId);
  // The plugin id is known here and nowhere downstream, so this is the only
  // place that can name the offender in the Log.
  const router = createEventRouter((ref, e) =>
    onError(pluginId, "capability event handler failed (" + ref + "): " +
                      (e && e.message ? e.message : String(e))));
```

añadir al objeto `ctx`:

```js
    // A capability is called by name: udp.send({...}). Async methods take a
    // handler as the second argument and return { ref }, which is what closes
    // them later with capability.close({ ref }).
    capability(name) {
      return guard("capability", () => new Proxy({}, {
        get(_, method) {
          // Awaiting the proxy itself must not look like a thenable, or `await
          // ctx.capability('x')` would call a method named "then" forever.
          if (method === "then" || typeof method !== "string") return undefined;
          return (args, onEvent) => invoke(name, method, args, onEvent);
        },
      }));
    },
```

y la función interna:

```js
  async function invoke(capability, method, args, onEvent) {
    if (disposed) throw new Error("capability called after deactivate");
    const ref = typeof onEvent === "function" ? mintRef() : "";
    if (ref) router.on(ref, onEvent);   // before the call: events can beat the reply
    const r = await postCmd("plugin_call",
      callBody({ client: CLIENT_ID, plugin: pluginId, capability, method, ref, args }));
    if (!r || !r.ok) {
      if (ref) router.off(ref);
      const why = (r && r.error) || "plugin_call failed";
      // Reported AND thrown. Throwing alone leaves an unhandled rejection when
      // the plugin does not catch, which is invisible to whoever is running the
      // show; reporting alone would let the plugin carry on as if it worked.
      onError(pluginId, capability + "." + method + ": " + why);
      throw new Error(why);
    }
    return ref ? { ref, result: r.result } : r.result;
  }
```

`dispose()` añade `for (const ref of router.refs()) router.off(ref);` — el host ya cierra lo nativo al desactivar, pero un manejador vivo apuntando a código descargado es la mitad JS de la misma fuga. `createContext` devuelve además `deliver: (ev) => router.route(ev)`.

- [ ] **Step 6: Entregar el evento al plugin dueño**

En `plugin_host.js`, guardar el `deliver` junto al `dispose` en `active` (`activateNow`: `active.set(id, { dispose, deliver, module: mod })`) y añadir al objeto devuelto:

```js
    // plugin_event never goes through the store: logEntry would record every
    // one and appendLog repaints, so a 100 datagram/s listener would be 100
    // repaints per second and would flush the 200-entry Log in two seconds.
    dispatchPluginEvent(ev) {
      const rec = active.get(ev && ev.plugin);
      if (!rec) return false;
      return rec.deliver(ev);
    },
```

- [ ] **Step 7: Interceptar antes del store**

En `app.js`, al principio de `onEvent` (`:974`):

```js
  if (ev.type === "plugin_event") {
    pluginHost.dispatchPluginEvent(ev);
    return;   // deliberately before the store: see dispatchPluginEvent
  }
```

- [ ] **Step 8: Verificar**

```
cd host/data/ui && node --check plugin_api.js && node --check plugin_host.js && node --check app.js && node --test *.test.mjs
```
Esperado: 218 pass. Además, comprobar por grep que ningún otro módulo importa `createContext` esperando el retorno de dos campos: hoy sólo lo hace `plugin_host.js:58`, y ahora devuelve tres.

- [ ] **Step 9: Commit**

```bash
git add host/data/ui/plugin_calls.mjs host/data/ui/plugin_calls.test.mjs host/data/ui/plugin_api.js host/data/ui/plugin_host.js host/data/ui/app.js
git commit -m "feat(plugins): ctx.capability() with panel-minted refs and event routing"
```

---

### Task 13: `dev_server` con capacidades y sonda offline

**Files:**
- Modify: `host/tools/dev_server.py`, `host/tools/fixtures/plugins/probe-plugin/main.mjs`
- Create: `tools/debug/probe_capabilities.py`

**Interfaces:**
- Consumes: todo lo anterior del lado panel; el `dev_server` sustituye al host C++.
- Produces: `probe_capabilities.py`, que arranca su propio `dev_server` (nunca lo espera corriendo) y sale con `PASS: true/false` por comprobación.

- [ ] **Step 1: Enseñar al `dev_server` el sobre RPC**

En `do_POST`, junto a los otros comandos:

```python
            elif cmd.get("cmd") == "plugin_call":
                # Mirrors the bridge: refuse a call with no owner, answer sync
                # methods inline and push async ones to that client only.
                resp = _plugin_call(cmd)
```

y una función a nivel de módulo con un `store` en memoria por plugin, `obs.enumerate` devolviendo el fixture, `midi.ports` una lista fija, `midi.listen` anotando el listener y `http.request` respondiendo tras 100 ms en un hilo. El detalle que importa: **`PENDING_EVENTS` deja de ser una lista global y pasa a `PENDING_BY_CLIENT: dict[str, list]`**, drenada en el bucle SSE por el `client` de la query. Con la lista global, el primer stream que llegue se lleva los eventos del otro y la comprobación de aislamiento entre paneles pasaría por accidente. `plugins_changed` sigue yendo a todos: se encola en cada entrada del diccionario.

- [ ] **Step 2: Enseñar al plugin de prueba a usar capacidades**

En `host/tools/fixtures/plugins/probe-plugin/main.mjs`, dentro de `activate(ctx)`, dejar rastro observable en `window` (el fixture es de sonda, no producto):

```js
  const store = ctx.capability("store");
  const obs = ctx.capability("obs");
  const midi = ctx.capability("midi");
  window.__probeCaps = { events: [], errors: [] };
  window.__probeRun = async () => {
    const before = await store.get();
    await store.set({ data: { runs: (before.runs || 0) + 1 } });
    window.__probeCaps.store = await store.get();
    window.__probeCaps.scenes = (await obs.enumerate()).scenes;
    const { ref } = await midi.listen({}, (p) => window.__probeCaps.events.push(p));
    window.__probeCaps.ref = ref;
    try { await midi.send({ port: "Fixture Port", bytes: [144, 60, 64] }); }
    catch (e) { window.__probeCaps.errors.push(String(e)); }
  };
```

- [ ] **Step 3: Escribir la sonda**

`tools/debug/probe_capabilities.py`, con el molde de `probe_plugin_host.py`: arranca **su propio** `dev_server` en `:8765`, lanza Chrome headless con `--remote-debugging-port=9333 --window-size 1400,1400`, y afirma, cada evaluación con `timeout: 8000`:

1. Activado el plugin, `window.__probeCaps` existe (el contexto entrega `capability`).
2. `store.get` de partida es `{}` y tras `set` vale `{runs: 1}`; una segunda ejecución da `{runs: 2}` (persistencia real, no eco).
3. `obs.enumerate` devuelve las escenas del fixture, **afirmando el valor exacto**, no que la lista exista.
4. `midi.listen` devuelve un `ref` con la forma `probe-plugin#<n>`.
5. Inyectado un evento MIDI por el `dev_server` para ese cliente, `window.__probeCaps.events` lo recibe con `port` y `bytes` exactos.
6. El mismo evento **no** entra en el Log: `store.getState().log` no crece (es la razón por la que `plugin_event` no pasa por el store).
7. `midi.send` con bytes inválidos rechaza y el error llega al plugin como excepción, no en silencio.
8. `capability.close({ref})` y después otro evento: `events` no crece.
9. Desactivado el plugin, un evento posterior no llega y `window.__probeCaps` deja de recibir (el ledger se revirtió).
10. Toda lectura de `window` con valor por defecto (`|| 0`, `|| []`): sin producto, la sonda tiene que **listar los FAIL**, no reventar con `TypeError`.

- [ ] **Step 4: Ejecutar**

```
python tools/debug/probe_capabilities.py
```
Esperado: todas las comprobaciones en PASS.

- [ ] **Step 5: Comprobación en negativo**

```
git status --porcelain host/data/ui
python tools/debug/negcheck.py 5fb6c4d tools/debug/probe_capabilities.py host/data/ui
```
Esperado: `negcheck` retrocede sólo `host/data/ui` y **caen las comprobaciones 1-9**; las que sigan pasando tienen que ser explicables una por una (el panel sigue vivo y poco más). Si pasan más de dos, la sonda está midiendo el fixture y no el producto.

- [ ] **Step 6: Commit**

```bash
git add host/tools/dev_server.py host/tools/fixtures/plugins/probe-plugin/main.mjs tools/debug/probe_capabilities.py
git commit -m "test(plugins): probe the capability round-trip offline, events included"
```

---

### Task 14: Smoke en vivo con dos paneles

**Files:**
- Create: `tools/debug/smoke_plugins_phase4.py`

**Interfaces:**
- Consumes: OBS real con el dll desplegado, `obs_netlisten.py` para excepciones a nivel de protocolo.

- [ ] **Step 1: Desplegar**

Cerrar OBS (el dll queda bloqueado mientras corre) y copiar:

- El dll y los archivos de UI a **`%ProgramData%\obs-studio\plugins\spectra-obs\`** (`bin\64bit\` y `data\`), **incluidos los que no generan `.bak`**: `plugin_calls.mjs` es nuevo y si no se copia a mano el panel instalado no arranca, porque `plugin_api.js` lo importa.
- El plugin de prueba a **`%APPDATA%\obs-studio\plugin_config\spectra-obs\plugins\<id>\`**, que es lo que devuelve `obs_module_config_path("plugins")` y la ruta que ya usa el smoke de la fase 3 (`smoke_plugins_phase3.py:23`). **No** es la carpeta de instalación del módulo: son dos sitios distintos y confundirlos deja el plugin invisible.

Archivar los `.bak` del despliegue en `.archive/deploy-backups/2026-08-04-plugins-phase4/`, nunca borrarlos.

- [ ] **Step 2: Relanzar OBS con DevTools**

```
obs64.exe --disable-updater --remote-debugging-port=9222
```
(CWD en `...\bin\64bit`.) El websocket al target necesita `suppress_origin=True`. Puerto del bridge: efímero, se saca de la url del target CDP. Token: `window.SPECTRA_TOKEN`. Señal de arranque: `.transport .go`, **nunca `tr.cue`** (una obra vacía es un panel sano sin filas).

- [ ] **Step 3: Ejecutar el smoke**

`tools/debug/smoke_plugins_phase4.py` afirma, con `obs_netlisten.py` capturando en paralelo:

1. `store.set` escribe **el fichero real**: leer `data.json` desde Python y comparar con lo que el plugin guardó. Offline no se ve: el `dev_server` guarda en memoria.
2. `obs.enumerate` devuelve las escenas **de la sesión real de OBS**, no un fixture.
3. `obs.set_scene` a una escena existente cambia la escena de programa de verdad. **Esperar a que cambie, con reintento y tope**, no afirmar justo después: el setter se encola al hilo UI de OBS (`obs_queue_task(..., false)`), así que `ok:true` es "aceptado" y afirmar en el mismo instante mide la carrera, no el producto.
4. `midi.send` a "Microsoft GS Wavetable Synth" no da error (mismo destino verificado en s74).
5. `midi.listen` recibe una nota real enviada por winmm (`midiOutShortMsg`) a loopMIDI, con los bytes exactos.
6. **SysEx**: enviado un SysEx por loopMIDI, llega al plugin. Es lo que la fase estrena y offline no existe.
7. `http.request` contra un receptor local devuelve status 200 y el cuerpo; contra un puerto cerrado devuelve `status 0` con `error` no vacío, y **ninguno de los dos aparece en el Log** (sólo `plugin_error` entra).
8. **Dos paneles**: un Chrome headless contra la URL de LAN del mismo bridge, con el mismo plugin activo. El `midi.listen` del panel A recibe la nota; el de B, que escucha otro puerto, no. Es la comprobación que ningún test unitario puede hacer.
9. **Cerrar el panel B**: su listener desaparece del host y el de A **sigue recibiendo**. Sin el `release` por cliente de la task 4, o se quedaría abierto para siempre o se llevaría el de A por delante.
10. **Desactivar el plugin desde el panel A**: ambos dejan de recibir (el estado activado es de la máquina) y `plugins_changed` llega a los dos.
11. Desde la LAN, un `plugin_call` a `store` **pasa** y uno a `fs` **da 403**: la allow-list de `plugin_capability_needs_loopback` haciendo su trabajo, verificada contra el bridge real y no contra el `dev_server`.
12. **Una reconexión del stream no se lleva nada por delante.** Cortar el `EventSource` del panel A
    (`window.__spectraES.close()` no vale: hay que forzar la reconexión desde el navegador o cortar el
    socket) y, pasada la reconexión pero **dentro** de los 15 s de gracia, enviar otra nota: el listener
    sigue recibiendo. Es el hueco que el periodo de gracia existe para tapar, y con liberación en el
    flanco esta comprobación sale roja.
13. **Un plugin que abre su recurso en `activate` funciona.** El panel activa los plugins **antes** de
    conectar el stream (`app.js:1027-1031`), así que el `midi.listen` se registra para un cliente sin
    socket. Recargar el panel con el plugin ya habilitado y, tras el arranque, enviar una nota: llega.
    Lo que se pierda en esa ventana de milisegundos se pierde, y es la conducta acordada.
14. Cero excepciones a nivel de protocolo en toda la ejecución.

Recargar siempre con `Page.reload{ignoreCache: True}`: el CEF cachea y `http_response` no manda cabeceras de caché.

- [ ] **Step 4: Cierre**

Cerrar OBS limpiamente, borrar el plugin de prueba, dejar `enabled_plugins` en `[]`, y anotar en `state.md` lo que sólo se vio en vivo.

- [ ] **Step 5: Commit**

```bash
git add tools/debug/smoke_plugins_phase4.py
git commit -m "test(plugins): live smoke of the capabilities, with two panels and real sysex"
```

---

## Verificación de la fase

- Host: la suite entera en verde. Baseline de entrada **1362 assertions en 341 test cases**; esta fase añade **29 test cases**: 1 id de cliente + 5 registro + 5 presencia + 4 store + 3 obs + 3 midi out + 1 sysex + 3 midi listen + 4 http.
- UI: `node --test *.test.mjs` → **218 en 29 archivos** (baseline 211/28): 7 tests nuevos en `plugin_calls.test.mjs`.
- `probe_capabilities.py` en verde y **vista fallar** con `negcheck.py` contra `5fb6c4d`.
- `smoke_plugins_phase4.py` en verde con dos paneles y cero excepciones de protocolo.
- Las sondas de las fases anteriores siguen en verde: `probe_plugin_host.py`, `probe_plugins_screen.py`, `probe_log.py`. La comprobación 2 de `probe_plugin_host` ("activate ran once") es la que detecta la carrera de reentrancia: si se pone roja, no es de esta fase pero hay que pararse.

## Lo que esta fase NO hace

- `udp`, `tcp`, `serial`, `fs`, `process`: fase 5.
- `ctx.declareTrigger` / `ctx.declareDestination`: fase 6. Todo lo de esta fase es **panel-lifetime**: si el operador cierra el panel, deja de funcionar. Es correcto y es la frontera que el spec define; la vía para lo que debe sobrevivir al cierre se construye en la 6.
- Documentación de plugins: fase 6, junto al plugin de referencia.
- **Descubrimiento de capacidades desde el plugin.** `CapabilityRegistry::names()` existe pero no se expone: un plugin que pida `ctx.capability('udp')` en esta fase no se entera hasta que llama un método y le contestan `unknown_capability`. Se deja fuera a propósito, porque el catálogo no está completo hasta la fase 5 y una lista que crece entre versiones invita a que los plugins la consulten en vez de declarar lo que necesitan. Se decide en la fase 6, con el manifiesto delante.
- **Encolar eventos para un cliente que aún no tiene stream.** Se pierden, y está dicho en la task 4.
- Nivel nativo (ABI): spec aparte, sin escribir.

## Auditoría del propio plan (misma sesión, dos pasadas)

### Segunda pasada: huecos del plan

Tres de fondo y seis de detalle, todos aplicados arriba.

1. **La reconexión del `EventSource` habría cerrado todo lo que el panel tenía abierto.** El plan ataba
   el `release` al `disconnected` del socket. Pero `api.js` documenta que el stream se reconecta solo y
   `app.js:1032` trata `onOpen` como "initial connect AND reconnect": un corte de un segundo habría
   cerrado los listeners de todos los plugins de ese panel, con el `ref` todavía vivo en el JS y **nada
   que los reabriera**. Silencio permanente sin un solo error. De ahí `ClientPresence` y el periodo de
   gracia de 15 s (task 4), y la comprobación 12 del smoke, que sale roja con la versión anterior.
2. **Un recurso podía nacer sin dueño al que devolvérselo.** `app.js:1027-1031` activa los plugins
   **antes** de `connectEvents`, con un comentario que dice que es deliberado. Un `midi.listen` en
   `activate` se registra para un cliente que todavía no tiene socket: sin gracia, ese recurso no
   habría tenido nunca una desconexión que lo liberase. El mismo mecanismo lo cubre, porque la
   presencia también arranca en el primer `plugin_call` (`ClientPresence::seen`).
3. **La ruta de errores tenía un agujero y un comentario que mentía sobre él.** `createEventRouter`
   capturaba el throw del manejador con un `catch (_)` que decía "reported by the caller", y **ningún
   llamante lo reportaba**; y una llamada de capacidad fallida sólo lanzaba al plugin, de modo que un
   plugin que no la capture deja una promesa rechazada invisible. Ahora el router recibe un
   `onHandlerError` obligatorio (sin defecto) e `invoke` reporta al Log **y** lanza. Test añadido.
4. **`obs` no es síncrono y el plan lo trataba como si lo fuera.** Los setters del backend real se
   encolan al hilo UI con `obs_queue_task(..., false)` (`real_obs_backend.cpp:687`), así que `ok:true`
   es "aceptado". Anotado en el header de la capacidad y corregida la comprobación 3 del smoke, que
   afirmaba el cambio de escena en el mismo instante y habría medido la carrera.
5. **La ruta de instalación del plugin de prueba estaba mal, y el texto arrastraba mi propia
   corrección a media frase.** Son dos sitios distintos: el módulo va a
   `%ProgramData%\obs-studio\plugins\spectra-obs\` y los plugins a
   `%APPDATA%\obs-studio\plugin_config\spectra-obs\plugins\`, que es lo que ya usa
   `smoke_plugins_phase3.py:23`.
6. **El `CallbackCtx` del tap de MIDI se podía quedar colgando.** RtMidi guarda el `void* user`
   mientras viva el callback; con el contexto por valor dentro del vector, la reasignación del próximo
   rescan de hotplug lo invalidaría en un hilo que no controlamos. Va en `unique_ptr` y **declarado
   antes** que el `RtMidiIn`, para que los miembros se destruyan en el orden correcto (inverso al de
   declaración): primero se cierra el puerto, después muere el contexto.
7. **Dos pasos eran prosa donde hacía falta código**: el cuerpo de `http_capability.cpp` y los miembros
   nuevos de `MidiCapability`. Escritos.
8. **La aritmética de la verificación no cuadraba** (19 frente a 23 en la misma línea). Recontado:
   29 test cases de C++ y 7 de UI.
9. **Trampa de nlohmann en los tests de argumentos**: `{{"bytes", {256}}}` es ambiguo entre array y
   objeto, y el test pasaría por la razón equivocada. Añadido a las restricciones globales.

### Primera pasada: el plan contra el código

Seis comprobaciones contra el código en `5fb6c4d`. Una cambia la task 10 y está ya aplicada arriba.

1. **El refactor de la task 10 toca código que ninguna prueba cubre, y con dos semánticas distintas dentro.**
   `RealHttpSender::fire` (`real_http_sender.cpp:42-59`) llama a `error_sink_` en **dos** casos: error de
   transporte (`reply->error() != NoError`) y **status fuera de 2xx**. `RealHttpSender` no entra en el
   target de tests, así que romper cualquiera de las dos ramas no pone nada en rojo: `test_http_cue.cpp`
   y `test_http_request.cpp` prueban el resolver puro, no esto. Dos consecuencias para la task 10:
   - Al parametrizar `fire` por callback, el `done` del camino de cues tiene que reproducir **las dos
     ramas literalmente**, con el mismo texto de mensaje. Es una traducción, no una mejora.
   - La capacidad **no hereda la regla de "no-2xx es error"**. Para un plugin, un 404 es una respuesta,
     no un fallo: `HttpReply` lleva el status y el plugin decide. `error` sólo se rellena cuando no
     hubo respuesta HTTP ninguna. El test "a failed http request reaches the plugin as an event" ya
     afirma justo esa distinción (`status 0` + `error` no vacío).
   - Además `fire` **nunca lee el cuerpo** hoy: `send_raw` tiene que añadir `reply->readAll()`, que no
     es un cambio de comportamiento del camino viejo pero sí código nuevo sin cobertura.

Comprobado y correcto, sin cambio:

2. **`FakeObsBackend` encaja con los tests de la task 6**: `env` es miembro público (`:176`) y
   `obs_calls` guarda las claves exactas que se afirman (`op`, `scene`, `source`, `visible`, `muted`,
   `active`, `hotkey`).
3. **`write_bytes` sale de un corte limpio**: `RealMidiSender::send` (`:45-57`) es "buscar el destino"
   más "copiar a `vector<unsigned char>` y `sendMessage` dentro de un `try`". La segunda mitad
   (`:48-56`) se extrae tal cual y `send` queda llamándola.
4. **Los tres seams tienen un solo implementador real y un solo fake**, verificado por grep: añadir un
   virtual puro no rompe nada más. `FeedbackDriver` guarda un `MidiSender&` (`feedback.cpp:39`) pero
   sólo llama a `send`.
5. **No hay ciclo de imports**: `api.js` no importa nada, así que traer `CLIENT_ID` desde
   `plugin_api.js` es una arista nueva y no un ciclo.
6. **`midi_capability.h` necesita `<mutex>`**, que sólo aparece en la task 9. Si la task 7 se ejecuta
   sola, el header no lo incluye todavía y está bien así: la task 9 añade miembro e include juntos.

Sin verificar, y deliberadamente: que el `Proxy` de `ctx.capability` funcione en el CEF de OBS. CEF 127
lo soporta y el panel es ESM entero, pero eso es una creencia razonada, no una comprobación. Lo cierra
el smoke de la task 14, no este documento.
