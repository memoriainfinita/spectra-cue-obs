# Timeline seek / scrubbing Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Reposicionar la reproducción de una cue o grupo timeline mientras suena (scrub en vivo) y armar una posición de arranque en una cue/grupo parado (Load to Time).

**Architecture:** Un primitivo `Engine::seek(cue_id, position)` que, si hay instancia viva, reposiciona (hoja: `CueInstance::seek`; grupo: reconcilia hijos); si no la hay, arma un offset transitorio (`armed_`) que `begin`/`begin_group` aplican al arrancar. Un comando de bridge `seek_cue` y dos affordances de UI (barra de fila + regla del timeline) que emiten `seek_cue` al soltar.

**Tech Stack:** C++17 (core sin deps, host con OBS/Qt tras un seam), Catch2, Preact/htm (UI), sondas CDP offline contra `dev_server.py`.

## Global Constraints

- Core no depende de OBS ni Qt; el seam es `ObsBackend` (Real/Fake).
- El seek es transporte, nunca comando de undo (`engine.h:79`).
- Sin `<select>` nativo nuevo en el panel (regla CEF sesión 33): la UI de este slice no añade selects.
- Sin nombres de producto ("QLab" etc.) en comentarios de código.
- Tests: core `core\build\Debug\spectra-core-tests.exe`; host `host\build\Debug\spectra-host-tests.exe`.
  Build con `C:\Program Files\CMake\bin` antepuesto; rutas absolutas o `-S`/`-B`.
- `Ms` = `std::chrono::milliseconds` (`spectra::Ms`); literales `std::chrono_literals` (`500ms`).
- `reap()` (que borra instancias `done`) solo corre en `tick()`. Tras un `seek` sin `tick`, las
  instancias paradas siguen en `live_`: en los tests, hacer `step(0ms)` antes de leer `live_count`.

**Orden de dependencias:** el contrato del core (`CueInstance::seek` virtual) va en Task 1, antes de
que Tasks 2-3 (host) lo overrideen. No reordenar.

---

### Task 1: `CueInstance::seek` (contrato) + `Engine::seek` para una cue hoja viva

**Files:**
- Modify: `core/include/spectra/cue_type.h:54` (virtual `seek`, default no-op, junto a `update`)
- Modify: `core/include/spectra/engine.h` (declarar `void seek(...)`)
- Modify: `core/src/engine.cpp` (implementar `Engine::seek` — solo hoja viva)
- Modify: `core/tests/fake_cue_type.h` (grabar seeks en `FakeInstance`/`FakeProxy`)
- Test: `core/tests/test_seek.cpp` (crear)

**Interfaces:**
- Consumes: `Engine::live_of`, `Engine::cue_duration`.
- Produces:
  - `virtual void CueInstance::seek(Ms position) {}` (default no-op).
  - `void Engine::seek(const std::string& cue_id, Ms position)` — en esta task solo maneja **cue
    hoja viva**: clampa a `[0, total]` (no-op si `total` indefinido) y llama `media->seek` en toda
    instancia viva no-`done` con media. Grupo y armado llegan en Tasks 4-5.

- [ ] **Step 1: Añadir el virtual al contrato**

En `core/include/spectra/cue_type.h`, tras `update` (línea 54):

```cpp
    // Reposition playback to `position` (playback time from the audible start).
    // Default no-op: metadata-only and instant cue-types ignore it.
    virtual void seek(Ms position) {}
```

- [ ] **Step 2: Grabar seeks en el fake**

En `core/tests/fake_cue_type.h`, en `FakeInstance` (tras `last_update_`, línea 35):

```cpp
    std::vector<spectra::Ms> seeks;
```

En `FakeProxy`, tras `update` (línea 51):

```cpp
    void seek(spectra::Ms position) override { rec_->seeks.push_back(position); }
```

- [ ] **Step 3: Escribir los tests que fallan**

Crea `core/tests/test_seek.cpp`:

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
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("seek repositions a live leaf cue", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");                 // FakeCueType duration = 1000ms
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 400ms);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[0]->seeks[0] == 400ms);
}

TEST_CASE("seek clamps to [0, total]", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 5000ms);             // beyond 1000ms total
    REQUIRE(f.fake->created[0]->seeks.back() == 1000ms);
    f.engine.seek(a.id, Ms{-100});
    REQUIRE(f.fake->created[0]->seeks.back() == 0ms);
}

TEST_CASE("seek with indefinite duration is a no-op", "[seek]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 400ms);
    REQUIRE(f.fake->created[0]->seeks.empty());
}

