# Choke groups Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Disparar una cue corta las otras cues vivas que comparten su número de "choke group" (exclusividad estilo mute-group de sampler), con fade o corte según el `fade_out` de cada víctima.

**Architecture:** Un campo `int choke_group` en `Cue`. El engine, en el paso común de disparo (`trigger_cue`), escanea las instancias vivas y para las de otras cues con el mismo número vía `stop()`. Serialización por `cue_to_json`/`cue_from_json` (cubre archivo + snapshot del UI + commit del inspector). Un campo numérico en el inspector.

**Tech Stack:** C++17 (core, Catch2 amalgamated), JS/Preact/htm (UI), CDP probe en Python contra `dev_server`.

## Global Constraints

- Build core: `cmake -S core -B core/build && cmake --build core/build --config Debug`, ejecutar `core\build\Debug\spectra-core-tests.exe`. CMake fuera del PATH: anteponer `C:\Program Files\CMake\bin`.
- Sin nombres de producto (QLab, etc.) en código ni comentarios.
- TDD: test que falla → implementación mínima → test pasa → commit. Un commit por tarea.
- `choke_group == 0` = no pertenece a ningún grupo (default). Membresía global al show.
- El choke NO se dispara en secuenciación interna de grupos (`begin_group`, playlist) ni en la reconciliación por seek: solo en `trigger_cue`.

---

### Task 1: Campo `choke_group` en `Cue` + serialización

**Files:**
- Modify: `core/include/spectra/cue.h:77` (junto a `group_mode`)
- Modify: `core/src/show_io.cpp:219` (write) y `:246` (read)
- Test: `core/tests/test_show_json.cpp`

**Interfaces:**
- Produces: `Cue::choke_group` (`int`, default 0); `cue_to_json` emite `"choke_group"` solo si `!= 0`; `cue_from_json` lee `j.value("choke_group", 0)`.

- [ ] **Step 1: Write the failing test**

Añadir al final de `core/tests/test_show_json.cpp` (usa las mismas cabeceras que el resto del archivo: `cue_to_json`/`cue_from_json` de `<spectra/show_io.h>`):

```cpp
TEST_CASE("choke_group round-trips and defaults to 0", "[show_json]") {
    Cue c = Cue::make("1", "fake");
    c.choke_group = 3;
    Cue back = cue_from_json(cue_to_json(c));
    REQUIRE(back.choke_group == 3);

    // absent in JSON => 0
    nlohmann::json j = cue_to_json(Cue::make("2", "fake"));
    REQUIRE(j.contains("choke_group") == false);       // not emitted when 0
    REQUIRE(cue_from_json(j).choke_group == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake -S core -B core/build && cmake --build core/build --config Debug`
Expected: FAIL de compilación — `Cue` no tiene miembro `choke_group`.

- [ ] **Step 3: Add the field**

En `core/include/spectra/cue.h`, tras la línea `GroupMode group_mode{GroupMode::none};` (77):

```cpp
    int choke_group{0};             // sampler-style mute group; 0 = none
```

- [ ] **Step 4: Serialize it**

En `core/src/show_io.cpp`, en `cue_to_json` tras la línea `if (c.playlist_shuffle) j["playlist_shuffle"] = true;` (219):

```cpp
    if (c.choke_group != 0) j["choke_group"] = c.choke_group;
```

En `cue_from_json` tras `c.playlist_shuffle = j.value("playlist_shuffle", false);` (246):

```cpp
    c.choke_group = j.value("choke_group", 0);
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[show_json]"`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/cue.h core/src/show_io.cpp core/tests/test_show_json.cpp
git commit -m "feat(core): choke_group field on Cue with serialization"
```

---

### Task 2: Choke en el disparo (engine)

**Files:**
- Modify: `core/src/engine.cpp:151` (`trigger_cue`) — añadir la llamada al choke
- Modify: `core/src/engine.cpp` — nueva función privada `Engine::choke`
- Modify: `core/include/spectra/engine.h` — declarar `void choke(const Cue& cue);` en la sección privada (junto a `trigger_cue`, línea 171)
- Test: `core/tests/test_choke.cpp` (nuevo)
- Modify: `core/CMakeLists.txt:55` (registrar el test)

**Interfaces:**
- Consumes: `Cue::choke_group` (Task 1); `Engine::stop(const std::string&)` (`engine.h:77`); `Engine::live_` (`std::vector<LivePtr>`, `engine.h:194`); `LivePtr->snapshot` (`Cue`); `Engine::live_count` (`engine.h:105`).
- Produces: `Engine::choke(const Cue& cue)` — para las instancias vivas de otras cues con el mismo `choke_group`.

- [ ] **Step 1: Register the new test file**

En `core/CMakeLists.txt`, tras `tests/test_set_commands.cpp` (55):

```cmake
  tests/test_choke.cpp
