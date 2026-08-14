# Multi-selección fase 1: backend plural — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Dejar en el core y el bridge todo lo que necesitan las fases 2-4: cinco comandos plurales con un solo undo, el campo `cause` en los eventos, y los dos arreglos de descendencia y playhead que hoy están mal.

**Architecture:** Los comandos plurales viven en `core/include/spectra/commands.h` junto a los singulares, que se conservan porque los usa la API de control. El bridge gana un comando plural por cada uno y `dev_server.py` los replica para que la sonda offline de la fase 2 mida el producto y no un decorado. Ningún cambio de UI: esta fase no se ve.

**Tech Stack:** C++17, Catch2 amalgamated, nlohmann::json, CMake + Visual Studio 17 2022, Python 3 para `dev_server.py`.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md` (v3).
- CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`.
- Rutas absolutas o `-S`/`-B` explícitos: el CWD de la shell varía entre llamadas.
- Core: `cmake -S core -B core/build` + `cmake --build core/build --config Debug`; ejecutar
  `core\build\Debug\spectra-core-tests.exe`.
- Host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`; ejecutar
  `host\build\Debug\spectra-host-tests.exe`.
- Baseline de partida (s91): host **2250 assertions / 484 test cases**, core **916 / 246**.
- **Una coma dentro del nombre de un `TEST_CASE` parte el filtro de Catch2.** No usar comas en los
  nombres nuevos.
- Cada archivo de test nuevo necesita su línea en `core/CMakeLists.txt` (lista explícita desde la 27)
  o `host/CMakeLists.txt`.
- Comentarios de código en inglés y **sin nombres de producto de terceros**.
- Los comandos singulares del bridge (`remove_cue`, `move_cue`, `edit_cue`, `color_cue`) **no se
  tocan**: son contrato público documentado en `documentation/control-api.md`.
- Commits en inglés, uno por task.

---

### Task 1: Reproducir el bug de los hijos vivos al borrar un grupo

**Files:**
- Create: `core/tests/test_remove_descendants.cpp`
- Modify: `core/CMakeLists.txt` (añadir la línea del test nuevo)

**Interfaces:**
- Consumes: `Engine`, `Cue::make`, `FakeCueType`, `SimulatedClock` (patrón de `core/tests/test_groups.cpp`).
- Produces: nada para otras tasks. Es la prueba que justifica la Task 2.

- [ ] **Step 1: Escribir el test que falla**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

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
    // Group "1" holding child "1.1"; returns the child id.
    std::string build_group_with_child() {
        Cue g = Cue::make("1", "group");
        g.group_mode = GroupMode::timeline;
        g.children.push_back(Cue::make("1.1", "fake"));
        std::string child_id = g.children[0].id;
        engine.show().active_list()->cues.push_back(g);
        return child_id;
    }
};
}  // namespace

TEST_CASE("removing a group stops its live children") {
    Fixture f;
    std::string child_id = f.build_group_with_child();
    f.engine.trigger(child_id);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.engine.live_count(child_id) == 1);

    std::string group_id = f.engine.show().active_list()->cues[0].id;
    f.engine.execute_command(std::make_unique<RemoveCueCommand>(group_id));

    // stops is the strongest signal available: it counts the engine actually
    // telling the instance to stop, not merely the cue disappearing.
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.live_count(child_id) == 0);
}
```

`live_count(cue_id)` es público (`core/include/spectra/engine.h:135`); `live_of` es **privado** y no
se puede llamar desde un test. `stops` lo lleva `FakeInstance` (`core/tests/fake_cue_type.h`), que
sobrevive al reap de la instancia, por eso se puede leer después del borrado.

- [ ] **Step 2: Registrar el test en CMake**

Añadir `  tests/test_remove_descendants.cpp` a la lista de fuentes de tests en
`core/CMakeLists.txt`, junto a las demás líneas `tests/test_*.cpp`.

- [ ] **Step 3: Compilar y ejecutar para verlo fallar**

```
cmake -S core -B core/build
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "removing a group stops its live children"
```

Esperado: **FAIL** en el último `REQUIRE`, con una instancia viva que sobrevive al borrado.

**Si pasa**, el bug no existe: anotarlo en el plan, borrar el test o quedárselo como regresión, y
saltar a la Task 3 sin hacer la Task 2. No arreglar lo que no está roto.

- [ ] **Step 4: Commit**

```bash
git add core/tests/test_remove_descendants.cpp core/CMakeLists.txt
git commit -m "test(core): a removed group leaves its children playing"
```

---

### Task 2: Reportar la descendencia al borrar y al deshacer un alta

**Files:**
- Modify: `core/include/spectra/commands.h:34` (`AddCueCommand::cues_removed_on_revert`)
- Modify: `core/include/spectra/commands.h:52` (`RemoveCueCommand::cues_removed_on_apply`)
- Modify: `core/src/engine.cpp:931-937` (`Engine::remove_cue`, camino no deshacible)
- Test: `core/tests/test_remove_descendants.cpp`

**Interfaces:**
- Produces: `std::vector<std::string> collect_subtree_ids(const Cue&)` en
  `core/include/spectra/commands.h`, usada por las Tasks 5, 8 y 10.

**Nota:** el host ya tiene un `collect_cue_ids` equivalente (`bridge_commands.cpp:43-48`), pero es
local al host y esto lo necesita el **core**. No mover ni borrar el del host: tiene otros llamantes.

- [ ] **Step 1: Escribir el helper y usarlo en los dos comandos**

En `commands.h`, antes de `AddCueCommand`:

```cpp
// A group carries its children: take_cue() removes the whole subtree, so the
// engine must be told about every id that disappears, not just the root.
inline void collect_subtree_ids(const Cue& c, std::vector<std::string>& out) {
    out.push_back(c.id);
    for (const Cue& child : c.children) collect_subtree_ids(child, out);
}
inline std::vector<std::string> collect_subtree_ids(const Cue& c) {
    std::vector<std::string> out;
    collect_subtree_ids(c, out);
    return out;
}
```

`AddCueCommand::cues_removed_on_revert()` pasa a:

```cpp
    std::vector<std::string> cues_removed_on_revert() const override {
        return collect_subtree_ids(cue_);
    }
```

