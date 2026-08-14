# Sistema de plugins — Fase 2: host de extensión del panel

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** el panel importa el JS de los plugins activados, les da un contexto, revierte solo todo lo que registran y sobrevive a que uno falle.

**Architecture:** dos módulos puros nuevos (`plugin_registry.mjs`, `plugin_manifest.mjs`) que se testean con `node --test` sin navegador, más dos impuros (`plugin_api.js`, `plugin_host.js`) que solo se verifican por sonda CDP, siguiendo el reparto `.mjs`/`.js` del proyecto. El cableado en `app.js` va al final. Una única corrección en C++ (validar `entrypoint` como ruta) obliga a recompilar el dll; el resto es cliente.

**Tech Stack:** ES modules en CEF (sin Node, sin cadena de build), Preact + htm desde `/vendor/`, `node --test` para los módulos puros, Catch2 para el C++, sondas CDP en Python.

**Spec:** `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`
**Fase anterior:** `docs/superpowers/plans/2026-08-03-spectra-plugins-phase1.md` (ejecutada, `07a6fe7`…`f7d074e`)

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo (`# SPDX…` en los `.py`).
- Comentarios y código en inglés. Sin nombres de producto de terceros en comentarios de código.
- Todo texto visible sale de `strings.json`, nunca literal en un `.js`.
- Los módulos `.mjs` son puros: sin DOM, sin Preact, sin reloj propio. Los `.js` pueden ser impuros y **no** entran en la suite de node.
- Preact y htm se importan de `/vendor/preact.mjs` y `/vendor/htm.mjs`. Un plugin que traiga su copia da dos instancias de Preact y los hooks fallan sin apuntar a la causa.
- Tests de UI: `cd host/data/ui` + `node --test *.test.mjs`. Pasarle el directorio en vez del glob falla. Baseline al empezar la fase: **179 tests en 25 archivos**.
- Tests del host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, ejecutar `host\build\Debug\spectra-host-tests.exe`. CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`. Baseline: **1348 assertions en 337 test cases**.
- Los `TEST_CASE` del proyecto no llevan tags: filtrar por nombre entre comillas, nunca por `[tag]` (Catch2 responde "No test cases matched" y se lee como verde).
- Las sondas se corren **de una en una**: encadenarlas provoca carrera por el puerto `:9333` y falla con `URLError … 10061`, que no tiene nada que ver con el producto.
- Comprobación en negativo de cada sonda nueva: retroceder **solo el código** (`git checkout <sha> -- host/data/ui`), nunca `git stash` a secas, que se lleva la sonda junto al arreglo y pasa por vacío.

## Correcciones al spec detectadas al planificar

Ya aplicadas al spec en la revisión **[s84]** (2026-08-04), junto con otras cuatro que salieron de la
auditoría completa. Se dejan aquí porque son las que afectan a lo que se construye en esta fase.

1. **`plugin_manifest.mjs` no valida `api`.** El spec le asignaba "compatibilidad de `api`", pero la fase 1 puso esa comprobación en el host (`parse_plugin_manifest`, que rechaza un `api` distinto de `kPluginApiVersion`) y `plugins_json` **ni siquiera emite el campo `api`**. Duplicar la comprobación en el panel sería un segundo sitio que arreglar para la misma regla. El módulo del panel valida la **forma de la entrada que llega por `/api/plugins`** y construye la URL del entrypoint.
2. **La lista de plugins no entra en el store en esta fase.** El spec la necesita para la pantalla de plugins, que es de la fase 3. Aquí vive dentro de `plugin_host.js`, que es quien la usa.
3. **Agujero de la fase 1: `entrypoint` no se valida como ruta** (Task 1). No es un cambio de diseño, es un defecto.

---

### Task 1: El entrypoint no puede salir de la carpeta del plugin

**Files:**
- Modify: `host/include/spectra_host/plugin_manifest.h`
- Modify: `host/src/plugin_manifest.cpp`
- Test: `host/tests/test_plugin_manifest.cpp`

**Interfaces:**
- Consumes: nada.
- Produces: `entrypoint_valid(const std::string&)`; `parse_plugin_manifest` la aplica.

**El defecto, concreto:** la fase 1 valida el `id` (que se vuelve segmento de URL y nombre de carpeta) pero deja `entrypoint` como una cadena cualquiera. `scan_plugins` solo comprueba `is_regular_file(dir / entrypoint)`, y `dir / "../../settings.json"` **es** un fichero regular, así que el plugin sale `loadable: true`. El panel construiría entonces `/plugins/hello/../../settings.json`, y el navegador **normaliza la ruta antes de enviarla**, de modo que la petición que llega al bridge es `/settings.json` y la sirve `resolve_static` desde la raíz de la UI. La guarda de confinamiento nunca llega a ver el `..`, que es justo el límite honesto que se anotó en la verificación en vivo de la fase 1. Se cierra donde nace: en la validación del manifiesto.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_plugin_manifest.cpp`:

```cpp
TEST_CASE("entrypoints that could leave the plugin folder are invalid") {
    REQUIRE(entrypoint_valid("main.mjs"));
    REQUIRE(entrypoint_valid("src/main.mjs"));       // subfolders are fine
    REQUIRE_FALSE(entrypoint_valid(""));
    REQUIRE_FALSE(entrypoint_valid("../main.mjs"));
    REQUIRE_FALSE(entrypoint_valid("src/../../main.mjs"));
    REQUIRE_FALSE(entrypoint_valid("/etc/passwd"));
    REQUIRE_FALSE(entrypoint_valid("C:\\x\\main.mjs"));
    REQUIRE_FALSE(entrypoint_valid("src\\main.mjs"));   // no backslashes: it is a URL too
    REQUIRE_FALSE(entrypoint_valid(".."));
}

TEST_CASE("an escaping entrypoint fails the manifest") {
    nlohmann::json j = good_manifest();
    j["entrypoint"] = "../../settings.json";
    ManifestResult r = parse_plugin_manifest(j);
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error.find("entrypoint") != std::string::npos);
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL al compilar, `entrypoint_valid` no declarada.

- [ ] **Step 3: Declare it**

En `host/include/spectra_host/plugin_manifest.h`, junto a `plugin_id_valid`:

```cpp
// The entrypoint becomes a URL path under /plugins/<id>/ and a path under the
// plugin folder. A browser normalises "a/../../b" before sending it, so the
// confinement guard on the server would never see the escape: it has to be
// refused here. Forward slashes allowed, backslashes and ".." segments not.
bool entrypoint_valid(const std::string& entrypoint);
```

- [ ] **Step 4: Implement and apply it**

En `host/src/plugin_manifest.cpp`, junto a `plugin_id_valid`:

```cpp
bool entrypoint_valid(const std::string& entrypoint) {
    if (entrypoint.empty()) return false;
    if (entrypoint.front() == '/') return false;
    if (entrypoint.find('\\') != std::string::npos) return false;
    if (entrypoint.find(':') != std::string::npos) return false;   // drive letters
    std::size_t start = 0;
    while (start <= entrypoint.size()) {
        std::size_t slash = entrypoint.find('/', start);
        std::string seg = entrypoint.substr(
            start, slash == std::string::npos ? std::string::npos : slash - start);
        if (seg.empty() || seg == "..") return false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return true;
}
```

Y dentro de `parse_plugin_manifest`, justo después del `take_string` de `entrypoint`:

```cpp
    if (!entrypoint_valid(m.entrypoint)) {
        r.error = "invalid entrypoint: relative path inside the plugin folder, "
                  "forward slashes only";
        return r;
    }
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `cmake --build host/build --config Debug` y `host\build\Debug\spectra-host-tests.exe`
Expected: PASS. Sube el total de assertions sobre 1348.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/plugin_manifest.h host/src/plugin_manifest.cpp host/tests/test_plugin_manifest.cpp
git commit -m "fix(plugins): refuse an entrypoint that could leave the plugin folder"
```

---

### Task 2: El libro de registro de contribuciones

**Files:**
- Create: `host/data/ui/plugin_registry.mjs`
- Test: `host/data/ui/plugin_registry.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `qualify(pluginId, localId)`, `createRegistry()` con `add(pluginId, kind, localId, value) -> key`, `removePlugin(pluginId)`, `byKind(kind) -> [{key, pluginId, localId, value}]`, `has(key)`, `snapshot() -> [{key, kind}]`.

**Qué fija cada regla:** el espaciado `<idPlugin>:<idContribución>` hace imposible la colisión entre plugins que el análisis de s71 dejaba abierta; el orden de inserción se conserva porque las contribuciones se pintan en listas y un orden que baila entre repintados es un defecto visible; y `snapshot()` existe para la comprobación que pide el spec — que desactivar deje el libro **idéntico** al estado previo a activar, comparando estructuras y no efectos.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/plugin_registry.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { createRegistry, qualify } from "./plugin_registry.mjs";

test("a contribution key is namespaced by its plugin", () => {
  assert.equal(qualify("artnet-out", "send"), "artnet-out:send");
});

test("two plugins may use the same local id", () => {
  const r = createRegistry();
  const a = r.add("one", "command", "clear", { label: "A" });
  const b = r.add("two", "command", "clear", { label: "B" });
  assert.equal(a, "one:clear");
  assert.equal(b, "two:clear");
  assert.equal(r.byKind("command").length, 2);
});

test("the same plugin cannot register one id twice", () => {
  const r = createRegistry();
  r.add("one", "command", "clear", {});
  assert.throws(() => r.add("one", "command", "clear", {}), /one:clear/);
});

test("the same local id in two kinds is still a collision", () => {
  // The key is the address of the contribution; two things answering to it
  // would make removal and lookup ambiguous.
  const r = createRegistry();
  r.add("one", "command", "x", {});
  assert.throws(() => r.add("one", "view", "x", {}), /one:x/);
});

test("byKind filters and keeps insertion order", () => {
  const r = createRegistry();
  r.add("one", "view", "b", { label: "B" });
  r.add("one", "command", "c", { label: "C" });
  r.add("one", "view", "a", { label: "A" });
  assert.deepEqual(r.byKind("view").map((c) => c.localId), ["b", "a"]);
  assert.deepEqual(r.byKind("command").map((c) => c.localId), ["c"]);
  assert.deepEqual(r.byKind("nothing"), []);
});

test("an entry carries its plugin, its local id and its value", () => {
  const r = createRegistry();
  r.add("one", "command", "clear", { label: "Clear", run: 1 });
  const [c] = r.byKind("command");
  assert.equal(c.key, "one:clear");
  assert.equal(c.pluginId, "one");
  assert.equal(c.localId, "clear");
  assert.equal(c.value.label, "Clear");
});

test("removePlugin takes out its own contributions and nobody else's", () => {
  const r = createRegistry();
  r.add("one", "command", "a", {});
  r.add("two", "command", "b", {});
  r.removePlugin("one");
  assert.equal(r.has("one:a"), false);
  assert.equal(r.has("two:b"), true);
  assert.equal(r.byKind("command").length, 1);
});

test("removing an unknown plugin is a no-op, not a throw", () => {
  const r = createRegistry();
  r.removePlugin("ghost");
  assert.deepEqual(r.snapshot(), []);
});

test("deactivating leaves the ledger identical to before activating", () => {
  // The property the whole auto-revert model rests on: what a plugin registered
  // is gone, and what everyone else registered is untouched, structurally.
  const r = createRegistry();
  r.add("other", "view", "keep", {});
  const before = r.snapshot();

  r.add("one", "command", "a", {});
  r.add("one", "view", "b", {});
  r.add("one", "event", "evt#1", {});
  assert.notDeepEqual(r.snapshot(), before);

  r.removePlugin("one");
  assert.deepEqual(r.snapshot(), before);
});

test("a plugin can register again after being removed", () => {
  // Reload is deactivate + activate: the second add must not collide with the
  // key the first one left behind.
  const r = createRegistry();
  r.add("one", "command", "a", {});
  r.removePlugin("one");
  assert.equal(r.add("one", "command", "a", {}), "one:a");
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: FAIL, `Cannot find module … plugin_registry.mjs`.

- [ ] **Step 3: Write the module**

Create `host/data/ui/plugin_registry.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// The ledger of what plugins have contributed. Pure: no DOM, no Preact, no
// import of anything a plugin gave us -- it stores values, it never calls them.
// Everything registered here is reverted by removePlugin, which is what makes
// "disabled" mean disabled instead of "stopped being called".

export function qualify(pluginId, localId) {
  return pluginId + ":" + localId;
}

export function createRegistry() {
  // Insertion order matters: contributions are painted in lists, and an order
  // that shuffles between repaints is a defect the operator sees.
  const items = [];

  const indexOfKey = (key) => items.findIndex((c) => c.key === key);

  return {
    add(pluginId, kind, localId, value) {
      const key = qualify(pluginId, localId);
      if (indexOfKey(key) !== -1)
        throw new Error("duplicate contribution id: " + key);
      items.push({ key, pluginId, kind, localId, value });
      return key;
    },
    removePlugin(pluginId) {
      for (let i = items.length - 1; i >= 0; i--)
        if (items[i].pluginId === pluginId) items.splice(i, 1);
    },
    byKind(kind) {
      return items.filter((c) => c.kind === kind);
    },
    has(key) {
      return indexOfKey(key) !== -1;
    },
    // Structure only, for comparing before/after without touching the values.
    snapshot() {
      return items.map((c) => ({ key: c.key, kind: c.kind }));
    },
  };
}
```

- [ ] **Step 4: Run the tests to verify they pass**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: PASS. El total sube de 179 a 189 tests en 26 archivos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/plugin_registry.mjs host/data/ui/plugin_registry.test.mjs
git commit -m "feat(plugins): ledger of plugin contributions with automatic revert"
```

---

### Task 3: Qué plugins se activan y de qué URL se importan

**Files:**
- Create: `host/data/ui/plugin_manifest.mjs`
- Test: `host/data/ui/plugin_manifest.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: `pluginEntryProblem(entry) -> ""|reason`, `activatablePlugins(list) -> entries`, `entrypointUrl(entry, revision) -> string`.

**Reparto con el host, para que no se duplique la regla:** la validez del manifiesto (campos, versión de `api`, `min_spectra`, id contra carpeta, entrypoint como ruta) es del host y solo del host; `/api/plugins` ya llega con el veredicto en `loadable` y el motivo en `error`. Lo que este módulo comprueba es que **la entrada que llega por el cable tiene la forma que el panel va a usar**, porque el panel construye una URL con ella y llama a `import()`: un `id` o un `entrypoint` ausente o de otro tipo daría una URL absurda y un fallo de red en vez de un mensaje.

**Por qué `revision` y no solo la versión:** recargar en caliente el mismo fichero sin cambiar la URL devuelve el módulo cacheado, y el CEF además cachea a nivel HTTP porque `http_response` no manda cabeceras de caché. La revisión sube en cada recarga, así que la URL cambia siempre.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/plugin_manifest.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { pluginEntryProblem, activatablePlugins, entrypointUrl } from "./plugin_manifest.mjs";

const entry = (over = {}) => ({
  id: "artnet-out", name: "Art-Net output", version: "1.0.0",
  author: "", description: "", entrypoint: "main.mjs",
  loadable: true, error: "", enabled: true, ...over,
});

test("a well-formed entry has no problem", () => {
  assert.equal(pluginEntryProblem(entry()), "");
});

test("an entry that is not an object is refused", () => {
  assert.notEqual(pluginEntryProblem(null), "");
  assert.notEqual(pluginEntryProblem("artnet-out"), "");
});

test("the fields the panel builds a URL from must be non-empty strings", () => {
  for (const key of ["id", "entrypoint"]) {
    assert.notEqual(pluginEntryProblem(entry({ [key]: "" })), "", key);
    assert.notEqual(pluginEntryProblem(entry({ [key]: undefined })), "", key);
    assert.notEqual(pluginEntryProblem(entry({ [key]: 7 })), "", key);
  }
});

test("the problem names the offending field", () => {
  assert.match(pluginEntryProblem(entry({ entrypoint: "" })), /entrypoint/);
});

test("only loadable, enabled and well-formed entries are activatable", () => {
  const list = [
    entry({ id: "yes" }),
    entry({ id: "off", enabled: false }),
    entry({ id: "broken", loadable: false, error: "manifest.json is not valid JSON" }),
    entry({ id: "malformed", entrypoint: "" }),
  ];
  assert.deepEqual(activatablePlugins(list).map((p) => p.id), ["yes"]);
});

test("activatablePlugins tolerates a missing or non-array payload", () => {
  // A bridge that answers 200 with something unexpected must not take the
  // panel down at boot.
  assert.deepEqual(activatablePlugins(undefined), []);
  assert.deepEqual(activatablePlugins({}), []);
});

test("activatable order is by id, so activation order is deterministic", () => {
  const list = [entry({ id: "zeta" }), entry({ id: "alpha" })];
  assert.deepEqual(activatablePlugins(list).map((p) => p.id), ["alpha", "zeta"]);
});

test("the entrypoint url is rooted at the plugin folder and cache-busted", () => {
  assert.equal(entrypointUrl(entry(), 0), "/plugins/artnet-out/main.mjs?v=1.0.0-0");
  assert.equal(entrypointUrl(entry(), 3), "/plugins/artnet-out/main.mjs?v=1.0.0-3");
});

test("a subfolder entrypoint keeps its path", () => {
  assert.equal(entrypointUrl(entry({ entrypoint: "src/main.mjs" }), 0),
    "/plugins/artnet-out/src/main.mjs?v=1.0.0-0");
});

test("the version is escaped, so it cannot inject query parameters", () => {
  assert.equal(entrypointUrl(entry({ version: "1&x=2" }), 0),
    "/plugins/artnet-out/main.mjs?v=1%26x%3D2-0");
});

test("a missing version still yields a usable url", () => {
  assert.equal(entrypointUrl(entry({ version: undefined }), 2),
    "/plugins/artnet-out/main.mjs?v=0-2");
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: FAIL, `Cannot find module … plugin_manifest.mjs`.

- [ ] **Step 3: Write the module**

Create `host/data/ui/plugin_manifest.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// What the panel needs from an /api/plugins entry. Pure: no fetch, no import.
//
// Validating the manifest itself is the host's job and only the host's: it
// already refused an unsupported api version, an id that does not match its
// folder and an entrypoint that could leave the folder, and it says why in
// `error`. What is checked here is the shape of the entry the panel is about to
// build a URL out of.

const nonEmptyString = (v) => typeof v === "string" && v.length > 0;

// "" when usable; otherwise a reason naming the field.
export function pluginEntryProblem(entry) {
  if (!entry || typeof entry !== "object") return "plugin entry is not an object";
  for (const key of ["id", "entrypoint"])
    if (!nonEmptyString(entry[key])) return "missing or non-string field: " + key;
  return "";
}

// Sorted by id: activation order must not depend on the order the host walked
// the directory in.
export function activatablePlugins(list) {
  if (!Array.isArray(list)) return [];
  return list
    .filter((e) => !pluginEntryProblem(e) && e.loadable === true && e.enabled === true)
    .sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
}

// `revision` rises on every reload. Without a changing URL, import() hands back
// the cached module and the CEF hands back the cached bytes, so editing a
// plugin would need an OBS restart to be seen.
export function entrypointUrl(entry, revision) {
  const version = typeof entry.version === "string" ? entry.version : "0";
  return "/plugins/" + entry.id + "/" + entry.entrypoint +
         "?v=" + encodeURIComponent(version) + "-" + revision;
}
```

- [ ] **Step 4: Run the tests to verify they pass**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: PASS. El total sube a 200 tests en 27 archivos.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/plugin_manifest.mjs host/data/ui/plugin_manifest.test.mjs
git commit -m "feat(plugins): decide which plugins activate and where their code is served from"
```

---

### Task 4: El error de un plugin entra en el Log

**Files:**
- Modify: `host/data/ui/log_buffer.mjs:10`
- Modify: `host/data/ui/log_buffer.test.mjs`
- Modify: `host/data/ui/strings.json` (familia `log_`, tras `log_show_modified_changed`)
- Modify: `host/data/ui/api.js`

**Interfaces:**
- Consumes: nada.
- Produces: el tipo de evento sintético `plugin_error`, reconocido por `logEntry` como severidad `error`; `getPlugins()` en `api.js`.

**Por qué el Log y no un toast:** el spec pone los errores de plugin en el Log con severidad `error` y el id del plugin delante, que es la infraestructura de s80. No se añade toast: `ctx.notice` es lo que un plugin usa **a propósito**, y convertir cada excepción interna en un toast pegajoso llenaría la pantalla en directo por culpa de un tercero. El plugin tampoco se desactiva solo (spec, sección Errores).

- [ ] **Step 1: Write the failing test**

Añadir a `host/data/ui/log_buffer.test.mjs`:

```js
test("a plugin error is logged with error severity", () => {
  const e = logEntry({ type: "plugin_error", message: "shot-log: activate failed" }, 1000);
  assert.equal(e.severity, "error");
  assert.equal(e.type, "plugin_error");
  assert.equal(e.message, "shot-log: activate failed");
  assert.equal(e.cueId, "");
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: FAIL, `severity` es `"info"`.

- [ ] **Step 3: Add the type**

En `host/data/ui/log_buffer.mjs:10`:

```js
const ERRORS = new Set(["cue_error", "cue_broken", "plugin_error"]);
```

- [ ] **Step 4: Run the tests to verify they pass**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: PASS. 201 tests en 27 archivos.

- [ ] **Step 5: Add the string and the fetch**

En `host/data/ui/strings.json`, tras `"log_show_modified_changed"`:

```json
  "log_plugin_error": "Plugin error",
```

En `host/data/ui/api.js`, junto a `getMidiPorts`:

```js
export async function getPlugins() {
  const res = await fetch("/api/plugins", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("plugins " + res.status);
  return res.json();   // [{id,name,version,author,description,entrypoint,loadable,error,enabled},…]
}
```

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/log_buffer.mjs host/data/ui/log_buffer.test.mjs host/data/ui/strings.json host/data/ui/api.js
git commit -m "feat(plugins): log plugin failures as errors and fetch the plugin list"
```

---

### Task 5: El contexto que recibe un plugin

**Files:**
- Create: `host/data/ui/plugin_api.js`

**Interfaces:**
- Consumes: `createRegistry` (Task 2, la instancia llega inyectada); `icon` de `/ui_icons.mjs`; `Dropdown` de `/dropdown.js`; `Modal` de `/modal.js`.
- Produces: `setStrings(S)`; `createContext(pluginId, deps) -> { ctx, dispose }`, con `deps = { registry, postCmd, getState, notice, onError }`.

**Impuro a propósito, y por eso `.js`:** importa Preact y componentes del panel, así que no entra en la suite de node. La lógica que sí es comprobable — el libro de registro — vive en `plugin_registry.mjs` (Task 2), que es donde está el test de que desactivar lo revierte todo.

**Qué NO entra en el contexto en esta fase, y por qué:** `ctx.capability` (fases 4 y 5), `ctx.store` (es la capacidad `store`, fase 4) y `ctx.declareTrigger`/`ctx.declareDestination` (fase 6). Poner ahora un stub que devuelva `undefined` haría que un plugin escrito contra él fallara de forma que no apunta a la causa; ausente, el `TypeError` dice exactamente qué falta.

- [ ] **Step 1: Write the module**

No hay test de node para este archivo: su verificación es la sonda de la Task 9. Create `host/data/ui/plugin_api.js`:

```js
// SPDX-License-Identifier: GPL-3.0
// The object a plugin receives in activate(). Everything registered through it
// is written to the ledger and undone by dispose(), so a plugin never has to
// clean up what it registered -- deactivate() is only for what it built itself.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";
import { Modal } from "/modal.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Where a view can be placed. Checked on registration so a typo fails at
// activate time with the slot named, instead of silently never being painted.
export const VIEW_SLOTS = ["sidebar", "bottom", "settings"];

export function createContext(pluginId, deps) {
  const { registry, postCmd, getState, notice, onError } = deps;
  const intervals = [];
  const domEvents = [];
  let eventSeq = 0;
  let disposed = false;

  const guard = (what, fn) => {
    if (disposed) throw new Error(what + " called after deactivate");
    return fn();
  };

  const ctx = {
    id: pluginId,

    // --- Contributions: all reverted by dispose() ---
    addCommand({ id, label, run }) {
      return guard("addCommand", () => {
        if (typeof run !== "function") throw new Error("addCommand needs a run function");
        return registry.add(pluginId, "command", id, { label, run });
      });
    },
    addView({ id, label, slot, render }) {
      return guard("addView", () => {
        if (!VIEW_SLOTS.includes(slot))
          throw new Error("unknown view slot: " + slot);
        if (typeof render !== "function") throw new Error("addView needs a render function");
        return registry.add(pluginId, "view", id, { label, slot, render });
      });
    },
    onEvent(handler) {
      return guard("onEvent", () => {
        if (typeof handler !== "function") throw new Error("onEvent needs a function");
        return registry.add(pluginId, "event", "evt#" + ++eventSeq, { handler });
      });
    },
    registerInterval(handle) {
      // Takes the handle setInterval returned, so the plugin keeps using the
      // platform timer it already knows and still gets it cleared on unload.
      intervals.push(handle);
      return handle;
    },
    registerDomEvent(target, type, fn, opts) {
      target.addEventListener(type, fn, opts);
      domEvents.push({ target, type, fn, opts });
    },

    // --- The show ---
    command(cmd, args) { return postCmd(cmd, args || {}); },
    show() { return getState().show; },

    // --- Panel surface ---
    notice(message, severity) { notice(message, severity || "info"); },
    ui: Object.freeze({ h, html, icon, Dropdown, Modal, strings: () => S }),
    report(message) { onError(pluginId, String(message)); },
  };

  function dispose() {
    disposed = true;
    for (const id of intervals) clearInterval(id);
    intervals.length = 0;
    for (const d of domEvents) d.target.removeEventListener(d.type, d.fn, d.opts);
    domEvents.length = 0;
    registry.removePlugin(pluginId);
  }

  return { ctx, dispose };
}
```

- [ ] **Step 2: Check it parses**

`plugin_api.js` no entra en la suite de node (importa de `/vendor/`), así que la comprobación de sintaxis se hace suelta, como en s81 con los 22 `.js` de componente:

Run: `cd host/data/ui` y `node --check plugin_api.js`
Expected: sin salida (ok).

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/plugin_api.js
git commit -m "feat(plugins): build the context object a plugin activates with"
```

---

### Task 6: El host de extensión

**Files:**
- Create: `host/data/ui/plugin_host.js`

**Interfaces:**
- Consumes: `createRegistry` (Task 2); `activatablePlugins`, `entrypointUrl`, `pluginEntryProblem` (Task 3); `createContext` (Task 5).
- Produces: `createPluginHost(deps) -> host`, con `deps = { registry, postCmd, getState, notice, onError }` y
  `host.setPlugins(list)`, `host.list()`, `host.entry(id)`, `await host.activate(id)`, `await host.deactivate(id)`, `await host.reload(id)`, `await host.activateEnabled()`, `host.dispatchEvent(ev)`, `host.active()`.

**Toda llamada a código de plugin va envuelta** (spec, sección Errores): importar, `activate`, `deactivate` y cada manejador de evento. Un throw se registra con el id del plugin delante y el panel sigue vivo. El plugin **no** se desactiva solo.

**El orden de `reload` importa:** desactivar, subir la revisión, reimportar. Al revés, un fallo al importar dejaría el plugin viejo activo y el nuevo a medias, y "recargar" sería a veces "duplicar".

- [ ] **Step 1: Write the module**

Create `host/data/ui/plugin_host.js`:

```js
// SPDX-License-Identifier: GPL-3.0
// Imports plugin code, runs its lifecycle and reverts everything it registered.
// Every call into plugin code is wrapped: a third party must not be able to
// take the panel down, and a plugin that throws stays enabled -- switching it
// off mid-show without being asked is worse than a broken widget.
import { activatablePlugins, entrypointUrl, pluginEntryProblem } from "/plugin_manifest.mjs";
import { createContext } from "/plugin_api.js";

export function createPluginHost(deps) {
  const { registry, onError } = deps;
  let entries = [];                 // last /api/plugins payload
  const active = new Map();         // id -> { dispose, module }
  const revisions = new Map();      // id -> import revision, rises on reload

  const report = (id, phase, err) =>
    onError(id, phase + ": " + (err && err.message ? err.message : String(err)));

  async function activate(id) {
    if (active.has(id)) return true;
    const entry = entries.find((e) => e.id === id);
    if (!entry) { onError(id, "not installed"); return false; }
    const problem = pluginEntryProblem(entry);
    if (problem) { onError(id, problem); return false; }
    if (!entry.loadable) { onError(id, entry.error || "not loadable"); return false; }

    const rev = revisions.get(id) || 0;
    let mod;
    try {
      mod = await import(entrypointUrl(entry, rev));
    } catch (e) { report(id, "import failed", e); return false; }

    if (typeof mod.activate !== "function") {
      onError(id, "entrypoint exports no activate function");
      return false;
    }
    const { ctx, dispose } = createContext(id, deps);
    try {
      await mod.activate(ctx);
    } catch (e) {
      // Roll back whatever it managed to register before throwing: a half
      // activated plugin with live contributions is worse than none.
      dispose();
      report(id, "activate failed", e);
      return false;
    }
    active.set(id, { dispose, module: mod });
    return true;
  }

  async function deactivate(id) {
    const rec = active.get(id);
    if (!rec) return false;
    active.delete(id);
    if (typeof rec.module.deactivate === "function") {
      try { await rec.module.deactivate(); }
      catch (e) { report(id, "deactivate failed", e); }
    }
    // Runs even when deactivate() threw: the ledger is the host's promise, not
    // the plugin's.
    rec.dispose();
    return true;
  }

  return {
    setPlugins(list) { entries = Array.isArray(list) ? list : []; },
    list() { return entries; },
    entry(id) { return entries.find((e) => e.id === id) || null; },
    active() { return Array.from(active.keys()); },
    activate,
    deactivate,
    async activateEnabled() {
      for (const e of activatablePlugins(entries)) await activate(e.id);
    },
    async reload(id) {
      await deactivate(id);
      revisions.set(id, (revisions.get(id) || 0) + 1);
      return activate(id);
    },
    dispatchEvent(ev) {
      for (const c of registry.byKind("event")) {
        try { c.value.handler(ev); }
        catch (e) { report(c.pluginId, "event handler failed", e); }
      }
    },
    contributions(kind) { return registry.byKind(kind); },
  };
}
```

- [ ] **Step 2: Check it parses**

Run: `cd host/data/ui` y `node --check plugin_host.js`
Expected: sin salida (ok).

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/plugin_host.js
git commit -m "feat(plugins): import, activate and revert plugins from the panel"
```

---

### Task 7: Cablearlo en el panel

**Files:**
- Modify: `host/data/ui/app.js:1-33` (imports), `:900-906` (`onEvent`), `:908-937` (`boot`)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: `setPluginEnabled(id, enabled)` y `reloadPlugin(id)` **exportadas** desde `app.js`; `pluginHost` como singleton del módulo.

**Por qué se exportan dos funciones desde `app.js`, que hoy no exporta nada:** son las que la pantalla de plugins de la fase 3 va a llamar, y son también por donde la sonda de la Task 9 acciona el ciclo de vida antes de que esa pantalla exista. `app.js` se carga como módulo, así que un `import("/app.js")` desde la sonda devuelve **la instancia ya cargada**, no una segunda copia: lo que la sonda acciona es el panel real.

**Orden en `boot`:** los plugins se activan **después** de `store.subscribe(draw)` y del primer `draw`, y **antes** de `connectEvents`. Después del primer draw porque un plugin que pinte algo necesita un panel montado; antes de la SSE porque un manejador registrado en `activate` no debe perderse los primeros eventos.

- [ ] **Step 1: Add the imports and the host instance**

En `host/data/ui/app.js`, junto a los demás imports:

```js
import { getPlugins } from "/api.js";
import { createRegistry } from "/plugin_registry.mjs";
import { createPluginHost } from "/plugin_host.js";
import { setStrings as setPluginApiStrings } from "/plugin_api.js";
```

`getPlugins` se añade a la lista que ya se importa de `/api.js` en `:4` en vez de en una línea nueva.

Y tras `const store = createStore();` (`:35`):

```js
const pluginRegistry = createRegistry();
// A plugin failure is a Log row, not a toast: ctx.notice is what a plugin says
// on purpose, and turning every internal throw into a sticky toast would fill
// the screen mid-show because of a third party.
const pluginHost = createPluginHost({
  registry: pluginRegistry,
  postCmd,
  getState: () => store.getState(),
  notice: (message, severity) => store.setNotice(message, severity),
  onError: (pluginId, message) => {
    console.error("plugin " + pluginId + ": " + message);
    store.appendLog({ type: "plugin_error", message: pluginId + ": " + message });
  },
});
```

- [ ] **Step 2: Refresh and drive the lifecycle**

Añadir, junto a las demás funciones de nivel superior de `app.js` (por ejemplo tras `saveNetworkPort`, `:65`):

```js
async function refreshPlugins() {
  try { pluginHost.setPlugins(await getPlugins()); }
  catch (e) { console.error("plugins", e); pluginHost.setPlugins([]); }
}

// Exported: the plugins screen (phase 3) drives the lifecycle through these.
export async function setPluginEnabled(id, enabled) {
  const r = await postCmd(enabled ? "enable_plugin" : "disable_plugin", { id });
  if (!r || !r.ok) { store.setNotice(S.plugin_toggle_failed, "error"); return false; }
  await refreshPlugins();
  const ok = enabled ? await pluginHost.activate(id) : await pluginHost.deactivate(id);
  draw(store.getState());
  return ok;
}

export async function reloadPlugin(id) {
  await postCmd("reload_plugin", { id });
  await refreshPlugins();
  const ok = await pluginHost.reload(id);
  draw(store.getState());
  return ok;
}
```

Y en `host/data/ui/strings.json`, junto a la familia de mensajes de red:

```json
  "plugin_toggle_failed": "Could not change the plugin",
```

- [ ] **Step 3: Fan events out to plugins**

En `onEvent` (`:900`), al final, después de que el store haya aplicado el evento. Se hace en las **tres** salidas de la función, así que se reescribe entera:

```js
function onEvent(ev) {
  store.appendLog(ev);   // before the early returns below: those two types are
                         // exactly what applyEvent never gets to see.
  if (ev.type === "show_loaded" || ev.type === "show_edited") { resync(); }
  else if (pendingEvents) { pendingEvents.push(ev); }
  else { store.applyEvent(ev); }
  // Plugins see every event, including the two the store never applies, and
  // including those buffered during a resync: a monitoring plugin that misses
  // events while the show reloads is a monitor with holes.
  pluginHost.dispatchEvent(ev);
}
```

- [ ] **Step 4: Activate at boot**

En `boot()`, tras `setSettingsStrings(S);` (`:922`):

```js
  setPluginApiStrings(S);
```

Y tras `draw(store.getState());` (`:931`), antes de `connectEvents`:

```js
  // After the first draw (a view needs a mounted panel) and before the event
  // stream (a handler registered in activate must not miss the first events).
  await refreshPlugins();
  await pluginHost.activateEnabled();
  draw(store.getState());
```

- [ ] **Step 5: Check it parses**

Run: `cd host/data/ui` y `node --check app.js`
Expected: sin salida (ok).

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(plugins): activate enabled plugins at boot and feed them events"
```

---

### Task 8: El dev_server sirve plugins, y dos plugins de fixture

**Files:**
- Create: `host/tools/fixtures/plugins/probe-plugin/manifest.json`
- Create: `host/tools/fixtures/plugins/probe-plugin/main.mjs`
- Create: `host/tools/fixtures/plugins/broken-plugin/manifest.json`
- Create: `host/tools/fixtures/plugins/broken-plugin/main.mjs`
- Modify: `host/tools/dev_server.py:30-38` (constantes), `:344-414` (`do_GET`), `:416-…` (`do_POST`)

**Interfaces:**
- Consumes: nada del panel.
- Produces: `GET /api/plugins`, `GET /plugins/<id>/<fichero>` y los comandos `enable_plugin`/`disable_plugin`/`reload_plugin` en el servidor de desarrollo.

**Por qué hay que extender el `dev_server` y no basta con el enlatado:** hoy solo muta el snapshot para `set_button`/`set_button_grid`; para todo lo demás responde `{"ok": true}` sin cambiar nada. Sin extenderlo, activar un plugin desde la sonda no cambiaría lo que `/api/plugins` devuelve y el refresco no se probaría offline. Es exactamente la trampa del fixture que falseó sondas en s78, s79, s80 y s81.

**Los fixtures escriben en `window`**, que sería inaceptable en un plugin de producto y es lo correcto aquí: son el instrumento de medida de la sonda. El plugin de referencia real llega en la fase 6.

- [ ] **Step 1: Write the fixture plugins**

Create `host/tools/fixtures/plugins/probe-plugin/manifest.json`:

```json
{
  "id": "probe-plugin",
  "name": "Probe plugin",
  "version": "1.0.0",
  "author": "spectra",
  "description": "Fixture used by the offline probe. Not a product plugin.",
  "entrypoint": "main.mjs",
  "api": 1,
  "min_spectra": "0.1.0"
}
```

Create `host/tools/fixtures/plugins/probe-plugin/main.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Fixture for the offline probe. It writes to window on purpose: those globals
// are the probe's instrument. A product plugin has no business doing this.
export function activate(ctx) {
  window.__probeActivations = (window.__probeActivations || 0) + 1;
  window.__probeTicks = 0;
  ctx.notice("probe plugin active", "info");
  ctx.addCommand({ id: "clear", label: "Clear", run: () => { window.__probeTicks = 0; } });
  ctx.addView({ id: "monitor", label: "Monitor", slot: "sidebar", render: () => null });
  ctx.onEvent((ev) => { window.__probeLastEvent = ev.type; });
  // Registered, so the host clears it: if deactivate left it running, the tick
  // count would keep rising after the plugin is off.
  ctx.registerInterval(setInterval(() => { window.__probeTicks++; }, 50));
}

export function deactivate() {
  window.__probeDeactivations = (window.__probeDeactivations || 0) + 1;
}
```

Create `host/tools/fixtures/plugins/broken-plugin/manifest.json`:

```json
{
  "id": "broken-plugin",
  "name": "Broken plugin",
  "version": "1.0.0",
  "author": "spectra",
  "description": "Throws in activate. Fixture used by the offline probe.",
  "entrypoint": "main.mjs",
  "api": 1,
  "min_spectra": "0.1.0"
}
```

Create `host/tools/fixtures/plugins/broken-plugin/main.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
export function activate(ctx) {
  ctx.addCommand({ id: "orphan", label: "Orphan", run: () => {} });
  throw new Error("boom");   // after registering, so the rollback is exercised
}
```

- [ ] **Step 2: Serve them from the dev server**

En `host/tools/dev_server.py`, junto a las constantes (`:30-38`):

```python
PLUGINS_DIR = os.path.join(os.path.dirname(__file__), "fixtures", "plugins")
# Mirrors what the bridge's plugins_json emits. `enabled` is mutated by the
# lifecycle commands below, like enabled_plugins in settings.json.
PLUGINS = [
    {"id": "broken-plugin", "name": "Broken plugin", "version": "1.0.0",
     "author": "spectra", "description": "Throws in activate.",
     "entrypoint": "main.mjs", "loadable": True, "error": "", "enabled": False},
    {"id": "probe-plugin", "name": "Probe plugin", "version": "1.0.0",
     "author": "spectra", "description": "Fixture used by the offline probe.",
     "entrypoint": "main.mjs", "loadable": True, "error": "", "enabled": False},
    {"id": "unloadable-plugin", "name": "unloadable-plugin", "version": "",
     "author": "", "description": "", "entrypoint": "",
     "loadable": False, "error": "manifest.json is not valid JSON", "enabled": False},
]
```

En `do_GET`, junto a las demás rutas `/api/` (antes del `else: super().do_GET()`):

```python
        elif self.path.startswith("/api/plugins"):
            with LOCK:
                self._json(copy.deepcopy(PLUGINS))
        elif self.path.startswith("/plugins/"):
            # Same shape as the bridge: files come from the plugin folder, and
            # nothing outside it is reachable.
            rel = self.path[len("/plugins/"):].split("?")[0]
            full = os.path.normpath(os.path.join(PLUGINS_DIR, rel))
            if not full.startswith(os.path.normpath(PLUGINS_DIR) + os.sep) \
               or not os.path.isfile(full):
                self.send_error(404); return
            with open(full, "rb") as f:
                body = f.read()
            self.send_response(200)
            self.send_header("Content-Type", self.EXT_MIME.get(
                os.path.splitext(full)[1], "application/octet-stream"))
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
```

En `do_POST`, dentro del `with LOCK:` y junto a los demás comandos:

```python
            elif cmd.get("cmd") in ("enable_plugin", "disable_plugin"):
                want = cmd.get("cmd") == "enable_plugin"
                resp = {"ok": False, "error": "unknown_plugin"}
                for p in PLUGINS:
                    if p["id"] == cmd.get("id"):
                        p["enabled"] = want
                        resp = {"ok": True}
                # No GENERATION bump: the plugin list is not show state, so it
                # must not ride on show_edited.
            elif cmd.get("cmd") == "reload_plugin":
                resp = {"ok": any(p["id"] == cmd.get("id") for p in PLUGINS)}
```

- [ ] **Step 3: Verify the server serves them**

Arrancar `python host/tools/dev_server.py` en segundo plano y comprobar de una vez:

Run:
```
curl -s http://127.0.0.1:8765/api/plugins
curl -s http://127.0.0.1:8765/plugins/probe-plugin/main.mjs
curl -s -o /dev/null -w "%{http_code}\n" http://127.0.0.1:8765/plugins/probe-plugin/../../dev_server.py
```
Expected: la lista con tres entradas; el fuente del fixture; `404`.

- [ ] **Step 4: Commit**

```bash
git add host/tools/fixtures/plugins host/tools/dev_server.py
git commit -m "test(plugins): serve a plugin list and plugin assets from the dev server"
```

---

### Task 9: Sonda CDP offline del ciclo de vida

**Files:**
- Create: `tools/debug/probe_plugin_host.py`

**Interfaces:**
- Consumes: `setPluginEnabled`, `reloadPlugin` (Task 7); los fixtures y las rutas del `dev_server` (Task 8).
- Produces: nada de código.

**Molde:** `tools/debug/probe_log.py` y `probe_focus_dropdown.py`. Se copian de ahí `wait_port`, `cdp`, `send`, `ev` y el arranque de Chrome; **no se reescriben de cero**.

**Trampas que ya están registradas y aplican aquí:** el valor de `Runtime.evaluate` llega en `msg.result.result.value` (doble anidamiento), con `awaitPromise:true` + `returnByValue:true`; ventana `--window-size 1400,1400`; y afirmar el **valor exacto**, nunca la mera presencia.

- [ ] **Step 1: Write the probe**

Create `tools/debug/probe_plugin_host.py`. Cabecera y helpers copiados de `probe_log.py`; el cuerpo de `main()`, tras esperar a que el panel pinte (`!!document.querySelector('.cuelist')`):

```python
    fails = []
    def check(name, got, want):
        ok = got == want
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})")
        if not ok:
            fails.append(name)

    # 1. Nothing is enabled at boot, so nothing activated.
    check("no plugin active at boot", ev(ws, "window.__probeActivations || 0"), 0)

    # 2. Enabling one runs activate: its notice is on screen and its interval ticks.
    ev(ws, "(async () => { const m = await import('/app.js');"
           "  return m.setPluginEnabled('probe-plugin', true); })()")
    check("activate ran once", ev(ws, "window.__probeActivations"), 1)
    check("its notice is showing",
          ev(ws, "document.querySelector('.notice .notice-text').textContent"),
          "probe plugin active")
    time.sleep(0.4)
    ticks_before = ev(ws, "window.__probeTicks")
    check("its interval is running", ticks_before > 0, True)

    # 3. Its event handler sees the SSE stream.
    time.sleep(0.8)
    check("it receives events", ev(ws, "window.__probeLastEvent"), "cue_progress")

    # 4. Disabling reverts everything: deactivate ran and the interval is cleared.
    ev(ws, "(async () => { const m = await import('/app.js');"
           "  return m.setPluginEnabled('probe-plugin', false); })()")
    check("deactivate ran", ev(ws, "window.__probeDeactivations"), 1)
    frozen = ev(ws, "window.__probeTicks")
    time.sleep(0.5)
    check("the registered interval is cleared", ev(ws, "window.__probeTicks"), frozen)

    # 5. A plugin that throws in activate is a log row, not a dead panel.
    ev(ws, "(async () => { const m = await import('/app.js');"
           "  return m.setPluginEnabled('broken-plugin', true); })()")
    check("the panel survived it", ev(ws, "!!document.querySelector('.cuelist')"), True)
    ev(ws, "document.querySelectorAll('.sidebar-tabs button')[2].click()")
    check("the failure is logged as an error, with the plugin named",
          ev(ws, "(() => { const r = document.querySelector('.log-row.error');"
                 "  return r ? r.querySelector('.log-what').textContent : ''; })()"),
          "broken-plugin: activate failed: boom")

    # 6. Reload re-imports with a fresh URL: activate ran a second time.
    ev(ws, "(async () => { const m = await import('/app.js');"
           "  await m.setPluginEnabled('probe-plugin', true);"
           "  return m.reloadPlugin('probe-plugin'); })()")
    check("reload activated it again", ev(ws, "window.__probeActivations"), 3)
    check("reload deactivated the old instance first",
          ev(ws, "window.__probeDeactivations"), 2)

    print("PROBE OK" if not fails else "PROBE FAILED: " + ", ".join(fails))
    sys.exit(1 if fails else 0)
```

**Lo que la sonda deliberadamente no comprueba**: que el libro de registro quede idéntico tras desactivar. El ledger no es alcanzable desde el navegador sin exportar más superficie de la que la fase necesita, y esa propiedad ya está cubierta por `plugin_registry.test.mjs` ("deactivating leaves the ledger identical to before activating"), que la afirma comparando estructuras. Lo que la sonda aporta y el test puro no puede es el efecto real: el intervalo parado y el panel vivo tras el fallo.

- [ ] **Step 2: Run it**

Arrancar `python host/tools/dev_server.py` y después, **sola**, sin encadenar con otras sondas:

Run: `python tools/debug/probe_plugin_host.py`
Expected: `PROBE OK`.

- [ ] **Step 3: Verify it fails against the previous code**

Retroceder **solo el cliente** al commit anterior a esta fase y volver a correrla:

Run:
```
git checkout db564ab -- host/data/ui
python tools/debug/probe_plugin_host.py
git checkout HEAD -- host/data/ui
```
Expected: `PROBE FAILED` ya en la aserción 2 (`import('/app.js')` no exporta `setPluginEnabled`). Si pasara en verde, la sonda no está comprobando lo que dice y hay que corregirla antes de seguir.

- [ ] **Step 4: Run the rest of the suite**

Run: `cd host/data/ui` y `node --test *.test.mjs`
Expected: PASS, 201 tests en 27 archivos.

Y una sonda ya existente, para descartar regresión del cableado de `app.js`, corrida sola:

Run: `python tools/debug/probe_log.py`
Expected: `PROBE OK`.

- [ ] **Step 5: Commit**

```bash
git add tools/debug/probe_plugin_host.py
git commit -m "test(plugins): probe the panel plugin lifecycle offline"
```

---

### Task 10: Verificación en vivo contra el CEF de OBS

**Files:** ninguno. Es verificación.

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: el resultado que se anota en `state.md`.

**Hay recompilación del dll**, al contrario que en las fases de UI: la Task 1 toca `plugin_manifest.cpp`.

- [ ] **Step 1: Build the plugin target**

Run:
```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila sin errores. Si `host/build-plugin` no está configurado, usar la línea de configuración de `state.md` → Build → Plugin OBS.

- [ ] **Step 2: Deploy**

Cerrar OBS (el dll queda bloqueado mientras corre). Copiar `host/build-plugin/RelWithDebInfo/spectra-obs.dll` a `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` y los archivos de `host/data/ui/` tocados en esta fase a `…\data\ui\`: `app.js`, `api.js`, `strings.json`, `log_buffer.mjs`, `plugin_registry.mjs`, `plugin_manifest.mjs`, `plugin_api.js`, `plugin_host.js`.

Los `.bak` que deja el deploy se **archivan** en `.archive/deploy-backups/2026-08-04-plugin-host/`, nunca se borran.

- [ ] **Step 3: Install the fixture plugin**

Copiar `host/tools/fixtures/plugins/probe-plugin/` a la carpeta `plugins/` bajo el directorio de configuración del módulo (la que la fase 1 crea al cargar; la verificación de s83 la localizó ahí).

- [ ] **Step 4: Verify**

Arrancar OBS con `--remote-debugging-port=9222` y `tools/debug/obs_netlisten.py` capturando excepciones a nivel de protocolo. Recargar el panel con `Page.reload{ignoreCache: true}` (el `http_response` del bridge no manda cabeceras de caché y el CEF puede correr JS viejo pese al redespliegue). Comprobar, por el mismo camino que la sonda:

1. `GET /api/plugins` lista `probe-plugin` con `loadable: true`, `enabled: false`.
2. `setPluginEnabled('probe-plugin', true)` → el toast aparece, `__probeActivations === 1`, y `settings.json` queda con `enabled_plugins: ["probe-plugin"]`.
3. Recargar el panel entero: el plugin **se reactiva solo** al arrancar, que es lo que `activateEnabled` promete y la sonda offline no cubre (allí el estado del servidor se reinicia).
4. `reloadPlugin('probe-plugin')` tras editar el `main.mjs` instalado (cambiar el texto del `notice`): el toast nuevo dice el texto nuevo. Esto es lo que prueba que el cache-busting funciona **contra el CEF**, que es donde el caché muerde.
5. `setPluginEnabled('probe-plugin', false)` → `__probeTicks` congelado y `enabled_plugins` vacío en `settings.json`.
6. Un manifiesto con `"entrypoint": "../../settings.json"` sale `loadable: false` con el motivo (Task 1), y el panel no intenta importarlo.
7. Cero excepciones en `obs_netlisten.py` durante todo el ciclo.

- [ ] **Step 5: Leave the machine clean**

Desactivar el plugin de prueba, borrar su carpeta, comprobar que `enabled_plugins` queda vacío y cerrar OBS limpiamente. Mismo cierre que en s83.

- [ ] **Step 6: Commit**

No hay código que commitear en esta task. Los resultados se anotan en `state.md` al cerrar la fase.

---

### Task 11: Documentar el contrato de plugin

**Files:**
- Create: `documentation/plugin-api.md`
- Modify: `documentation/control-api.md` (puntero cruzado desde la sección de comandos de plugin)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: nada de código.

**Por qué aquí y no en la fase 6:** `documentation/` es la carpeta pública y tracked, y el spec deja dicho que la mitad "bridge" del contrato ya está escrita (`control-api.md`, s76) y falta el host de extensión, "a documentar cuando exista". Existe al terminar esta fase. Es la misma regla que la Task 7 de la fase 1: se documenta en la fase que lo causa, porque en s80 aplazarlo tres planes costó revisar el manual entero a posteriori.

- [ ] **Step 1: Write the document**

`documentation/plugin-api.md`, en inglés, con la forma de las demás páginas de `documentation/`. Contenido, todo verificable contra el código de esta fase:

- **Where a plugin lives**: `plugins/<id>/` under the module config directory, beside `settings.json` and `logs/`. Uninstalling is deleting the folder.
- **`manifest.json`**: los ocho campos, cuáles son obligatorios (`id`, `name`, `version`, `entrypoint`, `api`), las reglas del `id` (minúsculas, dígitos y guiones) y del `entrypoint` (ruta relativa dentro de la carpeta, barras hacia delante, sin `..`), `api` = 1 y `min_spectra` contra la versión de la app.
- **Entrypoint**: ES module, sin cadena de build. `export function activate(ctx)` y `export function deactivate()` opcional.
- **Import Preact and htm from `/vendor/`**, con la razón: una copia propia da dos instancias y los hooks fallan de formas que no apuntan a la causa.
- **What `ctx` offers today**: `addCommand`, `addView` (slots `sidebar`/`bottom`/`settings`), `onEvent`, `registerInterval`, `registerDomEvent`, `command`, `show`, `notice`, `ui`, `report`. Con la regla de reversión automática: lo registrado por `ctx` lo deshace el host; `deactivate` es para lo que el plugin haya montado por su cuenta.
- **Namespacing**: toda contribución se dirige como `<pluginId>:<contributionId>`.
- **Errors**: una excepción se registra en el Log con severidad `error` y el id del plugin delante; el plugin **no se desactiva solo**.
- **Reloading**: `reload_plugin` desactiva, sube la revisión y reimporta con la URL cambiada.
- **Trust model**: un plugin corre con los privilegios del panel; el control es activarlo/desactivarlo. Puntero a `control-api.md` para la puerta de loopback.
- **Not available yet**, con la fase en que llega: capacidades (`ctx.capability`), almacén (`ctx.store`) y ejes declarativos (`ctx.declareTrigger`, `ctx.declareDestination`). Se dice explícitamente para que nadie escriba contra una superficie que aún no está.

- [ ] **Step 2: Cross-reference from the control API**

En `documentation/control-api.md`, en la fila de `enable_plugin`/`disable_plugin`/`reload_plugin`, añadir un puntero a `plugin-api.md` para el contrato del propio plugin.

- [ ] **Step 3: Verify the doc against the code**

Releer lo escrito comprobando **cada nombre** contra el código, no contra este plan: los métodos de `ctx` contra `plugin_api.js`, los slots contra `VIEW_SLOTS`, las reglas del manifiesto contra `plugin_manifest.cpp`, el formato del key contra `qualify`. El criterio del proyecto es que la documentación se verifica contra el código.

- [ ] **Step 4: Commit**

```bash
git add documentation/plugin-api.md documentation/control-api.md
git commit -m "docs: document the plugin manifest, lifecycle and context object"
```

---

## Al terminar la fase

- Anotar en `state.md` (History) qué se ejecutó, el resultado de la verificación en vivo de la Task 10 y los baselines nuevos (UI y host).
- Las correcciones al spec ya están marcadas (revisión **[s84]**); no hay nada que anotar allí al cerrar.
- La fase 3 (huecos de UI, pantalla de plugins y modo seguro) se planifica **después** de ejecutar esta, contra el árbol ya movido. Es la que consume `contributions("view")` y `contributions("command")`, que esta fase deja pobladas y sin pintar.