TEST_CASE("seek hits every live instance of the cue", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.retrigger = RetriggerPolicy::new_instance;    // stack, don't restart in place
    f.engine.trigger(a.id, TriggerMode::direct);
    f.engine.trigger(a.id, TriggerMode::direct);
    REQUIRE(f.fake->created.size() == 2);
    f.engine.seek(a.id, 200ms);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[1]->seeks.size() == 1);
}
```

Añade `tests/test_seek.cpp` a la lista de tests en `core/CMakeLists.txt` (junto a `test_transport.cpp`).

- [ ] **Step 4: Compilar y ver que falla**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug
```
Expected: error `no member named 'seek' in 'Engine'`.

- [ ] **Step 5: Declarar e implementar `Engine::seek` (solo hoja)**

En `engine.h`, tras `void fade_to(...)` (línea 73-74):

```cpp
    // Reposition playback. Live leaf: seek its source(s). Live timeline group:
    // reconcile children (Task 4). Stopped cue: arm a start offset (Task 5).
    // Transport, never undo.
    void seek(const std::string& cue_id, Ms position);
```

En `engine.cpp`:

```cpp
void Engine::seek(const std::string& cue_id, Ms position) {
    auto total = cue_duration(cue_id);
    if (!total) return;                       // indefinite: no scale, no-op
    if (position < Ms{0}) position = Ms{0};
    if (position > *total) position = *total;
    for (auto& l : live_of(cue_id)) {
        if (l->state == CueState::done) continue;
        if (l->media) l->media->seek(position);
    }
}
```

- [ ] **Step 6: Compilar y correr**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[seek]"
```
Expected: PASS (4 casos).

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/cue_type.h core/include/spectra/engine.h core/src/engine.cpp core/tests/fake_cue_type.h core/tests/test_seek.cpp core/CMakeLists.txt
git commit -m "feat(core): CueInstance::seek contract and Engine::seek for live leaf cues"
```

---

### Task 2: `MediaPlayback::seek` (host, contra el seam)

**Files:**
- Modify: `host/include/spectra_host/media_playback.h` (tras `apply_in_point`, ~línea 65)
- Test: `host/tests/test_media_playback.cpp` (crear)

**Interfaces:**
- Consumes: `ObsBackend::pause_backing/seek_media/resume_backing` (ya usados por `apply_in_point`);
  `create_for_bus` fija `start_ms_` desde `settings.start_ms` (`media_playback.cpp:31`).
- Produces: `void MediaPlayback::seek(spectra::Ms t)` — reposiciona a `t` (tiempo de reproducción;
  suma el in-point interno `start_ms_`).

- [ ] **Step 1: Escribir el test que falla**

Crea `host/tests/test_media_playback.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/media_playback.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;
using namespace std::chrono_literals;

TEST_CASE("MediaPlayback::seek gates the source and offsets by the in-point", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);                    // bus-mode ctor (no channel)
    MediaSettings s;
    s.file = "a.wav";
    s.start_ms = 200ms;                       // in-point
    REQUIRE(mp.create_for_bus("m", s, {}));
    obs.sources.back()->media_ops.clear();    // ignore create ops

    mp.seek(500ms);

    auto& ops = obs.sources.back()->media_ops;
    REQUIRE(ops == std::vector<std::string>{"pause", "seek", "resume"});
    REQUIRE(obs.sources.back()->time == 700ms);   // 500 playback + 200 in-point
}

TEST_CASE("MediaPlayback::seek leaves a paused source paused", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    mp.pause();
    obs.sources.back()->media_ops.clear();

    mp.seek(300ms);

    auto& ops = obs.sources.back()->media_ops;
    REQUIRE(ops == std::vector<std::string>{"pause", "seek"});   // no resume
    REQUIRE(obs.sources.back()->paused == true);
}
```

Añade `tests/test_media_playback.cpp` a la lista de fuentes de test en `host/CMakeLists.txt`
(junto a `test_audio_cue.cpp`).

- [ ] **Step 2: Compilar y ver que falla**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
```
Expected: error `no member named 'seek' in 'MediaPlayback'`.

- [ ] **Step 3: Implementar `seek`**

En `media_playback.h`, tras `apply_in_point()` (termina ~línea 65):

```cpp
    // Reposition to playback time t (0 = first audible frame). Reuses the
    // in-point gate: pause the backing media so the demux thread honors the
    // seek without its EOF detector tripping, seek, then resume unless the
    // instance was already paused. t is offset by the in-point to land on the
    // real file position, consistent with apply_in_point.
    void seek(spectra::Ms t) {
        if (!handle_) return;
        bool was_paused = paused_;
        obs_.pause_backing(handle_);
        obs_.seek_media(handle_, t + start_ms_);
        if (!was_paused) obs_.resume_backing(handle_);
    }