`RemoveCueCommand` no tiene la cue antes de aplicar, así que resuelve por el show. Cambiar la firma
del hook no es opción (es virtual y compartida), de modo que el comando guarda los ids en `apply()`
y `cues_removed_on_apply()` los devuelve; para que el motor los tenga **antes** de aplicar, el
comando los precalcula en el constructor a partir del show. Como el constructor actual no recibe el
show, añadir un constructor que sí lo reciba y dejar el antiguo delegando con lista vacía:

```cpp
class RemoveCueCommand : public Command {
public:
    explicit RemoveCueCommand(std::string cue_id) : cue_id_(std::move(cue_id)) {}
    RemoveCueCommand(const Show& show, std::string cue_id) : cue_id_(std::move(cue_id)) {
        if (const Cue* c = show.find_cue(cue_id_)) doomed_ = collect_subtree_ids(*c);
        else doomed_ = {cue_id_};
    }
    ...
    std::vector<std::string> cues_removed_on_apply() const override {
        return doomed_.empty() ? std::vector<std::string>{cue_id_} : doomed_;
    }
private:
    std::string cue_id_;
    std::vector<std::string> doomed_;
    ...
};
```

Si `Show::find_cue` no tiene sobrecarga const, usar la que exista o añadirla; comprobar con
`grep -n "find_cue" core/include/spectra/show.h`.

- [ ] **Step 2: Que el bridge use el constructor nuevo**

En `host/src/bridge_commands.cpp:266`, cambiar
`std::make_unique<spectra::RemoveCueCommand>(id)` por
`std::make_unique<spectra::RemoveCueCommand>(engine.show(), id)`.

- [ ] **Step 3: Arreglar el camino no deshacible**

En `core/src/engine.cpp:931-937`, `Engine::remove_cue` llama a `stop(cue_id)` solo con la raíz.
Sustituir por el recorrido del subárbol:

```cpp
void Engine::remove_cue(const std::string& cue_id) {
    const Cue* c = show_.find_cue(cue_id);
    if (!c) return;
    for (const auto& id : collect_subtree_ids(*c)) stop(id);
    ...
```

- [ ] **Step 4: Ejecutar el test y verlo pasar**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "removing a group stops its live children"
```

Esperado: **PASS**.

- [ ] **Step 5: Ejecutar la suite entera del core y del host**

```
core\build\Debug\spectra-core-tests.exe
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```

Esperado: sin regresiones; el recuento del core sube respecto a 916/246.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/engine.cpp host/src/bridge_commands.cpp
git commit -m "fix(core): stop every cue in a removed group, not just the root"
```

---

### Task 3: El playhead salta a la primera cue superviviente

**Files:**
- Modify: `core/src/engine.cpp:945-991` (`execute_command`, `undo`, `redo`)
- Test: `core/tests/test_remove_descendants.cpp`

**Interfaces:**
- Produces: comportamiento del que dependen las Tasks 5 y 8 (con N ids, el playhead nunca queda
  colgando).

**CORREGIDO EN EJECUCIÓN (sesión 92).** Esta task predecía que tras la Task 2 el fallo de orden ya
era alcanzable con `RemoveCueCommand`. **Es falso y se comprobó**: el test propuesto pasa contra el
código sin arreglar, porque `collect_subtree_ids` devuelve orden de documento y el bucle se cura solo
(mueve el playhead a `1.2`, y `1.2` viene después en la misma lista, así que lo vuelve a mover).

El fallo solo es alcanzable con una lista de ids **fuera de orden de documento**, y hoy nada puede
producirla. Por eso:

- El test de esta task **se conserva** en `core/tests/test_remove_descendants.cpp` como guarda de la
  suposición de orden de documento, con un comentario que dice explícitamente que no cubre el caso
  desordenado. Ya está commiteado y en verde.
- **El arreglo `move_playhead_off` se traslada a la Task 5**, donde el segundo test
  ("the playhead survives a plural removal given in reverse order") sí puede verse fallar.

Los pasos 1-6 de abajo quedan como referencia del arreglo a implementar en la Task 5; no se ejecutan
aquí.

- [ ] **Step 1: Escribir el test que falla**

Añadir a `core/tests/test_remove_descendants.cpp`:

```cpp
TEST_CASE("the playhead lands on a surviving cue after a group is removed") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("1.1", "fake"));
    g.children.push_back(Cue::make("1.2", "fake"));
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    list->cues.push_back(Cue::make("2", "fake"));

    std::string first_child = list->cues[0].children[0].id;
    std::string survivor = list->cues[1].id;
    f.engine.select(first_child);

    f.engine.execute_command(
        std::make_unique<RemoveCueCommand>(f.engine.show(), list->cues[0].id));

    REQUIRE(f.engine.show().active_list()->playhead_cue_id == survivor);
    REQUIRE(f.engine.show().find_cue(f.engine.show().active_list()->playhead_cue_id) != nullptr);
}
```

- [ ] **Step 2: Ejecutar para verlo fallar**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "the playhead lands on a surviving cue after a group is removed"
```

Esperado: **FAIL** — el playhead queda en `1.2`, que también desaparece, o vacío.

- [ ] **Step 3: Implementar el salto a superviviente**

En `core/src/engine.cpp`, añadir un helper privado y usarlo en los tres bucles:

```cpp
// The doomed ids are removed as a block: advancing one step can land on another
// cue that is about to disappear, so keep advancing until the candidate survives.
void Engine::move_playhead_off(const std::vector<std::string>& doomed) {
    std::set<std::string> gone(doomed.begin(), doomed.end());
    for (const auto& id : doomed) {
        CueList* list = show_.list_of(id);
        if (!list || list->playhead_cue_id != id) continue;
        std::string next = next_in_sequence(*list, id);
        std::set<std::string> seen;
        while (!next.empty() && gone.count(next) && seen.insert(next).second)
            next = next_in_sequence(*list, next);
        list->playhead_cue_id = gone.count(next) ? std::string{} : next;
    }
}
```

Declararlo en `core/include/spectra/engine.h` junto a los demás privados. En `execute_command`
(`:948`), `undo` (`:962`) y `redo` (`:979`), sustituir el bucle actual por:

```cpp
    auto doomed = cmd->cues_removed_on_apply();   // on_revert() en undo()
    for (const auto& id : doomed) stop(id);
    move_playhead_off(doomed);