```

- [ ] **Step 2: Write the failing tests**

Crear `core/tests/test_choke.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        engine.show().active_list()->cues.reserve(64);
    }
    Cue* add(const std::string& number, int choke) {
        Cue c = Cue::make(number, "fake");
        c.choke_group = choke;
        auto* list = engine.show().active_list();
        list->cues.push_back(c);
        return &list->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("triggering a cue chokes live cues in the same group", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    Cue* b = f.add("2", 1);
    f.engine.trigger(a->id);
    REQUIRE(f.engine.live_count(a->id) == 1);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // a was choked
    REQUIRE(f.engine.live_count(b->id) == 1);  // b is playing
}

TEST_CASE("choke ignores other groups and group 0", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    Cue* other = f.add("2", 2);
    Cue* none = f.add("3", 0);
    Cue* b = f.add("4", 1);
    f.engine.trigger(a->id);
    f.engine.trigger(other->id);
    f.engine.trigger(none->id);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 0);      // same group: choked
    REQUIRE(f.engine.live_count(other->id) == 1);  // group 2: untouched
    REQUIRE(f.engine.live_count(none->id) == 1);   // group 0: untouched
}

TEST_CASE("a cue never chokes itself", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    a->retrigger = RetriggerPolicy::new_instance;
    f.engine.trigger(a->id);
    f.engine.trigger(a->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 2);  // retrigger owns same-id, not choke
}
```

- [ ] **Step 3: Run tests to verify they fail**

Run: `cmake -S core -B core/build && cmake --build core/build --config Debug`
Expected: FAIL de compilación — `Engine::choke` no existe (o los tests fallan si se compilan sin el hook).

- [ ] **Step 4: Declare `choke` in the header**

En `core/include/spectra/engine.h`, en la sección privada tras `void trigger_cue(const Cue& cue, TriggerMode mode);` (171):

```cpp
    void choke(const Cue& cue);   // stop live cues sharing cue.choke_group
```

- [ ] **Step 5: Implement `choke` and call it from `trigger_cue`**

En `core/src/engine.cpp`, añadir la función justo antes de `trigger_cue` (línea 151):

```cpp
// Sampler-style exclusivity: stopping every live instance of *other* cues
// that share this cue's non-zero choke group. Same-id retrigger is handled
// separately in trigger_cue, so it is excluded here. stop() honors each
// victim's fade_out (a group victim has no media and hard-cuts its subtree).
void Engine::choke(const Cue& cue) {
    if (cue.choke_group == 0) return;
    std::vector<std::string> victims;
    for (auto& l : live_) {
        if (l->state == CueState::done) continue;
        if (l->snapshot.choke_group != cue.choke_group) continue;
        if (l->snapshot.id == cue.id) continue;
        if (std::find(victims.begin(), victims.end(), l->cue_id) == victims.end())
            victims.push_back(l->cue_id);
    }
    for (const auto& id : victims) stop(id);
}
```

En `trigger_cue`, tras el bloque `switch (cue.retrigger)` y justo antes de `start_instance(cue, 0, ...)` (línea 163):

```cpp
    choke(cue);
```

`std::find` ya está disponible: `engine.cpp:4` incluye `<algorithm>`. No hace falta tocar includes.

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[choke]"`
Expected: PASS (3 test cases).

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_choke.cpp core/CMakeLists.txt
git commit -m "feat(core): choke live cues sharing a group at trigger time"
```

---

### Task 3: Casos límite del choke (fade vs corte, grupo, pre-wait, secuenciación interna)

**Files:**
- Test: `core/tests/test_choke.cpp` (ampliar)

**Interfaces:**
- Consumes: `Engine::choke` (Task 2); `FakeCueType` con instancias que exponen `finish()` y estado de parada. Recordatorio: `live_count` (`engine.cpp:746`) cuenta instancias vivas incluidas las `done` aún no reapeadas; el reap ocurre en `tick()`, así que hay que hacer `f.step(0ms)` antes de aseverar 0.

- [ ] **Step 1: Write the failing tests**

Añadir a `core/tests/test_choke.cpp`. Verifican dos hechos del spec: la víctima con `fade_out` no muere en el instante (sigue viva durante la rampa) y sin `fade_out` muere seco; una víctima que es grupo corta seco todo su subárbol.

```cpp
TEST_CASE("victim with fade_out lingers during the ramp, hard without it", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    a->fade_out = FadeSpec{100ms, Curve{}};
    Cue* b = f.add("2", 1);
    f.engine.trigger(a->id);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 1);  // still fading, not gone yet
    f.step(100ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // fade elapsed

    // sin fade_out: corte seco
    Cue* c = f.add("3", 2);
    Cue* d = f.add("4", 2);
    f.engine.trigger(c->id);
    f.engine.trigger(d->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(c->id) == 0);  // hard cut
}

