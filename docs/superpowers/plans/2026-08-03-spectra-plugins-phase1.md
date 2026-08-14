# Sistema de plugins — Fase 1: manifiesto, escaneo, ajustes y rutas

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** el host descubre plugins instalados, recuerda cuáles están activados y los expone al panel por el bridge.

**Architecture:** todo lo de esta fase es host C++ y no toca el panel. Dos módulos puros nuevos (`plugin_manifest`, `plugin_registry`) que se testean sin OBS ni Qt, más ampliaciones de `app_settings` y `bridge_routes`. El cableado en `bridge_server.cpp` va al final porque es el único punto que necesita Qt y no entra en la suite de tests.

**Tech Stack:** C++17, nlohmann::json, Catch2 amalgamado (`core/third_party/catch2`), CMake.

**Spec:** `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo.
- Namespace `spectra::host` para todo lo de `host/`.
- Comentarios y código en inglés. Sin nombres de producto de terceros en comentarios de código.
- Cada archivo `.cpp` nuevo se añade a **los dos** targets de `host/CMakeLists.txt`: `spectra-host-tests` y el bloque `spectra-obs` bajo `if(BUILD_SPECTRA_PLUGIN)`. Los `tests/*.cpp` solo al primero.
- Build de tests: `cmake -S host -B host/build` y `cmake --build host/build --config Debug`; ejecutar `host\build\Debug\spectra-host-tests.exe`. CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`.
- Versión de contrato de plugin: `api` = **1**. Versión de la app contra la que se compara `min_spectra`: `PLUGIN_VERSION`, generado desde `host/CMakeLists.txt:3` (hoy `0.1.0`).
- Un plugin que falla se lista igualmente **con el motivo**; nunca desaparece en silencio.

---

### Task 1: Manifiesto — parseo, validación e id

**Files:**
- Create: `host/include/spectra_host/plugin_manifest.h`
- Create: `host/src/plugin_manifest.cpp`
- Test: `host/tests/test_plugin_manifest.cpp`
- Modify: `host/CMakeLists.txt` (añadir `src/plugin_manifest.cpp` a los dos targets, `tests/test_plugin_manifest.cpp` al de tests)

**Interfaces:**
- Consumes: nada.
- Produces: `PluginManifest`, `ManifestResult`, `parse_plugin_manifest(const nlohmann::json&)`, `plugin_id_valid(const std::string&)`, `version_at_least(const std::string& have, const std::string& want)`, `kPluginApiVersion`.

**Por qué `plugin_id_valid` importa:** el id se convierte en segmento de URL y en nombre de carpeta (`/plugins/<id>/…`). Un id con `..`, `/` o `\` sería un intento de salir del directorio antes de que la ruta llegue a la guarda de confinamiento.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_plugin_manifest.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/plugin_manifest.h>

using namespace spectra::host;

static nlohmann::json good_manifest() {
    return nlohmann::json{
        {"id", "artnet-out"}, {"name", "Art-Net output"}, {"version", "1.0.0"},
        {"author", "someone"}, {"description", "sends Art-Net"},
        {"entrypoint", "main.mjs"}, {"api", 1}, {"min_spectra", "0.1.0"}};
}

TEST_CASE("a complete manifest parses") {
    ManifestResult r = parse_plugin_manifest(good_manifest());
    REQUIRE(r.ok);
    REQUIRE(r.manifest.id == "artnet-out");
    REQUIRE(r.manifest.entrypoint == "main.mjs");
    REQUIRE(r.manifest.api == 1);
}

TEST_CASE("missing required fields are rejected by name") {
    for (const char* key : {"id", "name", "version", "entrypoint", "api"}) {
        nlohmann::json j = good_manifest();
        j.erase(key);
        ManifestResult r = parse_plugin_manifest(j);
        REQUIRE_FALSE(r.ok);
        REQUIRE(r.error.find(key) != std::string::npos);
    }
}

TEST_CASE("optional fields default to empty") {
    nlohmann::json j = good_manifest();
    j.erase("author");
    j.erase("description");
    j.erase("min_spectra");
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE(r.ok);
    REQUIRE(r.manifest.author.empty());
    REQUIRE(r.manifest.min_spectra.empty());
}

TEST_CASE("an unsupported api version is refused, not attempted") {
    nlohmann::json j = good_manifest();
    j["api"] = kPluginApiVersion + 1;
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error.find("api") != std::string::npos);
}

TEST_CASE("plugin ids that could escape their folder are invalid") {
    REQUIRE(plugin_id_valid("artnet-out"));
    REQUIRE(plugin_id_valid("a1"));
    REQUIRE_FALSE(plugin_id_valid(""));
    REQUIRE_FALSE(plugin_id_valid(".."));
    REQUIRE_FALSE(plugin_id_valid("a/b"));
    REQUIRE_FALSE(plugin_id_valid("a\\b"));
    REQUIRE_FALSE(plugin_id_valid("a.b"));
    REQUIRE_FALSE(plugin_id_valid("Caps"));
    REQUIRE_FALSE(plugin_id_valid("with space"));
}

TEST_CASE("an invalid id fails the manifest") {
    nlohmann::json j = good_manifest();
    j["id"] = "../evil";
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error.find("id") != std::string::npos);
}

TEST_CASE("version_at_least compares numerically, not as text") {
    REQUIRE(version_at_least("0.1.0", "0.1.0"));
    REQUIRE(version_at_least("0.2.0", "0.1.9"));
    REQUIRE(version_at_least("0.10.0", "0.9.0"));   // text compare would fail here
    REQUIRE(version_at_least("1.0.0", "0.9.9"));
    REQUIRE_FALSE(version_at_least("0.1.0", "0.2.0"));
    REQUIRE(version_at_least("0.1.0", ""));         // no floor declared
}
```

- [ ] **Step 2: Run the test to verify it fails**

Añadir **solo el archivo de test** a `host/CMakeLists.txt`, en la lista de `spectra-host-tests`:

```cmake
    tests/test_plugin_manifest.cpp
```

No añadir todavía `src/plugin_manifest.cpp`: CMake falla con "Cannot find source file" si el archivo no existe aún. Entra en el Step 4, cuando se escribe.

Run: `cmake -S host -B host/build` y `cmake --build host/build --config Debug`
Expected: FAIL al compilar, `spectra_host/plugin_manifest.h` no encontrado.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/plugin_manifest.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>

#include <nlohmann/json.hpp>

namespace spectra::host {

// Plugin contract version this build implements. A manifest asking for a
// different one is refused with a reason rather than loaded hopefully.
constexpr int kPluginApiVersion = 1;

struct PluginManifest {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string entrypoint;
    int api{0};
    std::string min_spectra;   // empty = no floor declared
};

struct ManifestResult {
    bool ok{false};
    std::string error;   // names the offending field; surfaced in the plugins screen
    PluginManifest manifest;
};

// The id becomes a URL segment and a folder name: lowercase letters, digits and
// dashes only, so it cannot carry a path separator or a parent reference.
bool plugin_id_valid(const std::string& id);

// Dotted numeric compare. An empty `want` means no floor and always passes.
bool version_at_least(const std::string& have, const std::string& want);

ManifestResult parse_plugin_manifest(const nlohmann::json& j);

}  // namespace spectra::host
```

- [ ] **Step 4: Write the implementation**

Ahora sí, añadir `src/plugin_manifest.cpp` a **los dos** targets de `host/CMakeLists.txt` (junto a `src/app_settings.cpp` en `spectra-host-tests`, y en el bloque `spectra-obs`), y crear `host/src/plugin_manifest.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/plugin_manifest.h>

#include <cctype>
#include <sstream>
#include <vector>

namespace spectra::host {

namespace {
std::vector<int> parts_of(const std::string& v) {
    std::vector<int> out;
    std::stringstream ss(v);
    std::string part;
    while (std::getline(ss, part, '.')) {
        try { out.push_back(std::stoi(part)); } catch (...) { out.push_back(0); }
    }
    return out;
}

// Required string field, non-empty. Returns false and fills `error` otherwise.
bool take_string(const nlohmann::json& j, const char* key, std::string& out,
                 std::string& error) {
    if (!j.contains(key) || !j[key].is_string() || j[key].get<std::string>().empty()) {
        error = std::string("missing or empty field: ") + key;
        return false;
    }
    out = j[key].get<std::string>();
    return true;
}
}  // namespace

bool plugin_id_valid(const std::string& id) {
    if (id.empty()) return false;
    for (unsigned char c : id) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool version_at_least(const std::string& have, const std::string& want) {
    if (want.empty()) return true;
    auto h = parts_of(have), w = parts_of(want);
    for (std::size_t i = 0; i < h.size() || i < w.size(); ++i) {
        int hv = i < h.size() ? h[i] : 0;
        int wv = i < w.size() ? w[i] : 0;
        if (hv != wv) return hv > wv;
    }
    return true;
}

ManifestResult parse_plugin_manifest(const nlohmann::json& j) {
    ManifestResult r;
    if (!j.is_object()) { r.error = "manifest is not an object"; return r; }

    PluginManifest m;
    if (!take_string(j, "id", m.id, r.error)) return r;
    if (!plugin_id_valid(m.id)) {
        r.error = "invalid id: lowercase letters, digits and dashes only";
        return r;
    }
    if (!take_string(j, "name", m.name, r.error)) return r;
    if (!take_string(j, "version", m.version, r.error)) return r;
    if (!take_string(j, "entrypoint", m.entrypoint, r.error)) return r;

    if (!j.contains("api") || !j["api"].is_number_integer()) {
        r.error = "missing or non-integer field: api";
        return r;
    }
    m.api = j["api"].get<int>();
    if (m.api != kPluginApiVersion) {
        r.error = "unsupported api version " + std::to_string(m.api) +
                  " (this build implements " + std::to_string(kPluginApiVersion) + ")";
        return r;
    }

    m.author = j.value("author", std::string());
    m.description = j.value("description", std::string());
    m.min_spectra = j.value("min_spectra", std::string());

    r.manifest = m;
    r.ok = true;
    return r;
}

}  // namespace spectra::host
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `cmake --build host/build --config Debug` y luego `host\build\Debug\spectra-host-tests.exe`

Los `TEST_CASE` del proyecto **no llevan tags**, así que filtrar por `[plugin]` no casaría con nada y Catch2 diría "No test cases matched". Para correr solo estos, filtrar por nombre entre comillas, por ejemplo `spectra-host-tests.exe "a complete manifest parses"`.

Expected: PASS, y el total de assertions sube respecto al baseline.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/plugin_manifest.h host/src/plugin_manifest.cpp host/tests/test_plugin_manifest.cpp host/CMakeLists.txt
git commit -m "feat(plugins): parse and validate the plugin manifest"
```

---

### Task 2: `enabled_plugins` en AppSettings

**Files:**
- Modify: `host/include/spectra_host/app_settings.h:11-19`
- Modify: `host/src/app_settings.cpp:21-44`
- Test: `host/tests/test_app_settings.cpp` (añadir un `TEST_CASE`)

**Interfaces:**
- Consumes: nada de Task 1.
- Produces: `AppSettings::enabled_plugins` (`std::vector<std::string>`), serializado bajo la clave `enabled_plugins`.

**Nota de diseño (spec, sección Persistencia):** aquí solo va la **lista de activados**. Los datos de cada plugin viven en `data.json` dentro de su carpeta, así que `AppSettings` no necesita preservar claves desconocidas.

- [ ] **Step 1: Write the failing test**

Añadir al final de `host/tests/test_app_settings.cpp`:

```cpp
TEST_CASE("enabled_plugins defaults empty and round-trips in order") {
    AppSettings d = app_settings_from_json(nlohmann::json::object());
    REQUIRE(d.enabled_plugins.empty());

    AppSettings s;
    s.enabled_plugins = {"artnet-out", "shot-log"};
    AppSettings r = app_settings_from_json(app_settings_to_json(s));
    REQUIRE(r.enabled_plugins.size() == 2);
    REQUIRE(r.enabled_plugins[0] == "artnet-out");
    REQUIRE(r.enabled_plugins[1] == "shot-log");
}

TEST_CASE("a malformed enabled_plugins value degrades to empty, not a throw") {
    nlohmann::json j = nlohmann::json::object();
    j["enabled_plugins"] = "not-an-array";
    AppSettings r = app_settings_from_json(j);
    REQUIRE(r.enabled_plugins.empty());
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL, `AppSettings` no tiene miembro `enabled_plugins`.

- [ ] **Step 3: Add the field**

En `host/include/spectra_host/app_settings.h`, añadir a `AppSettings` (tras `osc_input_port`) y el include:

```cpp
#include <string>
#include <vector>
```

```cpp
    int osc_input_port{9000};
    // Ids of the plugins the user has switched on. What is installed and
    // enabled belongs to this machine, not to the show.
    std::vector<std::string> enabled_plugins;
```

- [ ] **Step 4: Serialize it**

En `host/src/app_settings.cpp`, dentro de `app_settings_from_json`, antes del `return s;`:

```cpp
    if (j.contains("enabled_plugins") && j["enabled_plugins"].is_array()) {
        for (const auto& e : j["enabled_plugins"])
            if (e.is_string()) s.enabled_plugins.push_back(e.get<std::string>());
    }
```

Y en `app_settings_to_json`, añadir a la lista de inicialización:

```cpp
        {"enabled_plugins", s.enabled_plugins},
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `cmake --build host/build --config Debug` y `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, incluidos los dos `TEST_CASE` preexistentes de app settings.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/app_settings.h host/src/app_settings.cpp host/tests/test_app_settings.cpp
git commit -m "feat(plugins): remember enabled plugins in app settings"
```

---

### Task 3: Escaneo de la carpeta de plugins

**Files:**
- Create: `host/include/spectra_host/plugin_registry.h`
- Create: `host/src/plugin_registry.cpp`
- Test: `host/tests/test_plugin_registry.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `PluginManifest`, `ManifestResult`, `parse_plugin_manifest`, `version_at_least` (Task 1); `AppSettings::enabled_plugins` (Task 2) llega como `std::vector<std::string>`.
- Produces: `DiscoveredPlugin`, `scan_plugins(root, enabled, app_version)`, `plugins_json(const std::vector<DiscoveredPlugin>&)`.

**Reglas que los tests fijan:** salida ordenada por id (determinismo); el id del manifiesto **debe** coincidir con el nombre de la carpeta; un plugin que no carga sale en la lista con `loadable=false` y su motivo; `enabled` se cruza con la lista aunque el plugin esté roto (si no, activar algo que luego se rompe lo borraría de la lista sin avisar).

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_plugin_registry.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/plugin_registry.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;
namespace fs = std::filesystem;

namespace {
// Builds a temp plugins root; each call gets a fresh directory.
fs::path fresh_root() {
    static int n = 0;
    auto root = fs::temp_directory_path() / ("spectra_plugins_test_" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    return root;
}

void write_plugin(const fs::path& root, const std::string& dir_name,
                  const std::string& manifest_body, bool with_entrypoint = true) {
    auto dir = root / dir_name;
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream m(dir / "manifest.json");
    m << manifest_body;
    m.close();
    if (with_entrypoint) { std::ofstream e(dir / "main.mjs"); e << "export function activate(){}"; }
}

std::string manifest_of(const std::string& id, const std::string& min_spectra = "0.1.0") {
    return "{\"id\":\"" + id + "\",\"name\":\"" + id + "\",\"version\":\"1.0.0\","
           "\"entrypoint\":\"main.mjs\",\"api\":1,\"min_spectra\":\"" + min_spectra + "\"}";
}
}  // namespace

TEST_CASE("a missing plugins root scans to an empty list, not an error") {
    auto out = scan_plugins(fs::temp_directory_path() / "spectra_no_such_dir", {}, "0.1.0");
    REQUIRE(out.empty());
}

TEST_CASE("well-formed plugins are discovered and sorted by id") {
    auto root = fresh_root();
    write_plugin(root, "zeta", manifest_of("zeta"));
    write_plugin(root, "alpha", manifest_of("alpha"));

    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE(out.size() == 2);
    REQUIRE(out[0].manifest.id == "alpha");
    REQUIRE(out[1].manifest.id == "zeta");
    REQUIRE(out[0].loadable);
    REQUIRE(out[0].error.empty());
    REQUIRE_FALSE(out[0].enabled);
}

TEST_CASE("the enabled list is crossed in, broken plugins included") {
    auto root = fresh_root();
    write_plugin(root, "alpha", manifest_of("alpha"));
    write_plugin(root, "broken", "{ not json");

    auto out = scan_plugins(root, {"alpha", "broken"}, "0.1.0");
    REQUIRE(out.size() == 2);
    REQUIRE(out[0].manifest.id == "alpha");
    REQUIRE(out[0].enabled);
    REQUIRE(out[1].enabled);
    REQUIRE_FALSE(out[1].loadable);
}

TEST_CASE("a plugin that fails is listed with its reason, never dropped") {
    auto root = fresh_root();
    write_plugin(root, "unreadable", "{ not json");
    write_plugin(root, "noentry", manifest_of("noentry"), /*with_entrypoint=*/false);
    write_plugin(root, "mismatch", manifest_of("other-id"));
    write_plugin(root, "toonew", manifest_of("toonew", "9.9.9"));

    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE(out.size() == 4);
    for (const auto& p : out) {
        REQUIRE_FALSE(p.loadable);
        REQUIRE_FALSE(p.error.empty());
    }
}

