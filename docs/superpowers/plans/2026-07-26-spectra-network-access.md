# Acceso por red al panel de spectra — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que el panel del plugin, hoy solo en `127.0.0.1`, sea accesible desde cualquier navegador de la LAN en `http://<ip>:<puerto>/`, con el mismo control que el dock.

**Architecture:** Toda la lógica nueva es pura y testeable offline (settings, enumeración de IPs, allowlist de Host, gate por loopback, inyección de URL). La capa Qt del bridge (`bridge_server.cpp`) solo cablea esas piezas: bind a `AnyIPv4` con puerto de settings + fallback, enumera IPs con `QNetworkInterface`, y gatea a loopback los comandos que abren diálogo del host. Core intacto.

**Tech Stack:** C++17, nlohmann/json, Qt6 (Widgets/Core/Gui/Network, ya enlazado), Catch2 (amalgamado).

## Global Constraints

- Licencia SPDX en cada archivo nuevo: `// SPDX-License-Identifier: GPL-3.0`.
- Sin nombres de producto de terceros en comentarios de código.
- Puerto por defecto: `4470` (evita el `4455` de obs-websocket). Configurable en `settings.json`.
- `url()` del bridge se mantiene en loopback (`http://127.0.0.1:<port>/`): es la que carga el dock.
- Núcleo (`core/`) no se toca. Solo `host/`.
- Tests offline con: `cmake -S host -B host/build && cmake --build host/build --config Debug` y ejecutar `host\build\Debug\spectra-host-tests.exe`. Anteponer `C:\Program Files\CMake\bin` al PATH.

---

## File Structure

- `host/include/spectra_host/app_settings.h` / `host/src/app_settings.cpp` — campo `network_port`.
- `host/include/spectra_host/lan_addresses.h` / `host/src/lan_addresses.cpp` — **nuevo**, puro: filtra IPv4 usables y construye URLs. Sin Qt (para linkar en el target de tests).
- `host/include/spectra_host/bridge_routes.h` / `host/src/bridge_routes.cpp` — `host_ok` con allowlist; `command_needs_loopback`; `inject_lan_urls`.
- `host/src/bridge_server.{h,cpp}` — bind `AnyIPv4`+puerto+fallback, enumeración Qt, gate loopback, inyección en `serve_static`.
- `host/src/plugin_main.cpp` — pasar `g_settings.network_port` a `start()`.
- `host/data/ui/index.html` — placeholder `__SPECTRA_LAN_URLS__` + etiqueta de URL.
- `host/CMakeLists.txt` — añadir `lan_addresses.cpp` al target de tests y al del plugin; `test_lan_addresses.cpp` al de tests.
- Tests: `host/tests/test_app_settings.cpp`, `host/tests/test_lan_addresses.cpp` (nuevo), `host/tests/test_bridge_routes.cpp`.

---

### Task 1: Campo `network_port` en AppSettings

**Files:**
- Modify: `host/include/spectra_host/app_settings.h`
- Modify: `host/src/app_settings.cpp`
- Test: `host/tests/test_app_settings.cpp`

**Interfaces:**
- Produces: `AppSettings::network_port` (`int`, default `4470`); leído/escrito por `app_settings_from_json`/`app_settings_to_json` con la clave `"network_port"`.

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_app_settings.cpp`, dentro del `TEST_CASE` existente, añadir aserciones tras la línea `REQUIRE(d.default_monitoring == MonitoringType::none);`:

```cpp
    REQUIRE(d.network_port == 4470);
```

Y tras `REQUIRE(r.default_monitoring == MonitoringType::monitor_and_output);`, ampliar el struct de prueba y comprobar el round-trip. Sustituir el bloque:

```cpp
    AppSettings s{40, 60, std::chrono::milliseconds{250},
                  std::chrono::milliseconds{30000}, MonitoringType::monitor_and_output};
```

por:

```cpp
    AppSettings s{40, 60, std::chrono::milliseconds{250},
                  std::chrono::milliseconds{30000}, MonitoringType::monitor_and_output, 4488};
```

y añadir tras el último `REQUIRE`:

```cpp
    REQUIRE(r.network_port == 4488);
```

- [ ] **Step 2: Ejecutar el test para verlo fallar**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "app settings*"`
Expected: FAIL (no existe `network_port`; no compila).