```

- [ ] **Step 4: Compilar y correr**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[media_playback]"
```
Expected: PASS (2 casos).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/tests/test_media_playback.cpp host/CMakeLists.txt
git commit -m "feat(host): MediaPlayback::seek reuses the in-point gate"
```

---

### Task 3: `seek` en AudioCue y VideoCue

**Files:**
- Modify: `host/src/audio_cue.cpp` (clase `AudioCueInstance`, tras `resume`, ~línea 63)
- Modify: `host/src/video_cue.cpp` (clase de instancia de vídeo, junto a su `pause`/`resume`)
- Test: `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: `MediaPlayback::seek` (Task 2); `CueInstance::seek` virtual (Task 1); `BusFixture`
  (fixture del archivo: `obs`, `pool`, `events`, `buses` ya reconciliado con main + FX).
- Produces: `AudioCueInstance::seek` / la instancia de vídeo overridean `CueInstance::seek`
  reenviando a `mp_.seek`.

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_audio_cue.cpp`, añade (reusa el `BusFixture` y `make_audio` del archivo):

```cpp
TEST_CASE("audio cue instance forwards seek to the backing source", "[audio_cue]") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue cue = make_audio("a.wav");
    cue.params["media_in_ms"] = 0;
    cue.params["sends"] = nlohmann::json::array({{{"bus", spectra::kMainBusId}, {"level", 1.0}}});

    auto inst = type.create_instance(cue, {});
    REQUIRE(inst->start());
    f.member()->media_ops.clear();            // ignore create/in-point ops

    inst->seek(std::chrono::milliseconds{2500});

    REQUIRE(f.member()->time == std::chrono::milliseconds{2500});
    REQUIRE(f.member()->media_ops ==
            std::vector<std::string>{"pause", "seek", "resume"});
}
```

- [ ] **Step 2: Compilar y ver que falla**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[audio_cue]"
```
Expected: FAIL — `CueInstance::seek` es el no-op por defecto (Task 1), así que la fuente no recibe
ops y los asserts fallan.

- [ ] **Step 3: Implementar los overrides**

En `audio_cue.cpp`, tras `resume()` (línea ~63):

```cpp
    void seek(spectra::Ms position) override { mp_.seek(position); }
```

En `video_cue.cpp`, en la clase de instancia de vídeo, junto a su `pause`/`resume`, la misma línea:

```cpp
    void seek(spectra::Ms position) override { mp_.seek(position); }
```

- [ ] **Step 4: Compilar y correr**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[audio_cue]"
```
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): audio/video cue instances forward seek to MediaPlayback"
```

---

### Task 4: Reconciliación de grupo timeline en `Engine::seek`

**Files:**
- Modify: `core/include/spectra/engine.h` (firma de `start_instance` con `delay_override`; declarar `seek_group`)
- Modify: `core/src/engine.cpp` (`start_instance`, `seek` ramifica a grupo, `seek_group`)
- Test: `core/tests/test_seek.cpp`

**Interfaces:**
- Consumes: `children_of`, `stop_now`, `duration_of_cue`, `by_serial`, `timeline_.now()`,
  `handle_finished`.
- Produces:
  - `start_instance` acepta `std::optional<Ms> delay_override` que sustituye a `cue.pre_wait` al
    programar el `begin`.
  - `void Engine::seek_group(const LivePtr& group, Ms position)` — reconcilia hijos; hoja viva en
    ventana se seekea en sitio, hoja no-viva/pre-waiting se rearranca, pasado se para, futuro se
    reprograma a `off - T`.

- [ ] **Step 1: Escribir los tests que fallan**

Añade a `core/tests/test_seek.cpp` (fuera del `namespace` anónimo del fixture; un segundo
`namespace {}` anónimo es válido y se fusiona):

```cpp
namespace {
Cue* build_timeline(Fixture& f, Ms child2_off) {
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("1.1", "fake"));   // window [0, 1000)
    Cue c2 = Cue::make("1.2", "fake");
    c2.pre_wait = child2_off;                          // window [off, off+1000)
    g.children.push_back(c2);
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    return &list->cues.back();
}
}  // namespace

TEST_CASE("seek a timeline group reconciles its children", "[seek]") {
    Fixture f;
    Cue* g = build_timeline(f, 2000ms);   // 1.1:[0,1000)  1.2:[2000,3000)
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);              // only 1.1 started

    f.engine.seek(g->id, 2500ms);          // 1.1 past, 1.2 in-window at 500
    f.step(0ms);                            // reap the stopped instances

    REQUIRE(f.engine.live_count(g->children[0].id) == 0);   // 1.1 stopped
    REQUIRE(f.engine.live_count(g->children[1].id) == 1);   // 1.2 running
    REQUIRE(f.fake->created.size() == 2);                   // 1.2 created on start
    REQUIRE(f.fake->created.back()->seeks.back() == 500ms);
}

TEST_CASE("seek backward reschedules a future child", "[seek]") {
    Fixture f;
    Cue* g = build_timeline(f, 2000ms);
    f.engine.trigger(g->id);
    f.engine.seek(g->id, 2500ms);
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->children[1].id) == 1);   // 1.2 running

    f.engine.seek(g->id, 0ms);             // back to start
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->children[0].id) == 1);   // 1.1 restarted
    auto st12 = f.engine.live_states(g->children[1].id);
    REQUIRE(st12.size() == 1);
    REQUIRE(st12[0] == CueState::pre_waiting);              // 1.2 future again

    f.step(2000ms);                                         // 1.2 fires at its offset
    REQUIRE(f.engine.live_states(g->children[1].id)[0] == CueState::running);
}
```

