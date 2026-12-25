# Spectra Host + Audio Cue Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the OBS plugin host that runs `spectra-core` on a real thread and registers a fully working audio cue-type, delivering a plugin that loads in OBS and fires real audio cues end-to-end (start, retrigger, fade, pause, panic).

**Architecture:** The host depends on an abstract `ObsBackend` seam instead of calling libobs directly, so every piece of cue-type logic (param parsing, level-matrix → track-mask mapping, channel acquisition, fade ramp, callback wiring) is unit-tested against a `FakeObsBackend` with no OBS present — matching how the core was tested. Only one thin `RealObsBackend` and the plugin entry point touch libobs, and those are covered by a manual smoke-test checklist (design §6). Two small core additions make the seam sound: callback marshaling onto the engine thread, and a per-tick `update()` heartbeat for instances to drive fades and progress deterministically.

**Tech Stack:** C++17, CMake ≥3.28, Catch2 v3 (vendored in `core/third_party/`), nlohmann/json (vendored), libobs / obs-frontend-api / Qt6 + obs-browser panel API (real backend and plugin entry only).

## Global Constraints

- C++17. `// SPDX-License-Identifier: GPL-3.0` header on every new source and header file.
- CMake generator uses the CMake at `C:\Program Files\CMake\bin` (not on the session PATH — prepend it).
- Code, comments, commits in English. No emojis anywhere, including logs and test names.
- Vendored deps only for the test target: reuse `core/third_party/catch2` and `core/third_party/nlohmann`. The test target must build and run with **no** OBS, Qt, or libobs dependency.
- The core library `spectra-core` is consumed as-is except for the two additions in Tasks 1-2. Do not change core behavior otherwise; the existing 386 assertions must stay green.
- The show never stops because of an error (spec §5): a cue-type that throws or fails to start marks the cue broken; the sequence continues.
- All timing goes through the injected clock / `Timeline::now()`, never wall-clock directly, so global pause freezes it (spec §1).
- Media paths resolve relative to the show file when present (spec §3); the host receives already-resolved absolute paths from the cue's `target`/`params` — path resolution stays in the core and is out of scope here.

---

### Task 1: Core — marshal cue-type callbacks onto the engine thread

**Problem:** `Engine::begin` wires `on_finished`/`on_progress`/`on_error` to run engine mutations directly (`engine.cpp:123-139`). A real media source signals "ended" on an OBS thread, so these would mutate `live_` off the engine thread, racing `tick()`. Route every callback body through an injectable marshaler; `EngineThread` sets it to post onto its single queue.

**Files:**
- Modify: `core/include/spectra/engine.h` (add `set_marshaler`, member)
- Modify: `core/src/engine.cpp` (wrap the three callbacks; default marshaler)
- Modify: `core/include/spectra/engine_thread.h` and `core/src/engine_thread.cpp` (wire the marshaler to `post`)
- Test: `core/tests/test_marshaling.cpp` (create)
- Modify: `core/CMakeLists.txt` (add test file to the test target sources)

**Interfaces:**
- Produces: `void Engine::set_marshaler(std::function<void(std::function<void()>)> marshal);` — the engine calls `marshal(work)` for every cue-type callback body; `work()` runs the actual engine mutation. Default marshaler runs `work` inline (preserves current single-threaded test behavior).
- Consumes: nothing new.

- [ ] **Step 1: Write the failing test**

Add to `core/tests/test_marshaling.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/events.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

#include <thread>
#include <vector>

using namespace spectra;

TEST_CASE("cue-type callbacks route through the marshaler") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();   // id() == "fake"
    registry.register_type(fake);
    Engine engine(clock, registry, bus);

    // Marshaler that defers work instead of running it inline.
    std::vector<std::function<void()>> deferred;
    engine.set_marshaler([&deferred](std::function<void()> w) { deferred.push_back(std::move(w)); });

    // A show with one armed cue whose finish should emit cue_finished.
    Show show;
    CueList list; list.id = "L";
    Cue c = Cue::make("1", "fake"); c.armed = true;
    std::string cid = c.id;
    list.cues.push_back(c);
    show.lists.push_back(list);
    show.active_list_id = "L";
    engine.load_show(show);

    int finished_events = 0;
    bus.subscribe([&](const Event& e) { if (e.type == EventType::cue_finished) ++finished_events; });

    engine.trigger(cid);
    // Fire the media "finished" callback from another thread, as OBS would.
    // FakeInstance::finish() invokes the captured on_finished.
    std::thread([&] { fake->last->finish(); }).join();

    REQUIRE(finished_events == 0);       // marshaled: nothing ran yet
    for (auto& w : deferred) w();        // drain on the engine thread
    engine.tick();
    REQUIRE(finished_events == 1);
}
```

This uses the existing `core/tests/fake_cue_type.h` as-is: `FakeCueType::id()` returns `"fake"`, `fake->last` is the most recent `FakeInstance*`, and `FakeInstance::finish()` calls the captured `on_finished`. No change to the fake is needed for Task 1.

- [ ] **Step 2: Run test to verify it fails**

Run (from repo root, CMake on PATH): `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe "[.]cue-type callbacks route through the marshaler"`
Expected: compile error — `Engine::set_marshaler` not declared.

- [ ] **Step 3: Add the marshaler to the engine**

In `core/include/spectra/engine.h`, in the public section near `set_logger`:

```cpp
    // Cue-type callbacks may fire on any thread (a media source ends on an
    // OBS thread). The marshaler hops the callback body onto the engine
    // thread; default runs inline for single-threaded tests (spec §5).
    void set_marshaler(std::function<void(std::function<void()>)> marshal) {
        marshal_ = std::move(marshal);
    }
```

Add `#include <functional>` if not already present. In the private members:

```cpp
    std::function<void(std::function<void()>)> marshal_{
        [](std::function<void()> w) { w(); }};
```

In `core/src/engine.cpp`, replace the three callback assignments in `begin` (currently `engine.cpp:123-139`) with marshaled versions:

```cpp
            cb.on_finished = [this, serial] {
                marshal_([this, serial] {
                    if (auto l = by_serial(serial)) handle_finished(l);
                });
            };
            cb.on_progress = [this, serial](double p, Ms position) {
                marshal_([this, serial, p, position] {
                    if (auto l = by_serial(serial)) {
                        Event e;
                        e.type = EventType::cue_progress;
                        e.cue_id = l->cue_id;
                        e.progress = p;
                        e.position = position;
                        e.time = timeline_.now();
                        bus_.emit(e);
                    }
                });
            };
            cb.on_error = [this, serial](const std::string& m) {
                marshal_([this, serial, m] {
                    if (auto l = by_serial(serial)) emit(EventType::cue_error, l->cue_id, m);
                });
            };
```

- [ ] **Step 4: Wire the marshaler in EngineThread (production path)**

The default marshaler runs inline; production must route callbacks onto the engine's own queue, or a media source ending on an OBS thread still mutates `live_` off-thread. Set the marshaler in the `EngineThread` constructor **before the worker thread starts**.

In `core/include/spectra/engine_thread.h`, remove `thread_` from the constructor initializer list (declare it as a default-constructed member started in the body). In `core/src/engine_thread.cpp`, change the constructor:

```cpp
EngineThread::EngineThread(CueTypeRegistry& registry, EventBus& bus)
    : engine_(clock_, registry, bus) {
    // Callbacks (may fire on an OBS thread) hop onto this thread's queue.
    engine_.set_marshaler([this](std::function<void()> w) {
        post([w = std::move(w)](Engine&) { w(); });
    });
    thread_ = std::thread([this] { run(); });
}
```

- [ ] **Step 5: Test the EngineThread marshaling end-to-end**

Add to `core/tests/test_marshaling.cpp` a case that fires a callback off-thread through a real `EngineThread` and asserts the effect only lands after the queue is serviced (poll an `EventBus` counter with a short timeout). Use a `CueType` fake whose instance captures `on_finished` and a test hook to invoke it from `std::thread`. Keep the assertion tolerant of timing (wait up to ~200 ms for the counter), since the worker services the queue asynchronously.