TEST_CASE("choking a group hard-cuts its subtree", "[choke]") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.choke_group = 1;
    g.children.push_back(Cue::make("1.1", "fake"));
    g.children.push_back(Cue::make("1.2", "fake"));
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    Cue* group = &list->cues.back();
    // live_count keys on cue id (a generated "cue-..." string), NOT the number
    // "1.1"; capture the children ids from the stored copy.
    std::string child0 = group->children[0].id;
    std::string child1 = group->children[1].id;
    Cue* b = f.add("2", 1);

    f.engine.trigger(group->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(child0) == 1);
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(group->id) == 0);  // group gone
    REQUIRE(f.engine.live_count(child0) == 0);      // child gone
    REQUIRE(f.engine.live_count(child1) == 0);      // child gone
}

TEST_CASE("choke cancels a victim still in pre-wait", "[choke]") {
    Fixture f;
    Cue* a = f.add("1", 1);
    a->pre_wait = 1000ms;
    Cue* b = f.add("2", 1);
    f.engine.trigger(a->id);
    REQUIRE(f.engine.live_count(a->id) == 1);  // scheduled, pre-waiting
    f.engine.trigger(b->id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // cancelled before it started
    f.step(1000ms);
    REQUIRE(f.engine.live_count(a->id) == 0);  // the scheduled begin never fires
}

TEST_CASE("internal group sequencing does not choke siblings", "[choke]") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;   // children start together, internally
    g.children.push_back(Cue::make("1.1", "fake"));
    g.children.push_back(Cue::make("1.2", "fake"));
    g.children[0].choke_group = 1;
    g.children[1].choke_group = 1;        // same group, but not triggered directly
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    Cue* group = &list->cues.back();
    std::string child0 = group->children[0].id;
    std::string child1 = group->children[1].id;

    f.engine.trigger(group->id);          // group's own choke_group is 0
    f.step(0ms);
    REQUIRE(f.engine.live_count(child0) == 1);  // start_instance never chokes
    REQUIRE(f.engine.live_count(child1) == 1);  // both siblings coexist
}
```

Verificado en el código: una cue `fake` armada asigna `live->media = create_instance(...)` (`engine.cpp:238`), estado `running` síncrono tras `trigger` con pre_wait 0, y `default_fade_param` = `"volume"` (`fake_cue_type.h:71`). Por tanto el camino de fade de `stop()` (`engine.cpp:606`) se ejecuta y la víctima con `fade_out` sigue viva durante la rampa. Los tres asserts son firmes, sin condicionales.

- [ ] **Step 2: Run tests to verify they fail then pass (behavior already implemented in Task 2)**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[choke]"`
Expected: los nuevos casos PASAN sin tocar el engine (Task 2 ya enruta por `stop()`, que honra `fade_out` y corta seco los grupos).

- [ ] **Step 3: Commit**

```bash
git add core/tests/test_choke.cpp
git commit -m "test(core): choke fade-vs-hard and group-victim subtree cut"
```

---

### Task 4: Campo "Choke group" en el inspector

**Files:**
- Modify: `host/data/ui/inspector.js` (`BasicsTab`, tras el campo `armed`, línea 125)
- Modify: `host/data/ui/strings.json` (nueva clave `f_choke_group`)
- Test: `tools/debug/probe_choke_group.py` (nuevo; patrón de `tools/debug/probe_cue_add_palette.py`)

**Interfaces:**
- Consumes: `Cue.choke_group` en el snapshot (Task 1, vía `show_to_json`); helpers `commit(cue, patch)`, `Field`, `num` de `inspector.js`.
- Produces: campo que hace `commit(cue, { choke_group })` con entero ≥ 0.