- [ ] **Step 2: Compilar y ver que falla**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug
```
Expected: FAIL — `seek` sobre el grupo no reconcilia (los `live_count`/`live_states` no cuadran).

- [ ] **Step 3: `start_instance` con delay override**

En `engine.h`, cambia la firma (línea ~144):

```cpp
    LivePtr start_instance(const Cue& cue, std::uint64_t parent_serial = 0,
                           bool out_of_sequence = false,
                           std::optional<Ms> delay_override = std::nullopt);
```

En `engine.cpp`, en `start_instance`, sustituye el bloque de pre-espera (líneas 147-156) por:

```cpp
    Ms delay = delay_override.value_or(cue.pre_wait);
    if (delay > Ms{0}) {
        live->state = CueState::pre_waiting;
        std::uint64_t serial = live->serial;
        timeline_.schedule_in(delay, [this, serial] {
            if (auto l = by_serial(serial))
                if (l->state == CueState::pre_waiting) begin(l);
        }, serial);
    } else {
        begin(live);
    }
    return live;
```

- [ ] **Step 4: Ramificar `seek` a grupo e implementar `seek_group`**

En `engine.h`, declara junto a los helpers privados (tras `begin_group`, línea ~147):

```cpp
    void seek_group(const LivePtr& group, Ms position);
```

En `engine.cpp`, reemplaza el cuerpo de `Engine::seek` por (añade la ramificación a grupo):

```cpp
void Engine::seek(const std::string& cue_id, Ms position) {
    auto total = cue_duration(cue_id);
    if (!total) return;
    if (position < Ms{0}) position = Ms{0};
    if (position > *total) position = *total;
    const Cue* cue = show_.find_cue(cue_id);
    if (cue && cue->group_mode == GroupMode::timeline) {
        for (auto& g : live_of(cue_id))
            if (g->state != CueState::done) seek_group(g, position);
        return;
    }
    for (auto& l : live_of(cue_id)) {
        if (l->state == CueState::done) continue;
        if (l->media) l->media->seek(position);
    }
}
```

Añade `seek_group` (tras `begin_group`, ~línea 283):

```cpp
void Engine::seek_group(const LivePtr& group, Ms T) {
    const Cue& g = group->snapshot;
    // Guard the pending count so a child_done during teardown can't finish the
    // group mid-reconciliation; the real count is set at the end.
    group->children_pending = static_cast<int>(g.children.size()) + 1;

    auto live_children = children_of(group->serial);
    auto find_live = [&](const std::string& id) -> LivePtr {
        for (auto& c : live_children)
            if (c->cue_id == id && c->state != CueState::done) return c;
        return nullptr;
    };

    int pending = 0;
    for (const Cue& child : g.children) {
        Ms off = child.pre_wait;
        auto d = duration_of_cue(child);
        bool past = d && (off + *d <= T);
        bool in_window = (T >= off) && (!d || T < off + *d);
        LivePtr inst = find_live(child.id);

        if (in_window) {
            if (inst && inst->media && inst->state == CueState::running) {
                inst->media->seek(T - off);            // playing: reposition in place
            } else {
                if (inst) stop_now(inst);              // pre-waiting/media-less: rebuild
                auto started = start_instance(child, group->serial,
                                              group->out_of_sequence, Ms{0});
                if (started->media) started->media->seek(T - off);
            }
            ++pending;
        } else if (past) {
            if (inst) stop_now(inst);
        } else {  // future: off > T
            if (inst) stop_now(inst);
            start_instance(child, group->serial, group->out_of_sequence, off - T);
            ++pending;
        }
    }

    group->elapsed = T;
    group->last_now = timeline_.now();
    group->children_pending = pending;
    if (pending == 0) handle_finished(group);
}
```

- [ ] **Step 5: Compilar y correr todo el core**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe
```
Expected: PASS (todos, incluidos `[seek]` y `[groups]` sin regresión).

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_seek.cpp
git commit -m "feat(core): timeline group reconciliation in Engine::seek"
```

---

### Task 5: Load to Time (offset armado transitorio)

**Files:**
- Modify: `core/include/spectra/engine.h` (miembro `armed_`)
- Modify: `core/src/engine.cpp` (`seek` arma si no hay instancia; `begin`/`begin_group` aplican; limpiar en `select`/`go`)
- Test: `core/tests/test_seek.cpp`

**Interfaces:**
- Consumes: `Engine::seek`, `begin`, `begin_group`, `seek_group`, `select`, `go`.
- Produces: `std::optional<std::pair<std::string, Ms>> armed_`. `seek` sobre una cue sin instancia
  viva escribe `armed_`; el arranque de esa cue lo aplica y lo limpia; `select`/`go` a otra cue lo
  limpian.

- [ ] **Step 1: Escribir los tests que fallan**

Añade a `core/tests/test_seek.cpp`:

```cpp
TEST_CASE("Load to Time arms a stopped leaf and GO starts from the offset", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.select(a.id);
    f.engine.seek(a.id, 400ms);            // no live instance -> arm
    REQUIRE(f.engine.live_count(a.id) == 0);
    f.engine.go();                          // fires the playhead cue (a)
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[0]->seeks[0] == 400ms);
}