- [ ] **Step 3: Implementar**

En `app_settings.h`, añadir el campo al final del struct (tras `default_monitoring`):

```cpp
    MonitoringType default_monitoring{MonitoringType::none};
    int network_port{4470};
```

En `app_settings.cpp`, en `app_settings_from_json`, antes de `return s;`:

```cpp
    s.network_port = j.value("network_port", s.network_port);
```

y en `app_settings_to_json`, añadir al objeto:

```cpp
        {"network_port", s.network_port},
```

- [ ] **Step 4: Ejecutar el test para verlo pasar**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "app settings*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/app_settings.h host/src/app_settings.cpp host/tests/test_app_settings.cpp
git commit -m "feat(host): add network_port setting (default 4470)"
```

---

### Task 2: Enumeración pura de IPs LAN + construcción de URLs

**Files:**
- Create: `host/include/spectra_host/lan_addresses.h`
- Create: `host/src/lan_addresses.cpp`
- Create: `host/tests/test_lan_addresses.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces:
  - `struct NicAddr { std::string ip; bool is_ipv4; bool is_loopback; bool is_up; };`
  - `std::vector<std::string> usable_ipv4(const std::vector<NicAddr>& nics);` — devuelve las `ip` de las NIC con `is_ipv4 && !is_loopback && is_up`, en orden de entrada.
  - `std::vector<std::string> make_lan_urls(const std::vector<std::string>& hosts, int port);` — `"http://<host>:<port>/"` por cada host.

- [ ] **Step 1: Escribir el test que falla**

Crear `host/tests/test_lan_addresses.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/lan_addresses.h>

using namespace spectra::host;

TEST_CASE("usable_ipv4 keeps up, non-loopback IPv4 in order") {
    std::vector<NicAddr> nics{
        {"127.0.0.1", true, true, true},     // loopback -> out
        {"192.168.1.50", true, false, true}, // in
        {"10.0.0.9", true, false, false},    // down -> out
        {"fe80::1", false, false, true},     // ipv6 -> out
        {"192.168.1.51", true, false, true}, // in
    };
    auto out = usable_ipv4(nics);
    REQUIRE(out == std::vector<std::string>{"192.168.1.50", "192.168.1.51"});
}

TEST_CASE("usable_ipv4 handles no candidates") {
    std::vector<NicAddr> nics{{"127.0.0.1", true, true, true}};
    REQUIRE(usable_ipv4(nics).empty());
}

TEST_CASE("make_lan_urls builds one url per host") {
    auto urls = make_lan_urls({"192.168.1.50", "10.0.0.9"}, 4470);
    REQUIRE(urls == std::vector<std::string>{
        "http://192.168.1.50:4470/", "http://10.0.0.9:4470/"});
    REQUIRE(make_lan_urls({}, 4470).empty());
}
```

- [ ] **Step 2: Registrar el módulo en CMake y ver el fallo de link/compilación**

En `host/CMakeLists.txt`, en el target `spectra-host-tests` (`add_executable`, ~línea 19), añadir tras `src/app_settings.cpp`:

```cmake
    src/lan_addresses.cpp
```

y en la lista de tests (~línea 40, tras `tests/test_app_settings.cpp`):

```cmake
    tests/test_lan_addresses.cpp
```

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL (no existe `lan_addresses.h`/`.cpp`).

- [ ] **Step 3: Implementar el header**

Crear `host/include/spectra_host/lan_addresses.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

namespace spectra::host {

struct NicAddr {
    std::string ip;
    bool is_ipv4{false};
    bool is_loopback{false};
    bool is_up{false};
};

// Pure: the IPv4, non-loopback, up addresses, in input order.
std::vector<std::string> usable_ipv4(const std::vector<NicAddr>& nics);

// Pure: "http://<host>:<port>/" for each host.
std::vector<std::string> make_lan_urls(const std::vector<std::string>& hosts, int port);

}  // namespace spectra::host
```

- [ ] **Step 4: Implementar el .cpp**

Crear `host/src/lan_addresses.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/lan_addresses.h>

namespace spectra::host {

std::vector<std::string> usable_ipv4(const std::vector<NicAddr>& nics) {
    std::vector<std::string> out;
    for (const auto& n : nics)
        if (n.is_ipv4 && !n.is_loopback && n.is_up) out.push_back(n.ip);
    return out;
}

std::vector<std::string> make_lan_urls(const std::vector<std::string>& hosts, int port) {
    std::vector<std::string> out;
    out.reserve(hosts.size());
    for (const auto& h : hosts)
        out.push_back("http://" + h + ":" + std::to_string(port) + "/");
    return out;
}

}  // namespace spectra::host
```

