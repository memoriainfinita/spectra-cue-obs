# Sistema de plugins — Fase 3: huecos de UI, pantalla de plugins y modo seguro

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** lo que un plugin registra se ve y se usa (pestaña de sidebar, pestaña del panel inferior, sección de configuración), hay una pantalla desde la que activarlo, desactivarlo y recargarlo, un panel se entera de lo que hace el otro, y existe una vía de arranque sin plugins cuando uno impide abrir la app.

**Architecture:** dos módulos puros nuevos (`panel_tabs.mjs` para la resolución de pestañas, ampliación de `settings_nav.mjs` y de `plugin_manifest.mjs`) que se testean con `node --test`; dos impuros (`plugin_view.js`, `plugins_screen.js`) que solo se verifican por sonda; el cableado en `sidebar.js`, `settings.js` y `app.js`. En C++ entra el transporte del evento `plugins_changed`, que obliga a recompilar el dll: una función pura nueva en `bridge_events` (testeable) y su difusión en `BridgeServer` (que no entra en el target de tests).

**Tech Stack:** ES modules en CEF (sin Node, sin cadena de build), Preact + htm desde `/vendor/`, `node --test` para los módulos puros, Catch2 para el C++, sondas CDP en Python.

**Spec:** `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`
**Fase anterior:** `docs/superpowers/plans/2026-08-04-spectra-plugins-phase2.md` (ejecutada, `9910132`…`5282d1f`)

## Global Constraints

- Cabecera `// SPDX-License-Identifier: GPL-3.0` en todo archivo nuevo (`# SPDX…` en los `.py`).
- Comentarios y código en inglés. Sin nombres de producto de terceros en comentarios de código.
- Todo texto visible sale de `strings.json`, nunca literal en un `.js`. Excepción única y explícita: el texto que aporta un plugin (el `label` de su vista o de su comando), que es suyo.
- Los módulos `.mjs` son puros: sin DOM, sin Preact, sin reloj propio. Los `.js` pueden ser impuros y **no** entran en la suite de node.
- Colores: variables de `styles.css`, nunca hex fijo. Es un TODO abierto del proyecto y esta fase no debe engordarlo.
- Tests de UI: `cd host/data/ui` + `node --test *.test.mjs`. Pasarle el directorio en vez del glob falla. Baseline al empezar la fase: **201 tests en 27 archivos**.
- Tests del host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, ejecutar `host\build\Debug\spectra-host-tests.exe`. CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`. Baseline: **1359 assertions en 339 test cases**.
- Los `TEST_CASE` del proyecto no llevan tags: filtrar por nombre entre comillas, nunca por `[tag]` (Catch2 responde "No test cases matched" y se lee como verde).
- Las sondas se corren **de una en una**: encadenarlas provoca carrera por el puerto `:9333` y falla con `URLError … 10061`, que no tiene nada que ver con el producto.
- Comprobación en negativo de la sonda nueva: retroceder **solo el código** (`git checkout 37ebc8e -- host/data/ui`), nunca `git stash` a secas, que se lleva la sonda junto al arreglo y pasa por vacío.
- Un control dentro de un `<details>` plegado está en el DOM pero no es enfocable: si la sonda afirma foco, desplegar antes y afirmar `document.activeElement`.

## Huecos detectados al planificar (gap-check contra `37ebc8e`)

Cinco cambian lo que hay que construir; tres se resuelven con lo que ya existe.

1. **`plugins_changed` no tiene por dónde salir.** Todo el camino SSE está tipado a `spectra::Event`: `sse_frame` (`bridge_events.cpp:8`) lo toma y `deliver_event` (`bridge_server.cpp:444`) lo difunde. `plugins_changed` no es un tipo del core y no debe serlo — es exactamente el argumento que el spec ya usa para `push_plugin_event`. De ahí las tasks 1 y 2, que dejan montado el transporte de JSON crudo sobre el que la fase 4 construirá `push_plugin_event`.
2. **No existe reconciliación, solo activación.** `activateEnabled()` (`plugin_host.js:71`) activa y nunca desactiva. Consumir `plugins_changed` exige una sincronización idempotente, porque el panel que pulsó recibe también su propio evento (task 5).
3. **El sidebar no tiene resolución de pestaña ninguna.** `sidebar.js:244` es un ternario encadenado cuyo `else` cae a "lists": una pestaña de plugin desaparecida se comportaría bien por accidente, no por diseño. `resolveBottomTab` sí existe pero decide con tres booleanos y necesita recibir la lista (task 3).
4. **`resolveSettingsSection` valida contra la constante** (`settings_nav.mjs:30`), así que una sección de plugin caería a "buses" al abrir el diálogo (task 4).
5. **El error boundary actual mataría el panel.** `draw` (`app.js:849`) captura y **vuelve a renderizar lo mismo**; con un throw determinista en la vista de un plugin, el segundo `render` lanza fuera del `try` y no queda panel. Verificado que el Preact de `/vendor/` exporta `Component` y trae `componentDidCatch` (task 6).

Se resuelven con lo existente, sin trabajo extra:

6. **`plugins_changed` entra en el Log** por `store.appendLog`, que no filtra tipos desconocidos. Es de baja frecuencia y operacionalmente relevante ("alguien activó X en la otra máquina"), así que se deja entrar con su string. No es el caso de `plugin_event` de la fase 4, que sí inundaría.
7. **`dev_server` ya tiene `_emit_event`** (dev-only, s80), pero su `enable_plugin` no emite nada. Se le enseña a emitir `plugins_changed` como el bridge: si no, la sonda probaría contra un fixture que no es lo que emite el producto (trampa de s81).
8. **La guarda de loopback ya cubre los tres comandos** (`bridge_routes.cpp:123-124`, con test). Esta fase solo tiene que reflejarlo en la UI, con el patrón `IS_LOCAL` que ya usa el puerto de red (`app.js:65`).

## Auditoría del propio plan (misma sesión, tras escribirlo)

Ocho comprobaciones contra el código; cinco cambiaron el plan y están ya aplicadas arriba.

1. **El plan dejaba el panel muerto durante cuatro tasks.** La task 3 retira `resolveBottomTab` de `layout.mjs` y `app.js:21` lo importa de allí: un import que no resuelve tira el módulo entero, así que desde la task 3 hasta la 8 no habría panel que sondear. La adaptación mínima de `app.js` se movió **dentro** de la task 3, con lista de plugins vacía; la task 8 solo la rellena.
2. **No existe la variable CSS `--error`** que el plan daba por buena. La paleta de `:root` (`styles.css:3-6`) es `--bg --panel --row --row-alt --text --dim --accent --running --broken --playhead --border --focus --paused`; el rojo de `.notice.error` y `.log-row.error` está escrito como hex y es parte del TODO abierto. Fijada `--broken`.
3. **Los dos componentes nuevos tienen `setStrings` y nadie los llamaba.** Sin la línea en `boot()`, `S.plugin_view_failed` es `undefined` y el aviso de vista rota sale **en blanco** — el fallo silencioso que ese componente existe para evitar. Añadido en las tasks 6 y 10.
4. **El `git stash` de la comprobación en negativo sobraba y habría fallado.** Todo lo que se retrocede está en `host/data/ui`; la sonda, los fixtures y el `dev_server` están fuera, y un `stash push` de la sonda sin trackear no la habría guardado. Retirado, con la advertencia de verificar `git status` limpio antes de retroceder.
5. **El `draw()` del consumo de `plugins_changed` parecía redundante y no lo es**: `store.applyEvent` termina en `default: return` (`store.js:169`), así que un tipo desconocido no llama a `notify()`. Anotado, porque quitarlo "por limpieza" sería un fallo difícil de ver (la pestaña aparecería en el siguiente repintado por otra causa, que puede no llegar).

Comprobado y correcto, sin cambio:

6. **Nadie más usa lo que se muda.** `resolveBottomTab` solo lo tocan `app.js`, `layout.mjs` y `layout.test.mjs`; `activateEnabled` solo `app.js:980` y su definición — **ninguna sonda lo llama**, así que renombrarlo no rompe la verificación existente. `settingsBlocks()` solo `settings.js:74` y sus tests. Los otros hits del grep son copias en `.archive/deploy-backups/`.
7. **`PENDING_EVENTS` se drena bajo `LOCK` en el hilo SSE** (`dev_server.py:410-416`) y `do_POST` ya escribe bajo ese mismo `LOCK`: el `append` de la task 11 es el patrón exacto de `_emit_event`, sin riesgo de bloqueo.
8. **Baselines verificadas ejecutando, no citadas**: UI **201/201 en 27 archivos** ahora mismo.

## Decisiones de diseño de esta fase

- **Las secciones de plugin van en un bloque propio del diálogo**, tercero tras Show y Application, no dentro de Application. El reparto actual es por persistencia (la obra frente a la instalación); una sección de un tercero no es ninguna de las dos, y su presencia aparece y desaparece con lo activado. Un bloque vacío no se pinta.
- **`plugins_changed` no lleva la lista.** Solo el tipo; el panel refresca por `/api/plugins`, que es la fuente única. Meter la lista en el evento sería un segundo camino para el mismo dato, y quedaría obsoleto en cuanto `plugins_json` gane un campo.
- **En modo seguro el interruptor sigue funcionando.** Desactivar al culpable es el único caso de uso del modo seguro; un modo seguro con la pantalla de solo lectura no sirve para nada. Lo que hace es persistir en `enabled_plugins` sin activar nada, y decirlo en pantalla.
- **El boundary no necesita versión en la `key`.** Recargar un plugin es desactivar + activar, y eso retira y vuelve a dar de alta sus contribuciones en el registro, así que el componente se desmonta y vuelve a montar con el estado de fallo limpio. Ninguna `key` compuesta.

---

### Task 1: Una trama SSE puede llevar JSON que no es un evento del core

**Files:**
- Modify: `host/include/spectra_host/bridge_events.h`
- Modify: `host/src/bridge_events.cpp`
- Test: `host/tests/test_bridge_events.cpp`

**Interfaces:**
- Consumes: nada.
- Produces: `sse_frame_json(const std::string& data, std::uint64_t id)`; `sse_frame(const Event&, id)` pasa a construirse encima.

**Por qué así:** la firma toma la carga ya serializada, no un `nlohmann::json`. `bridge_events.h` no incluye hoy nlohmann y lo incluyen varias unidades; meter el tipo en la cabecera por una función de una línea es coste de compilación a cambio de nada. Además deja explícito que el emisor decide la forma del objeto y esta función solo pone el sobre.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_bridge_events.cpp`:

El fichero tiene `using namespace spectra;` en la cabecera, así que los tipos van sin cualificar, como los tres `TEST_CASE` que ya hay:

```cpp
TEST_CASE("sse_frame_json wraps an arbitrary payload with its id") {
    std::string f = sse_frame_json("{\"type\":\"plugins_changed\"}", 12);
    REQUIRE(f == "id: 12\ndata: {\"type\":\"plugins_changed\"}\n\n");
}

TEST_CASE("sse_frame builds on sse_frame_json") {
    // The event frame must keep the exact shape the panel already parses: same
    // envelope, same id line, whatever the internals are refactored into.
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = "c1";
    std::string f = sse_frame(e, 4);
    REQUIRE(f.rfind("id: 4\ndata: {", 0) == 0);
    REQUIRE(f.substr(f.size() - 2) == "\n\n");
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL al compilar, `sse_frame_json` no declarada.

- [ ] **Step 3: Declare it**

En `host/include/spectra_host/bridge_events.h`, sobre `sse_frame`:

```cpp
// The SSE envelope, given an already serialized payload. The core's Event is
// not the only thing that travels this stream: the plugin system pushes frames
// the core neither produces nor understands, and widening spectra::Event to
// carry them would put panel concerns inside the engine's vocabulary.
std::string sse_frame_json(const std::string& data, std::uint64_t id);
```

- [ ] **Step 4: Implement**

En `host/src/bridge_events.cpp`:

```cpp
std::string sse_frame_json(const std::string& data, std::uint64_t id) {
    return "id: " + std::to_string(id) + "\ndata: " + data + "\n\n";
}
```

Y `sse_frame` termina con `return sse_frame_json(j.dump(), id);`.

- [ ] **Step 5: Run the test to verify it passes**

Run: `host\build\Debug\spectra-host-tests.exe "sse_frame*"`
Expected: PASS, incluidos los tres `TEST_CASE` que ya había sobre `sse_frame`.

- [ ] **Step 6: Full suite**

Run: `host\build\Debug\spectra-host-tests.exe`
Expected: 339 test cases + los 2 nuevos, cero fallos.

- [ ] **Step 7: Commit**

`feat(bridge): put an SSE frame around an arbitrary payload`

---

### Task 2: El host avisa a todos los paneles de un cambio de plugins

**Files:**
- Modify: `host/src/bridge_server.h`
- Modify: `host/src/bridge_server.cpp`

**Interfaces:**
- Consumes: `sse_frame_json` (task 1).
- Produces: `BridgeServer::broadcast_json(const std::string&)`, y la emisión de `{"type":"plugins_changed"}` tras un `enable_plugin`/`disable_plugin`/`reload_plugin` que devolvió `ok`.

**Cobertura, dicha de frente:** `bridge_server.cpp` solo entra en el target con Qt, así que **esta task no tiene test automático**, igual que la Task 6 de la fase 1. Lo que la verifica es el smoke en vivo con dos paneles, y la parte que sí es testeable (el sobre) ya quedó cubierta en la task 1. No inventar un test que no ejercite nada.

**Detalle que importa:** `handle()` corre en el hilo Qt (los sockets son de Qt y `deliver_event` ya salta a ese hilo desde el bus), así que emitir desde el bloque de comandos de ciclo de vida no necesita marshalar. `broadcast_json` sí comparte `next_event_id_` con `deliver_event`: dos numeraciones sobre el mismo stream serían ids repetidos hacia el mismo cliente.

- [ ] **Step 1: Extraer la difusión**

Dos funciones con papeles distintos, para que no queden dos nombres casi iguales: `write_frame` recibe la **trama ya montada** y la escribe a todo cliente vivo podando los muertos (es el cuerpo actual de `deliver_event` a partir del `sse_frame`); `broadcast_json` recibe la **carga** y es la que usará también la fase 4.

En `bridge_server.h`, junto a `deliver_event`:

```cpp
    void deliver_event(const spectra::Event& e);   // runs on the Qt thread
    // Writes one ready-made frame to every live SSE client, dropping the dead
    // ones. Qt thread only.
    void write_frame(const std::string& frame);
    // Same, given a payload that is not a core event. Shares next_event_id_
    // with deliver_event: two counters on one stream would hand the same id to
    // a client twice.
    void broadcast_json(const std::string& data);
```

En `bridge_server.cpp`:

```cpp
void BridgeServer::deliver_event(const spectra::Event& e) {
    if (!throttle_.allow(e)) return;
    if (sse_clients_.empty()) { ++next_event_id_; return; }  // no client: drop (spec)
    write_frame(sse_frame(e, next_event_id_++));
}