TEST_CASE("Load to Time arms a stopped timeline group", "[seek]") {
    Fixture f;
    Cue* g = build_timeline(f, 2000ms);
    f.engine.select(g->id);
    f.engine.seek(g->id, 2500ms);          // arm at 2500
    REQUIRE(f.engine.live_count(g->id) == 0);
    f.engine.trigger(g->id);
    f.step(0ms);                            // reap the 1.1 started-then-stopped
    REQUIRE(f.engine.live_count(g->children[0].id) == 0);   // 1.1 past
    REQUIRE(f.engine.live_count(g->children[1].id) == 1);   // 1.2 in-window
    REQUIRE(f.fake->created.back()->seeks.back() == 500ms);
}

TEST_CASE("moving the playhead clears an armed offset", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.select(a.id);
    f.engine.seek(a.id, 400ms);            // arm a
    f.engine.select(b.id);                  // move playhead -> clears
    f.engine.select(a.id);
    f.engine.trigger(a.id);
    REQUIRE(f.fake->created[0]->seeks.empty());   // no armed seek applied
}
```

- [ ] **Step 2: Compilar y ver que falla**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug
```
Expected: FAIL (el arranque no aplica ningún offset; `seeks` vacío donde se espera 400/500).

- [ ] **Step 3: Añadir el miembro y armar en `seek`**

En `engine.h`, en la sección de miembros privados (junto a `transport_paused_`, ~línea 181):

```cpp
    // Load to Time: a single transient start offset for the playhead cue,
    // applied at begin() and cleared on start or playhead move. Never serialized.
    std::optional<std::pair<std::string, Ms>> armed_;
```

En `engine.cpp`, reemplaza el cuerpo de `Engine::seek` por (arma si no hay instancia viva):

```cpp
void Engine::seek(const std::string& cue_id, Ms position) {
    auto total = cue_duration(cue_id);
    if (!total) return;
    if (position < Ms{0}) position = Ms{0};
    if (position > *total) position = *total;

    bool has_live = false;
    for (auto& l : live_of(cue_id))
        if (l->state != CueState::done) { has_live = true; break; }
    if (!has_live) { armed_ = {cue_id, position}; return; }   // Load to Time

    const Cue* cue = show_.find_cue(cue_id);
    if (cue && cue->group_mode == GroupMode::timeline) {
        for (auto& g : live_of(cue_id))
            if (g->state != CueState::done) seek_group(g, position);
        return;
    }
    for (auto& l : live_of(cue_id)) {
        if (l->state == CueState::done) continue;
        if (l->media) l->media->seek(position);
    }
}
```

- [ ] **Step 4: Aplicar el offset en `begin`/`begin_group`**

En `begin` (rama leaf), tras el bloque que maneja el fallo de start (líneas 214-217) y antes de
`if (live->media && cue.duration_override)` (línea 219), inserta:

```cpp
        if (live->media && armed_ && armed_->first == cue.id) {
            live->media->seek(armed_->second);
            armed_.reset();
        }
```

En `begin_group`, reemplaza el `case GroupMode::timeline:` (líneas 262-268) por:

```cpp
    case GroupMode::timeline:
        live->elapsed = Ms{0};
        live->last_now = timeline_.now();
        live->children_pending = static_cast<int>(g.children.size());
        for (const Cue& child : g.children)
            start_instance(child, live->serial, live->out_of_sequence);
        if (armed_ && armed_->first == g.id) {
            Ms at = armed_->second;
            armed_.reset();
            seek_group(live, at);
        }
        break;
```

- [ ] **Step 5: Limpiar el offset al mover el playhead**

En `Engine::select` (línea 69-79), tras `list->playhead_cue_id = cue_id;`:

```cpp
    if (armed_ && armed_->first != cue_id) armed_.reset();
```