```

El `seen` corta un ciclo si `next_in_sequence` devolviera algo ya visto; sin él, una lista mal
formada colgaría el motor en un bucle infinito.

- [ ] **Step 4: Ejecutar los dos tests del archivo**

```
core\build\Debug\spectra-core-tests.exe "the playhead lands on a surviving cue after a group is removed"
core\build\Debug\spectra-core-tests.exe "removing a group stops its live children"
```

Esperado: **PASS** los dos.

- [ ] **Step 5: Suite entera**

```
core\build\Debug\spectra-core-tests.exe
```

Esperado: sin regresiones.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_remove_descendants.cpp
git commit -m "fix(core): the playhead skips cues that are being removed too"
```

---

### Task 4: `cause` en los eventos de playhead

**Files:**
- Modify: `core/include/spectra/events.h:63-75` (struct `Event`)
- Modify: `core/src/engine.cpp:73` (`fire`) y `:92` (`select`)
- Modify: `host/src/bridge_events.cpp:17-35` (`sse_frame`)
- Test: `core/tests/test_remove_descendants.cpp` (tiene el `Fixture` con `Engine`),
  `host/tests/test_bridge_events.cpp`

**Interfaces:**
- Produces: `Event::cause`, con valores `PlayheadCause::select` y `PlayheadCause::advance`; en el
  JSON del evento, la clave `"cause"` con los strings `"select"` y `"advance"`. La fase 2 la consume
  para decidir el colapso del conjunto.

- [ ] **Step 1: Escribir los tests que fallan**

**No va en `core/tests/test_events.cpp`**: ese archivo prueba el `EventBus` a secas y no tiene
`Engine`. Va en `core/tests/test_remove_descendants.cpp`, que ya trae el `Fixture`. Añadir al
`Fixture` un helper de dos cues planas:

```cpp
    // Appends cues "1" and "2"; returns their ids.
    std::vector<std::string> build_two() {
        std::vector<std::string> ids;
        auto* list = engine.show().active_list();
        for (int i = 1; i <= 2; ++i) {
            Cue c = Cue::make(std::to_string(i), "fake");
            ids.push_back(c.id);
            list->cues.push_back(c);
        }
        return ids;
    }
```

y el test:

```cpp
TEST_CASE("select and advance report different playhead causes") {
    Fixture f;
    std::vector<Event> seen;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::playhead_moved) seen.push_back(e);
    });
    auto ids = f.build_two();

    f.engine.select(ids[0]);
    REQUIRE_FALSE(seen.empty());
    REQUIRE(seen.back().cause == PlayheadCause::select);

    f.engine.go();
    REQUIRE(seen.back().cause == PlayheadCause::advance);
}
```

`bus.subscribe(cb)` es la API real (`core/tests/test_events.cpp:15`). El archivo necesita
`#include <spectra/events.h>`.

En `host/tests/test_bridge_events.cpp`, un test que construya un `Event` de tipo `playhead_moved`
con `cause = PlayheadCause::advance`, lo pase por `sse_frame(e, 1)` y afirme que el JSON del cuerpo
lleva `"cause":"advance"`. Seguir el patrón de los tests que ya hay en ese archivo.

- [ ] **Step 2: Ejecutar para verlos fallar**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "select and advance report different playhead causes"
```

Esperado: **FAIL** de compilación (`PlayheadCause` no existe). Un fallo de compilación cuenta como
rojo válido aquí: el símbolo no está.

- [ ] **Step 3: Implementar**

En `core/include/spectra/events.h`, junto a `EventType`:

```cpp
// Why the playhead moved. A client cannot tell an operator's click from a GO
// otherwise, and both arrive as the same event on every connected panel.
enum class PlayheadCause { select, advance };
```

y en `struct Event`, junto a los demás campos:

```cpp
    PlayheadCause cause{PlayheadCause::select};   // playhead_moved only
```

En `engine.cpp:73` (dentro de `fire`), poner `e.cause = PlayheadCause::advance;`. En `:92` (dentro
de `select`), `e.cause = PlayheadCause::select;`.

En `host/src/bridge_events.cpp`, dentro de `sse_frame` (`:17-35`): **no hay rama por tipo de
evento**, el objeto se construye plano y con todos los campos siempre. Añadir una línea más a ese
inicializador, junto a `{"volume", e.volume},`:

```cpp
        {"cause", e.cause == spectra::PlayheadCause::advance ? "advance" : "select"},
```

Sale en todos los eventos, como ya pasa con `bus_id` o `loops_total`; es la forma que tiene el
archivo y no se cambia por un campo.

- [ ] **Step 4: Ejecutar los dos tests**

```
cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "select and advance report different playhead causes"
cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*playhead*cause*"
```

Esperado: **PASS**.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/events.h core/src/engine.cpp host/src/bridge_events.cpp core/tests/test_events.cpp host/tests/test_bridge_events.cpp
git commit -m "feat(core): playhead_moved says whether it was a select or an advance"
```

---

### Task 5: `RemoveCuesCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (clase nueva junto a `RemoveCueCommand`)
- Create: `core/tests/test_plural_commands.cpp`
- Modify: `core/CMakeLists.txt`

**Interfaces:**
- Consumes: `collect_subtree_ids` (Task 2), `move_playhead_off` (Task 3).
- Produces: `RemoveCuesCommand(const Show&, std::vector<std::string> ids)`; la Task 10 la construye
  desde el bridge.

- [ ] **Step 1: Escribir los tests que fallan**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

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
    // Appends N flat cues numbered 1..N; returns their ids in order.
    std::vector<std::string> build_flat(int n) {
        std::vector<std::string> ids;
        auto* list = engine.show().active_list();
        for (int i = 1; i <= n; ++i) {
            Cue c = Cue::make(std::to_string(i), "fake");
            ids.push_back(c.id);
            list->cues.push_back(c);
        }
        return ids;
    }
};
}  // namespace