- [ ] **Step 5: Ejecutar los tests**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*ipv4*" "*lan_urls*"`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/lan_addresses.h host/src/lan_addresses.cpp host/tests/test_lan_addresses.cpp host/CMakeLists.txt
git commit -m "feat(host): pure LAN IPv4 enumeration + url builder"
```

---

### Task 3: Allowlist de Host en `route_request`

**Files:**
- Modify: `host/include/spectra_host/bridge_routes.h`
- Modify: `host/src/bridge_routes.cpp`
- Test: `host/tests/test_bridge_routes.cpp`

**Interfaces:**
- Consumes: `HttpRequest` (`bridge_http.h`).
- Produces: `Route route_request(const HttpRequest& r, const std::string& token, const std::vector<std::string>& lan_hosts = {});` — `host_ok` acepta `127.0.0.1`, `localhost` y cualquier IP en `lan_hosts` (comparando el hostname del header `Host`, sin puerto). El parámetro por defecto vacío mantiene el comportamiento loopback-only y los llamadores/tests actuales.

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_bridge_routes.cpp`, añadir un `TEST_CASE` nuevo tras el de "rejects a non-local Host header":

```cpp
TEST_CASE("host_ok accepts loopback and enumerated LAN ips") {
    const std::vector<std::string> lan{"192.168.1.50"};
    HttpRequest r = req("GET", "/");           // helper sets host 127.0.0.1:1
    REQUIRE(route_request(r, "T", lan) == Route::ui_static);

    r.headers["host"] = "localhost:4470";
    REQUIRE(route_request(r, "T", lan) == Route::ui_static);

    r.headers["host"] = "192.168.1.50:4470";
    REQUIRE(route_request(r, "T", lan) == Route::ui_static);

    r.headers["host"] = "192.168.1.99:4470";   // not enumerated
    REQUIRE(route_request(r, "T", lan) == Route::forbidden);

    r.headers["host"] = "evil.example:4470";   // arbitrary hostname
    REQUIRE(route_request(r, "T", lan) == Route::forbidden);
}
```

- [ ] **Step 2: Ejecutar el test para verlo fallar**

Run: `cmake --build host/build --config Debug`
Expected: FAIL (compilación: `route_request` no acepta 3 args).

- [ ] **Step 3: Implementar**

En `bridge_routes.h`, incluir `<vector>` (junto a los otros includes) y cambiar la firma:

```cpp
#include <vector>
```
```cpp
Route route_request(const HttpRequest& r, const std::string& token,
                    const std::vector<std::string>& lan_hosts = {});
```

En `bridge_routes.cpp`, reemplazar `host_ok` por:

```cpp
bool host_ok(const HttpRequest& r, const std::vector<std::string>& lan_hosts) {
    auto it = r.headers.find("host");
    if (it == r.headers.end()) return false;
    const std::string& raw = it->second;
    std::string name = raw.substr(0, raw.find(':'));   // strip :port
    if (name == "127.0.0.1" || name == "localhost") return true;
    for (const auto& ip : lan_hosts)
        if (name == ip) return true;
    return false;
}
```

y en `route_request`, la firma y la llamada:

```cpp
Route route_request(const HttpRequest& r, const std::string& token,
                    const std::vector<std::string>& lan_hosts) {
    if (!host_ok(r, lan_hosts)) return Route::forbidden;
```

(el resto del cuerpo no cambia).