TEST_CASE("the manifest id must match the folder name") {
    auto root = fresh_root();
    write_plugin(root, "mismatch", manifest_of("other-id"));
    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE(out.size() == 1);
    REQUIRE_FALSE(out[0].loadable);
    REQUIRE(out[0].error.find("folder") != std::string::npos);
    // The folder name wins as the identity, so the entry is still addressable.
    REQUIRE(out[0].id == "mismatch");
}

TEST_CASE("a plugin below the app version floor is refused with a reason") {
    auto root = fresh_root();
    write_plugin(root, "toonew", manifest_of("toonew", "9.9.9"));
    auto out = scan_plugins(root, {}, "0.1.0");
    REQUIRE_FALSE(out[0].loadable);
    REQUIRE(out[0].error.find("9.9.9") != std::string::npos);
}

TEST_CASE("an enabled id whose folder is gone is not listed, and stays in settings") {
    auto root = fresh_root();
    write_plugin(root, "alpha", manifest_of("alpha"));

    auto out = scan_plugins(root, {"alpha", "uninstalled"}, "0.1.0");
    // The scan reports folders, not settings: a plugin that is not there is not
    // a broken plugin, it is absent. Pruning the id from settings here would
    // silently forget the user's choice if a folder is temporarily unavailable,
    // so removal is never the scan's job.
    REQUIRE(out.size() == 1);
    REQUIRE(out[0].id == "alpha");
}