TEST_CASE("removing several cues is one undo step") {
    Fixture f;
    auto ids = f.build_flat(4);
    f.engine.execute_command(std::make_unique<RemoveCuesCommand>(
        f.engine.show(), std::vector<std::string>{ids[0], ids[2]}));
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);

    REQUIRE(f.engine.undo());
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues.size() == 4);
    REQUIRE(cues[0].id == ids[0]);
    REQUIRE(cues[1].id == ids[1]);
    REQUIRE(cues[2].id == ids[2]);
    REQUIRE(cues[3].id == ids[3]);
}

TEST_CASE("the playhead survives a plural removal given in reverse order") {
    Fixture f;
    auto ids = f.build_flat(4);
    f.engine.select(ids[1]);
    f.engine.execute_command(std::make_unique<RemoveCuesCommand>(
        f.engine.show(), std::vector<std::string>{ids[2], ids[1]}));
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == ids[3]);
}
```

El segundo test es el que destapa el fallo de orden: sin el arreglo de la Task 3, el playhead acaba
en `ids[2]`, que también se borra.

- [ ] **Step 2: Registrar en CMake y ejecutar para verlos fallar**

Añadir `  tests/test_plural_commands.cpp` a `core/CMakeLists.txt`, compilar y ejecutar. Esperado:
**FAIL** de compilación (`RemoveCuesCommand` no existe).

- [ ] **Step 3: Implementar**

En `commands.h`, tras `RemoveCueCommand`:

```cpp
// Removes N cues as one undo step. Each location is recorded as the cue is
// taken, so it is an index into a tree the earlier takes have already shrunk.
// Reverting therefore walks the takes BACKWARDS: putting them back in the
// opposite order is what makes every saved index valid again. Sorting by index
// instead would interleave them ([a,b,c,d,e] minus a and c comes back as
// [a,c,b,d,e]).
class RemoveCuesCommand : public Command {
public:
    RemoveCuesCommand(const Show& show, std::vector<std::string> ids)
        : ids_(std::move(ids)) {
        for (const auto& id : ids_)
            if (const Cue* c = show.find_cue(id))
                collect_subtree_ids(*c, doomed_);
    }
    void apply(Show& show) override {
        taken_.clear();
        for (const auto& id : ids_) {
            auto loc = show.locate(id);
            auto cue = show.take_cue(id);
            if (loc && cue) taken_.push_back({*loc, std::move(*cue)});
        }
    }
    void revert(Show& show) override {
        for (auto it = taken_.rbegin(); it != taken_.rend(); ++it)
            show.insert_cue(it->first, it->second);
    }
    std::string label() const override {
        return "Remove " + std::to_string(ids_.size()) + " cues";
    }
    std::vector<std::string> cues_removed_on_apply() const override { return doomed_; }

private:
    std::vector<std::string> ids_;
    std::vector<std::string> doomed_;
    std::vector<std::pair<CueLocation, Cue>> taken_;
};
```

No hace falta `<algorithm>`: el `revert` recorre hacia atrás, sin ordenar.

- [ ] **Step 4: Ejecutar los dos tests**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "removing several cues is one undo step"
core\build\Debug\spectra-core-tests.exe "the playhead survives a plural removal given in reverse order"
```

Esperado: **PASS** los dos.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_plural_commands.cpp core/CMakeLists.txt
git commit -m "feat(core): RemoveCuesCommand removes N cues in one undo step"
```

---

### Task 6: `MoveCuesCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (tras `MoveCueCommand`)
- Test: `core/tests/test_plural_commands.cpp`

**Interfaces:**
- Produces: `MoveCuesCommand(std::vector<std::string> ids, CueLocation to)`; la Task 10 la construye
  desde el bridge.

- [ ] **Step 1: Escribir el test que falla**

```cpp
TEST_CASE("moving several cues lands them contiguous and in visible order") {
    Fixture f;
    auto ids = f.build_flat(5);          // 1 2 3 4 5
    f.engine.execute_command(std::make_unique<MoveCuesCommand>(
        std::vector<std::string>{ids[0], ids[1]},
        CueLocation{f.engine.show().active_list()->id, "", 3}));
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues.size() == 5);
    REQUIRE(cues[0].id == ids[2]);
    REQUIRE(cues[1].id == ids[3]);
    REQUIRE(cues[2].id == ids[4]);
    REQUIRE(cues[3].id == ids[0]);
    REQUIRE(cues[4].id == ids[1]);

    REQUIRE(f.engine.undo());
    auto& back = f.engine.show().active_list()->cues;
    for (std::size_t i = 0; i < ids.size(); ++i) REQUIRE(back[i].id == ids[i]);
}
```

El índice 3 se interpreta **sobre el árbol ya sin las cues movidas**, que es lo que el spec fija para
`computeMultiMove` y lo que la fase 2 enviará.

- [ ] **Step 2: Ejecutar para verlo fallar**

Esperado: **FAIL** de compilación.

- [ ] **Step 3: Implementar**

```cpp
// The target index is read against the tree WITHOUT the moved cues: the panel
// computes it that way (computeMultiMove), and take-then-insert would otherwise
// shift by however many of the moved cues sat before the target.
class MoveCuesCommand : public Command {
public:
    MoveCuesCommand(std::vector<std::string> ids, CueLocation to)
        : ids_(std::move(ids)), to_(std::move(to)) {}
    void apply(Show& show) override {
        from_.clear();
        std::vector<Cue> block;
        for (const auto& id : ids_) {
            auto loc = show.locate(id);
            auto cue = show.take_cue(id);
            if (loc && cue) { from_.push_back({*loc, cue->id}); block.push_back(std::move(*cue)); }
        }
        CueLocation at = to_;
        for (auto& cue : block) { show.insert_cue(at, cue); ++at.index; }
    }
    void revert(Show& show) override {
        // Backwards, for the same reason as RemoveCuesCommand: each recorded
        // index belongs to the tree as it was at that point of the removal.
        for (auto it = from_.rbegin(); it != from_.rend(); ++it)
            if (auto cue = show.take_cue(it->second)) show.insert_cue(it->first, std::move(*cue));
    }
    std::string label() const override {
        return "Move " + std::to_string(ids_.size()) + " cues";
    }

private:
    std::vector<std::string> ids_;
    CueLocation to_;
    std::vector<std::pair<CueLocation, std::string>> from_;
};
```