En `Engine::go` (línea 53-67), tras `list->playhead_cue_id = next_in_sequence(*list, fired);`
(línea 57), añade (conserva el offset de la cue que se dispara, descarta cualquier otro):

```cpp
    if (armed_ && armed_->first != fired) armed_.reset();
```

- [ ] **Step 6: Compilar y correr todo el core**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe
```
Expected: PASS (todos, sin regresión en `[transport]`/`[groups]`/`[go]`).

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_seek.cpp
git commit -m "feat(core): Load to Time armed offset applied at begin"
```

---

### Task 6: Comando de bridge `seek_cue`

**Files:**
- Modify: `host/src/bridge_commands.cpp` (junto a `stop_cue`/`play_cue`, ~línea 80-93)
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `Engine::seek` (Tasks 1, 4, 5), `apply_command`.
- Produces: comando `seek_cue` con payload `{cue_id, position_ms}`.

- [ ] **Step 1: Escribir el test que falla**

En `host/tests/test_bridge_commands.cpp`, añade (mismo patrón que `play_cue`: `EngineFixture` +
`HoldType` + `hold_cue_show`). El test verifica el contrato de aceptación (cue_id requerido,
payload bien formado aceptado); el reposicionamiento ya se testea en core:

```cpp
TEST_CASE("seek_cue accepts cue_id and position_ms") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    f.engine.load_show(hold_cue_show());
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "seek_cue"}}).ok);   // missing cue_id
    REQUIRE(apply_command(f.ctx, {{"cmd", "seek_cue"}, {"cue_id", "c1"}, {"position_ms", 500}}).ok);
}
```

- [ ] **Step 2: Compilar y ver que falla**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "seek_cue accepts cue_id and position_ms"
```
Expected: FAIL — `seek_cue` cae en el default (comando desconocido → ok=false), así que el segundo `REQUIRE(...ok)` falla.

- [ ] **Step 3: Implementar el comando**

En `bridge_commands.cpp`, tras el bloque `stop_cue` (línea 85), añade:

```cpp
        if (cmd == "seek_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.seek(id, spectra::Ms{body.value("position_ms", 0)});
            return {true, {}};
        }
```

- [ ] **Step 4: Compilar y correr**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "seek_cue accepts cue_id and position_ms"
```
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): seek_cue bridge command"
```

---

### Task 7: `dev_server.py` refleja `seek_cue` y sirve una cue viva

**Files:**
- Modify: `host/tools/dev_server.py` (dispatch de comandos ~línea 282-296; fixture SNAPSHOT `live`)

**Interfaces:**
- Consumes: nada nuevo.
- Produces: el server acepta `seek_cue` (ya devuelve `ok` por defecto) y expone `LAST_POST` para que las sondas verifiquen el `position_ms`; una entrada `live` en el SNAPSHOT para que la fila pinte barra de progreso arrastrable.

- [ ] **Step 1: Reflejar seek_cue y bumpear generación**

En el dispatch (tras el `elif cmd.get("cmd") == "edit_cue":` block, ~línea 296), añade:

```python
            elif cmd.get("cmd") == "seek_cue":
                # Reflect a live progress move so the row bar re-renders offline.
                cid = cmd.get("cue_id", "")
                total = 1000  # fixture leaf duration (ms)
                SNAPSHOT.setdefault("live", {})[cid] = {
                    "progress": min(1.0, max(0.0, cmd.get("position_ms", 0) / total)),
                    "state": "running",
                }
                GENERATION += 1
```

- [ ] **Step 2: Sembrar una cue viva en el fixture**

Busca la definición de `SNAPSHOT` (cerca de la línea 60, donde se preselecciona `g1b`) y asegúrate de que tiene una clave `live` con al menos una cue reproduciéndose, para que la barra de fila exista antes de arrastrar. Si no existe, añade tras la construcción del SNAPSHOT:

```python
SNAPSHOT.setdefault("live", {})
# a leaf cue shown as playing at 30% so its row renders a draggable progress bar
SNAPSHOT["live"]["g1b"] = {"progress": 0.3, "state": "running"}
```

(Usa el id de una cue hoja real del fixture; `g1b` es la media cue preseleccionada según el comentario de la línea 60. Ajusta si el id difiere.)

- [ ] **Step 3: Verificar que el server arranca**

Run:
```
python host/tools/dev_server.py &
```
Luego en otra shell:
```
curl -s -X POST http://127.0.0.1:8765/cmd -d "{\"cmd\":\"seek_cue\",\"cue_id\":\"g1b\",\"position_ms\":500}"
```
Expected: `{"ok": true}`. Para el server tras verificar.

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(host): dev_server reflects seek_cue and serves a live cue"
```

---

### Task 8: Scrub de la barra de fila (UI)