TEST_CASE("plugins_json carries what the plugins screen needs, failures included") {
    auto root = fresh_root();
    write_plugin(root, "alpha", manifest_of("alpha"));
    write_plugin(root, "broken", "{ not json");

    auto j = plugins_json(scan_plugins(root, {"alpha"}, "0.1.0"));
    REQUIRE(j.is_array());
    REQUIRE(j.size() == 2);
    REQUIRE(j[0]["id"] == "alpha");
    REQUIRE(j[0]["enabled"] == true);
    REQUIRE(j[0]["loadable"] == true);
    REQUIRE(j[0]["entrypoint"] == "main.mjs");
    REQUIRE(j[1]["id"] == "broken");
    REQUIRE(j[1]["loadable"] == false);
    REQUIRE(j[1]["error"].get<std::string>().empty() == false);
}
```

- [ ] **Step 2: Run the test to verify it fails**

Añadir **solo** `tests/test_plugin_registry.cpp` a `host/CMakeLists.txt`; `src/plugin_registry.cpp` entra en el Step 4, cuando exista.

Run: `cmake -S host -B host/build` y `cmake --build host/build --config Debug`
Expected: FAIL al compilar, `spectra_host/plugin_registry.h` no encontrado.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/plugin_registry.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra_host/plugin_manifest.h>

namespace spectra::host {

// One folder under the plugins root. A plugin that cannot load is still a
// DiscoveredPlugin: it is listed with its reason so it never vanishes silently.
struct DiscoveredPlugin {
    std::string id;                  // folder name: the identity, always present
    std::filesystem::path dir;
    PluginManifest manifest;         // only meaningful when loadable
    bool loadable{false};
    std::string error;               // why not, when !loadable
    bool enabled{false};
};

// Scans `root` for `<id>/manifest.json`. `enabled` is the id list from
// AppSettings; `app_version` is compared against each manifest's min_spectra.
// A missing root is an empty list, not a failure. Sorted by id.
std::vector<DiscoveredPlugin> scan_plugins(const std::filesystem::path& root,
                                           const std::vector<std::string>& enabled,
                                           const std::string& app_version);

nlohmann::json plugins_json(const std::vector<DiscoveredPlugin>& plugins);

}  // namespace spectra::host
```