- [ ] **Step 4: Ejecutar y ver pasar**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "moving several cues lands them contiguous and in visible order"
```

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_plural_commands.cpp
git commit -m "feat(core): MoveCuesCommand moves a block in one undo step"
```

---

### Task 7: `EditCuesCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (tras `EditCueCommand`)
- Test: `core/tests/test_plural_commands.cpp`

**Interfaces:**
- Produces: `EditCuesCommand(std::vector<std::pair<Cue, Cue>> before_after)`; la Task 11 la construye
  desde el bridge tras expandir el patch.

- [ ] **Step 1: Escribir el test que falla**

```cpp
TEST_CASE("editing several cues is one undo step") {
    Fixture f;
    auto ids = f.build_flat(3);
    auto& cues = f.engine.show().active_list()->cues;
    std::vector<std::pair<Cue, Cue>> pairs;
    for (auto& c : cues) { Cue after = c; after.pre_wait = Ms{500}; pairs.push_back({c, after}); }

    f.engine.execute_command(std::make_unique<EditCuesCommand>(pairs));
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{500});

    REQUIRE(f.engine.undo());
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{0});
}
```

- [ ] **Step 2: Ejecutar para verlo fallar**

Esperado: **FAIL** de compilación.

- [ ] **Step 3: Implementar**

```cpp
// N cues, one undo entry. A cue that vanished between capture and apply is
// skipped rather than resurrected: find_cue returning null is the guard.
class EditCuesCommand : public Command {
public:
    explicit EditCuesCommand(std::vector<std::pair<Cue, Cue>> pairs)
        : pairs_(std::move(pairs)) {}
    void apply(Show& show) override {
        for (auto& [before, after] : pairs_)
            if (Cue* c = show.find_cue(after.id)) *c = after;
    }
    void revert(Show& show) override {
        for (auto& [before, after] : pairs_)
            if (Cue* c = show.find_cue(before.id)) *c = before;
    }
    std::string label() const override {
        return "Edit " + std::to_string(pairs_.size()) + " cues";
    }

private:
    std::vector<std::pair<Cue, Cue>> pairs_;
};
```

- [ ] **Step 4: Ejecutar y ver pasar**

```
core\build\Debug\spectra-core-tests.exe "editing several cues is one undo step"
```

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_plural_commands.cpp
git commit -m "feat(core): EditCuesCommand edits N cues in one undo step"
```

---

### Task 8: `AddCuesCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (tras `AddCueCommand`)
- Test: `core/tests/test_plural_commands.cpp`

**Interfaces:**
- Consumes: `collect_subtree_ids` (Task 2).
- Produces: `AddCuesCommand(CueLocation at, std::vector<Cue> cues)`; la Task 12 la construye desde el
  bridge y la fase 4 la usa para pegar y duplicar.

- [ ] **Step 1: Escribir el test que falla**

```cpp
TEST_CASE("undoing a paste stops the children it brought in") {
    Fixture f;
    Cue g = Cue::make("9", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("9.1", "fake"));
    std::string child_id = g.children[0].id;

    f.engine.execute_command(std::make_unique<AddCuesCommand>(
        CueLocation{f.engine.show().active_list()->id, "", 0}, std::vector<Cue>{g}));
    f.engine.trigger(child_id);
    REQUIRE(f.engine.live_count(child_id) == 1);

    REQUIRE(f.engine.undo());
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.live_count(child_id) == 0);
}
```

- [ ] **Step 2: Ejecutar para verlo fallar**

Esperado: **FAIL** de compilación.

- [ ] **Step 3: Implementar**

```cpp
// Paste and duplicate. Unlike AddCueCommand, the cues can be groups with
// children, so the revert hook has to report the whole subtree or the engine
// leaves their instances playing.
class AddCuesCommand : public Command {
public:
    AddCuesCommand(CueLocation at, std::vector<Cue> cues)
        : at_(std::move(at)), cues_(std::move(cues)) {}
    void apply(Show& show) override {
        CueLocation at = at_;
        for (const Cue& c : cues_) { show.insert_cue(at, c); ++at.index; }
    }
    void revert(Show& show) override {
        for (const Cue& c : cues_) show.take_cue(c.id);
    }
    std::string label() const override {
        return "Add " + std::to_string(cues_.size()) + " cues";
    }
    std::vector<std::string> cues_removed_on_revert() const override {
        std::vector<std::string> out;
        for (const Cue& c : cues_) collect_subtree_ids(c, out);
        return out;
    }

private:
    CueLocation at_;
    std::vector<Cue> cues_;
};
```

- [ ] **Step 4: Ejecutar y ver pasar**

```
core\build\Debug\spectra-core-tests.exe "undoing a paste stops the children it brought in"
```

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_plural_commands.cpp
git commit -m "feat(core): AddCuesCommand inserts a block in one undo step"
```

---

### Task 9: `ColorCuesCommand` acepta varias raíces

**Files:**
- Modify: `core/include/spectra/commands.h:118-130`
- Modify: `core/src/commands.cpp` (implementación de `apply`/`revert`)
- Test: `core/tests/test_plural_commands.cpp`

**Interfaces:**
- Produces: `ColorCuesCommand(std::vector<std::string> ids, std::uint32_t color)`. **El constructor de
  una sola cue se conserva** delegando en el plural, porque lo usa `color_cue` del bridge.

- [ ] **Step 1: Escribir el test que falla**

```cpp
TEST_CASE("colouring several cues is one undo step") {
    Fixture f;
    auto ids = f.build_flat(3);
    f.engine.execute_command(std::make_unique<ColorCuesCommand>(
        std::vector<std::string>{ids[0], ids[2]}, 0x336699u));
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues[0].color == 0x336699u);
    REQUIRE(cues[1].color == 0u);
    REQUIRE(cues[2].color == 0x336699u);

    REQUIRE(f.engine.undo());
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.color == 0u);
}
```

- [ ] **Step 2: Ejecutar para verlo fallar**

Esperado: **FAIL** de compilación (no hay constructor con vector).

- [ ] **Step 3: Implementar**

En `commands.h`, cambiar el miembro `cue_id_` por `ids_` y añadir los dos constructores:

```cpp
    ColorCuesCommand(std::string cue_id, std::uint32_t color)
        : ids_{std::move(cue_id)}, color_(color) {}
    ColorCuesCommand(std::vector<std::string> ids, std::uint32_t color)
        : ids_(std::move(ids)), color_(color) {}