- [ ] **Step 6: Register the test file**

In `core/CMakeLists.txt`, add `tests/test_marshaling.cpp` to the list of test sources (alongside the other `tests/test_*.cpp` entries).

- [ ] **Step 7: Run the full core suite**

Run: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
Expected: PASS, all previous assertions still green plus the new cases.

- [ ] **Step 8: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/include/spectra/engine_thread.h core/src/engine_thread.cpp core/tests/test_marshaling.cpp core/CMakeLists.txt
git commit -m "feat(core): marshal cue-type callbacks onto the engine thread"
```

---

### Task 2: Core — per-tick `update()` heartbeat for instances

**Why:** Fades and progress must advance on engine time (frozen by global pause) and on the engine thread. `tick()` runs every ~5ms in `EngineThread`; give live media instances a heartbeat there.

**Files:**
- Modify: `core/include/spectra/cue_type.h` (add `CueInstance::update`)
- Modify: `core/src/engine.cpp` (call `update` in `tick`)
- Test: `core/tests/test_instance_update.cpp` (create)
- Modify: `core/CMakeLists.txt`

**Interfaces:**
- Produces: `virtual void CueInstance::update(Ms engine_now) {}` — default no-op. The engine calls it once per `tick()` for each live, non-paused instance that has media, passing `timeline_.now()`.
- Consumes: `Timeline::now()`.

- [ ] **Step 1: Write the failing test**

`core/tests/test_instance_update.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

TEST_CASE("engine updates live instances each tick with engine time, and skips per-cue-paused ones") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    Engine engine(clock, registry, bus);

    Show show; CueList list; list.id = "L";
    Cue c = Cue::make("1", "fake"); c.armed = true;
    std::string cid = c.id;
    list.cues.push_back(c); show.lists.push_back(list); show.active_list_id = "L";
    engine.load_show(show);

    engine.trigger(cid);
    auto* inst = fake->last;

    clock.advance(std::chrono::milliseconds{10});
    engine.tick();
    REQUIRE(inst->last_update_ == std::chrono::milliseconds{10});

    // Per-cue pause (not global): engine wall time keeps advancing, but a
    // paused instance must not be updated. This proves the !l->paused guard.
    engine.pause(cid);
    clock.advance(std::chrono::milliseconds{100});
    engine.tick();
    REQUIRE(inst->last_update_ == std::chrono::milliseconds{10});  // frozen while paused

    engine.resume(cid);
    clock.advance(std::chrono::milliseconds{5});
    engine.tick();
    REQUIRE(inst->last_update_ == std::chrono::milliseconds{115});  // updates again
}
```

Extend `core/tests/fake_cue_type.h` in this step (both the recorder and the proxy):
- In `FakeInstance`, add `spectra::Ms last_update_{0};`.
- In `FakeProxy`, forward the heartbeat to the recorder:

```cpp
    void update(spectra::Ms t) override { rec_->last_update_ = t; }
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build core/build --config Debug` then the exe filtered to this case.
Expected: FAIL — `CueInstance::update` not called (default no-op) so `last_update()` stays default.

- [ ] **Step 3: Add `update` to the contract and call it**

In `core/include/spectra/cue_type.h`, inside `class CueInstance` after `fade_to`:

```cpp
    // Per-tick heartbeat on the engine thread; engine passes engine time
    // (frozen by global pause). Instances drive fade ramps and progress here.
    virtual void update(Ms engine_now) {}
```

In `core/src/engine.cpp`, extend `tick`:

```cpp
void Engine::tick() {
    timeline_.tick();
    Ms t = timeline_.now();
    for (auto& l : live_) {
        if (l->media && !l->paused && l->state != CueState::done)
            l->media->update(t);
    }
    reap();
}
```

- [ ] **Step 4: Register and run**

Add `tests/test_instance_update.cpp` to `core/CMakeLists.txt`. Run the full suite.
Expected: PASS, all green.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/cue_type.h core/src/engine.cpp core/tests/test_instance_update.cpp core/tests/fake_cue_type.h core/CMakeLists.txt
git commit -m "feat(core): per-tick update heartbeat for live instances"
```

---

### Task 3: Host — scaffold, CMake test target, ObsBackend seam, FakeObsBackend

**Files:**
- Create: `host/CMakeLists.txt`
- Create: `host/include/spectra_host/obs_backend.h`
- Create: `host/tests/fake_obs_backend.h`
- Create: `host/tests/test_scaffold.cpp`

**Interfaces:**
- Produces: the `spectra::host::ObsBackend` abstract interface and `FakeObsBackend`. Signatures below are consumed by every later host task.

- [ ] **Step 1: Define the ObsBackend seam**

`host/include/spectra_host/obs_backend.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include <spectra/clock.h>  // spectra::Ms

namespace spectra::host {

using spectra::Ms;

// Opaque handle to a backend source. Null = no source.
struct SourceHandle {
    void* ptr{nullptr};
    explicit operator bool() const { return ptr != nullptr; }
    bool operator==(const SourceHandle& o) const { return ptr == o.ptr; }
};

enum class MonitoringType { none, monitor_only, monitor_and_output };

struct MediaSettings {
    std::string file;
    bool looping{false};       // true when play_count is infinite
    int play_count{1};         // 0 = infinite
    double rate{1.0};          // 0.03..33
    bool preserve_pitch{true};
};

// Everything the media cue-types need from OBS. The real impl calls libobs;
// the fake records calls and simulates media time / end for tests.
class ObsBackend {
public:
    virtual ~ObsBackend() = default;

    // on_ended fires when the media reaches its natural end (may be called
    // from any thread). Returns a null handle on failure.
    virtual SourceHandle create_media_source(const std::string& name,
                                             const MediaSettings& settings,
                                             std::function<void()> on_ended) = 0;
    virtual void release_source(SourceHandle) = 0;

    virtual void set_output_channel(int channel, SourceHandle) = 0;  // null clears the channel
    virtual void media_restart(SourceHandle) = 0;

    virtual void set_volume(SourceHandle, float linear) = 0;
    virtual void set_audio_mixers(SourceHandle, std::uint32_t track_mask) = 0;
    virtual void set_monitoring(SourceHandle, MonitoringType) = 0;

    virtual std::optional<Ms> media_time(SourceHandle) = 0;              // current playhead
    virtual std::optional<Ms> probe_duration(const std::string& file) = 0;  // without playing
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the FakeObsBackend**

`host/tests/fake_obs_backend.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/obs_backend.h>

#include <map>
#include <memory>
#include <vector>

namespace spectra::host {

// Records operations and lets tests drive media time and the "ended" signal.
class FakeObsBackend : public ObsBackend {
public:
    struct SourceRec {
        std::string name;
        MediaSettings settings;
        std::function<void()> on_ended;
        float volume{1.0f};
        std::uint32_t track_mask{0};
        MonitoringType monitoring{MonitoringType::none};
        Ms time{0};
        bool released{false};
    };

    std::map<int, SourceHandle> channels;                 // channel -> handle (or null)
    std::vector<std::unique_ptr<SourceRec>> sources;      // stable addresses
    std::map<std::string, Ms> probe_table;                // file -> duration

    SourceRec* rec(SourceHandle h) { return static_cast<SourceRec*>(h.ptr); }

    SourceHandle create_media_source(const std::string& name, const MediaSettings& s,
                                     std::function<void()> on_ended) override {
        auto r = std::make_unique<SourceRec>();
        r->name = name; r->settings = s; r->on_ended = std::move(on_ended);
        SourceHandle h{r.get()};
        sources.push_back(std::move(r));
        return h;
    }
    void release_source(SourceHandle h) override { if (h) rec(h)->released = true; }
    void set_output_channel(int ch, SourceHandle h) override { channels[ch] = h; }
    void media_restart(SourceHandle h) override { if (h) rec(h)->time = Ms{0}; }
    void set_volume(SourceHandle h, float v) override { if (h) rec(h)->volume = v; }
    void set_audio_mixers(SourceHandle h, std::uint32_t m) override { if (h) rec(h)->track_mask = m; }
    void set_monitoring(SourceHandle h, MonitoringType t) override { if (h) rec(h)->monitoring = t; }
    std::optional<Ms> media_time(SourceHandle h) override {
        return h ? std::optional<Ms>(rec(h)->time) : std::nullopt;
    }
    std::optional<Ms> probe_duration(const std::string& f) override {
        auto it = probe_table.find(f);
        return it == probe_table.end() ? std::nullopt : std::optional<Ms>(it->second);
    }