- [ ] **Step 4: Write the implementation**

Añadir `src/plugin_registry.cpp` a los dos targets de `host/CMakeLists.txt` y crear `host/src/plugin_registry.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/plugin_registry.h>

#include <algorithm>
#include <fstream>

namespace spectra::host {

namespace {
DiscoveredPlugin inspect(const std::filesystem::path& dir, const std::string& app_version) {
    DiscoveredPlugin p;
    p.id = dir.filename().string();
    p.dir = dir;

    std::ifstream in(dir / "manifest.json");
    if (!in) { p.error = "manifest.json is missing or unreadable"; return p; }

    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded()) { p.error = "manifest.json is not valid JSON"; return p; }

    ManifestResult r = parse_plugin_manifest(j);
    if (!r.ok) { p.error = r.error; return p; }

    if (r.manifest.id != p.id) {
        p.error = "manifest id \"" + r.manifest.id + "\" does not match its folder \"" +
                  p.id + "\"";
        return p;
    }
    if (!version_at_least(app_version, r.manifest.min_spectra)) {
        p.error = "needs spectra " + r.manifest.min_spectra + ", this build is " + app_version;
        return p;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(dir / r.manifest.entrypoint, ec) || ec) {
        p.error = "entrypoint not found: " + r.manifest.entrypoint;
        return p;
    }

    p.manifest = r.manifest;
    p.loadable = true;
    return p;
}
}  // namespace

std::vector<DiscoveredPlugin> scan_plugins(const std::filesystem::path& root,
                                           const std::vector<std::string>& enabled,
                                           const std::string& app_version) {
    std::vector<DiscoveredPlugin> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec) || ec) return out;

    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        if (ec) break;
        if (!entry.is_directory()) continue;
        out.push_back(inspect(entry.path(), app_version));
    }

    for (auto& p : out)
        p.enabled = std::find(enabled.begin(), enabled.end(), p.id) != enabled.end();

    std::sort(out.begin(), out.end(),
              [](const DiscoveredPlugin& a, const DiscoveredPlugin& b) { return a.id < b.id; });
    return out;
}

nlohmann::json plugins_json(const std::vector<DiscoveredPlugin>& plugins) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : plugins) {
        arr.push_back(nlohmann::json{
            {"id", p.id},
            {"name", p.loadable ? p.manifest.name : p.id},
            {"version", p.manifest.version},
            {"author", p.manifest.author},
            {"description", p.manifest.description},
            {"entrypoint", p.manifest.entrypoint},
            {"loadable", p.loadable},
            {"error", p.error},
            {"enabled", p.enabled},
        });
    }
    return arr;
}

}  // namespace spectra::host
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `cmake --build host/build --config Debug` y `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/plugin_registry.h host/src/plugin_registry.cpp host/tests/test_plugin_registry.cpp host/CMakeLists.txt
git commit -m "feat(plugins): scan the plugins folder and report what failed"
```

---

### Task 4: Rutas del bridge — lista y assets

**Files:**
- Modify: `host/include/spectra_host/bridge_routes.h:12-13` (enum) y `:23-27`
- Modify: `host/src/bridge_routes.cpp:23-65`
- Test: `host/tests/test_bridge_routes.cpp`

**Interfaces:**
- Consumes: `plugin_id_valid` (Task 1).
- Produces: `Route::api_plugins`, `Route::plugin_asset`, `resolve_plugin_asset(plugins_root, url_path)`.

**Mejora incluida:** `resolve_static` (`bridge_routes.cpp:48-65`) lleva dentro la lógica de confinamiento. Se extrae a un helper `confine(root, rel)` y las dos funciones lo usan. Sin extraerlo habría dos copias de una guarda de seguridad, que es exactamente donde no puede haber dos copias.

**Cuidado con el orden:** `route_request` termina con `if (r.method == "GET") return Route::ui_static;` (`bridge_routes.cpp:44`). La regla de `/plugins/` tiene que ir **antes**, o los assets de plugin se resolverían contra la raíz de la UI.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_bridge_routes.cpp`, **usando el helper `req(...)` que el archivo ya define** (`:10-18`; añade solo la cabecera `host` y acepta headers y query como mapas). El archivo ya incluye `<filesystem>` y `<fstream>` (`:5-6`).