```

En `core/src/commands.cpp`, el `apply` que hoy recorre la descendencia de una cue pasa a recorrer la
de cada id de `ids_`, acumulando en el mismo `old_colors_`. `revert` no cambia: ya restaura desde
`old_colors_`.

- [ ] **Step 4: Ejecutar y ver pasar**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "colouring several cues is one undo step"
core\build\Debug\spectra-core-tests.exe
```

Esperado: el test nuevo pasa y los que ya usaban el constructor de una cue siguen pasando.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_plural_commands.cpp
git commit -m "feat(core): ColorCuesCommand takes several roots"
```

---

### Task 10: Comandos plurales sencillos del bridge

**Files:**
- Modify: `host/src/bridge_commands.cpp` (junto a los singulares, `:262-304`)
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `RemoveCuesCommand` (Task 5), `MoveCuesCommand` (Task 6), `ColorCuesCommand` plural
  (Task 9).
- Produces: `remove_cues { cue_ids }`, `move_cues { cue_ids, location }`, y `color_cue` aceptando
  `cue_ids`. La fase 2 los llama.

- [ ] **Step 1: Escribir los tests que fallan**

En `host/tests/test_bridge_commands.cpp`. El idioma real del archivo es `EngineFixture f` +
`apply_command(f.ctx, body)` → `CommandResult` con `.ok` y `.error`, y el helper `two_cue_show()`
para una obra de dos cues (ver el test "color_cue on an unknown cue reports an error", `:895-901`):

```cpp
TEST_CASE("remove_cues removes every id it is given") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto& cues = f.engine.show().active_list()->cues;
    std::string id1 = cues[0].id, id2 = cues[1].id;

    CommandResult r = apply_command(f.ctx, {{"cmd", "remove_cues"},
                                            {"cue_ids", {id1, id2}}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.empty());
}

TEST_CASE("remove_cues rejects an unknown id without touching the show") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string id1 = f.engine.show().active_list()->cues[0].id;

    CommandResult r = apply_command(f.ctx, {{"cmd", "remove_cues"},
                                            {"cue_ids", {id1, "nope"}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);
}
```

El segundo fija el todo-o-nada del spec también para el borrado, no solo para `edit_cues`. Y un
tercero para la normalización, que es la decisión 5 del spec vista desde el bridge:

```cpp
TEST_CASE("remove_cues ignores a child listed next to its own group") {
    EngineFixture f;
    Show show;
    CueList list; list.id = "L1"; list.name = "Main";
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("1.1", "stub"));
    list.cues.push_back(g);
    list.cues.push_back(Cue::make("2", "stub"));
    show.lists.push_back(list);
    f.engine.load_show(show);

    auto& cues = f.engine.show().active_list()->cues;
    CommandResult r = apply_command(f.ctx, {{"cmd", "remove_cues"},
        {"cue_ids", {cues[0].id, cues[0].children[0].id}}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.size() == 1);   // only cue "2" left
}
```

Comprobar cómo construye obras el archivo (`two_cue_show()`) y el id de cue-type registrado en
`EngineFixture` antes de usar `"stub"`; el punto del test es el grupo con su hijo, no el tipo.

- [ ] **Step 2: Ejecutar para verlos fallar**

```
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "remove_cues removes every id it is given"
```

Esperado: **FAIL** (`unknown command`).

- [ ] **Step 3: Implementar**

En `bridge_commands.cpp`, junto a los singulares. Un helper primero:

```cpp
// Reads cue_ids[], fails if any id is unknown, and drops any id that already
// travels inside another one: every plural command is all-or-nothing, and a
// group plus one of its own children is an incoherent list the panel never
// sends but the bridge is public and must not trust (spec decision 5).
std::optional<std::vector<std::string>> need_cue_ids(
        const nlohmann::json& body, const spectra::Show& show, std::string& err) {
    if (!body.contains("cue_ids") || !body["cue_ids"].is_array()) { err = "missing cue_ids"; return std::nullopt; }
    std::vector<std::string> ids;
    for (const auto& j : body["cue_ids"]) {
        if (!j.is_string()) { err = "cue_ids must be strings"; return std::nullopt; }
        std::string id = j.get<std::string>();
        if (!show.find_cue(id)) { err = "no such cue: " + id; return std::nullopt; }
        ids.push_back(id);
    }
    if (ids.empty()) { err = "empty cue_ids"; return std::nullopt; }

    // Prune descendants of any other selected id.
    std::set<std::string> owned;
    for (const auto& id : ids) {
        std::vector<std::string> sub;
        spectra::collect_subtree_ids(*show.find_cue(id), sub);
        for (std::size_t i = 1; i < sub.size(); ++i) owned.insert(sub[i]);
    }
    std::vector<std::string> out;
    for (const auto& id : ids) if (!owned.count(id)) out.push_back(id);
    return out;
}
```

Requiere `#include <set>` en `bridge_commands.cpp` si no está.

y los tres comandos:

```cpp
        if (cmd == "remove_cues") {
            std::string err;
            auto ids = need_cue_ids(body, engine.show(), err);
            if (!ids) return {false, err};
            engine.execute_command(
                std::make_unique<spectra::RemoveCuesCommand>(engine.show(), *ids));
            return {true, {}};
        }
        if (cmd == "move_cues") {
            std::string err;
            auto ids = need_cue_ids(body, engine.show(), err);
            if (!ids) return {false, err};
            if (!body.contains("location")) return {false, "missing location"};
            engine.execute_command(
                std::make_unique<spectra::MoveCuesCommand>(*ids, location_from(body, engine)));
            return {true, {}};
        }
```

y en `color_cue`, antes del camino de `cue_id`, aceptar la forma plural:

```cpp
        if (cmd == "color_cue") {
            const auto color = static_cast<std::uint32_t>(body.value("color", 0)) & 0xFFFFFFu;
            if (body.contains("cue_ids")) {
                std::string err;
                auto ids = need_cue_ids(body, engine.show(), err);
                if (!ids) return {false, err};
                engine.execute_command(std::make_unique<spectra::ColorCuesCommand>(*ids, color));
                return {true, {}};
            }
            // ... camino singular actual, intacto ...
        }
```

- [ ] **Step 4: Ejecutar los tests**

```
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "remove_cues removes every id it is given"
host\build\Debug\spectra-host-tests.exe "remove_cues rejects an unknown id without touching the show"
```

Esperado: **PASS**.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): remove_cues, move_cues and a plural color_cue"
```

---

### Task 11: `edit_cues` con patch y `unset`

**Files:**
- Modify: `host/src/bridge_commands.cpp`
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `EditCuesCommand` (Task 7).
- Produces: `edit_cues { cue_ids, patch, unset? }`. La fase 3 lo llama desde el inspector.

**Reglas del spec que este comando implementa:**
- Fusión **superficial** en el primer nivel del objeto de cue, en el vocabulario de `cue_to_json`.
- `params` se **sustituye entero**, no se fusiona.
- `unset: ["clave", ...]` quita claves; sin él, la duración propia es inexpresable.
- Validación **entera antes de ejecutar**: tipo inmutable, número duplicado, `params` sobre tipos
  heterogéneos.

- [ ] **Step 1: Escribir los tests que fallan**

```cpp
TEST_CASE("edit_cues applies the same patch to every cue") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto& cues = f.engine.show().active_list()->cues;
    std::string id1 = cues[0].id, id2 = cues[1].id;

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {id1, id2}},
                                            {"patch", {{"pre_wait_ms", 500}}}});
    REQUIRE(r.ok);
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{500});
}