**Files:**
- Modify: `host/data/ui/app.js` (fila de cue, ~línea 339-368; la barra `.progress`)
- Modify: `host/data/ui/styles.css` (cursor/hit-area de la pista de scrub)

**Interfaces:**
- Consumes: `postCmd` (`/api.js`), `st.live`, `st.durations`, `st.playheads`, `st.activeListId`.
- Produces: arrastrar la barra de una fila viva, o la pista de la fila del playhead parada, emite `seek_cue {cue_id, position_ms}` al soltar.

- [ ] **Step 1: Escribir la sonda que falla**

Crea `host/tools/debug/probe_seek_row.py` a partir de `host/tools/debug/probe.py` (reusa su arranque de Chrome headless + CDP + `--window-size 1400,1400`; no reescribir de cero). La sonda debe:
1. Navegar fresco al panel servido por `dev_server`.
2. Localizar la fila viva (`.row` con `.progress`), simular un `pointerdown` en su barra, `pointermove` a ~60% del ancho, `pointerup`.
3. Leer `LAST_POST` del server (endpoint o variable expuesta) y afirmar `cmd == "seek_cue"`, `cue_id` correcto, `position_ms` ≈ 0.6 × 1000 = 600 (±50).
4. Afirmar que **no** se emitió `seek_cue` durante el `pointermove` (solo al `pointerup`): contar posts.

Expected en primer run: FAIL (la barra no es interactiva todavía).

- [ ] **Step 2: Implementar el arrastre en la barra**

En `app.js`, donde se pinta `.progress` (línea 367-368), envuelve la barra en una pista interactiva. Sustituye el fragmento:

```js
          ${live && live.progress > 0 ? html`<div class="progress"
              style=${`width:${(live.progress * 100).toFixed(1)}%`}></div>` : null}
```

por (define `onSeekDown` en el componente de fila, con `cue`, `st` en scope):

```js
          ${seekable(cue, st) ? html`<div class="seektrack" onPointerDown=${onSeekDown}>
              <div class="progress" style=${`width:${seekPct(cue, st)}%`}></div>
            </div>` : null}
```

Añade en el mismo módulo (junto a las otras helpers de fila):

```js
// A row is scrubbable if it has a finite duration and is either live or the
// standing-by playhead cue (Load to Time on a stopped cue).
function seekable(cue, st) {
  const dur = st.durations[cue.id];
  if (dur == null) return false;
  const live = st.live[cue.id];
  const isPlayhead = st.playheads[st.activeListId] === cue.id;
  return (live && live.progress != null) || isPlayhead;
}
function seekPct(cue, st) {
  const live = st.live[cue.id];
  return live && live.progress ? (live.progress * 100).toFixed(1) : "0";
}
```

Y el handler (arrastre con preview visual, commit al soltar):

```js
const onSeekDown = (e) => {
  const dur = st.durations[cue.id];
  if (dur == null) return;
  e.preventDefault(); e.stopPropagation();
  const track = e.currentTarget;
  const bar = track.querySelector(".progress");
  const rect = track.getBoundingClientRect();
  let ratio = 0;
  const move = (ev) => {
    ratio = Math.min(1, Math.max(0, (ev.clientX - rect.left) / rect.width));
    bar.style.width = (ratio * 100).toFixed(1) + "%";
  };
  move(e);
  const up = () => {
    window.removeEventListener("pointermove", move);
    window.removeEventListener("pointerup", up);
    postCmd("seek_cue", { cue_id: cue.id, position_ms: Math.round(ratio * dur) });
  };
  window.addEventListener("pointermove", move);
  window.addEventListener("pointerup", up);
};
```

- [ ] **Step 3: Estilo de la pista**

En `styles.css`, añade (reusa las variables de color existentes del `.progress`):

```css
.seektrack { position: absolute; inset: 0; cursor: pointer; }
.seektrack .progress { pointer-events: none; }
```

Ajusta el posicionamiento para no romper el layout de la fila (la pista cubre la zona donde hoy vive `.progress`; si `.progress` estaba dentro de una celda concreta, limita `.seektrack` a esa celda en lugar de `inset:0`).

- [ ] **Step 4: Correr la sonda**