void BridgeServer::broadcast_json(const std::string& data) {
    if (sse_clients_.empty()) { ++next_event_id_; return; }
    write_frame(sse_frame_json(data, next_event_id_++));
}
```

- [ ] **Step 2: Emitir tras el ciclo de vida**

En el bloque de `bridge_server.cpp:222`:

```cpp
        if (cmd == "enable_plugin" || cmd == "disable_plugin" || cmd == "reload_plugin") {
            const std::string id = body.value("id", std::string());
            bool ok = plugin_enabler_ && plugin_enabler_(cmd, id);
            // Every panel has to hear this, not just the one that asked: the
            // enabled list belongs to the machine, so a second panel would keep
            // running a plugin that is already off. The payload carries no list
            // on purpose -- /api/plugins is the single source and would drift.
            if (ok) broadcast_json("{\"type\":\"plugins_changed\"}");
            respond(QPointer<QTcpSocket>(sock), {ok, ok ? std::string() : "unknown_plugin"});
            return;
        }
```

- [ ] **Step 3: Compilar el dll**

Run:
```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila. (Configuración del target en `state.md` → Build → Plugin OBS.)

- [ ] **Step 4: La suite del host sigue verde**

Run: `cmake --build host/build --config Debug` y `host\build\Debug\spectra-host-tests.exe`
Expected: sin cambios respecto a la task 1.

- [ ] **Step 5: Commit**

`feat(plugins): tell every panel when the enabled list changes`

---

### Task 3: Resolución pura de las pestañas de sidebar y panel inferior

**Files:**
- Create: `host/data/ui/panel_tabs.mjs`
- Create: `host/data/ui/panel_tabs.test.mjs`
- Modify: `host/data/ui/layout.mjs` (sale `resolveBottomTab`)
- Modify: `host/data/ui/layout.test.mjs` (salen sus tests)

**Interfaces:**
- Consumes: nada.
- Produces: `bottomTabIds({timeline, waveform, warp}, pluginKeys)`, `resolveBottomTab(chosen, ids)`, `sidebarTabIds(pluginKeys)`, `resolveSidebarTab(chosen, ids)`.

**Por qué se muda `resolveBottomTab`:** el gemelo del sidebar no tiene sitio en `layout.mjs`, que es persistencia y clamps de tamaños. Tenerlos separados dejaría dos reglas de "qué pestaña se ve" en dos ficheros distintos, y la del sidebar no existe hoy más que como efecto lateral de un ternario. Se mudan las dos al mismo módulo, que es el punto.

- [ ] **Step 1: Write the failing test**

Crear `host/data/ui/panel_tabs.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { bottomTabIds, resolveBottomTab, sidebarTabIds, resolveSidebarTab } from "./panel_tabs.mjs";

test("bottom tabs: inspector always, the contextual ones only when available", () => {
  assert.deepEqual(bottomTabIds({}, []), ["inspector"]);
  assert.deepEqual(bottomTabIds({ timeline: true, waveform: true, warp: true }, []),
    ["inspector", "timeline", "waveform", "warp"]);
  assert.deepEqual(bottomTabIds({ waveform: true }, []), ["inspector", "waveform"]);
});

test("bottom tabs: plugin tabs come last and keep their given order", () => {
  assert.deepEqual(bottomTabIds({ timeline: true }, ["p:b", "q:a"]),
    ["inspector", "timeline", "p:b", "q:a"]);
});

test("sidebar tabs: the three fixed ones, then the plugins", () => {
  assert.deepEqual(sidebarTabIds([]), ["lists", "active", "log"]);
  assert.deepEqual(sidebarTabIds(["p:mon"]), ["lists", "active", "log", "p:mon"]);
});

test("a chosen tab is honoured when it is available", () => {
  assert.equal(resolveBottomTab("waveform", ["inspector", "waveform"]), "waveform");
  assert.equal(resolveBottomTab("p:x", ["inspector", "p:x"]), "p:x");
  assert.equal(resolveSidebarTab("log", ["lists", "active", "log"]), "log");
  assert.equal(resolveSidebarTab("p:x", ["lists", "active", "log", "p:x"]), "p:x");
});

test("a tab that is no longer there falls back to the fixed default", () => {
  // This is the deactivation case: the plugin whose tab was open is switched
  // off mid-show and the panel must land somewhere, not paint an empty body.
  assert.equal(resolveBottomTab("p:x", ["inspector"]), "inspector");
  assert.equal(resolveSidebarTab("p:x", ["lists", "active", "log"]), "lists");
  assert.equal(resolveBottomTab("timeline", ["inspector"]), "inspector");
});

test("garbage in, default out", () => {
  assert.equal(resolveBottomTab(undefined, ["inspector"]), "inspector");
  assert.equal(resolveBottomTab("inspector", null), "inspector");
  assert.equal(resolveSidebarTab(null, null), "lists");
  assert.deepEqual(bottomTabIds(null, null), ["inspector"]);
  assert.deepEqual(sidebarTabIds(null), ["lists", "active", "log"]);
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui && node --test panel_tabs.test.mjs`
Expected: FAIL, no existe `./panel_tabs.mjs`.

- [ ] **Step 3: Implement**

Crear `host/data/ui/panel_tabs.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Which tabs exist and which one is showing, for the sidebar and for the bottom
// panel. Pure: no DOM, no Preact.
//
// Both lists are now "the fixed ones plus whatever plugins registered", and both
// need the same fallback: a plugin can be switched off while its tab is the one
// on screen, from this panel or from another one, and the answer cannot be an
// empty body. Keeping the pair here rather than one in layout.mjs and the other
// inlined in sidebar.js is the point of the module.

export const BOTTOM_DEFAULT = "inspector";
export const SIDEBAR_DEFAULT = "lists";

const list = (v) => (Array.isArray(v) ? v : []);

// caps: { timeline, waveform, warp } -- context the selected cue does or does
// not give. pluginKeys: qualified contribution keys, in registry order.
export function bottomTabIds(caps, pluginKeys) {
  const c = caps && typeof caps === "object" ? caps : {};
  const ids = [BOTTOM_DEFAULT];
  if (c.timeline) ids.push("timeline");
  if (c.waveform) ids.push("waveform");
  if (c.warp) ids.push("warp");
  return ids.concat(list(pluginKeys));
}

export function sidebarTabIds(pluginKeys) {
  return [SIDEBAR_DEFAULT, "active", "log"].concat(list(pluginKeys));
}

export function resolveBottomTab(chosen, ids) {
  return list(ids).includes(chosen) ? chosen : BOTTOM_DEFAULT;
}

export function resolveSidebarTab(chosen, ids) {
  return list(ids).includes(chosen) ? chosen : SIDEBAR_DEFAULT;
}
```

- [ ] **Step 4: Retirar la versión vieja**

Borrar `resolveBottomTab` de `layout.mjs` (líneas 73-82, con su comentario) y sus seis tests de `layout.test.mjs`, incluido el import. **No** dejar un reexport de compatibilidad: dos nombres para la misma regla es justo lo que esta task quita.

- [ ] **Step 5: Dejar `app.js` funcionando en la misma task**

Sin esto el panel **no arranca** desde aquí hasta la task 8: `app.js:21` importa `resolveBottomTab` de `/layout.mjs`, que ya no lo exporta, y un import que no resuelve tira el módulo entero. Cuatro tasks con el panel muerto son cuatro tasks sin poder correr una sonda, así que la adaptación mínima va aquí y la task 8 solo añade las pestañas de plugin.

En `app.js`, quitar `resolveBottomTab` del import de `/layout.mjs` y añadir:

```js
import { bottomTabIds, resolveBottomTab } from "/panel_tabs.mjs";
```

Y en `BottomPanel`, sustituir la línea 748 por:

```js
  const ids = bottomTabIds({ timeline: canTimeline, waveform: canWaveform, warp: canWarp }, []);
  const tab = resolveBottomTab(uiState.bottomTab, ids);
```

La lista de plugins va vacía a propósito: la rellena la task 8, que es la que sabe pintarlas.

- [ ] **Step 6: Run the tests to verify they pass**

Run: `cd host/data/ui && node --test *.test.mjs` y `node --check app.js`
Expected: `panel_tabs.test.mjs` en verde; `layout.test.mjs` en verde con 6 tests menos.

Run: `python tools/debug/probe_inspector_bottom.py`
Expected: PROBE OK. Es la sonda que cubre la resolución de pestañas de antes de esta fase, y aquí demuestra que la mudanza no cambió el comportamiento.

- [ ] **Step 7: Commit**

`refactor(ui): move tab resolution into a module of its own`

---

### Task 4: El diálogo de configuración admite secciones de plugin

**Files:**
- Modify: `host/data/ui/settings_nav.mjs`
- Modify: `host/data/ui/settings_nav.test.mjs`

**Interfaces:**
- Consumes: nada.
- Produces: la sección fija `plugins`; `settingsBlocks(pluginSections)` y `resolveSettingsSection(chosen, pluginSections)`.

**Forma de `pluginSections`:** `[{ id, label }]`, donde `id` es la clave cualificada (`<plugin>:<vista>`) y `label` el texto que dio el plugin. No llevan `stringKey`: su texto es suyo y no está en `strings.json`. El render tiene que aceptar las dos formas, y por eso el test lo fija.

- [ ] **Step 1: Write the failing test**

Añadir a `host/data/ui/settings_nav.test.mjs`:

```js
test("the plugins screen is an application section, after network", () => {
  const app = SETTINGS_SECTIONS.filter((s) => s.block === "application").map((s) => s.id);
  assert.deepEqual(app, ["network", "plugins"]);
});

test("plugin sections get a block of their own, last", () => {
  const blocks = settingsBlocks([{ id: "p:setup", label: "Setup" }]);
  assert.deepEqual(blocks.map((b) => b.block), ["show", "application", "plugins"]);
  assert.deepEqual(blocks[2].sections, [{ id: "p:setup", label: "Setup", block: "plugins" }]);
});

test("with no plugin sections the block is not there at all", () => {
  // An empty labelled block reads as something broken, not as something absent.
  assert.deepEqual(settingsBlocks([]).map((b) => b.block), ["show", "application"]);
  assert.deepEqual(settingsBlocks().map((b) => b.block), ["show", "application"]);
});

test("a plugin section can be the selected one", () => {
  const secs = [{ id: "p:setup", label: "Setup" }];
  assert.equal(resolveSettingsSection("p:setup", secs), "p:setup");
  assert.equal(resolveSettingsSection("plugins", secs), "plugins");
});

test("a plugin section that is gone falls back to the first section", () => {
  // The deactivation case: its panel must not stay selected and empty.
  assert.equal(resolveSettingsSection("p:setup", []), "buses");
  assert.equal(resolveSettingsSection("p:setup"), "buses");
});
```

Y actualizar el test existente `"every section declares a block and a string key"` para que el bloque válido incluya `plugins`… **no**: ese test recorre `SETTINGS_SECTIONS`, que solo tiene fijas, y `plugins` es fija con `stringKey`. Se queda como está, y así sigue afirmando que toda sección **fija** tiene su clave de string.

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui && node --test settings_nav.test.mjs`
Expected: FAIL en los cinco nuevos.

- [ ] **Step 3: Implement**

En `settings_nav.mjs`:

```js
export const SETTINGS_SECTIONS = [
  …
  { id: "network", block: "application", stringKey: "network" },
  { id: "plugins", block: "application", stringKey: "tab_plugins" },
];

// Plugin sections do not join the two blocks above: those are split by where
// they persist (the show file vs this installation), and a third party's screen
// is neither. It is also the only block whose contents come and go while the
// app is running.
const BLOCK_ORDER = ["show", "application"];

export function settingsBlocks(pluginSections) {
  const extra = Array.isArray(pluginSections) ? pluginSections : [];
  const blocks = BLOCK_ORDER.map((block) => ({
    block,
    sections: SETTINGS_SECTIONS.filter((s) => s.block === block),
  }));
  if (extra.length)
    blocks.push({ block: "plugins",
                  sections: extra.map((s) => ({ ...s, block: "plugins" })) });
  return blocks;
}

export function resolveSettingsSection(chosen, pluginSections) {
  const extra = Array.isArray(pluginSections) ? pluginSections : [];
  const known = SETTINGS_SECTIONS.some((s) => s.id === chosen) ||
                extra.some((s) => s.id === chosen);
  return known ? chosen : SETTINGS_SECTIONS[0].id;
}
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: verde. Las llamadas de `settings.js` sin argumento siguen valiendo (bloque de plugins ausente), así que nada se rompe hasta que la task 9 las cablee.

- [ ] **Step 5: Commit**

`feat(plugins): let plugin views take a settings block of their own`

---

### Task 5: Sincronizar con la lista de activados, y no activar en modo seguro

**Files:**
- Modify: `host/data/ui/plugin_manifest.mjs`
- Modify: `host/data/ui/plugin_manifest.test.mjs`
- Modify: `host/data/ui/plugin_host.js`

**Interfaces:**
- Consumes: `activatablePlugins` (fase 2).
- Produces: `pluginsToSync(entries, activeIds, safeMode)` (puro); `host.syncEnabled()`, `host.safeMode` (impuro).

**El problema, concreto:** hoy solo hay `activateEnabled()`, que activa lo que toca y **nunca desactiva**. Con `plugins_changed` un panel tiene que poder ir del estado que tiene al que dice la lista, en los dos sentidos, y hacerlo repetidas veces sin efecto acumulado: el panel que pulsó el interruptor recibe su propio evento y volverá a sincronizar sobre un estado que ya es el bueno.

- [ ] **Step 1: Write the failing test**

Añadir a `host/data/ui/plugin_manifest.test.mjs`:

```js
test("pluginsToSync: activates the enabled ones that are not running", () => {
  const entries = [
    { id: "a", entrypoint: "m.mjs", loadable: true, enabled: true },
    { id: "b", entrypoint: "m.mjs", loadable: true, enabled: false },
  ];
  assert.deepEqual(pluginsToSync(entries, [], false), { activate: ["a"], deactivate: [] });
});

test("pluginsToSync: deactivates what is running and no longer enabled", () => {
  const entries = [{ id: "a", entrypoint: "m.mjs", loadable: true, enabled: false }];
  assert.deepEqual(pluginsToSync(entries, ["a"], false), { activate: [], deactivate: ["a"] });
});

test("pluginsToSync: deactivates what is running and is no longer installed", () => {
  // The folder was deleted between scans; without this the panel would keep
  // running code that is not there any more and claim it is enabled.
  assert.deepEqual(pluginsToSync([], ["ghost"], false), { activate: [], deactivate: ["ghost"] });
});

test("pluginsToSync: nothing to do when both sides already agree", () => {
  const entries = [{ id: "a", entrypoint: "m.mjs", loadable: true, enabled: true }];
  assert.deepEqual(pluginsToSync(entries, ["a"], false), { activate: [], deactivate: [] });
});

test("pluginsToSync: safe mode activates nothing and stops what is running", () => {
  const entries = [{ id: "a", entrypoint: "m.mjs", loadable: true, enabled: true }];
  assert.deepEqual(pluginsToSync(entries, ["a"], true), { activate: [], deactivate: ["a"] });
  assert.deepEqual(pluginsToSync(entries, [], true), { activate: [], deactivate: [] });
});

test("pluginsToSync: a broken plugin is never activated even if enabled", () => {
  const entries = [{ id: "a", entrypoint: "m.mjs", loadable: false, error: "bad", enabled: true }];
  assert.deepEqual(pluginsToSync(entries, [], false), { activate: [], deactivate: [] });
});
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cd host/data/ui && node --test plugin_manifest.test.mjs`
Expected: FAIL, `pluginsToSync` no exportada.