TEST_CASE("edit_cues unset clears the duration override") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string id1 = f.engine.show().active_list()->cues[0].id;
    f.engine.show().find_cue(id1)->duration_override = Ms{4000};

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {id1}},
                                            {"patch", nlohmann::json::object()},
                                            {"unset", {"duration_ms"}}});
    REQUIRE(r.ok);
    REQUIRE_FALSE(f.engine.show().find_cue(id1)->duration_override.has_value());
}

TEST_CASE("edit_cues refuses a params patch across different cue types") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto& cues = f.engine.show().active_list()->cues;
    // Make the two cues differ in type: the second becomes a group.
    cues[1].type = "group";
    cues[1].group_mode = GroupMode::timeline;

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {cues[0].id, cues[1].id}},
                                            {"patch", {{"params", {{"whatever", 1}}}}}});
    REQUIRE_FALSE(r.ok);
}
```

Comprobar antes de escribir que `two_cue_show()` deja las dos cues del mismo tipo; si no, ajustar el
tercer test para que el contraste de tipos siga siendo real.

- [ ] **Step 2: Ejecutar para verlos fallar**

Esperado: **FAIL** (`unknown command`).

- [ ] **Step 3: Implementar**

```cpp
        if (cmd == "edit_cues") {
            std::string err;
            auto ids = need_cue_ids(body, engine.show(), err);
            if (!ids) return {false, err};
            const nlohmann::json patch = body.value("patch", nlohmann::json::object());
            if (!patch.is_object()) return {false, "patch must be an object"};

            // params is an opaque per-type section: applying one across mixed
            // types would leave bodies no cue-type knows how to read.
            if (patch.contains("params")) {
                std::string t = engine.show().find_cue((*ids)[0])->type;
                for (const auto& id : *ids)
                    if (engine.show().find_cue(id)->type != t)
                        return {false, "params patch across mixed cue types"};
            }

            std::vector<std::pair<spectra::Cue, spectra::Cue>> pairs;
            for (const auto& id : *ids) {
                const spectra::Cue* current = engine.show().find_cue(id);
                nlohmann::json j = spectra::cue_to_json(*current);
                for (auto it = patch.begin(); it != patch.end(); ++it) j[it.key()] = it.value();
                if (body.contains("unset"))
                    for (const auto& k : body["unset"]) j.erase(k.get<std::string>());
                spectra::Cue after = spectra::cue_from_json(j);
                after.id = current->id;                       // the patch may not move a cue
                if (after.type != current->type) return {false, "cue type is immutable"};
                if (after.number != current->number) return {false, "cue number is per-cue"};
                pairs.push_back({*current, std::move(after)});
            }
            engine.execute_command(std::make_unique<spectra::EditCuesCommand>(pairs));
            for (const auto& id : *ids) engine.revalidate_cue(id);
            return {true, {}};
        }
```

El rechazo de `number` implementa la decisión 8 en el bridge: el número se edita por
`edit_cue`, de una en una, donde ya está la comprobación de duplicados.

Requiere `#include <spectra/show_io.h>` en `bridge_commands.cpp` si no está.

- [ ] **Step 4: Ejecutar los tres tests**

```
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "edit_cues applies the same patch to every cue"
host\build\Debug\spectra-host-tests.exe "edit_cues unset clears the duration override"
host\build\Debug\spectra-host-tests.exe "edit_cues refuses a params patch across different cue types"
```