    // Test helpers.
    void set_time(SourceHandle h, Ms t) { if (h) rec(h)->time = t; }
    void end_media(SourceHandle h) { if (h && rec(h)->on_ended) rec(h)->on_ended(); }
};

}  // namespace spectra::host
```

- [ ] **Step 3: Scaffold test + CMake**

`host/tests/test_scaffold.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_obs_backend.h"

using namespace spectra::host;

TEST_CASE("fake backend records a source on a channel") {
    FakeObsBackend obs;
    auto h = obs.create_media_source("s", MediaSettings{}, [] {});
    obs.set_output_channel(50, h);
    REQUIRE(obs.channels[50] == h);
    REQUIRE(obs.rec(h)->released == false);
}
```

`host/CMakeLists.txt`:

```cmake
# SPDX-License-Identifier: GPL-3.0
cmake_minimum_required(VERSION 3.28)
project(spectra-host LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../core)

# Reuse the existing spectra-core STATIC library target (core/CMakeLists.txt)
# instead of re-listing its sources, so the two can never drift. Its PUBLIC
# include dirs (core/include, core/third_party) propagate to anything linking it.
add_subdirectory(${CORE_DIR} ${CMAKE_BINARY_DIR}/core-build)

# Test target: no OBS, no Qt. Links spectra-core + host logic sources.
add_executable(spectra-host-tests
    ${CORE_DIR}/third_party/catch2/catch_amalgamated.cpp
    tests/test_scaffold.cpp   # host logic sources added by later tasks
)
target_link_libraries(spectra-host-tests PRIVATE spectra-core)
target_include_directories(spectra-host-tests PRIVATE include tests)
```

(`add_subdirectory` on the core also configures its own `spectra-core-tests` target; that is harmless. Linking `spectra-core` gives the host access to `core/include` and `core/third_party`, including Catch2, via the library's PUBLIC include dirs.)

- [ ] **Step 4: Configure, build, run**

Run: `cmake -S host -B host/build` then `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, 1 assertion.

- [ ] **Step 5: Commit**

```bash
git add host/CMakeLists.txt host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/tests/test_scaffold.cpp
git commit -m "feat(host): obs backend seam, fake backend and test scaffold"
```

---

### Task 4: Host — ChannelPool

**Files:**
- Create: `host/include/spectra_host/channel_pool.h`
- Create: `host/src/channel_pool.cpp`
- Test: `host/tests/test_channel_pool.cpp`
- Modify: `host/CMakeLists.txt` (add both to sources)

**Interfaces:**
- Produces: `ChannelPool(int lo, int hi)`, `std::optional<int> acquire()`, `void release(int)`, `bool in_use(int) const`. `acquire` returns the lowest free channel in `[lo, hi]`; `nullopt` when exhausted (caller marks the cue broken, spec §2). Acquisition order defines z-order (documented; confirmed by smoke test).

- [ ] **Step 1: Write the failing test**

`host/tests/test_channel_pool.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/channel_pool.h>

using namespace spectra::host;

TEST_CASE("channel pool hands out lowest free and refuses when exhausted") {
    ChannelPool pool(50, 52);           // channels 50,51,52
    REQUIRE(pool.acquire() == 50);
    REQUIRE(pool.acquire() == 51);
    REQUIRE(pool.in_use(51));
    REQUIRE(pool.acquire() == 52);
    REQUIRE(pool.acquire() == std::nullopt);  // exhausted
    pool.release(51);
    REQUIRE_FALSE(pool.in_use(51));
    REQUIRE(pool.acquire() == 51);            // lowest free reused
}
```

- [ ] **Step 2: Run to verify it fails**

Run: build + `host\build\Debug\spectra-host-tests.exe "[.]channel pool*"`
Expected: FAIL — header not found.

- [ ] **Step 3: Implement**

`host/include/spectra_host/channel_pool.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <optional>
#include <set>

namespace spectra::host {

// Dynamic pool over a configurable output-channel range. OBS shares the 64
// channels (channel 0 = main, others used by OBS and plugins), so the range
// is configurable and exhaustion is a normal, survivable condition (spec §2).
class ChannelPool {
public:
    ChannelPool(int lo, int hi) : lo_(lo), hi_(hi) {}
    std::optional<int> acquire();
    void release(int channel);
    bool in_use(int channel) const { return used_.count(channel) > 0; }

private:
    int lo_;
    int hi_;
    std::set<int> used_;
};

}  // namespace spectra::host
```

`host/src/channel_pool.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/channel_pool.h>

namespace spectra::host {

std::optional<int> ChannelPool::acquire() {
    for (int ch = lo_; ch <= hi_; ++ch) {
        if (used_.count(ch) == 0) {
            used_.insert(ch);
            return ch;
        }
    }
    return std::nullopt;
}

void ChannelPool::release(int channel) { used_.erase(channel); }

}  // namespace spectra::host
```

- [ ] **Step 4: Register, build, run**

Add `src/channel_pool.cpp` and `tests/test_channel_pool.cpp` to `spectra-host-tests` sources in `host/CMakeLists.txt`. Build and run the suite.
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/channel_pool.h host/src/channel_pool.cpp host/tests/test_channel_pool.cpp host/CMakeLists.txt
git commit -m "feat(host): dynamic output-channel pool"
```

---

### Task 5: Host — AppSettings (operational settings, JSON)

Operational settings live outside the show file (spec §3): pool range, panic fade, autosave interval, default monitoring.

**Files:**
- Create: `host/include/spectra_host/app_settings.h`
- Create: `host/src/app_settings.cpp`
- Test: `host/tests/test_app_settings.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces: `struct AppSettings { int pool_lo; int pool_hi; Ms panic_fade; Ms autosave_interval; MonitoringType default_monitoring; };`, `AppSettings app_settings_from_json(const nlohmann::json&)`, `nlohmann::json app_settings_to_json(const AppSettings&)`. Missing keys fall back to defaults.

- [ ] **Step 1: Write the failing test**

`host/tests/test_app_settings.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/app_settings.h>

using namespace spectra::host;

TEST_CASE("app settings default when keys are missing and round-trip") {
    AppSettings d = app_settings_from_json(nlohmann::json::object());
    REQUIRE(d.pool_lo == 32);
    REQUIRE(d.pool_hi == 63);
    REQUIRE(d.panic_fade == std::chrono::milliseconds{500});
    REQUIRE(d.autosave_interval == std::chrono::milliseconds{60000});
    REQUIRE(d.default_monitoring == MonitoringType::none);

    AppSettings s{40, 60, std::chrono::milliseconds{250},
                  std::chrono::milliseconds{30000}, MonitoringType::monitor_and_output};
    AppSettings r = app_settings_from_json(app_settings_to_json(s));
    REQUIRE(r.pool_lo == 40);
    REQUIRE(r.pool_hi == 60);
    REQUIRE(r.panic_fade == std::chrono::milliseconds{250});
    REQUIRE(r.default_monitoring == MonitoringType::monitor_and_output);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: build + filter `"[.]app settings*"`. Expected: FAIL — header not found.

- [ ] **Step 3: Implement**

`host/include/spectra_host/app_settings.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <nlohmann/json.hpp>
#include <spectra/clock.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

struct AppSettings {
    int pool_lo{32};
    int pool_hi{63};
    Ms panic_fade{500};
    Ms autosave_interval{60000};
    MonitoringType default_monitoring{MonitoringType::none};
};

AppSettings app_settings_from_json(const nlohmann::json&);
nlohmann::json app_settings_to_json(const AppSettings&);

}  // namespace spectra::host
```

`host/src/app_settings.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/app_settings.h>