- [ ] **Step 3: Implement the pure half**

En `plugin_manifest.mjs`, tras `activatablePlugins`:

```js
// The difference between what is running and what should be. Returned as two
// lists rather than applied here so the arithmetic is testable without a
// browser, and so calling it twice in a row is a no-op: the panel that pressed
// the switch also receives the plugins_changed it caused.
export function pluginsToSync(entries, activeIds, safeMode) {
  const active = Array.isArray(activeIds) ? activeIds : [];
  const want = safeMode ? [] : activatablePlugins(entries).map((e) => e.id);
  return {
    activate: want.filter((id) => !active.includes(id)),
    deactivate: active.filter((id) => !want.includes(id)),
  };
}
```

- [ ] **Step 4: Wire it into the host**

En `plugin_host.js`:

- `createPluginHost(deps)` lee `const safeMode = deps.safeMode === true;` y lo expone como `isSafeMode()`.
- `activate(id)` sale al principio si `safeMode`:

```js
    if (safeMode) return false;   // no error row: safe mode is a state the
                                  // plugins screen already announces, not a
                                  // failure of this plugin
```

- `activateEnabled()` se sustituye por `syncEnabled()`:

```js
    async syncEnabled() {
      const plan = pluginsToSync(entries, Array.from(active.keys()), safeMode);
      for (const id of plan.deactivate) await deactivate(id);
      for (const id of plan.activate) await activate(id);
      return plan;
    },
```

Orden: primero desactivar. Si un plugin se recarga por sustitución de carpeta, activar antes dejaría dos instancias vivas un instante y sus intervalos solapados.

En `app.js`, `boot()` pasa `await pluginHost.syncEnabled();` donde llamaba a `activateEnabled()`, y `createPluginHost` recibe `safeMode`:

```js
// Safe mode: a plugin that breaks the panel would otherwise leave no way in,
// because it is activated during boot. URL parameter only, deliberately: it
// does not survive a reload, so nobody has to remember to clear it.
const SAFE_MODE = new URLSearchParams(location.search).has("safe");
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: verde, 6 tests más.

- [ ] **Step 6: Commit**

`feat(plugins): reconcile the panel with the enabled list, and skip it in safe mode`

---

### Task 6: Una vista de plugin que revienta no se lleva el panel

**Files:**
- Create: `host/data/ui/plugin_view.js`
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `Component` de `/vendor/preact.mjs`.
- Produces: `<PluginView contribution=${c} st=${st} onError=${fn} />`.

**El defecto que evita:** `draw` (`app.js:849`) captura el throw y **vuelve a renderizar lo mismo**. Con un fallo determinista, el segundo `render` lanza fuera del `try` y no queda panel: la propia red de seguridad se convierte en el fallo. El spec lo pide explícito ("un throw en render no puede desmontar la raíz por culpa de un tercero").

**Los dos caminos, que son distintos:** un throw en la llamada `contribution.value.render(...)` ocurre dentro de nuestro `render` y **no** lo ve el `componentDidCatch` propio (Preact busca el boundary hacia arriba desde el que falló). Un throw dentro de un componente que la vista devolvió sí lo ve. Hacen falta los dos mecanismos, y por eso el fixture de la sonda ejercita los dos.

- [ ] **Step 1: Implement**

Crear `host/data/ui/plugin_view.js`:

```js
// SPDX-License-Identifier: GPL-3.0
// A boundary around one plugin view. Without it a third party's render error
// takes the whole panel down: app.js catches, remounts the same tree, and the
// second render throws outside the try.
//
// Two paths, both real: calling the plugin's render function throws here, in
// this component (componentDidCatch would not see that -- Preact looks for a
// boundary above the component that failed), while anything the returned tree
// throws while mounting does reach componentDidCatch.
//
// No state is kept across activations on purpose: reloading a plugin removes
// and re-adds its contributions, so this component unmounts and comes back
// clean.
import { h, Component } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

export class PluginView extends Component {
  componentDidCatch(err) { this.fail(err); }

  fail(err) {
    const message = (err && err.message) || String(err);
    this.setState({ failed: message });
    if (this.props.onError) this.props.onError(this.props.contribution.pluginId, message);
  }

  render() {
    if (this.state.failed)
      return html`<div class="plugin-failed">
        <div class="plugin-failed-title">${S.plugin_view_failed}</div>
        <div class="plugin-failed-why">${this.state.failed}</div>
      </div>`;
    try {
      return this.props.contribution.value.render({ st: this.props.st });
    } catch (e) {
      this.fail(e);
      return html`<div class="plugin-failed">
        <div class="plugin-failed-title">${S.plugin_view_failed}</div>
      </div>`;
    }
  }
}
```

Nota: `this.fail` dentro de `render` llama a `setState` durante el render. Preact lo tolera (encola), y el valor devuelto en esa misma pasada ya es el aviso, así que la pantalla es correcta con o sin repintado. Si en el smoke apareciera un bucle de repintado, mover el `setState` a un `queueMicrotask` — pero **no** hacerlo preventivamente: sería complicar por una hipótesis.

- [ ] **Step 2: Strings**

En `strings.json`: `"plugin_view_failed": "This plugin view failed"`.

- [ ] **Step 3: Estilos**

`styles.css` **no tiene una variable `--error`**: las de la paleta son `--bg --panel --row --row-alt --text --dim --accent --running --broken --playhead --border --focus --paused` (`:root`, líneas 3-6). El rojo de error se escribió como hex en `.notice.error` y `.log-row.error`, que es parte del TODO abierto de hexes fijos. La variable correcta aquí es **`--broken`**, que es exactamente "esto está roto":

```css
.plugin-failed { padding: 12px; color: var(--dim); }
.plugin-failed-title { color: var(--broken); margin-bottom: 4px; }
.plugin-failed-why { font-family: monospace; font-size: 11px; }
```

Ni un hex nuevo: el TODO de hexes ya tiene 15 reglas y esta fase no le añade ninguna.

- [ ] **Step 4: Cablear las cadenas**

`plugin_view.js` tiene su propio `setStrings`, y sin llamarlo `S.plugin_view_failed` es `undefined` y el aviso sale **vacío** — que es justo el fallo silencioso que este componente existe para evitar. En `boot()` (`app.js:953-967`), junto al resto del reparto:

```js
  setPluginViewStrings(S);
```

con su import en la cabecera, siguiendo el patrón de los otros trece `setXStrings`.

- [ ] **Step 5: Verify**

Run: `cd host/data/ui && node --check plugin_view.js app.js`
Expected: sin salida. (Los `.js` no entran en la suite de node; la verificación real es la sonda de la task 12.)

- [ ] **Step 6: Commit**

`feat(plugins): isolate a plugin view that throws`

---

### Task 7: El sidebar pinta las pestañas de los plugins

**Files:**
- Modify: `host/data/ui/sidebar.js`
- Modify: `host/data/ui/app.js`

**Interfaces:**
- Consumes: `sidebarTabIds`/`resolveSidebarTab` (task 3), `PluginView` (task 6).
- Produces: `<Sidebar … pluginViews=${[…]} onPluginError=${fn} />`.

- [ ] **Step 1: Implement**

`Sidebar` recibe `pluginViews` (contribuciones de `kind: "view"` con `slot === "sidebar"`, en orden de registro) y:

```js
  const ids = sidebarTabIds(pluginViews.map((c) => c.key));
  const cur = resolveSidebarTab(tab, ids);