Esperado: **PASS** los tres.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): edit_cues with a shallow patch and explicit unset"
```

---

### Task 12: `add_cues` devolviendo los ids

**Files:**
- Modify: `host/src/bridge_commands.cpp`
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `AddCuesCommand` (Task 8).
- Produces: `add_cues { location, cues }` → `r.data = { "cue_ids": [...] }`. La fase 4 lo usa para
  pegar y para seleccionar lo pegado.

- [ ] **Step 1: Escribir el test que falla**

```cpp
TEST_CASE("add_cues inserts the block and returns its ids") {
    EngineFixture f;
    std::string list_id = f.engine.show().active_list()->id;
    std::size_t before = f.engine.show().active_list()->cues.size();

    nlohmann::json cues = nlohmann::json::array();
    cues.push_back(cue_to_json(Cue::make("7", "fake")));
    cues.push_back(cue_to_json(Cue::make("8", "fake")));

    CommandResult r = apply_command(f.ctx, {
        {"cmd", "add_cues"},
        {"location", {{"list_id", list_id}, {"parent_id", ""}, {"index", 0}}},
        {"cues", cues}});
    REQUIRE(r.ok);
    REQUIRE(r.data["cue_ids"].size() == 2);
    REQUIRE(f.engine.show().active_list()->cues.size() == before + 2);
    REQUIRE(f.engine.show().find_cue(r.data["cue_ids"][0].get<std::string>()) != nullptr);
}
```

- [ ] **Step 2: Ejecutar para verlo fallar**

Esperado: **FAIL** (`unknown command`).

- [ ] **Step 3: Implementar**

```cpp
        if (cmd == "add_cues") {
            if (!body.contains("cues") || !body["cues"].is_array())
                return {false, "missing cues"};
            spectra::CueLocation loc = location_from(body, engine);
            if (!engine.show().find_list(loc.list_id)) return {false, "no such list"};
            std::vector<spectra::Cue> cues;
            std::vector<std::string> ids;
            for (const auto& j : body["cues"]) {
                spectra::Cue c = spectra::cue_from_json(j);
                if (c.id.empty() || engine.show().find_cue(c.id))
                    return {false, "cue id missing or already in the show"};
                ids.push_back(c.id);
                cues.push_back(std::move(c));
            }
            if (cues.empty()) return {false, "empty cues"};
            engine.execute_command(
                std::make_unique<spectra::AddCuesCommand>(loc, std::move(cues)));
            CommandResult r{true, {}};
            r.data = {{"cue_ids", ids}};
            return r;
        }
```

El rechazo de un id ya presente es lo que obliga a que la re-acuñación de la fase 4 ocurra **antes**
de llamar, y convierte un pegado mal re-acuñado en un error con nombre en vez de en dos cues con el
mismo id.

- [ ] **Step 4: Ejecutar y ver pasar**

```
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "add_cues inserts the block and returns its ids"
```

- [ ] **Step 5: Suite entera de host y core**

```
host\build\Debug\spectra-host-tests.exe
core\build\Debug\spectra-core-tests.exe
```

Esperado: sin regresiones; anotar los recuentos nuevos para el state.

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): add_cues inserts a block and returns the new ids"
```

---

### Task 13: `dev_server.py` aprende los comandos plurales y `cause`

**Files:**
- Modify: `host/tools/dev_server.py`

**Interfaces:**
- Consumes: la forma de los cinco comandos (Tasks 10-12).
- Produces: el sustituto offline que la sonda de la fase 2 va a medir.

**Por qué es una task y no un detalle:** el `dev_server` es lo único que hay al otro lado de la sonda
offline. Si no conoce los comandos, la sonda pasa midiendo un decorado — es la trampa de s86 (una
comprobación que leía un global del propio fixture) y de s85 (una sonda que no arrancaba su servidor).

- [ ] **Step 1: Leer cómo muta hoy el snapshot**

`dev_server.py` ya muta el snapshot y emite `show_edited` para `set_button`/`set_button_grid`; el
resto de comandos están enlatados. Leer esa parte y seguir su forma exacta, sin reescribirla.

- [ ] **Step 2: Implementar los cinco comandos sobre el snapshot en memoria**

`remove_cues`, `move_cues`, `edit_cues` (con `patch` y `unset`), `add_cues` (devolviendo `cue_ids`) y
`color_cue` con `cue_ids`. Cada uno muta el snapshot y emite `show_edited`, como los de botones.

- [ ] **Step 3: Añadir `cause` a los eventos `playhead_moved`**

El `select` enlatado emite `cause: "select"`; el `go` emite `cause: "advance"`. Sin esto, la fase 2
no puede probar offline la regla del colapso.

- [ ] **Step 4: Verificar a mano**

Arrancar el servidor y comprobar con `curl` (o el cliente que use el propio archivo) que
`remove_cues` con dos ids deja el snapshot con dos cues menos y que `playhead_moved` trae `cause`.
Recordar: el puerto del `dev_server` es **`:8765`**; `:9333` es el puerto CDP.

- [ ] **Step 5: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(dev-server): plural cue commands and the playhead cause"
```

---

### Task 14: Comprobación en negativo y cierre de la fase

**Files:**
- Modify: `state.md` (History + TODO)

- [ ] **Step 1: Ejecutar las tres suites y anotar los recuentos**

```
core\build\Debug\spectra-core-tests.exe
host\build\Debug\spectra-host-tests.exe
cd host/data/ui && node --test *.test.mjs
```

Esperado: core y host por encima del baseline (916/246 y 2250/484); UI sin cambio (220/29), porque
esta fase no toca el panel.

- [ ] **Step 2: Comprobar que el plugin sigue compilando**

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

Esperado: compila. El campo `cause` atraviesa el core y el bridge; si algún sitio de construcción de
`Event` quedó sin actualizar, sale aquí.

- [ ] **Step 3: Comprobación en negativo de los dos arreglos**

Los dos tests de las Tasks 1 y 3 ya se vieron fallar contra el código anterior, que es la
comprobación en negativo de esta fase. Anotar en el commit de cierre **qué falló y con qué mensaje**,
no "se comprobó".

- [ ] **Step 4: Actualizar `state.md`**

Entrada en History con: los dos bugs preexistentes encontrados leyendo y confirmados en ejecución,
los cinco comandos plurales, el campo `cause` y su motivo (dos paneles), y los recuentos nuevos.
Marcar la fase 1 como hecha en el TODO de multi-selección.

- [ ] **Step 5: Commit**

```bash
git add state.md
git commit -m "docs(state): multi-selection phase 1 done"
```

---

## Notas para quien ejecute

- **No tocar la UI en esta fase.** Nada de `host/data/ui/*` salvo que un test existente lo exija.
- **Los singulares del bridge se quedan como están.** Si un test antiguo empieza a fallar tras la
  Task 9, la causa probable es el constructor de una cue de `ColorCuesCommand`: debe seguir existiendo.
- **Si un test se ve pasar antes de escribir la implementación**, parar. Significa que mide otra cosa
  — el fallo más caro de este proyecto, repetido en s85, s86 y s90.
- **Nombres de `TEST_CASE` sin comas**: el filtro de Catch2 las lee como separador y contesta "No test
  cases matched" por cada mitad, un falso verde.