- [ ] **Step 4: Ejecutar los tests**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*Host*" "*token*"`
Expected: PASS (incluidos los casos previos "routes and enforces the token" y "rejects a non-local Host header").

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(host): allow enumerated LAN hosts past the Host guard"
```

---

### Task 4: Gate por loopback + inyección de URLs (helpers puros)

**Files:**
- Modify: `host/include/spectra_host/bridge_routes.h`
- Modify: `host/src/bridge_routes.cpp`
- Test: `host/tests/test_bridge_routes.cpp`

**Interfaces:**
- Produces:
  - `bool command_needs_loopback(const std::string& cmd);` — `true` para `open_show`, `save_show`, `pick_file`, `import_media` (los que abren diálogo del host); `false` para el resto.
  - `std::string inject_lan_urls(std::string html, const std::vector<std::string>& urls);` — sustituye `__SPECTRA_LAN_URLS__` por la lista de URLs entrecomilladas y separadas por comas (vacío si no hay).

- [ ] **Step 1: Escribir los tests que fallan**

En `host/tests/test_bridge_routes.cpp`, añadir:

```cpp
TEST_CASE("command_needs_loopback flags host-dialog commands") {
    REQUIRE(command_needs_loopback("pick_file"));
    REQUIRE(command_needs_loopback("import_media"));
    REQUIRE(command_needs_loopback("open_show"));
    REQUIRE(command_needs_loopback("save_show"));
    REQUIRE_FALSE(command_needs_loopback("go"));
    REQUIRE_FALSE(command_needs_loopback("edit_cue"));
    REQUIRE_FALSE(command_needs_loopback("play_cue"));
}

TEST_CASE("inject_lan_urls substitutes the placeholder") {
    const std::string tpl = "window.U=[__SPECTRA_LAN_URLS__];";
    REQUIRE(inject_lan_urls(tpl, {"http://192.168.1.50:4470/"}) ==
            "window.U=[\"http://192.168.1.50:4470/\"];");
    REQUIRE(inject_lan_urls(tpl, {"http://a/", "http://b/"}) ==
            "window.U=[\"http://a/\",\"http://b/\"];");
    REQUIRE(inject_lan_urls(tpl, {}) == "window.U=[];");
}
```

- [ ] **Step 2: Ejecutar para ver el fallo**

Run: `cmake --build host/build --config Debug`
Expected: FAIL (funciones no declaradas).

- [ ] **Step 3: Implementar**

En `bridge_routes.h`, declarar tras `inject_token`:

```cpp
bool command_needs_loopback(const std::string& cmd);
std::string inject_lan_urls(std::string html, const std::vector<std::string>& urls);  // __SPECTRA_LAN_URLS__
```

En `bridge_routes.cpp`, implementar (por ejemplo tras `inject_token`):

```cpp
bool command_needs_loopback(const std::string& cmd) {
    return cmd == "open_show" || cmd == "save_show" ||
           cmd == "pick_file" || cmd == "import_media";
}

std::string inject_lan_urls(std::string html, const std::vector<std::string>& urls) {
    std::string list;
    for (std::size_t i = 0; i < urls.size(); ++i) {
        if (i) list += ',';
        list += '"' + urls[i] + '"';
    }
    const std::string ph = "__SPECTRA_LAN_URLS__";
    if (auto pos = html.find(ph); pos != std::string::npos) html.replace(pos, ph.size(), list);
    return html;
}
```

- [ ] **Step 4: Ejecutar los tests**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*loopback*" "*inject_lan*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(host): loopback-gate predicate + lan-url injection helper"
```

---

### Task 5: Cablear en BridgeServer (bind LAN, enumeración, gate, inyección)

**Files:**
- Modify: `host/src/bridge_server.h`
- Modify: `host/src/bridge_server.cpp`
- Modify: `host/src/plugin_main.cpp`
- Modify: `host/CMakeLists.txt` (target del plugin)

**Interfaces:**
- Consumes: `usable_ipv4`, `make_lan_urls` (Task 2); `route_request(r, token, lan_hosts)` (Task 3); `command_needs_loopback`, `inject_lan_urls` (Task 4); `AppSettings::network_port` (Task 1).
- Produces: `bool BridgeServer::start(std::uint16_t desired_port);` — bind `AnyIPv4:desired_port`, fallback a `AnyIPv4:0`; almacena `lan_hosts_`/`lan_urls_`.

No hay test unitario (capa Qt/OBS): se verifica por compilación del plugin y smoke real en la Task 7.

- [ ] **Step 1: Registrar `lan_addresses.cpp` en el target del plugin**

En `host/CMakeLists.txt`, en `add_library(spectra-obs MODULE ...)` (~línea 100), añadir tras `src/app_settings.cpp`:

```cmake
        src/lan_addresses.cpp
```

- [ ] **Step 2: Cambiar la firma de `start` y añadir estado en el header**

En `host/src/bridge_server.h`:

- Cambiar la declaración:

```cpp
    bool start(std::uint16_t desired_port);   // listen on 0.0.0.0:port (fallback ephemeral)
```

- Añadir miembros junto a `std::string token_;`:

```cpp
    std::vector<std::string> lan_hosts_;
    std::vector<std::string> lan_urls_;
```

- Añadir el include del módulo puro con los otros `spectra_host/*`:

```cpp
#include <spectra_host/lan_addresses.h>
```

- [ ] **Step 3: Implementar el bind + enumeración en `start`**

En `host/src/bridge_server.cpp`, añadir includes Qt de red al principio (junto a los otros Qt):

```cpp
#include <QAbstractSocket>   // QAbstractSocket::IPv4Protocol
#include <QHostAddress>
#include <QNetworkInterface>
```

Reemplazar el cuerpo de `start()` (líneas ~55-68) por:

```cpp
bool BridgeServer::start(std::uint16_t desired_port) {
    server_ = new QTcpServer(this);
    QObject::connect(server_, &QTcpServer::newConnection, this,
                     &BridgeServer::on_new_connection);
    if (!server_->listen(QHostAddress::AnyIPv4, desired_port)) {
        obs_log(LOG_WARNING,
                "spectra: network port %u in use, using an ephemeral port; "
                "change network_port in settings.json", desired_port);
        if (!server_->listen(QHostAddress::AnyIPv4, 0)) return false;
    }

    // Enumerate the machine's usable IPv4 addresses (any-thread Qt call) for the
    // Host allowlist and the shown URLs. Computed once at start (spec: limitación).
    std::vector<NicAddr> nics;
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        const bool up = iface.flags().testFlag(QNetworkInterface::IsUp) &&
                        iface.flags().testFlag(QNetworkInterface::IsRunning);
        for (const QNetworkAddressEntry& e : iface.addressEntries()) {
            const QHostAddress a = e.ip();
            nics.push_back(NicAddr{
                a.toString().toStdString(),
                a.protocol() == QAbstractSocket::IPv4Protocol,
                a.isLoopback(),
                up});
        }
    }
    lan_hosts_ = usable_ipv4(nics);
    lan_urls_ = make_lan_urls(lan_hosts_, port());
    for (const auto& u : lan_urls_)
        obs_log(LOG_INFO, "spectra: panel on %s", u.c_str());

    bus_subscription_ = bus_.subscribe([this](const spectra::Event& e) {
        QMetaObject::invokeMethod(this, [this, e] { deliver_event(e); },
                                  Qt::QueuedConnection);
    });
    return true;
}
```

- [ ] **Step 4: Pasar la allowlist a `route_request`**

En `handle()` (línea ~100), cambiar:

```cpp
    switch (route_request(req, token_)) {
```
por:
```cpp
    switch (route_request(req, token_, lan_hosts_)) {
```

- [ ] **Step 5: Gatear a loopback los comandos de diálogo del host**

En `handle()`, en el `case Route::api_cmd:`, justo después de obtener `const std::string cmd = body.value("cmd", std::string());` (línea ~157) y ANTES de los `if (cmd == "open_show") ...`, insertar:

```cpp
        if (command_needs_loopback(cmd) && !sock->peerAddress().isLoopback()) {
            sock->write(QByteArray::fromStdString(http_response(
                403, "application/json",
                "{\"ok\":false,\"error\":\"local only\"}")));
            sock->disconnectFromHost();
            return;
        }
```

- [ ] **Step 6: Inyectar las URLs en index.html**

En `serve_static()` (línea ~191), cambiar:

```cpp
    if (file->filename() == "index.html") body = inject_token(std::move(body), token_);
```
por:
```cpp
    if (file->filename() == "index.html") {
        body = inject_token(std::move(body), token_);
        body = inject_lan_urls(std::move(body), lan_urls_);
    }
```

- [ ] **Step 7: Pasar el puerto de settings en plugin_main**

En `host/src/plugin_main.cpp` (línea ~182), cambiar:

```cpp
    if (g_bridge->start())
```
por:
```cpp
    if (g_bridge->start(static_cast<std::uint16_t>(g_settings.network_port)))
```

- [ ] **Step 8: Verificar que los tests offline siguen verdes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (todo el suite; `route_request` con arg por defecto sigue compilando el resto).

- [ ] **Step 9: Commit**