```cpp
TEST_CASE("GET /api/plugins needs the token") {
    const std::string tok = "T";
    REQUIRE(route_request(req("GET", "/api/plugins"), tok) == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/plugins", {{"x-spectra-token", "T"}}), tok)
            == Route::api_plugins);
}

TEST_CASE("plugin assets route like static files, before the ui fallback") {
    // No token: the asset is same-origin, like every other static file.
    REQUIRE(route_request(req("GET", "/plugins/artnet-out/main.mjs"), "T")
            == Route::plugin_asset);
    // The generic GET fallback must not swallow it.
    REQUIRE(route_request(req("GET", "/app.js"), "T") == Route::ui_static);
}

TEST_CASE("resolve_plugin_asset confines to the plugins root") {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / "spectra_plugin_assets";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "artnet-out", ec);
    { std::ofstream f(root / "artnet-out" / "main.mjs"); f << "export function activate(){}"; }
    // Sibling root: must not be reachable through the plugins root.
    fs::create_directories(fs::path(root.string() + "2"), ec);
    { std::ofstream f(fs::path(root.string() + "2") / "secret.mjs"); f << "x"; }

    REQUIRE(resolve_plugin_asset(root, "/plugins/artnet-out/main.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/artnet-out/../../secret.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/../spectra_plugin_assets2/secret.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/artnet-out/nope.mjs").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/").has_value());
    REQUIRE_FALSE(resolve_plugin_asset(root, "/plugins/Bad-Id/main.mjs").has_value());

    fs::remove_all(root, ec);
    fs::remove_all(fs::path(root.string() + "2"), ec);
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL, `Route::api_plugins` no existe.

- [ ] **Step 3: Extend the header**

En `host/include/spectra_host/bridge_routes.h`:

```cpp
enum class Route { ui_static, api_cmd, api_snapshot, api_events, api_descriptors,
                   api_media, api_obs_env, api_midi_ports, api_plugins, plugin_asset,
                   forbidden, not_found };
```

Y junto a `resolve_static`:

```cpp
// Same confinement as resolve_static, rooted at the plugins folder. The first
// path segment after /plugins/ must be a valid plugin id.
std::optional<std::filesystem::path> resolve_plugin_asset(
    const std::filesystem::path& plugins_root, const std::string& url_path);