```

La fila de pestañas añade un botón por vista, con `title` además del texto porque el nombre lo pone un tercero y puede no caber:

```js
      ${pluginViews.map((c) => html`<button key=${c.key}
        class=${cur === c.key ? "active" : ""} title=${c.value.label || c.localId}
        onClick=${() => setTab(c.key)}>${c.value.label || c.localId}</button>`)}
```

El cuerpo se decide con una búsqueda, no con un test sobre la forma de la clave: si la contribución está, es una vista de plugin; si no, es una de las tres fijas. El ternario existente pasa a colgar del `else`:

```js
  const pv = pluginViews.find((c) => c.key === cur);
  …
    ${pv
      ? html`<${PluginView} contribution=${pv} st=${st} onError=${onPluginError} />`
      : cur === "active"
      ? html`<${ActiveCuesPanel} st=${st} />`
      : cur === "log"
      ? html`<${LogPanel} st=${st} onClear=${onClearLog} />`
      : html`<div class="sidebar-body">…</div>`}
```

Y las tres comparaciones de la fila de pestañas pasan de `tab` a `cur`: hoy comparan contra el valor crudo, que puede ser la clave de un plugin que ya no está, y entonces ninguna pestaña saldría marcada como activa mientras el cuerpo pinta las listas.

En `app.js`, el sitio de llamada pasa las vistas y el reportador de error, que es el mismo `onError` que ya alimenta el Log:

```js
          <${Sidebar} st=${st} tab=${uiState.sidebarTab} setTab=${setSidebarTab}
            pluginViews=${pluginHost.contributions("view").filter((c) => c.value.slot === "sidebar")}
            onPluginError=${reportPluginError}
            … />
```

`reportPluginError(pluginId, message)` se extrae del `onError` que hoy está en línea dentro de `createPluginHost` (`app.js:48`) para que lo compartan las dos vías, sin duplicar el formato de la fila de Log.

- [ ] **Step 2: Verify**

Run: `cd host/data/ui && node --check sidebar.js app.js` y `node --test *.test.mjs`
Expected: sin salida y suite verde.

- [ ] **Step 3: Commit**

`feat(plugins): paint plugin views in the sidebar`

---

### Task 8: El panel inferior pinta las pestañas de los plugins

**Files:**
- Modify: `host/data/ui/app.js`

**Interfaces:**
- Consumes: `bottomTabIds`/`resolveBottomTab` de `/panel_tabs.mjs` (ya importados en la task 3), `PluginView` (task 6).

- [ ] **Step 1: Implement**

En `BottomPanel`, la lista vacía que dejó la task 3 pasa a ser la real:

```js
  const pluginViews = pluginHost.contributions("view").filter((c) => c.value.slot === "bottom");
  const ids = bottomTabIds({ timeline: canTimeline, waveform: canWaveform, warp: canWarp },
                           pluginViews.map((c) => c.key));
  const tab = resolveBottomTab(uiState.bottomTab, ids);
  const pv = pluginViews.find((c) => c.key === tab);
```

Los tres botones condicionales se quedan como están (su condición ya es la misma que alimenta `ids`), y detrás van los de plugin, con el mismo patrón de `title` que el sidebar. En el cuerpo, el caso `pv` va **primero** en el ternario, como en el sidebar.

- [ ] **Step 2: Verify**

Run: `cd host/data/ui && node --check app.js` y `node --test *.test.mjs`
Expected: sin salida y verde. La sonda `probe_inspector_bottom.py` en verde, que es la que cubre la resolución de pestañas de antes de esta fase:

Run: `python tools/debug/probe_inspector_bottom.py`
Expected: PROBE OK.

- [ ] **Step 3: Commit**

`feat(plugins): paint plugin views in the bottom panel`

---

### Task 9: El diálogo de configuración pinta las secciones de los plugins

**Files:**
- Modify: `host/data/ui/settings.js`
- Modify: `host/data/ui/app.js`

**Interfaces:**
- Consumes: `settingsBlocks(pluginSections)`/`resolveSettingsSection(chosen, pluginSections)` (task 4), `PluginView` (task 6).

**Trampa del código actual:** `Body` (`settings.js:50`) usa `default:` para la sección de red. Con secciones de plugin, cualquier id desconocido caería en Network. Hay que convertirlo en `case "network":` y dejar el `default` para buscar la vista de plugin.

- [ ] **Step 1: Implement**

`SettingsDialog` recibe `pluginSections` (contribuciones con `slot === "settings"`, mapeadas a `{ id: c.key, label: c.value.label || c.localId }`) y las contribuciones completas para poder renderizar.

- Nav: `settingsBlocks(props.pluginSections)` y la etiqueta de cada sección pasa a `S[s.stringKey] || s.label || s.id`, que cubre las dos formas.
- La etiqueta del bloque nuevo sale de `S.settings_plugins`.
- `Body`: `case "network":` explícito; `case "plugins":` renderiza `PluginsScreen` (task 10); `default:` busca la contribución por `key` y devuelve `<PluginView>`, o `null` si no está.

En `app.js`, el sitio de llamada pasa `pluginSections` y las contribuciones. Y `setSettingsSection` no necesita cambios: la resolución ocurre en el render, que es donde se sabe qué hay activado.

- [ ] **Step 2: Verify**

Run: `cd host/data/ui && node --check settings.js app.js` y `python tools/debug/probe_settings.py`
Expected: sin salida; PROBE OK (es la sonda del diálogo de la s78, y afirma la navegación por bloques).

- [ ] **Step 3: Commit**

`feat(plugins): paint plugin settings sections in the dialog`

---

### Task 10: Pantalla de plugins

**Files:**
- Create: `host/data/ui/plugins_screen.js`
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css`
- Modify: `host/data/ui/settings.js`

**Interfaces:**
- Consumes: `pluginHost.list()`, `pluginHost.active()`, `pluginHost.isSafeMode()`, `setPluginEnabled`/`reloadPlugin` (ya exportadas en `app.js`, fase 2), `IS_LOCAL`.
- Produces: `<PluginsScreen entries activeIds isLocal safeMode onToggle onReload />`.

**Qué pinta cada fila:** nombre, versión, autor, descripción, y para los que no cargan el **motivo** (`entry.error`), que es lo que convierte "no aparece" en "no carga porque X". Un interruptor y un botón de recarga.

**Deshabilitado, no silencioso:**
- Fuera de loopback los tres controles van `disabled` con el aviso de "solo desde la cabina", mismo texto y patrón que el puerto de red (`settings.js:46`). El host ya responde 403 (`bridge_routes.cpp:123-124`); un interruptor que responde 403 sin explicar nada es peor que uno apagado.
- Un plugin con `loadable: false` tiene el interruptor deshabilitado: activarlo persistiría un id que nunca se va a cargar.
- La recarga solo tiene sentido en lo activo: deshabilitada si no está en `activeIds`.

**Modo seguro:** banda arriba con `S.plugins_safe_mode`, y los interruptores **siguen activos**. Es el único modo de apagar al culpable.

- [ ] **Step 1: Implement**

Crear `host/data/ui/plugins_screen.js` con `PluginsScreen`. Sin estado propio: todo viene por props y las acciones son las funciones de `app.js`, que ya refrescan y repintan.