namespace spectra::host {

static const char* mon_name(MonitoringType t) {
    switch (t) {
    case MonitoringType::monitor_only: return "monitor_only";
    case MonitoringType::monitor_and_output: return "monitor_and_output";
    case MonitoringType::none: default: return "none";
    }
}
static MonitoringType mon_parse(const std::string& s) {
    if (s == "monitor_only") return MonitoringType::monitor_only;
    if (s == "monitor_and_output") return MonitoringType::monitor_and_output;
    return MonitoringType::none;
}

AppSettings app_settings_from_json(const nlohmann::json& j) {
    AppSettings s;
    s.pool_lo = j.value("pool_lo", s.pool_lo);
    s.pool_hi = j.value("pool_hi", s.pool_hi);
    s.panic_fade = Ms{j.value("panic_fade_ms", static_cast<long long>(s.panic_fade.count()))};
    s.autosave_interval = Ms{j.value("autosave_interval_ms",
                                     static_cast<long long>(s.autosave_interval.count()))};
    s.default_monitoring = mon_parse(j.value("default_monitoring", std::string("none")));
    return s;
}

nlohmann::json app_settings_to_json(const AppSettings& s) {
    return nlohmann::json{
        {"pool_lo", s.pool_lo},
        {"pool_hi", s.pool_hi},
        {"panic_fade_ms", static_cast<long long>(s.panic_fade.count())},
        {"autosave_interval_ms", static_cast<long long>(s.autosave_interval.count())},
        {"default_monitoring", mon_name(s.default_monitoring)},
    };
}

}  // namespace spectra::host
```

- [ ] **Step 4: Register, build, run** — add both files to CMake; run suite. Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/app_settings.h host/src/app_settings.cpp host/tests/test_app_settings.cpp host/CMakeLists.txt
git commit -m "feat(host): operational app settings with json round-trip"
```

---

### Task 6: Host — audio params + level-matrix mapping

Pure functions: parse a cue's `params` json into an `AudioParams` struct, and map the level matrix to an OBS track mask plus a master linear volume. **Scope limit (documented):** OBS routes audio per source with a 6-track on/off mask + monitoring, not per-file-channel gain. This slice maps a matrix column (output track) to "on" when any crosspoint in it exceeds `-inf`, and derives a single master volume from the loudest crosspoint. Full per-crosspoint gain is deferred (see plan closing note).

**Files:**
- Create: `host/include/spectra_host/audio_params.h`
- Create: `host/src/audio_params.cpp`
- Test: `host/tests/test_audio_params.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces:
  - `struct AudioParams { std::string file; int play_count; double rate; bool preserve_pitch; std::vector<std::vector<double>> levels; MonitoringType monitoring; std::optional<spectra::FadeSpec> fade_in; };`
  - `AudioParams audio_params_from_cue(const spectra::Cue& cue, MonitoringType default_monitoring);` — reads `cue.target` (file), `cue.params`, and `cue.fade_in`; falls back to `default_monitoring`.
  - `std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels);` — bit set per output column with any crosspoint > `kMinusInfDb`.
  - `float master_volume_from_levels(const std::vector<std::vector<double>>& levels);` — linear gain from the loudest crosspoint (`0 dB` → `1.0`; empty → `1.0`).
  - `constexpr double kMinusInfDb = -96.0;`

- [ ] **Step 1: Write the failing test**

`host/tests/test_audio_params.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_params.h>
#include <spectra/cue.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("audio params parse from cue with defaults") {
    Cue c = Cue::make("1", "audio");
    c.target = "audio/foo.wav";
    c.params = {{"play_count", 0}, {"rate", 1.5}, {"preserve_pitch", false}};
    AudioParams p = audio_params_from_cue(c, MonitoringType::none);
    REQUIRE(p.file == "audio/foo.wav");
    REQUIRE(p.play_count == 0);
    REQUIRE(p.rate == Catch::Approx(1.5));
    REQUIRE(p.preserve_pitch == false);
}

TEST_CASE("level matrix maps to track mask and master volume") {
    // 2 file channels x 3 output tracks. Column 0 and 2 active, column 1 muted.
    std::vector<std::vector<double>> levels = {
        {0.0, kMinusInfDb, -6.0},
        {-3.0, kMinusInfDb, -6.0},
    };
    REQUIRE(track_mask_from_levels(levels) == 0x5);        // bits 0 and 2
    REQUIRE(master_volume_from_levels(levels) == Catch::Approx(1.0));  // loudest is 0 dB
}
```

- [ ] **Step 2: Run to verify it fails** — build + filter `"[.]audio params*","[.]level matrix*"`. Expected: FAIL, header not found.

- [ ] **Step 3: Implement**

`host/include/spectra_host/audio_params.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <spectra/cue.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

constexpr double kMinusInfDb = -96.0;

struct AudioParams {
    std::string file;
    int play_count{1};        // 0 = infinite loop; otherwise plays once (finite N>1 deferred)
    double rate{1.0};
    bool preserve_pitch{true};
    std::vector<std::vector<double>> levels;  // rows=file channels, cols=output tracks
    MonitoringType monitoring{MonitoringType::none};
    std::optional<spectra::FadeSpec> fade_in;  // ramp 0 -> master over start (design §1b)
};

AudioParams audio_params_from_cue(const spectra::Cue& cue, MonitoringType default_monitoring);
std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels);
float master_volume_from_levels(const std::vector<std::vector<double>>& levels);

}  // namespace spectra::host
```

`host/src/audio_params.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_params.h>

#include <algorithm>
#include <cmath>

namespace spectra::host {

static MonitoringType mon_parse(const std::string& s, MonitoringType fallback) {
    if (s == "none") return MonitoringType::none;
    if (s == "monitor_only") return MonitoringType::monitor_only;
    if (s == "monitor_and_output") return MonitoringType::monitor_and_output;
    return fallback;
}

AudioParams audio_params_from_cue(const spectra::Cue& cue, MonitoringType default_monitoring) {
    AudioParams p;
    p.file = cue.target;
    const auto& j = cue.params;
    p.play_count = j.value("play_count", 1);
    p.rate = j.value("rate", 1.0);
    p.preserve_pitch = j.value("preserve_pitch", true);
    if (j.contains("levels")) p.levels = j["levels"].get<std::vector<std::vector<double>>>();
    p.monitoring = mon_parse(j.value("monitoring", std::string()), default_monitoring);
    p.fade_in = cue.fade_in;  // FadeSpec lives on the Cue, not in params
    return p;
}

std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels) {
    std::uint32_t mask = 0;
    for (const auto& row : levels)
        for (std::size_t col = 0; col < row.size() && col < 6; ++col)
            if (row[col] > kMinusInfDb) mask |= (1u << col);
    return mask;
}

float master_volume_from_levels(const std::vector<std::vector<double>>& levels) {
    double loudest = kMinusInfDb;
    for (const auto& row : levels)
        for (double db : row) loudest = std::max(loudest, db);
    if (loudest <= kMinusInfDb) return 1.0f;                 // no matrix: full volume
    return static_cast<float>(std::pow(10.0, loudest / 20.0));
}

}  // namespace spectra::host
```

- [ ] **Step 4: Register, build, run** — add both files to CMake; run suite. Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/tests/test_audio_params.cpp host/CMakeLists.txt
git commit -m "feat(host): audio param parsing and level-matrix to track-mask mapping"
```

---

### Task 7: Host — AudioCueType (descriptor, validate, duration_of) + AudioCueInstance start/stop