```

- [ ] **Step 4: Implement the route and the resolver**

En `host/src/bridge_routes.cpp`, incluir el manifiesto arriba:

```cpp
#include <spectra_host/plugin_manifest.h>   // plugin_id_valid
```

Añadir la regla de `/api/plugins` junto a las demás `/api/`, **antes** de `if (r.path.rfind("/api/", 0) == 0)`:

```cpp
    if (r.path == "/api/plugins" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_plugins : Route::forbidden;
```

Y la de assets **antes** del fallback a `ui_static`:

```cpp
    if (r.method == "GET" && r.path.rfind("/plugins/", 0) == 0) return Route::plugin_asset;
    if (r.method == "GET") return Route::ui_static;
```

Extraer el confinamiento. Sustituir el cuerpo de `resolve_static` (`:48-65`) por:

```cpp
namespace {
// Canonical confinement: `full` must live under `root`, and the character right
// after the root must be a separator, so a sibling like …/ui2/x cannot pass for
// root …/ui. Returns nullopt if it escapes or is not a regular file.
std::optional<std::filesystem::path> confine(const std::filesystem::path& root_in,
                                             const std::string& rel) {
    std::error_code ec;
    auto root = std::filesystem::weakly_canonical(root_in, ec);
    if (ec) return std::nullopt;
    auto full = std::filesystem::weakly_canonical(root / rel, ec);
    if (ec) return std::nullopt;
    auto rs = root.native();
    auto fs = full.native();
    if (fs.size() <= rs.size() || fs.compare(0, rs.size(), rs) != 0) return std::nullopt;
    if (fs[rs.size()] != std::filesystem::path::preferred_separator && fs[rs.size()] != '/')
        return std::nullopt;
    if (!std::filesystem::is_regular_file(full, ec) || ec) return std::nullopt;
    return full;
}
}  // namespace

std::optional<std::filesystem::path> resolve_static(const std::filesystem::path& ui_root,
                                                    const std::string& url_path) {
    std::string rel = url_path == "/" ? "index.html" : url_path.substr(1);
    return confine(ui_root, rel);
}

std::optional<std::filesystem::path> resolve_plugin_asset(
    const std::filesystem::path& plugins_root, const std::string& url_path) {
    const std::string prefix = "/plugins/";
    if (url_path.rfind(prefix, 0) != 0) return std::nullopt;
    std::string rel = url_path.substr(prefix.size());
    auto slash = rel.find('/');
    if (slash == std::string::npos || slash == 0) return std::nullopt;
    if (!plugin_id_valid(rel.substr(0, slash))) return std::nullopt;
    return confine(plugins_root, rel);
}
```

El bloque anónimo existente con `host_ok`/`header_token_ok` se queda donde está; este `namespace { … }` va justo antes de `resolve_static`.

- [ ] **Step 5: Run the tests to verify they pass**

Run: `cmake --build host/build --config Debug` y `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, incluidos los `TEST_CASE` preexistentes de `resolve_static`, que ahora corren sobre el helper extraído.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(plugins): route the plugin list and serve plugin assets confined to their root"
```

---

### Task 5: Puerta de loopback para los comandos de plugin

**Files:**
- Modify: `host/src/bridge_routes.cpp:91-95`
- Modify: `host/include/spectra_host/bridge_routes.h:30-32`
- Test: `host/tests/test_bridge_routes.cpp:92-101`

**Interfaces:**
- Consumes: nada.
- Produces: `command_needs_loopback` reconoce `enable_plugin`/`disable_plugin`/`reload_plugin`; nueva `plugin_capability_needs_loopback(const std::string& capability)`.

**Por qué (spec, sección Puerta de loopback):** el panel se sirve a toda la LAN desde s69. Sin esto, cualquiera en la red podría pedir `plugin_call` con `process.spawn` en la máquina del show. No limita lo que el plugin puede hacer, sino desde dónde se le puede pedir. `command_needs_loopback` recibe solo el nombre del comando, así que `plugin_call` necesita una segunda función que mire la capacidad del cuerpo.

**Y se escribe como allow-list, no como deny-list.** La spec enumeraba las tres que tocan la máquina (`fs`, `process`, `serial`), y programarlo así tiene un fallo: el cuerpo puede no traer `capability`, o traer un nombre nuevo o mal escrito, y entonces la puerta se abre por omisión. Una capacidad añadida en la fase 5 sin acordarse de esta lista quedaría accesible desde la LAN. Invertida: se listan las que se sabe que no salen de la red, y **todo lo demás es solo-cabina**. Añadir una capacidad de red es un cambio deliberado de una línea; olvidarse falla del lado seguro.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_bridge_routes.cpp`:

```cpp
TEST_CASE("plugin lifecycle commands are booth-only") {
    REQUIRE(command_needs_loopback("enable_plugin"));
    REQUIRE(command_needs_loopback("disable_plugin"));
    REQUIRE(command_needs_loopback("reload_plugin"));
    // plugin_call is gated per capability, not by name.
    REQUIRE_FALSE(command_needs_loopback("plugin_call"));
}

TEST_CASE("capabilities that touch the machine are booth-only, network ones are not") {
    REQUIRE(plugin_capability_needs_loopback("fs"));
    REQUIRE(plugin_capability_needs_loopback("process"));
    REQUIRE(plugin_capability_needs_loopback("serial"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("udp"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("tcp"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("http"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("midi"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("obs"));
    REQUIRE_FALSE(plugin_capability_needs_loopback("store"));
}

TEST_CASE("an unknown or absent capability is treated as booth-only") {
    // A gate must fail closed: a typo, or a capability added later without
    // touching this list, must not become reachable from the LAN by omission.
    REQUIRE(plugin_capability_needs_loopback(""));
    REQUIRE(plugin_capability_needs_loopback("typo"));
    REQUIRE(plugin_capability_needs_loopback("Fs"));
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL, `plugin_capability_needs_loopback` no declarada.

- [ ] **Step 3: Implement**

En `host/include/spectra_host/bridge_routes.h`, junto a `command_needs_loopback`:

```cpp
// plugin_call is gated by what the capability reaches, not by the command name.
// Fails closed: only the capabilities known to stay on the network are allowed
// from off-machine clients, so an unknown or misspelled name is booth-only.
bool plugin_capability_needs_loopback(const std::string& capability);
```

En `host/src/bridge_routes.cpp`:

```cpp
bool command_needs_loopback(const std::string& cmd) {
    return cmd == "open_show" || cmd == "save_show" ||
           cmd == "pick_file" || cmd == "import_media" ||
           cmd == "set_network_port" || cmd == "set_osc_input_port" ||   // host config: booth-only
           cmd == "enable_plugin" || cmd == "disable_plugin" ||
           cmd == "reload_plugin";                                       // what runs on this machine
}

bool plugin_capability_needs_loopback(const std::string& capability) {
    // Allow-list, not deny-list: anything not named here is booth-only. Adding a
    // network capability is a deliberate one-line change; forgetting to add a
    // machine-touching one must not open it to the LAN by default.
    return !(capability == "udp" || capability == "tcp" || capability == "http" ||
             capability == "midi" || capability == "obs" || capability == "store");
}
```

- [ ] **Step 4: Run the tests to verify they pass**

Run: `cmake --build host/build --config Debug` y `host\build\Debug\spectra-host-tests.exe`
Expected: PASS. El `TEST_CASE` preexistente "command_needs_loopback flags host-dialog commands" sigue verde.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(plugins): gate plugin lifecycle and machine-touching capabilities to loopback"
```

---

### Task 6: Cableado en el servidor y en el arranque

**Files:**
- Modify: `host/src/bridge_server.h:50-52` (inyecciones) y `:60` y `:79` (método y miembros)
- Modify: `host/src/bridge_server.cpp:165` (rutas), `:196-201` (puerta), `:230` (servir asset)
- Modify: `host/src/plugin_main.cpp:120-139` (carpeta) y la zona donde se cablea el `BridgeServer`
- Modify: `host/CMakeLists.txt` (comprobar que `plugin_manifest.cpp` y `plugin_registry.cpp` están también en el bloque `spectra-obs`)

**Interfaces:**
- Consumes: `scan_plugins`, `plugins_json` (Task 3); `Route::api_plugins`, `Route::plugin_asset`, `resolve_plugin_asset` (Task 4); `command_needs_loopback`, `plugin_capability_needs_loopback` (Task 5); `AppSettings::enabled_plugins` (Task 2).
- Produces: nada que consuman tareas posteriores de esta fase.

**Esta task no se puede cubrir con la suite**: `bridge_server.cpp` solo entra en el target `spectra-obs`, que necesita Qt y libobs. Su verificación es compilar el plugin y comprobar las rutas contra el OBS real. Se deja explícito en vez de fingir un test.

**Dos contratos de la clase que hay que respetar, y que no son opcionales:**

1. **`BridgeServer` no tiene settings ni sabe de rutas de configuración.** Está escrito en su propia cabecera: *"the bridge itself owns no settings"* (`bridge_server.h:48-49`). Todo lo que necesita del entorno entra por `std::function` inyectadas desde `plugin_main` (`set_port_writer`, `set_osc_port_writer`, `set_midi_ports_provider`). Los plugins siguen ese patrón: **nada de punteros a `AppSettings` dentro del servidor**.
2. **Los comandos de ciclo de vida no pasan por `apply_command`.** Esa función corre en el hilo del motor (`bridge_commands.h:48-52`) y esto no es asunto del motor. El precedente exacto es `set_network_port`, atendido en el transporte (`bridge_server.cpp:202-207`).

**Dos notas de hilo y coste, para que no las levante una revisión posterior:**

- Las dos lambdas inyectadas corren en el **hilo Qt**, que es donde se atienden las rutas y los comandos de transporte. `g_settings.enabled_plugins` se lee y se muta solo desde ahí, así que **no hace falta cerrojo**. El motor no toca ese campo.
- `scan_plugins` hace **E/S de disco en el hilo GUI** en cada `GET /api/plugins`. Se acepta: son unas pocas carpetas, ocurre a petición y no por tick, y es el mismo trato que ya recibe `serve_static`, que resuelve su raíz y lee el fichero ahí mismo. Si algún día la lista se pidiera en bucle, se cachea; hoy no.

- [ ] **Step 1: Add the two injection points**

En `host/src/bridge_server.h`, junto a los `set_*` existentes (`:50-52`):

```cpp
    // Plugin list for GET /api/plugins, built by the module (it owns settings
    // and the app version). The bridge only serializes what it is handed.
    void set_plugins_provider(std::function<nlohmann::json()> p) { plugins_ = std::move(p); }
    // Enable/disable/reload by id; the module mutates settings and persists.
    // Returns false with a reason when the id is unknown.
    void set_plugin_enabler(std::function<bool(const std::string&, const std::string&)> e) {
        plugin_enabler_ = std::move(e);
    }
```

Y en la zona de miembros privados (junto a `midi_ports_`, `:79`):

```cpp
    std::function<nlohmann::json()> plugins_;
    std::function<bool(const std::string&, const std::string&)> plugin_enabler_;
```

Añadir también la declaración del método que sirve el asset, junto a `serve_static` (`:60`):

```cpp
    void serve_plugin_asset(QTcpSocket* sock, const HttpRequest& req);
```

- [ ] **Step 2: Serve GET /api/plugins**

En `host/src/bridge_server.cpp`, en el `switch` de rutas, junto al caso `api_midi_ports` (`:165`), que es el modelo de respuesta JSON:

```cpp
    case Route::api_plugins: {
        nlohmann::json list = plugins_ ? plugins_() : nlohmann::json::array();
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", list.dump())));
        sock->disconnectFromHost();
        return;
    }
    case Route::plugin_asset:
        serve_plugin_asset(sock, req);
        return;
```

- [ ] **Step 3: Serve the plugin asset**

Añadir el método **junto a `serve_static` (`:230-...`), copiando su forma**: resuelve la raíz, confina, y si hay fichero cae en el mismo camino de `QFile` + `mime_for` que ya usa. La única diferencia es la raíz y el resolvedor:

```cpp
void BridgeServer::serve_plugin_asset(QTcpSocket* sock, const HttpRequest& req) {
    char* pdir = obs_module_config_path("plugins");
    std::filesystem::path root = pdir ? pdir : "";
    if (pdir) bfree(pdir);
    auto file = resolve_plugin_asset(root, req.path);
    if (!file) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    // From here the body is identical to serve_static: QFile open, read,
    // http_response(200, mime_for(*file), body). Reuse that tail verbatim; do
    // not write a second file reader.
}
```

Nota: `serve_static` resuelve su raíz con `obs_module_file("ui")` en cada llamada (`:231-233`) en vez de guardarla como miembro. Aquí se hace igual con `obs_module_config_path("plugins")`, por coherencia y porque evita un miembro más.

- [ ] **Step 4: Handle the lifecycle commands and the capability gate**

En el bloque `Route::api_cmd`, justo después de la comprobación de `command_needs_loopback` (`:196-201`):

```cpp
        if (cmd == "plugin_call" &&
            plugin_capability_needs_loopback(body.value("capability", std::string())) &&
            !sock->peerAddress().isLoopback()) {
            sock->write(QByteArray::fromStdString(http_response(
                403, "application/json", "{\"ok\":false,\"error\":\"local only\"}")));
            sock->disconnectFromHost();
            return;
        }
        if (cmd == "enable_plugin" || cmd == "disable_plugin" || cmd == "reload_plugin") {
            const std::string id = body.value("id", std::string());
            bool ok = plugin_enabler_ && plugin_enabler_(cmd, id);
            respond(QPointer<QTcpSocket>(sock), {ok, ok ? std::string() : "unknown_plugin"});
            return;
        }
```

El despacho real de `plugin_call` llega en la fase 4; aquí solo se instala la puerta.

- [ ] **Step 5: Wire it from the module**

En `host/src/plugin_main.cpp`, tras el bloque que resuelve `settings.json` (`:120-139`), crear la carpeta:

```cpp
    // Plugins live beside settings.json and logs/, under the module config dir.
    {
        char* pdir = obs_module_config_path("plugins");
        if (pdir) {
            std::error_code ec;
            std::filesystem::create_directories(pdir, ec);
            bfree(pdir);
        }
    }
```

El servidor es el global `g_bridge` (`plugin_main.cpp:68`), construido en `:212` y arrancado en `:229`. Las inyecciones van **entre medias**, junto a `set_midi_ports_provider` (`:215`) y `set_port_writer` (`:224`), nunca después de `start()`. `g_settings` y `g_settings_path` ya existen en el archivo (`:124`):

```cpp
    g_bridge->set_plugins_provider([]() -> nlohmann::json {
        char* pdir = obs_module_config_path("plugins");
        std::filesystem::path root = pdir ? pdir : "";
        if (pdir) bfree(pdir);
        return plugins_json(scan_plugins(root, g_settings.enabled_plugins, PLUGIN_VERSION));
    });
    g_bridge->set_plugin_enabler([](const std::string& cmd, const std::string& id) {
        if (id.empty()) return false;
        auto& list = g_settings.enabled_plugins;
        auto it = std::find(list.begin(), list.end(), id);
        if (cmd == "enable_plugin" && it == list.end()) list.push_back(id);
        else if (cmd == "disable_plugin" && it != list.end()) list.erase(it);
        // reload_plugin leaves the enabled list alone: the panel re-imports.
        return g_settings_path.empty() ? false : write_app_settings(g_settings_path, g_settings);
    });
```

Incluir en `plugin_main.cpp` `<spectra_host/plugin_registry.h>` y `<algorithm>`, y respetar la regla del archivo: **los headers de core/host van antes que los de Qt** (la macro `emit` de Qt choca con `Engine::emit`).

- [ ] **Step 6: Build the plugin target**

Run:
```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila sin errores. Si `host/build-plugin` no está configurado, usar la línea de configuración de `state.md` → Build → Plugin OBS.

- [ ] **Step 7: Verify against the running app**

Cerrar OBS, copiar el dll y los datos a `%ProgramData%\obs-studio\plugins\spectra-obs\`, arrancar OBS y comprobar:

1. Se ha creado la carpeta `plugins/` bajo el directorio de configuración del módulo.
2. Crear a mano `plugins/hello/manifest.json` con un manifiesto válido y `main.mjs`, y pedir `GET /api/plugins` con el token: devuelve el plugin con `loadable: true` y `enabled: false`.
3. `POST /api/cmd {"cmd":"enable_plugin","id":"hello"}` responde `ok`, y `settings.json` queda con `enabled_plugins: ["hello"]`. Repetir `GET /api/plugins`: `enabled: true`.
4. Romper el JSON del manifiesto y repetir la lista: el plugin **sigue apareciendo**, con `loadable: false` y el motivo.
5. `GET /plugins/hello/main.mjs` devuelve el archivo; `GET /plugins/hello/../../settings.json` devuelve 404.

El token se lee del panel por `window.SPECTRA_TOKEN` y va en la cabecera `x-spectra-token`; el puerto del bridge es efímero y se saca de la url del target CDP (ver `state.md` → Sondas CDP contra el CEF vivo).

- [ ] **Step 4: Build the plugin target**

Run:
```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila sin errores. Si `host/build-plugin` no está configurado, usar la línea de configuración de `state.md` → Build → Plugin OBS.

- [ ] **Step 5: Verify against the running app**

Cerrar OBS, copiar el dll y los datos a `%ProgramData%\obs-studio\plugins\spectra-obs\`, arrancar OBS y comprobar:

1. Se ha creado la carpeta `plugins/` bajo el directorio de configuración del módulo.
2. Crear a mano `plugins/hello/manifest.json` con un manifiesto válido y `main.mjs`, y pedir `GET /api/plugins` con el token: devuelve el plugin con `loadable: true`.
3. Romper el JSON del manifiesto y repetir: sigue apareciendo, con `loadable: false` y el motivo.
4. `GET /plugins/hello/main.mjs` devuelve el archivo; `GET /plugins/hello/../../settings.json` devuelve 404.

El token se lee del panel por `window.SPECTRA_TOKEN` y va en la cabecera `x-spectra-token`; el puerto del bridge es efímero y se saca de la url del target CDP (ver `state.md` → Sondas CDP contra el CEF vivo).

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_server.cpp host/src/bridge_server.h host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(plugins): serve the plugin list and assets from the bridge"
```

---

---

### Task 7: Documentar la superficie nueva del bridge

**Files:**
- Modify: `documentation/control-api.md` (tabla de rutas en `:47-49`, y la tabla de comandos)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: nada de código.

**Por qué es una task y no una nota al final:** `documentation/` es la carpeta pública y tracked, y `control-api.md` es **la referencia de la API de control**, la mitad del contrato de plugins de nivel 1 según la spec. La fase 1 añade dos rutas y cuatro comandos: si no se documentan aquí, quedan sin documentar. En s80 pasó exactamente esto — el manual se había quedado atrás en tres planes seguidos y hubo que revisarlo entero a posteriori. Se hace en la fase que lo causa.

- [ ] **Step 1: Add the two routes**

En la tabla de rutas de `documentation/control-api.md` (junto a `/api/midi_ports`, `:49`), en inglés y con el mismo formato de columnas:

- `/api/plugins` | GET | `X-Spectra-Token` header | Installed plugins: `[{id,name,version,author,description,entrypoint,loadable,error,enabled},…]`. Plugins that failed to load are listed too, with `loadable:false` and the reason in `error`.
- `/plugins/<id>/<file>` | GET | none (same-origin, like static files) | Serves a file from that plugin's folder, confined to it.

- [ ] **Step 2: Add the four commands**

En la tabla de comandos, con la nota de alcance:

- `enable_plugin` `{id}` — switches a plugin on and persists it in app settings. **Loopback only.**
- `disable_plugin` `{id}` — switches it off. **Loopback only.**
- `reload_plugin` `{id}` — re-reads the manifest and re-imports the entrypoint. **Loopback only.**
- `plugin_call` `{plugin, capability, method, args}` — invokes a host capability. **Loopback only unless the capability is one of `udp`, `tcp`, `http`, `midi`, `obs`, `store`.** Dispatch lands in a later phase; the gate is already in place.

- [ ] **Step 3: State the trust model once**

Añadir un párrafo corto en la sección donde el documento ya explica el gateo a loopback, diciendo que un plugin corre con los privilegios del panel, que el control es activar/desactivar y el modo seguro, y que la puerta de loopback limita **desde dónde** se puede pedir una capacidad, no lo que un plugin activado puede hacer.

- [ ] **Step 4: Verify the doc against the code**

Releer lo escrito comprobando cada nombre de campo contra `plugins_json` (Task 3) y cada nombre de comando contra el `if` de `bridge_server.cpp` (Task 6). El criterio del proyecto es que la documentación se verifica contra el código, no contra el plan.

- [ ] **Step 5: Commit**

```bash
git add documentation/control-api.md
git commit -m "docs: document the plugin routes and lifecycle commands"
```

---

## Al terminar la fase

- Anotar en `state.md` (History) qué se ejecutó y el resultado de la verificación en vivo de la Task 6.
- El baseline de tests del host sube; anotar el número nuevo, que las fases siguientes usan como referencia.
- La fase 2 (host de extensión del panel) se planifica **después** de ejecutar esta, contra el árbol ya movido.