- [ ] **Step 1: Add the string**

En `host/data/ui/strings.json`, tras `"f_armed": "Armed",` (60):

```json
  "f_choke_group": "Choke group",
```

- [ ] **Step 2: Add the field to BasicsTab**

En `host/data/ui/inspector.js`, tras la `label` del campo `armed` (línea 124-125), antes del bloque `group_mode`:

```javascript
    <label>${S.f_choke_group}<${Field} id=${cue.id + ":choke"} type="number"
      value=${cue.choke_group || 0} extra=${{ min: 0 }}
      onCommit=${(v) => commit(cue, { choke_group: Math.max(0, Math.floor(num(v, 0))) })} /></label>
```

Se muestra para todos los tipos (mismo nivel que `armed`, sin gating por `group_mode`).

- [ ] **Step 3: Write the probe**

Crear `tools/debug/probe_choke_group.py` copiando la estructura de `tools/debug/probe_cue_add_palette.py` (arranque de `dev_server`, conexión CDP offline con las trampas de sesión 28: `awaitPromise:true` + `returnByValue:true`, `--window-size 1400,1400`). El fixture de `dev_server` ya tiene una hoja `c1` (audio) y un grupo `g1` (`host/tools/dev_server.py:56,65`). El probe debe:
  1. Seleccionar `c1` (hoja) y verificar que el `label` "Choke group" está presente en el inspector.
  2. Seleccionar `g1` (grupo) y verificar que "Choke group" también está presente (se muestra para todos los tipos).
  3. Con `c1` seleccionado, escribir `2` en el input `#c1:choke`, disparar blur, y leer `GET /api/lastpost`: aseverar que el último `edit_cue` lleva `cue.choke_group == 2`.

Leer `tools/debug/probe_cue_add_palette.py` completo antes de escribirlo para reutilizar sus helpers (no reescribir la conexión de cero). La aserción del commit va contra `/api/lastpost` (el `edit_cue` de `dev_server` es enlatado), no contra el snapshot — igual que el palette probe.

- [ ] **Step 4: Run the probe**

Run: `python tools/debug/probe_choke_group.py`
Expected: PASS (3 aserciones: campo en hoja, campo en grupo, `choke_group` en el post).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/strings.json tools/debug/probe_choke_group.py
git commit -m "feat(ui): choke group field in the inspector"
```

---

### Task 5: Build del plugin, deploy y smoke

**Files:** ninguno de código (recompilación + copia).

- [ ] **Step 1: Rebuild the plugin**

Run (rutas absolutas, ver `state.md` → Build):
```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila limpio; salida `host/build-plugin/RelWithDebInfo/spectra-obs.dll`.

- [ ] **Step 2: Deploy**

Cerrar OBS (autorizado, ver memoria). Copiar el dll a `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (backup con fecha del dll anterior) y los archivos UI cambiados (`inspector.js`, `strings.json`) a `...\spectra-obs\data\ui\`. Relanzar OBS.

- [ ] **Step 3: Smoke (usuario)**

Guion para el usuario: crear dos Action Buttons (o dos cues) de audio; poner `choke_group = 1` en ambos en el inspector; disparar uno y luego el otro → el primero se corta. Repetir con `fade_out` puesto en uno → se va con fade. Confirmar que cues con `choke_group` distinto o 0 no se afectan.

- [ ] **Step 4: Commit (state.md)**

Actualizar `state.md` (History + marcar el TODO de choke groups como hecho) y commit `docs:`.

---

## Notas de verificación (self-review del plan)

- Cobertura del spec: modelo de datos (Task 1), comportamiento engine + recogida de víctimas + no-self-choke (Task 2), fade-vs-corte + víctima-grupo + víctima en pre-wait + secuenciación interna que no choka (Task 3), UI para todos los tipos + clamp ≥ 0 (Task 4), serialización única que cubre archivo/snapshot/edit_cue (Task 1), deploy + smoke (Task 5). Todos los ítems de la sección Verificación del spec tienen test asociado.
- Caso límite "chokar hija secuenciada notifica al padre": aceptado en el spec, no requiere código ni test propio (comportamiento emergente de `stop_now`).
- Nombres consistentes: `choke_group` (campo), `Engine::choke` (función), `f_choke_group` (string), `#<id>:choke` (input id).