**Files:**
- Create: `host/include/spectra_host/audio_cue.h`
- Create: `host/src/audio_cue.cpp`
- Test: `host/tests/test_audio_cue.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces:
  - `class AudioCueType : public spectra::CueType` constructed with `AudioCueType(ObsBackend& obs, ChannelPool& pool, MonitoringType default_monitoring)`. `id()=="audio"`. `descriptor().default_fade_param=="volume"`. `validate` false when the target is empty or the file does not exist. `duration_of` = probed base divided by rate (`nullopt` if unknown or looping).
  - `class AudioCueInstance : public spectra::CueInstance` — created by `create_instance`; on `start()` acquires a channel, creates the source via the backend, applies track mask + monitoring + master volume, puts it on the channel; `stop()` releases the source and frees the channel; `duration()` mirrors `duration_of`.

**Retrigger note (design §1):** the engine's `restart` policy does `hard_stop` + a fresh `start_instance`, so each retrigger creates and destroys a new OBS source rather than reusing `obs_source_media_restart`. Accepted for this slice (correct and simple). If the smoke test shows latency on rapid bursts (cart / machine-gun SFX), a later task can add a fast-path that reuses the instance via `media_restart` — that is why `ObsBackend::media_restart` stays in the interface.

**Interfaces consumed:** `ObsBackend`, `ChannelPool`, `audio_params_from_cue`, `track_mask_from_levels`, `master_volume_from_levels` (Task 6); `spectra::CueType`, `spectra::CueInstance`, `spectra::Cue`, `spectra::CueTypeCallbacks` (core).

- [ ] **Step 1: Write the failing test**

`host/tests/test_audio_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_cue.h>
#include "fake_obs_backend.h"

#include <filesystem>
#include <fstream>

using namespace spectra;
using namespace spectra::host;

static Cue make_audio(const std::string& file) {
    Cue c = Cue::make("1", "audio");
    c.target = file;
    c.params = {{"levels", {{0.0, kMinusInfDb, 0.0}}}};  // tracks 0 and 2 on
    return c;
}

TEST_CASE("audio cue validates file existence and reports descriptor") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    REQUIRE(type.id() == "audio");
    REQUIRE(type.descriptor().default_fade_param == std::string("volume"));

    auto tmp = std::filesystem::temp_directory_path() / "spectra_test_audio.wav";
    { std::ofstream f(tmp); f << "x"; }
    REQUIRE(type.validate(make_audio(tmp.string())));       // exists
    REQUIRE_FALSE(type.validate(make_audio("")));           // empty target
    REQUIRE_FALSE(type.validate(make_audio("no_such_file_98765.wav")));  // missing
    std::filesystem::remove(tmp);
}

TEST_CASE("looping audio cue does not fire on_finished at a loop boundary") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    Cue c = make_audio("a.wav");
    c.params["play_count"] = 0;  // infinite loop
    CueTypeCallbacks cb;
    bool finished = false;
    cb.on_finished = [&] { finished = true; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    obs.end_media(obs.channels[50]);   // OBS would signal media_ended each loop
    REQUIRE_FALSE(finished);           // suppressed for looping cues
}

TEST_CASE("audio instance start acquires a channel and configures the source") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    Cue c = make_audio("a.wav");
    CueTypeCallbacks cb;
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());

    REQUIRE(pool.in_use(50));
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->track_mask == 0x5);
    REQUIRE(obs.rec(h)->settings.file == "a.wav");

    inst->stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released == true);
    REQUIRE_FALSE(obs.channels[50]);   // channel cleared
}

TEST_CASE("audio instance start fails cleanly when the pool is exhausted") {
    FakeObsBackend obs; ChannelPool pool(50, 50);
    (void)pool.acquire();  // occupy the only channel
    AudioCueType type(obs, pool, MonitoringType::none);
    auto inst = type.create_instance(make_audio("a.wav"), CueTypeCallbacks{});
    REQUIRE_FALSE(inst->start());  // engine marks the cue broken; show continues
}
```

- [ ] **Step 2: Run to verify it fails** — build + filter `"[.]audio cue*","[.]audio instance*"`. Expected: FAIL, header not found.

- [ ] **Step 3: Implement**

`host/include/spectra_host/audio_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/audio_params.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class AudioCueType : public spectra::CueType {
public:
    AudioCueType(ObsBackend& obs, ChannelPool& pool, MonitoringType default_monitoring)
        : obs_(obs), pool_(pool), default_monitoring_(default_monitoring) {}

    std::string id() const override { return "audio"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;  // target set and file exists
    std::optional<spectra::Ms> duration_of(const spectra::Cue& cue) const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    MonitoringType default_monitoring_;
};

}  // namespace spectra::host
```

`host/src/audio_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

#include <filesystem>

namespace spectra::host {

using spectra::Ms;

// Effective duration from a probed base and rate. play_count 0 = infinite loop
// (unknown duration); any other value plays once in this slice (finite N>1 is a
// later audio task, so duration must not claim N x or it would lie about playback).
static std::optional<Ms> effective_duration(std::optional<Ms> base, double rate, int play_count) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    return Ms{static_cast<long long>(static_cast<double>(base->count()) / rate)};
}

namespace {
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(ObsBackend& obs, ChannelPool& pool, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : obs_(obs), pool_(pool), params_(std::move(params)),
          duration_(duration), cb_(std::move(cb)) {}

    ~AudioCueInstance() override { stop(); }

    bool start() override {
        auto ch = pool_.acquire();
        if (!ch) return false;              // pool exhausted -> cue broken (spec §2)
        channel_ = *ch;
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.looping = params_.play_count == 0;
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        // An infinite loop has no natural end: do not wire on_ended, or OBS's
        // media_ended signal would fire "trigger after end" every loop (T3).
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        handle_ = obs_.create_media_source("spectra_audio", s, std::move(on_ended));
        if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
        obs_.set_audio_mixers(handle_, track_mask_from_levels(params_.levels));
        obs_.set_monitoring(handle_, params_.monitoring);
        obs_.set_volume(handle_, master_volume_from_levels(params_.levels));
        obs_.set_output_channel(channel_, handle_);
        return true;
    }

    void stop() override {
        if (channel_ >= 0) {
            obs_.set_output_channel(channel_, SourceHandle{});
            pool_.release(channel_);
            channel_ = -1;
        }
        if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
    }

    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, Ms) override {}
    std::optional<Ms> duration() const override { return duration_; }

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    AudioParams params_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    int channel_{-1};
    SourceHandle handle_{};
};
}  // namespace

spectra::PropertyDescriptor AudioCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "volume";
    d.properties = {
        {"file", "Audio file", "file", {{"filters", "*.wav *.mp3 *.flac *.ogg *.m4a"}}},
        {"levels", "Level matrix", "matrix", {}},
        {"play_count", "Play count", "number", {{"min", 0}}},
        {"rate", "Rate", "number", {{"min", 0.03}, {"max", 33.0}}},
        {"preserve_pitch", "Preserve pitch", "bool", {}},
        {"monitoring", "Monitoring", "enum",
         {{"values", {"none", "monitor_only", "monitor_and_output"}}}},
    };
    return d;
}

// Pre-GO validation (design §5): the operator sees broken cues before firing.
// A missing file marks the cue broken at load/arm, not only at start.
bool AudioCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> AudioCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    return effective_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
}

std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    auto dur = effective_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
    return std::make_unique<AudioCueInstance>(obs_, pool_, std::move(p), dur, std::move(callbacks));
}

}  // namespace spectra::host
```

- [ ] **Step 4: Register, build, run** — add both files to CMake; run the suite. Expected: PASS (start/stop, exhaustion, descriptor).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_cue.h host/src/audio_cue.cpp host/tests/test_audio_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): audio cue-type with channel-managed start and stop"
```

---

### Task 8: Host — AudioCueInstance fade ramp + progress via `update()`

Implement `fade_to`, the `update()`-driven volume ramp (frozen by pause), progress reporting, and pause/resume of backend media.

**Files:**
- Modify: `host/src/audio_cue.cpp` (flesh out `fade_to`, `update`, `pause`, `resume`)
- Test: `host/tests/test_audio_cue.cpp` (add cases)

**Interfaces:**
- Consumes: `spectra::curve_value` (core `curve.h`), `ObsBackend::media_time`, `CueTypeCallbacks::on_progress`.
- Produces: no new public signatures — behavior added to `AudioCueInstance`.

Ramp rule (deterministic, testable): `fade_to` records `from` (current volume), `to`, `curve`, `duration`, and resets the active-elapsed accumulator. Each `update(now)` advances active-elapsed by `now - last_now` (skipping the first tick after a resume so a pause gap is not counted), computes `t = clamp(active/duration, 0, 1)`, sets volume to `from + (to-from)*curve_value(curve, t)`, and calls `on_progress` with `media_time`. Global pause freezes `now`; per-cue pause stops `update` calls and reseats `last_now` on resume.