Run:
```
python host/tools/debug/probe_seek_row.py
```
Expected: PASS — un solo `seek_cue` al soltar, `position_ms` ≈ 600.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css host/tools/debug/probe_seek_row.py
git commit -m "feat(ui): scrub the row progress bar to seek (commit on release)"
```

---

### Task 9: Scrub de la regla del timeline (UI)

**Files:**
- Modify: `host/data/ui/timeline.js` (`Ruler`/`TimelinePanel`, líneas 15-22, 161-189)

**Interfaces:**
- Consumes: `postCmd`, `pxToMs` (`timeline_geom.mjs`), `st.live`, `st.durations`.
- Produces: clic/arrastre en la regla del timeline emite `seek_cue` sobre el grupo enfocado al soltar.

- [ ] **Step 1: Escribir la sonda que falla**

Crea `host/tools/debug/probe_seek_ruler.py` (base en `probe.py`). Con el fixture del timeline (un grupo timeline enfocado, vivo o parado):
1. Navegar fresco; abrir el timeline panel.
2. `pointerdown` en `.tl-ruler` a un x conocido (p.ej. 300px), `pointerup`.
3. Afirmar `LAST_POST.cmd == "seek_cue"`, `cue_id` = id del grupo, `position_ms` ≈ `pxToMs(300, pxPerSec)`.

Expected primer run: FAIL (la regla no responde).

- [ ] **Step 2: Hacer la regla interactiva**

En `timeline.js`, en `TimelinePanel`, añade un handler que traduzca x→ms y emita al soltar. Tras obtener `group` y `pxPerSec` (línea 162-165), define:

```js
  const onRulerDown = (e) => {
    const total = st.durations[group.id];
    if (total == null) return;
    e.preventDefault();
    const canvas = e.currentTarget;                 // .tl-canvas
    const rect = canvas.getBoundingClientRect();
    let ms = 0;
    const move = (ev) => {
      const x = Math.max(0, ev.clientX - rect.left);
      ms = Math.min(total, Math.max(0, pxToMs(x, pxPerSec)));
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: group.id, position_ms: Math.round(ms) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
```

Cablea el handler en el contenedor del canvas. Cambia la línea de `.tl-canvas` (línea 179):

```js
      <div class="tl-canvas" style=${`width:${widthPx}px`} onPointerDown=${onRulerDown}>
```

Para no robar los `pointerdown` de los bloques (que ya tienen su `onBodyDown` con `stopPropagation`), verifica que los handlers de `Track` llaman `e.stopPropagation()` (lo hacen: `onBodyDown`/`onHandleDown`/`onLeftDown` en `timeline.js:59,83,115`). Así arrastrar un bloque no dispara el seek; solo el clic en la regla/zona vacía.

- [ ] **Step 3: Correr la sonda**

Run:
```
python host/tools/debug/probe_seek_ruler.py
```
Expected: PASS — `seek_cue` sobre el grupo con el `position_ms` esperado.

- [ ] **Step 4: Correr todas las sondas de UI y ambas suites**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe
python host/tools/debug/probe_seek_row.py && python host/tools/debug/probe_seek_ruler.py
```
Expected: todo verde.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/timeline.js host/tools/debug/probe_seek_ruler.py
git commit -m "feat(ui): scrub the timeline ruler to seek the focused group"
```

---

### Task 10: Recompilar el plugin, desplegar y smoke

**Files:**
- Ninguno de código nuevo; recompilación del plugin OBS.

**Interfaces:**
- Consumes: todo lo anterior.
- Produces: `spectra-obs.dll` con el seek en vivo y Load to Time, desplegado en OBS.

- [ ] **Step 1: Recompilar el plugin**

Run (rutas absolutas; ver `state.md` → Build → Plugin OBS):
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` recompilado.

- [ ] **Step 2: Archivar el dll desplegado y copiar el nuevo**

Cerrar OBS primero (el dll queda bloqueado). Archivar el dll instalado con sufijo de fecha antes de sobreescribir (regla: nunca sobreescribir sin archivar), luego copiar el nuevo a
`%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\spectra-obs.dll`. Copiar también `host/data/ui/*` cambiados (app.js, styles.css, timeline.js) al `data\` instalado.

- [ ] **Step 3: Relanzar OBS y smoke del usuario**

Relanzar OBS. Smoke a recorrer con el usuario:
1. Cue de audio sonando → arrastrar su barra de fila → el audio salta al soltar.
2. Grupo timeline sonando → arrastrar la regla → los hijos se recolocan (el que toca suena desde su punto, los pasados callan, los futuros esperan).
3. Cue parada en el playhead → arrastrar su pista → GO arranca desde ahí (Load to Time).
4. Grupo timeline parado → clic en la regla → GO arranca desde ese punto.

- [ ] **Step 4: Commit (si hubo ajustes de despliegue) y cierre**

Registrar en `state.md`: cerrar el TODO "Timeline seek (scrubbing)", añadir entrada en History, y anotar el backup del dll.

---

## Notas de alcance (de la spec)

Fuera de v1: campo numérico de Load to Time y negativos-desde-el-final; scrub continuo (seek por frame); pre-carga fiel (instancia pausada sin sonar); reconciliación interna de subgrupos anidados a un punto interno; hijo con `duration_override` re-arrancado en ventana cuyo auto-stop se programa a duración completa desde el seek (el fin natural de media no se ve afectado); loop desde el in-point.