```js
// SPDX-License-Identifier: GPL-3.0
// The plugins screen: what is installed, what is running, and the switch.
//
// Plugins that failed to load are listed too, with the reason the host gave.
// Hiding them would turn a broken manifest into a plugin that silently does not
// exist, which is the hardest thing to debug from the outside.
```

Estructura por fila: `.plug-row` con `.plug-head` (nombre + versión), `.plug-meta` (autor), `.plug-desc`, `.plug-error` si aplica, `.plug-actions` con los dos botones.

- [ ] **Step 2: Strings**

Añadir a `strings.json`:

```
"tab_plugins": "Plugins"
"settings_plugins": "Plugins"
"plugins_none": "No plugins installed"
"plugins_folder_hint": "Plugins live in the plugins folder of the module configuration directory"
"plugins_enable": "Enable"
"plugins_disable": "Disable"
"plugins_reload": "Reload"
"plugins_local_only": "Plugins can only be enabled from the booth"
"plugins_safe_mode": "Safe mode: no plugin was started. Reload without the parameter to start them again"
"plugins_by": "by"
"plugins_not_loadable": "Does not load"
"log_plugins_changed": "Plugins changed"
```

- [ ] **Step 3: Estilos**

En `styles.css`, con variables (`--panel`, `--row`, `--dim`, la de error). Sin hex fijo, sin excepciones: el TODO de hex fijos ya tiene 15 reglas y esta fase no le añade ninguna.

- [ ] **Step 4: Cablear en el diálogo y las cadenas**

`case "plugins":` en `Body`, con las props que llegan desde `app.js`.

Y `setPluginsScreenStrings(S)` en `boot()`, junto al resto del reparto: como en la task 6, sin esa línea toda la pantalla sale con los textos vacíos y parece un fallo de maquetación.

- [ ] **Step 5: Verify**

Run: `cd host/data/ui && node --check plugins_screen.js settings.js app.js`
Expected: sin salida.

- [ ] **Step 6: Commit**

`feat(plugins): add the plugins screen to the settings dialog`

---

### Task 11: Un panel se entera de lo que hace el otro

**Files:**
- Modify: `host/data/ui/app.js`
- Modify: `host/tools/dev_server.py`

**Interfaces:**
- Consumes: `plugins_changed` por SSE (task 2), `syncEnabled` (task 5).

**Por qué el `dev_server` también:** si su `enable_plugin` no emite lo que emite el bridge, la sonda de la task 12 pasaría sin ejercitar el camino real. Es la trampa registrada en s81 (el fixture no es lo que emite el producto), y aquí se evita antes de que muerda.

- [ ] **Step 1: Consumir el evento**

En `onEvent` (`app.js:940`), tras `store.appendLog(ev)`:

```js
  if (ev.type === "plugins_changed") {
    // The enabled list belongs to the machine, so this can come from another
    // panel -- or from this one, which then re-syncs over a state that is
    // already right. pluginsToSync makes that a no-op.
    refreshPlugins()
      .then(() => pluginHost.syncEnabled())
      .then(() => draw(store.getState()));
  }
```

Va **antes** del `if (show_loaded …)` y no sustituye a nada: el evento sigue bajando a `pluginHost.dispatchEvent(ev)` como cualquier otro, porque un plugin que monitoriza el sistema tiene derecho a verlo.

El `draw()` explícito es obligatorio y no redundante: `store.applyEvent` termina en `default: return` (`store.js:169`), así que un tipo que no conoce no toca el estado ni llama a `notify()`. Sin ese `draw` la pestaña del plugin aparecería o desaparecería en el siguiente repintado por otra causa, que en una sala parada puede no llegar nunca.

- [ ] **Step 2: Emitirlo offline**

En `dev_server.py`, en el bloque de `enable_plugin`/`disable_plugin` (`:461`) y en el de `reload_plugin` (`:470`), cuando la respuesta es `ok`:

```python
                    # Mirrors the bridge: every panel hears a lifecycle change.
                    PENDING_EVENTS.append({"type": "plugins_changed"})
```

- [ ] **Step 3: Verify**

Run: `cd host/data/ui && node --check app.js` y `python tools/debug/probe_plugin_host.py`
Expected: sin salida; PROBE OK 11/11 — la sonda de la fase 2 sigue en verde, ahora con el evento circulando además.

- [ ] **Step 4: Commit**

`feat(plugins): react to a lifecycle change made from another panel`

---

### Task 12: Sonda offline de la pantalla y de los tres huecos

**Files:**
- Create: `tools/debug/probe_plugins_screen.py`
- Modify: `host/tools/fixtures/plugins/probe-plugin/main.mjs`
- Create: `host/tools/fixtures/plugins/bad-view-plugin/` (`manifest.json` + `main.mjs`)
- Modify: `host/tools/dev_server.py` (la constante `PLUGINS`)

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: `probe_plugins_screen.py`, molde `probe_plugin_host.py`.

**Ampliación del fixture:** `probe-plugin` registra hoy una vista de sidebar que devuelve `null`. Pasa a registrar tres vistas con contenido identificable (`sidebar`, `bottom`, `settings`), porque una vista que no pinta nada no distingue "el hueco funciona" de "el hueco está vacío". El fixture nuevo `bad-view-plugin` tiene **dos** vistas: una que lanza al llamar a `render` y otra que devuelve un componente que lanza al montarse — los dos caminos de la task 6, que se atrapan por mecanismos distintos.

- [ ] **Step 1: Extender los fixtures**

`probe-plugin/main.mjs`, dentro de `activate`:

```js
  const { html } = ctx.ui;
  ctx.addView({ id: "monitor", label: "Monitor", slot: "sidebar",
                render: () => html`<div class="probe-sidebar-view">probe sidebar view</div>` });
  ctx.addView({ id: "meter", label: "Meter", slot: "bottom",
                render: () => html`<div class="probe-bottom-view">probe bottom view</div>` });
  ctx.addView({ id: "setup", label: "Setup", slot: "settings",
                render: () => html`<div class="probe-settings-view">probe settings view</div>` });
```

`bad-view-plugin/main.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Fixture: the two ways a plugin view can fail. One throws when the host calls
// render, the other returns a component that throws while mounting -- caught by
// different mechanisms, so both have to be exercised.
export function activate(ctx) {
  const { h, html } = ctx.ui;
  ctx.addView({ id: "direct", label: "Direct throw", slot: "sidebar",
                render: () => { throw new Error("render exploded"); } });
  const Bomb = () => { throw new Error("mount exploded"); };
  ctx.addView({ id: "child", label: "Child throw", slot: "bottom",
                render: () => h(Bomb, {}) });
}
```

Y su entrada en `PLUGINS` de `dev_server.py`, con `enabled: False`.

- [ ] **Step 2: Escribir la sonda**

`tools/debug/probe_plugins_screen.py`, molde `probe_plugin_host.py` (Chrome headless, `Page.reload{ignoreCache:True}`, `import('/app.js')` para accionar las exportadas). Comprobaciones, en este orden:

1. **La pantalla existe y lista lo instalado**: abrir el diálogo, ir a la sección `plugins`, contar `.plug-row` = 4 (los 3 de antes más `bad-view-plugin`).
2. **El que no carga aparece con su motivo**: la fila de `unloadable-plugin` contiene el texto `manifest.json is not valid JSON`.
3. **El interruptor activa**: pulsar el de `probe-plugin` y afirmar `window.__probeActivations === 1`.
4. **Los tres huecos se llenan**: existe el botón de pestaña con `title="Monitor"` en `.sidebar-tabs`, el de `title="Meter"` en `.bottom-tabs`, y la sección `Setup` en el bloque de plugins del diálogo.
5. **Y pintan**: clicar cada uno y afirmar el texto exacto de `.probe-sidebar-view`, `.probe-bottom-view` y `.probe-settings-view`. Afirmar **el texto**, no la mera presencia del nodo (regla de s81: "existe X" puede pasar por un defecto del navegador).
6. **Una vista que revienta no mata el panel**: activar `bad-view-plugin`, abrir su pestaña de sidebar y afirmar a la vez `.plugin-failed` presente **y** `document.querySelectorAll('tr.cue').length > 0` — que el panel siga en pie es la mitad de la comprobación. Repetir con la pestaña del panel inferior (el otro camino).
7. **Y deja rastro**: la fila de Log de `plugin_error` con el id del plugin delante.
8. **Desactivar retira los tres huecos**: los `title` desaparecen de las dos filas de pestañas y la sección del diálogo se va; con la pestaña de plugin abierta, el panel cae a `lists` / `inspector` en vez de quedarse en blanco.
9. **`plugins_changed` reconcilia solo**: con `probe-plugin` activo, hacer el `POST /api/cmd` **desde el proceso de la sonda, no desde la página**, que es lo que de verdad simula a un segundo panel: `urllib.request` contra `http://127.0.0.1:9333/api/cmd` con cabecera `X-Spectra-Token: devtoken` (el nombre que usa `api.js:52` y el token del `dev_server`) y cuerpo `{"cmd":"disable_plugin","id":"probe-plugin"}`. Esperar a que llegue la trama y afirmar `(window.__probeDeactivations || 0) === 1` y que la pestaña se fue. Hacerlo con `fetch` dentro de la página seguiría siendo el mismo cliente SSE y probaría menos.
10. **Modo seguro**: navegar a `?safe=1`, afirmar `window.__probeActivations` sin cambios pese a estar `enabled`, que la pantalla muestra `.plugins-safe`, y que el interruptor **no** está deshabilitado.

Toda lectura de `window.__loQueSea` con `|| 0`: sin el valor por defecto devuelve `None` y la comprobación en negativo revienta con `TypeError` en vez de listar los FAIL (trampa de s84).

Nada de afirmar textos de toast tras un paso lento: un aviso `info` se autolimpia a los 3 s (`store.js:54`).

- [ ] **Step 3: Run the probe**

Run: `python tools/debug/probe_plugins_screen.py`
Expected: PROBE OK, todas las comprobaciones.

- [ ] **Step 4: Comprobación en negativo**

Aquí **no hace falta `git stash`**, y meterlo sería un error: la trampa de s81 era que `git stash` a secas se lleva la sonda junto al arreglo, y en esta fase todo lo que hay que retroceder vive en `host/data/ui`, mientras que la sonda (`tools/debug/`), los fixtures y el `dev_server` (`host/tools/`) están fuera de esa ruta. Un `stash push` de la sonda además fallaría por estar sin trackear todavía.

```
git checkout 37ebc8e -- host/data/ui
python tools/debug/probe_plugins_screen.py
git checkout HEAD -- host/data/ui
```

Expected: caen las comprobaciones 1, 4, 5, 6, 8, 9 y 10. **Anotar cuáles pasan y por qué**: la 2 y la 3 deben pasar (la lista y el ciclo de vida son de las fases 1 y 2), y si pasa alguna de las otras, la sonda no está midiendo lo que dice.

Ojo al restaurar: `git checkout HEAD -- host/data/ui` solo devuelve lo commiteado. Las tasks 1-11 van commiteadas una a una, así que esto es exacto — pero si alguna quedó sin commitear, el retroceso **la destruye**. Verificar `git status` limpio en `host/data/ui` antes de retroceder.

- [ ] **Step 5: El resto de sondas siguen verdes**

Correr **de una en una**: `probe_plugin_host.py`, `probe_settings.py`, `probe_inspector_bottom.py`, `probe_sidebar_lists.py`, `probe_log.py`, `probe_consistency.py`.
Expected: todas PROBE OK.

- [ ] **Step 6: Commit**

`test(plugins): probe the plugins screen and the three UI slots offline`

---

## Verificación de la fase

- [ ] **Suites completas**

```
cd host/data/ui && node --test *.test.mjs
host\build\Debug\spectra-host-tests.exe
core\build\Debug\spectra-core-tests.exe
```

Esperado: UI por encima de 201/27 (suben `panel_tabs`, `settings_nav` y `plugin_manifest`); host por encima de 1359/339 (suben los 2 de `sse_frame_json`); core 916/246 intacto.

- [ ] **`node --check` sobre los `.js` tocados y nuevos**, que no entran en la suite: `plugin_view.js`, `plugins_screen.js`, `settings.js`, `sidebar.js`, `app.js`, `plugin_host.js`.

- [ ] **Despliegue e instalación**: cerrar OBS, recopiar el dll y los archivos de UI a `%ProgramData%\obs-studio\plugins\spectra-obs\`, **archivando** los `.bak` que genere en `.archive/deploy-backups/2026-08-04-plugins-phase3/`. Verificar hash de cada archivo de UI copiado.

  Los **tres archivos nuevos** (`panel_tabs.mjs`, `plugin_view.js`, `plugins_screen.js`) no existen en el destino, así que no generan `.bak` y es fácil olvidarlos: sin ellos el panel instalado falla al importar y no arranca, con el dll nuevo puesto. Copiarlos explícitamente y comprobar que están antes de abrir OBS. Modificados: `app.js`, `sidebar.js`, `settings.js`, `settings_nav.mjs`, `layout.mjs`, `plugin_host.js`, `plugin_manifest.mjs`, `strings.json`, `styles.css`.

- [ ] **Smoke en vivo con `obs_netlisten.py` corriendo**, recargando con `ignoreCache: true`. Con **un** panel:
  1. La sección Plugins aparece en el diálogo, con lo instalado y el motivo de lo que no carga.
  2. Activar un plugin real llena los tres huecos y desactivarlo los vacía.
  3. Recarga en caliente: editar el `main.mjs` instalado, pulsar Recargar, y ver el cambio sin reiniciar OBS.
  4. `?safe=1` arranca sin plugins pese a `enabled_plugins`, y desde ahí se puede desactivar uno.
  5. Cero excepciones a nivel de protocolo.

- [ ] **Smoke con DOS paneles**, que es lo que no se ve de ninguna otra forma y lo que el spec [s84] añadió: el dock de OBS y una segunda ventana contra la URL de LAN.
  1. Activar desde el dock → **el panel de LAN se entera** y su pestaña aparece sin recargar.
  2. Desactivar desde el dock → desaparece en los dos.
  3. En el panel de LAN los tres controles salen **deshabilitados** con el texto de cabina, y la lista sí se ve.
  4. Confirmar con `obs_netlisten.py` que la trama `plugins_changed` llegó a los dos clientes SSE con ids distintos y correlativos.

- [ ] **Cierre**: OBS cerrado limpiamente, plugins de prueba borrados, `enabled_plugins` de vuelta a `[]`.

## Lo que esta fase NO hace

- **No hay capacidades**: `plugin_call` sigue llegando al despacho vacío de la fase 1. Es la fase 4.
- **No hay `push_plugin_event` ni etiquetado por (cliente, plugin)**: la task 2 deja el transporte de JSON crudo, pero el id de cliente nace con el registro de capacidades, que es donde se usa. Meterlo antes sería un campo sin lector.
- **No hay ejes declarativos** (`ctx.declareTrigger`, `ctx.declareDestination`): fase 6.
- **No hay plugin de referencia ni documentación de plugins**: fase 6.
- **No hay paleta de comandos.** `ctx.addCommand` sigue registrando comandos que solo puede invocar el propio plugin desde su vista o su sección, que es lo que decidió el spec al retirar los Action Buttons como superficie.