- [ ] **Step 1: Write the failing test**

Add to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio instance ramps volume across update ticks and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    auto inst = type.create_instance(make_audio("a.wav"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    obs.rec(h)->volume = 1.0f;

    inst->fade_to("volume", 0.0, spectra::Curve{}, std::chrono::milliseconds{100});

    inst->update(std::chrono::milliseconds{0});     // t=0
    REQUIRE(obs.rec(h)->volume == Catch::Approx(1.0f));
    inst->update(std::chrono::milliseconds{50});     // t=0.5 linear
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));

    inst->pause();
    inst->update(std::chrono::milliseconds{80});      // ignored: paused
    inst->resume();
    inst->update(std::chrono::milliseconds{130});      // reseat tick: no advance, t stays 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{180});      // +50 active -> t=1.0
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("audio cue with fade_in ramps up from silence on start") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    Cue c = make_audio("a.wav");                 // master volume = 1.0 (0 dB crosspoint)
    c.fade_in = spectra::FadeSpec{std::chrono::milliseconds{100}, spectra::Curve{}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f));   // starts silent

    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{50});           // t=0.5 -> 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{100});          // t=1.0 -> master 1.0
    REQUIRE(obs.rec(h)->volume == Catch::Approx(1.0f).margin(0.01));
}

TEST_CASE("audio instance reports progress from media time") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    CueTypeCallbacks cb;
    double last_progress = -1; Ms last_pos{0};
    cb.on_progress = [&](double p, Ms pos) { last_progress = p; last_pos = pos; };
    // Probe table so effective duration is known (1000 ms).
    obs.probe_table["a.wav"] = std::chrono::milliseconds{1000};
    auto inst = type.create_instance(make_audio("a.wav"), std::move(cb));
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    obs.set_time(h, std::chrono::milliseconds{250});
    inst->update(std::chrono::milliseconds{10});
    REQUIRE(last_pos == std::chrono::milliseconds{250});
    REQUIRE(last_progress == Catch::Approx(0.25).margin(0.01));
}
```

- [ ] **Step 2: Run to verify it fails** — build + filter `"[.]audio instance ramps*","[.]audio instance reports*"`. Expected: FAIL (ramp not implemented; volume unchanged).

- [ ] **Step 3: Implement the ramp and progress**

In `host/src/audio_cue.cpp`, add `#include <spectra/curve.h>` and `#include <algorithm>`. Replace the stubbed `pause`/`resume`/`fade_to` and add `update`, plus the ramp state members:

```cpp
    void pause() override {
        paused_ = true;
        if (handle_) obs_.pause_backing(handle_);  // see note below
    }
    void resume() override {
        paused_ = false;
        reseat_ = true;                            // skip the gap on the next update
        if (handle_) obs_.resume_backing(handle_);
    }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "volume" || !handle_) return;
        arm_fade(current_volume(), value, curve, duration);
    }

    // Shared by fade_to (fade_out/panic/fade cues) and the fade_in at start().
    void arm_fade(double from, double to, const spectra::Curve& curve, Ms duration) {
        fading_ = true;
        fade_from_ = from;
        fade_to_ = to;
        fade_curve_ = curve;
        fade_duration_ = duration;
        fade_active_ = Ms{0};
        have_last_ = false;
    }

    void update(Ms now) override {
        if (paused_) return;
        if (!have_last_ || reseat_) { last_now_ = now; have_last_ = true; reseat_ = false; }
        Ms delta = now - last_now_;
        last_now_ = now;
        if (delta < Ms{0}) delta = Ms{0};

        if (fading_ && handle_) {
            fade_active_ += delta;
            double t = fade_duration_.count() > 0
                           ? std::min(1.0, static_cast<double>(fade_active_.count()) /
                                               fade_duration_.count())
                           : 1.0;
            double v = fade_from_ + (fade_to_ - fade_from_) * spectra::curve_value(fade_curve_, t);
            obs_.set_volume(handle_, static_cast<float>(v));
            if (t >= 1.0) fading_ = false;
        }
        if (handle_ && cb_.on_progress) {
            if (auto pos = obs_.media_time(handle_)) {
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(pos->count()) /
                                                      duration_->count())
                                  : 0.0;
                cb_.on_progress(prog, *pos);
            }
        }
    }
```

Add these members to `AudioCueInstance` and a `current_volume()` helper (tracks the last volume set, since the backend is write-through in tests):

```cpp
    double current_volume() const { return last_volume_; }
    // in set flow, keep last_volume_ updated wherever obs_.set_volume is called
    bool paused_{false};
    bool fading_{false};
    bool have_last_{false};
    bool reseat_{false};
    Ms last_now_{0};
    Ms fade_active_{0};
    Ms fade_duration_{0};
    double fade_from_{1.0};
    double fade_to_{0.0};
    double last_volume_{1.0};
    spectra::Curve fade_curve_{};
```

Update every `obs_.set_volume(handle_, X)` call (in `start` and `update`) to also set `last_volume_ = X;`. In `start`, after setting master volume: `last_volume_ = master_volume_from_levels(params_.levels);`.

Also in `start()` (Task 7), append the fade-in kickoff so a cue with `fade_in` ramps from silence to its master volume on the engine's `update()` ticks (design §1b). The target volume is the cue-type's master level, which is why fade-in lives here, not in the core:

```cpp
        if (params_.fade_in && params_.fade_in->duration > Ms{0}) {
            float master = master_volume_from_levels(params_.levels);
            obs_.set_volume(handle_, 0.0f);
            last_volume_ = 0.0;
            arm_fade(0.0, master, params_.fade_in->curve, params_.fade_in->duration);
        }
        return true;
```

(replacing the bare `return true;` at the end of `start()`).

**Backend note:** `pause_backing`/`resume_backing` are two new `ObsBackend` methods for pausing the underlying media (OBS `obs_source_media_play_pause`). Add them to the interface and the fake in this step:

In `host/include/spectra_host/obs_backend.h`, add to `ObsBackend`:

```cpp
    virtual void pause_backing(SourceHandle) = 0;
    virtual void resume_backing(SourceHandle) = 0;
```

In `host/tests/fake_obs_backend.h`, add a `bool paused{false};` to `SourceRec` and:

```cpp
    void pause_backing(SourceHandle h) override { if (h) rec(h)->paused = true; }
    void resume_backing(SourceHandle h) override { if (h) rec(h)->paused = false; }
```