```bash
git add host/src/bridge_server.h host/src/bridge_server.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(host): bind panel to LAN with Host allowlist + loopback gate"
```

---

### Task 6: Placeholder y etiqueta de URL en el panel

**Files:**
- Modify: `host/data/ui/index.html`

**Interfaces:**
- Consumes: `inject_lan_urls` sustituye `__SPECTRA_LAN_URLS__` (Task 4/5). `window.SPECTRA_LAN_URLS` es un array de strings (vacío si solo local).

La app monta en `#root` (`index.html:11`); el elemento de la etiqueta va como hermano y Preact
no lo pisa. El JS del panel (`api.js`, `waveform_data.js`) ya usa rutas **relativas**
(`/api/cmd`, `/api/events`, `/api/media`...), así que un cliente LAN pega contra su propio
origen sin cambios en el JS. No tocar `api.js`.

Sin test unitario (HTML servido). Se verifica en el smoke real (Task 7): la etiqueta muestra la URL LAN.

- [ ] **Step 1: Añadir el placeholder de URLs**

En `host/data/ui/index.html`, tras la línea 8 (`<script>window.SPECTRA_TOKEN = "__SPECTRA_TOKEN__";</script>`), añadir:

```html
  <script>window.SPECTRA_LAN_URLS = [__SPECTRA_LAN_URLS__];</script>
```

- [ ] **Step 2: Añadir un elemento visible y poblarlo**

En el `<body>` de `index.html`, antes del nodo raíz de la app, añadir un contenedor y un script inline que lo rellena sin acoplarse a Preact:

```html
  <div id="lan-url" style="font: 11px monospace; opacity: .6; padding: 2px 6px;"></div>
  <script>
    (function () {
      var urls = window.SPECTRA_LAN_URLS || [];
      var el = document.getElementById('lan-url');
      if (el) el.textContent = urls.length ? ('Network: ' + urls.join('  ·  ')) : '';
    })();
  </script>
```

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/index.html
git commit -m "feat(ui): show the LAN url of the panel"
```

---

### Task 7: Build del plugin, deploy y smoke real

**Files:** ninguno (build + despliegue).

Sigue la receta de `state.md` (Build → Plugin OBS, Instalación en OBS) y la memoria `spectra-obs-cdp-backend-recipe`. `spectra-i-close-obs`: autorizado a cerrar/relanzar OBS.

- [ ] **Step 1: Compilar el plugin**

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" ^
  -D BUILD_SPECTRA_PLUGIN=ON ^
  -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` recién generado.

- [ ] **Step 2: Cerrar OBS con gracia, backup del dll y copiar**

Cerrar OBS (no `Stop-Process -Force`: deja el diálogo de crash, lección s64). Backup con fecha del dll instalado en `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` y copiar el nuevo. Copiar también `host/data/ui/index.html` a `...\spectra-obs\data\ui\`.

- [ ] **Step 3: Relanzar OBS y confirmar la URL en el log**

Relanzar OBS. En el log de OBS debe aparecer `spectra: panel on http://192.168.x.x:4470/`. Verificar que el dock del panel carga normal (loopback intacto).

- [ ] **Step 4: Smoke desde un dispositivo de la LAN**

Desde el móvil/otro navegador de la misma red, abrir `http://<ip-mostrada>:4470/`. Verificar: carga el panel, se ve el estado del show, y un GO / disparo de cue funciona.

Si no conecta, es el Firewall de Windows bloqueando la entrada (fuera de alcance de la feature).
Regla puntual para el puerto (PowerShell/cmd como administrador):

```
netsh advfirewall firewall add rule name="Spectra panel 4470" dir=in action=allow protocol=TCP localport=4470
```

(ajustar el puerto si se cambió `network_port`). Para revertir: misma línea con `delete rule name="Spectra panel 4470"`.

- [ ] **Step 5: Verificar el gate de loopback**

Desde el dispositivo LAN, comprobar que "Import media"/abrir/guardar show devuelven error controlado (no abren diálogo en la máquina de OBS); desde el dock local sí funcionan.

---

## Notas de verificación (resumen)

- Offline (host-tests): Tasks 1-4 con tests rojos antes del fix.
- Compilación del plugin: Task 5.
- Real (OBS + dispositivo LAN): Task 7 (URL, control, gate loopback, aviso de firewall).