- [ ] **Step 4: Build and run the suite** — Expected: PASS, ramp and progress cases green, earlier cases still green.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/src/audio_cue.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): audio cue fade ramp and progress via update heartbeat"
```

---

### Task 9: Host — RealObsBackend (libobs implementation)

The single libobs-touching translation of the seam. **No automated tests** (design §6); verified by the Task 10 smoke-test checklist. Compiled only into the plugin target.

**Files:**
- Create: `host/src/real_obs_backend.h`
- Create: `host/src/real_obs_backend.cpp`
- Modify: `host/CMakeLists.txt` (plugin target only — added in Task 10)

**Interfaces:**
- Produces: `class RealObsBackend : public ObsBackend` implementing every method against libobs. `SourceHandle::ptr` holds an `obs_source_t*`. `create_media_source` builds an `ffmpeg_source` (per PoC `poc_create_media_source`), sets it hidden, connects the `media_ended` signal to `on_ended`, and returns the handle. `probe_duration` reads `obs_source_media_get_duration`.

- [ ] **Step 1: Write the header**

`host/src/real_obs_backend.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// The only libobs-touching component. Mechanisms validated in the PoC
// (docs/archive/poc-resultados.md): ffmpeg_source on an output channel, volume ramp,
// audio mixers + monitoring, media_ended signal.
class RealObsBackend : public ObsBackend {
public:
    SourceHandle create_media_source(const std::string& name, const MediaSettings&,
                                     std::function<void()> on_ended) override;
    void release_source(SourceHandle) override;
    void set_output_channel(int channel, SourceHandle) override;
    void media_restart(SourceHandle) override;
    void set_volume(SourceHandle, float) override;
    void set_audio_mixers(SourceHandle, std::uint32_t) override;
    void set_monitoring(SourceHandle, MonitoringType) override;
    void pause_backing(SourceHandle) override;
    void resume_backing(SourceHandle) override;
    std::optional<Ms> media_time(SourceHandle) override;
    std::optional<Ms> probe_duration(const std::string& file) override;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Implement against libobs**

`host/src/real_obs_backend.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_obs_backend.h"

#include <obs.h>

namespace spectra::host {

namespace {
obs_source_t* src(SourceHandle h) { return static_cast<obs_source_t*>(h.ptr); }

// media_ended signal trampoline; the on_ended std::function is heap-owned
// and released when the source is released.
struct EndedCtx { std::function<void()> fn; };
void on_media_ended(void* data, calldata_t*) {
    auto* ctx = static_cast<EndedCtx*>(data);
    if (ctx && ctx->fn) ctx->fn();
}
}  // namespace

SourceHandle RealObsBackend::create_media_source(const std::string& name, const MediaSettings& s,
                                                 std::function<void()> on_ended) {
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "local_file", s.file.c_str());
    obs_data_set_bool(settings, "looping", s.looping);
    obs_data_set_double(settings, "speed_percent", s.rate * 100.0);
    obs_source_t* source = obs_source_create("ffmpeg_source", name.c_str(), settings, nullptr);
    obs_data_release(settings);
    if (!source) return SourceHandle{};
    obs_source_set_hidden(source, true);

    // A null on_ended (looping cues, T3) means no natural end: skip the signal
    // so media_ended cannot fire "trigger after end" on every loop.
    if (on_ended) {
        auto* ctx = new EndedCtx{std::move(on_ended)};
        signal_handler_t* sh = obs_source_get_signal_handler(source);
        signal_handler_connect(sh, "media_ended", on_media_ended, ctx);
        // Stash ctx pointer so release can free it.
        obs_data_t* priv = obs_source_get_private_settings(source);
        obs_data_set_int(priv, "spectra_ended_ctx", reinterpret_cast<long long>(ctx));
        obs_data_release(priv);
    }
    return SourceHandle{source};
}

void RealObsBackend::release_source(SourceHandle h) {
    if (!h) return;
    obs_source_t* s = src(h);
    obs_data_t* priv = obs_source_get_private_settings(s);
    auto* ctx = reinterpret_cast<EndedCtx*>(obs_data_get_int(priv, "spectra_ended_ctx"));
    obs_data_release(priv);
    obs_source_release(s);
    delete ctx;
}

void RealObsBackend::set_output_channel(int ch, SourceHandle h) {
    obs_set_output_source(static_cast<std::uint32_t>(ch), h ? src(h) : nullptr);
}
void RealObsBackend::media_restart(SourceHandle h) { if (h) obs_source_media_restart(src(h)); }
void RealObsBackend::set_volume(SourceHandle h, float v) { if (h) obs_source_set_volume(src(h), v); }
void RealObsBackend::set_audio_mixers(SourceHandle h, std::uint32_t m) {
    if (h) obs_source_set_audio_mixers(src(h), m);
}
void RealObsBackend::set_monitoring(SourceHandle h, MonitoringType t) {
    if (!h) return;
    obs_monitoring_type mt = OBS_MONITORING_TYPE_NONE;
    if (t == MonitoringType::monitor_only) mt = OBS_MONITORING_TYPE_MONITOR_ONLY;
    else if (t == MonitoringType::monitor_and_output) mt = OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT;
    obs_source_set_monitoring_type(src(h), mt);
}
void RealObsBackend::pause_backing(SourceHandle h) {
    if (h) obs_source_media_play_pause(src(h), true);
}
void RealObsBackend::resume_backing(SourceHandle h) {
    if (h) obs_source_media_play_pause(src(h), false);
}
std::optional<Ms> RealObsBackend::media_time(SourceHandle h) {
    if (!h) return std::nullopt;
    return Ms{obs_source_media_get_time(src(h))};
}
std::optional<Ms> RealObsBackend::probe_duration(const std::string& file) {
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "local_file", file.c_str());
    obs_source_t* tmp = obs_source_create_private("ffmpeg_source", "spectra_probe", settings);
    obs_data_release(settings);
    if (!tmp) return std::nullopt;
    int64_t dur = obs_source_media_get_duration(tmp);
    obs_source_release(tmp);
    if (dur <= 0) return std::nullopt;
    return Ms{dur};
}

}  // namespace spectra::host
```

(Signatures such as `obs_source_media_get_duration`, `obs_source_media_play_pause`, and the `media_ended` signal are the OBS 32 media-source API; verify names against the installed `libobs` headers in `poc/.deps/obs-studio-*/libobs/obs.h` while implementing and adjust if the local SDK differs.)

- [ ] **Step 3: Commit** (builds only with the plugin target from Task 10; commit the source now)

```bash
git add host/src/real_obs_backend.h host/src/real_obs_backend.cpp
git commit -m "feat(host): libobs implementation of the obs backend"
```

---

### Task 10: Host — plugin entry, EngineThread wiring, media tick, dock; smoke-test

Wire the plugin: instantiate `EngineThread` with the real clock, register `AudioCueType` backed by `RealObsBackend`, drive `tick()` from a Qt timer via `post()`, create the CEF dock (reuse the PoC panel), and clean up on unload. This target links libobs/Qt and is **verified by manual smoke test**, not automated tests.

Because the bridge and UI are plan 3, this slice has no user-facing way to load a show or press GO. The plugin therefore ships a **temporary smoke-test harness**: it loads a bundled `test-show.spectra` (one audio cue targeting a bundled wav) and registers an OBS frontend hotkey "Spectra: GO" that posts `go()`. Both are throwaway scaffolding removed when the bridge lands in plan 3.

Note: `EngineThread::run()` already calls `engine_.tick()` every ~5 ms, so the per-tick `update()` heartbeat (fades, progress) runs without any external timer — the plugin only needs to `post()` commands, never to drive `tick()` itself.

**Files:**
- Create: `host/src/plugin_main.cpp`
- Create: `host/src/browser-panel.hpp` (copy from `poc/src/browser-panel.hpp`)
- Create: `host/src/plugin-support.h`, `host/src/plugin-support.c.in` (copy from `poc/src/`)
- Create: `host/data/test-show.spectra` (one audio cue) and `host/data/beep.wav` (bundled test media)
- Modify: `host/CMakeLists.txt` (add the `spectra-obs` plugin target)
- Create: `docs/archive/smoke-test-audio.md` (the manual checklist)

**Interfaces:**
- Consumes: `spectra::EngineThread`, `spectra::CueTypeRegistry`, `spectra::EventBus`, `AudioCueType`, `RealObsBackend`, `ChannelPool`, `AppSettings`.

- [ ] **Step 1: Write the plugin entry**

`host/src/plugin_main.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QVBoxLayout>
#include <QWidget>
#include <QUrl>

#include <memory>
#include <string>

#include <spectra/engine_thread.h>
#include <spectra/show_io.h>
#include <spectra_host/app_settings.h>
#include <spectra_host/audio_cue.h>
#include <spectra_host/channel_pool.h>
#include "browser-panel.hpp"
#include "real_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

namespace {
CueTypeRegistry g_registry;
EventBus g_bus;
RealObsBackend g_backend;
std::unique_ptr<ChannelPool> g_pool;
std::unique_ptr<EngineThread> g_engine;
QCef* g_cef = nullptr;
obs_hotkey_id g_go_hotkey = OBS_INVALID_HOTKEY_ID;
}  // namespace

// Smoke-test harness (removed when the bridge lands in plan 3): GO from a hotkey.
static void on_go_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed && g_engine) g_engine->post([](Engine& e) { e.go(); });
}

bool obs_module_load(void) {
    obs_log(LOG_INFO, "spectra host loaded (version %s)", PLUGIN_VERSION);
    return true;
}

void obs_module_post_load(void) {
    AppSettings settings;  // TODO(plan 3): load from OBS config dir
    g_pool = std::make_unique<ChannelPool>(settings.pool_lo, settings.pool_hi);
    g_registry.register_type(
        std::make_shared<AudioCueType>(g_backend, *g_pool, settings.default_monitoring));
    // EngineThread runs its own loop and ticks every ~5 ms; we only post().
    g_engine = std::make_unique<EngineThread>(g_registry, g_bus);

    // Smoke harness: load a bundled show and expose GO via a frontend hotkey.
    if (char* show = obs_module_file("test-show.spectra")) {
        std::string path = show;
        bfree(show);
        g_engine->post([path](Engine& e) {
            auto res = spectra::load_show(path);
            if (res.ok) e.load_show(std::move(res.show));
        });
    }
    g_go_hotkey = obs_hotkey_register_frontend("spectra_go", "Spectra: GO", on_go_hotkey, nullptr);

    // CEF dock, per PoC (docs/archive/poc-resultados.md). Placeholder page until plan 3.
    g_cef = obs_browser_init_panel();
    if (g_cef) {
        g_cef->init_browser();
        g_cef->wait_for_browser_init();
        if (char* html = obs_module_file("panel.html")) {
            std::string url = QUrl::fromLocalFile(QString::fromUtf8(html)).toString().toStdString();
            bfree(html);
            QWidget* container = new QWidget();
            QVBoxLayout* layout = new QVBoxLayout(container);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->addWidget(g_cef->create_widget(container, url, nullptr));
            obs_frontend_add_dock_by_id("spectra_dock", "Spectra", container);
        }
    }
}

void obs_module_unload(void) {
    if (g_go_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_go_hotkey);
    if (g_engine) { g_engine->post([](Engine& e) { e.panic(); }); g_engine.reset(); }
    g_pool.reset();
    obs_log(LOG_INFO, "spectra host unloaded");
}
```

Copy `poc/src/browser-panel.hpp`, `poc/src/plugin-support.h`, `poc/src/plugin-support.c.in` into `host/src/`. Provide a minimal `host/data/panel.html` placeholder (a static page; the real UI is plan 3). Author `host/data/test-show.spectra` by building a one-cue show in a scratch test and serializing it with `spectra::show_to_json` (one audio cue, `armed=true`, `target` set to the bundled wav; use an absolute path or confirm the core resolves paths relative to the show file), and drop a short `host/data/beep.wav`.

- [ ] **Step 2: Add the plugin target to CMake**

Append to `host/CMakeLists.txt` a guarded plugin target that only configures when libobs is available (so the test target still builds standalone):

```cmake
# Plugin target: links libobs + Qt. Built via the obs-plugintemplate flow,
# not required for the test target above.
option(BUILD_SPECTRA_PLUGIN "Build the OBS plugin target" OFF)
if(BUILD_SPECTRA_PLUGIN)
    find_package(libobs REQUIRED)
    find_package(obs-frontend-api REQUIRED)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Core Gui)
    add_library(spectra-obs MODULE
        src/plugin_main.cpp
        src/real_obs_backend.cpp
        src/channel_pool.cpp
        src/audio_params.cpp
        src/audio_cue.cpp
        src/app_settings.cpp
    )
    # spectra-core comes from the add_subdirectory at the top of this file.
    target_include_directories(spectra-obs PRIVATE include src)
    target_link_libraries(spectra-obs PRIVATE spectra-core OBS::libobs OBS::obs-frontend-api Qt6::Widgets Qt6::Core Qt6::Gui)
    set_target_properties(spectra-obs PROPERTIES AUTOMOC ON)
endif()
```

(The plugin is normally built through the obs-plugintemplate CMake flow used for the PoC. Reconcile this target with that template's presets when integrating; the block above documents the required sources and links.)

- [ ] **Step 3: Verify the test target still builds without OBS**

Run: `cmake -S host -B host/build` then `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, all host assertions green (plugin target OFF by default).

- [ ] **Step 4: Write the smoke-test checklist**

`docs/archive/smoke-test-audio.md` — a reproducible manual checklist (design §6). Bind "Spectra: GO" to a key in OBS Settings → Hotkeys first (the harness registers it). Include, one line each: plugin loads in OBS 32.1.1 without errors; Spectra dock appears; the bundled show loads (log line); pressing the GO hotkey fires the audio cue and it is audible on an output channel; GO again retriggers per policy; a fade_out cue ramps to silence over its duration without clicks; global pause freezes a running fade and resume continues it; panic stops all with the panic fade; setting the pool range to a single occupied channel makes the cue go broken and the show continues; the cue's displayed duration is non-zero (verifies `probe_duration` actually returns a value against the real SDK — it can return 0 until the media is opened); OBS closes cleanly (ordered shutdown). Reference the PoC install path `%ProgramData%\obs-studio\plugins\` and the "close OBS before recopying the dll" note.

- [ ] **Step 5: Commit**

```bash
git add host/src/plugin_main.cpp host/src/browser-panel.hpp host/src/plugin-support.h host/src/plugin-support.c.in host/data/panel.html host/data/test-show.spectra host/data/beep.wav host/CMakeLists.txt docs/archive/smoke-test-audio.md
git commit -m "feat(host): obs plugin entry, engine-thread wiring and audio smoke-test checklist"
```

- [ ] **Step 6: Manual smoke test**

Build the plugin target through the obs-plugintemplate flow, install to `%ProgramData%\obs-studio\plugins\spectra\`, launch OBS 32.1.1, and walk `docs/archive/smoke-test-audio.md`. Record results (pass/fail per line) at the bottom of that file. This step gates the plan's completion.

---

## Self-Review

**Spec coverage (design §1b Audio, §2 host, §3 settings, §5 execution, §6 testing):**
- Audio cue params (file, play count, rate, preserve pitch, monitoring): Tasks 6-7. Level matrix: Task 6 (mapped to track mask + master volume; **full per-crosspoint gain deferred** — see note below). Fade envelope: Task 8 — `fade_in` ramps up from silence in the instance's `start()` (the target volume is cue-type-specific, so it belongs here, not the core); `fade_out`/panic/fade cues drive `fade_to` from the core.
- Host instantiates core with real clock, registers media cue-type: Task 10. Dynamic channel pool with exhaustion → broken: Tasks 4, 7. Dock + bridge: dock in Task 10; the bridge (UI↔core) is plan 3, out of scope.
- Operational settings separate from show file: Task 5 (loading from the OBS config dir is stubbed with a TODO for plan 3, since it depends on the bridge/host config path work).
- Execution robustness — single input queue (EngineThread), callbacks marshaled, errors → broken: Tasks 1, 7, 10.
- Testing — core-style unit tests without OBS for all logic; smoke-test checklist for libobs parts: Tasks 3-8 (automated), 9-10 (manual).

**Deferred / out of scope (recorded intentionally):**
- Full level-matrix per-crosspoint gain: OBS routes audio per source (6-track mask + monitoring), not per-file-channel gain. This slice maps columns to a track mask and derives a master volume. Full matrix needs per-channel processing (multiple sources or an audio filter) — a later audio task.
- Finite repeat (`play_count > 1`) and slices with independent play counts (design §1b): not in this slice. `ffmpeg_source` has no native "play N times", so `play_count` here means 0 = infinite loop, anything else = play once; `effective_duration` reflects that so the displayed duration never lies about playback. Real repeat/slices are a later audio task.
- Fast retrigger via `obs_source_media_restart`: the engine recreates the source per trigger (see the retrigger note in Task 7). Accepted for this slice; a fast-path is a later task if smoke testing shows latency.
- Video and image cue-types: plan 2b.
- Bridge, UI, settings persistence to disk: plan 3.

**Placeholder scan:** No "TBD"/"handle appropriately" left. The two `TODO(plan 3)` markers (settings load, bridge) are explicit scope boundaries, not unfinished steps.

**Type consistency:** `SourceHandle`, `MediaSettings`, `MonitoringType`, `AudioParams`, `track_mask_from_levels`, `master_volume_from_levels`, `effective_duration`, `Engine::set_marshaler`, `CueInstance::update` are named identically across the tasks that define and consume them.
