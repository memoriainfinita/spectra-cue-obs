# OBS cue Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add an `obs` cue-type that controls OBS objects (scenes, source visibility, mute, filters, transitions, recording/streaming, hotkeys) from the cue engine, via the libobs frontend API directly.

**Architecture:** New cue-type with a real `CueInstance` (not engine-intercepted like `control`). Its `start()` dispatches on `params.action` to a setter on the `ObsBackend` seam and fires `on_finished` at once. The seam gains environment **queries** (for the inspector) and **setters** (the actions); the real backend marshals setters to the OBS UI thread, the fake runs inline and records. The inspector fetches an `obs_environment` snapshot over a new GET route and renders dynamic, dependent dropdowns.

**Tech Stack:** C++17 (core + host, Catch2 tests), libobs frontend API (plugin-only), nlohmann::json, Preact/htm UI (node test runner), Python dev_server + CDP probe.

## Global Constraints

- SPDX header `// SPDX-License-Identifier: GPL-3.0` on every new C++ and JS file.
- No product names in code comments (docs are fine). "OBS" as an identifier is allowed (mirrors existing `ObsBackend`).
- Native `<select>` is banned in the panel: use `Dropdown` from `/dropdown.js` (CEF corrupts Preact commits on native select — session 33).
- Cue-type logic is unit-tested against `FakeObsBackend`; the real backend (`real_obs_backend.cpp`) is plugin-only (gated by `BUILD_SPECTRA_PLUGIN`) and verified by the user's smoke in OBS.
- Core tests: `cmake --build core/build --config Debug` then run `core\build\Debug\spectra-core-tests.exe`. Host tests: `cmake --build host/build --config Debug` then run `host\build\Debug\spectra-host-tests.exe`. CMake needs `C:\Program Files\CMake\bin` on PATH.
- Node UI tests: `node <file>.test.mjs` from `host/data/ui`.
- Params are opaque JSON on `Cue.params` and persist generically through `show_io` (verified in Task 2) — a new cue-type needs no `show_io` change.

**Canonical names used across tasks** (define once, reuse verbatim):

- Cue-type id: `"obs"`. Params keys: `action`, `scene`, `source`, `filter`, `hotkey`.
- Action values: `set_scene`, `show_source`, `hide_source`, `mute`, `unmute`, `enable_filter`, `disable_filter`, `transition`, `rec_start`, `rec_stop`, `stream_start`, `stream_stop`, `trigger_hotkey`.
- Seam struct `ObsEnvironment { std::vector<std::string> scenes; std::map<std::string,std::vector<std::string>> scene_sources; std::vector<std::string> audio_sources; std::map<std::string,std::vector<std::string>> source_filters; std::vector<ObsHotkeyInfo> hotkeys; }` with `ObsHotkeyInfo { std::string name; std::string description; }`.
- Seam methods (see Task 1 for full signatures): `enumerate_environment`, `set_program_scene`, `set_source_visible`, `set_muted`, `set_filter_enabled`, `trigger_transition`, `set_recording`, `set_streaming`, `trigger_hotkey`.
- Bridge: `obs_environment_json(ObsBackend&)`, `Route::api_obs_env`, path `/api/obs_environment`.
- UI store field `st.obsEnv` mirrors the JSON of `ObsEnvironment`. Inspector kinds: `obs_scene`, `obs_source` (`depends_on: "scene"`), `obs_filter` (`depends_on: "source"`), `obs_hotkey`.

---

## File Structure

- Create `host/include/spectra_host/obs_cue.h` — `ObsCueType` declaration.
- Create `host/src/obs_cue.cpp` — `ObsCueType` + internal `ObsCueInstance`.
- Create `host/tests/test_obs_cue.cpp` — cue-type + instance tests.
- Modify `host/include/spectra_host/obs_backend.h` — `ObsEnvironment`/`ObsHotkeyInfo` structs + 9 new pure-virtual methods.
- Modify `host/tests/fake_obs_backend.h` — implement the new methods (record calls + canned env).
- Modify `host/src/real_obs_backend.cpp` + `.h` — real libobs implementation (plugin-only, Task 9).
- Modify `host/src/plugin_main.cpp:131` — register `ObsCueType`.
- Modify `host/include/spectra_host/bridge_snapshot.h` + `host/src/bridge_snapshot.cpp` — `obs_environment_json`.
- Modify `host/include/spectra_host/bridge_routes.h` + `host/src/bridge_routes.cpp` — `Route::api_obs_env`.
- Modify `host/src/bridge_server.h` + `host/src/bridge_server.cpp` — `ObsBackend& obs_` ctor arg + member; `case Route::api_obs_env`.
- Modify `host/tests/test_bridge_routes.cpp` + `host/tests/test_bridge_snapshot.cpp` — route + serializer tests.
- Create `host/data/ui/obs_fields.mjs` + `host/data/ui/obs_fields.test.mjs` — pure option/dependency helper.
- Modify `host/data/ui/cue_icons.mjs` + `host/data/ui/cue_icons.test.mjs` — `obs` icon + per-action mapping.
- Modify `host/data/ui/inspector.js` — `obs_*` field kinds + refresh button.
- Modify `host/data/ui/api.js` — `getObsEnvironment()`.
- Modify `host/data/ui/store.js` + `host/data/ui/app.js` — `obsEnv` state, `setObsEnv`/`refreshObsEnv`, boot + selection fetch, `obsTargetLabel` in the row.
- Modify `host/data/ui/strings.json` — labels.
- Modify `host/tools/dev_server.py` — canned `/api/obs_environment` + action echo.
- Create `host/tools/debug/probe_obs_cue.py` — offline CDP probe.

---

### Task 1: Seam — environment struct + query/setter methods + fake

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h`
- Modify: `host/tests/fake_obs_backend.h`
- Test: `host/tests/test_obs_cue.cpp` (created here, one seam smoke test)

**Interfaces:**
- Produces: the `ObsEnvironment`/`ObsHotkeyInfo` structs and 9 methods listed in Global Constraints; `FakeObsBackend::obs_calls` (`std::vector<nlohmann::json>`) recording setter calls, and `FakeObsBackend::env` (an `ObsEnvironment` the test populates) returned by `enumerate_environment()`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_obs_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_test_macros.hpp>
#include "fake_obs_backend.h"

using namespace spectra::host;

TEST_CASE("fake backend records setter calls and returns the canned environment") {
    FakeObsBackend obs;
    obs.env.scenes = {"Main", "Cam"};
    obs.set_program_scene("Cam");
    REQUIRE(obs.enumerate_environment().scenes == std::vector<std::string>{"Main", "Cam"});
    REQUIRE(obs.obs_calls.size() == 1);
    REQUIRE(obs.obs_calls[0]["op"] == "set_program_scene");
    REQUIRE(obs.obs_calls[0]["scene"] == "Cam");
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `ObsEnvironment`, `set_program_scene`, `env`, `obs_calls` undefined. (First add `tests/test_obs_cue.cpp` to the `spectra-host-tests` source list in `host/CMakeLists.txt`, after `tests/test_event_logger.cpp`. There is NO `host/tests/CMakeLists.txt`: every source is listed explicitly in the two `add_executable`/`add_library` blocks of `host/CMakeLists.txt`.)

- [ ] **Step 3: Add the structs and methods to the seam**

In `host/include/spectra_host/obs_backend.h`, add `#include <map>` and `#include <vector>` at the top, and before the closing `};` of `class ObsBackend`:

```cpp
    // --- OBS environment control (obs cue-type, spec 2026-07-23) ---
    // Queries build the inspector's dropdowns; setters run the cue's action.
    // The real backend marshals setters to the OBS UI thread; the fake runs
    // them inline. scene_sources / source_filters are flattened recursively
    // through groups and EXCLUDE spectra's own internal scenes/sources/buses.
    virtual ObsEnvironment enumerate_environment() = 0;
    virtual void set_program_scene(const std::string& scene) = 0;
    // scene empty = the current program scene, resolved at fire time.
    virtual void set_source_visible(const std::string& scene, const std::string& source,
                                    bool visible) = 0;
    virtual void set_muted(const std::string& source, bool muted) = 0;
    virtual void set_filter_enabled(const std::string& source, const std::string& filter,
                                    bool enabled) = 0;
    // No-op + log if studio mode is inactive; uses the active transition.
    virtual void trigger_transition(const std::string& preview_scene) = 0;
    virtual void set_recording(bool active) = 0;   // idempotent
    virtual void set_streaming(bool active) = 0;    // idempotent
    virtual void trigger_hotkey(const std::string& hotkey_name) = 0;  // by stable reg name
```

Above `class ObsBackend` (after the `GeometryParams` struct), add:

```cpp
struct ObsHotkeyInfo {
    std::string name;         // stable registration name (obs_hotkey_get_name)
    std::string description;  // human-readable (obs_hotkey_get_description)
};
struct ObsEnvironment {
    std::vector<std::string> scenes;
    std::map<std::string, std::vector<std::string>> scene_sources;
    std::vector<std::string> audio_sources;
    std::map<std::string, std::vector<std::string>> source_filters;
    std::vector<ObsHotkeyInfo> hotkeys;
};
```

- [ ] **Step 4: Implement the methods in the fake**

In `host/tests/fake_obs_backend.h`, add `#include <nlohmann/json.hpp>` and inside `class FakeObsBackend` (public), after the existing members:

```cpp
    ObsEnvironment env;                       // canned; tests populate it
    std::vector<nlohmann::json> obs_calls;    // ordered setter log

    ObsEnvironment enumerate_environment() override { return env; }
    void set_program_scene(const std::string& s) override {
        obs_calls.push_back({{"op", "set_program_scene"}, {"scene", s}});
    }
    void set_source_visible(const std::string& scene, const std::string& src, bool vis) override {
        obs_calls.push_back({{"op", "set_source_visible"}, {"scene", scene},
                             {"source", src}, {"visible", vis}});
    }
    void set_muted(const std::string& src, bool m) override {
        obs_calls.push_back({{"op", "set_muted"}, {"source", src}, {"muted", m}});
    }
    void set_filter_enabled(const std::string& src, const std::string& f, bool en) override {
        obs_calls.push_back({{"op", "set_filter_enabled"}, {"source", src},
                             {"filter", f}, {"enabled", en}});
    }
    void trigger_transition(const std::string& preview) override {
        obs_calls.push_back({{"op", "trigger_transition"}, {"scene", preview}});
    }
    void set_recording(bool a) override {
        obs_calls.push_back({{"op", "set_recording"}, {"active", a}});
    }
    void set_streaming(bool a) override {
        obs_calls.push_back({{"op", "set_streaming"}, {"active", a}});
    }
    void trigger_hotkey(const std::string& name) override {
        obs_calls.push_back({{"op", "trigger_hotkey"}, {"hotkey", name}});
    }
```

- [ ] **Step 5: Run the test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[obs]" ` (or run the full suite).
Expected: the seam test PASSES; every other `ObsBackend` subclass still compiles (only the fake exists in the test build).

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/tests/test_obs_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): OBS environment seam (queries + setters) + fake"
```

---

### Task 2: ObsCueType — descriptor, defaults, structural validate

**Files:**
- Create: `host/include/spectra_host/obs_cue.h`
- Create: `host/src/obs_cue.cpp` (type only; instance in Task 3)
- Test: `host/tests/test_obs_cue.cpp`

**Interfaces:**
- Consumes: `ObsBackend&` (Task 1).
- Produces: `class ObsCueType : public spectra::CueType` with ctor `explicit ObsCueType(ObsBackend&)`, id `"obs"`, a descriptor whose properties use kinds `enum`/`obs_scene`/`obs_source`/`obs_filter`/`obs_hotkey` gated by `show_when`, `default_params()` = `{"action":"set_scene"}`, and an action-dependent structural `validate`.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_obs_cue.cpp`:

```cpp
#include <spectra_host/obs_cue.h>
#include <spectra/cue.h>

static spectra::Cue obs_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "obs");
    c.params = std::move(params);
    return c;
}

TEST_CASE("obs cue-type identity and defaults") {
    FakeObsBackend obs;
    ObsCueType t(obs);
    REQUIRE(t.id() == "obs");
    REQUIRE(t.default_params()["action"] == "set_scene");
    REQUIRE(t.duration_of(obs_cue({{"action", "set_scene"}})) == spectra::Ms{0});  // instant, not indefinite
}

TEST_CASE("obs cue validate is structural and action-dependent") {
    FakeObsBackend obs;
    ObsCueType t(obs);
    REQUIRE(t.validate(obs_cue({{"action", "set_scene"}, {"scene", "Main"}})));
    REQUIRE_FALSE(t.validate(obs_cue({{"action", "set_scene"}})));            // scene missing
    REQUIRE(t.validate(obs_cue({{"action", "rec_start"}})));                  // no target needed
    REQUIRE(t.validate(obs_cue({{"action", "enable_filter"},
                                {"source", "Cam"}, {"filter", "Blur"}})));
    REQUIRE_FALSE(t.validate(obs_cue({{"action", "enable_filter"}, {"source", "Cam"}})));  // filter missing
    REQUIRE_FALSE(t.validate(obs_cue({{"action", "bogus"}})));               // unknown action
}

TEST_CASE("obs cue descriptor exposes action plus obs_* fields with show_when") {
    FakeObsBackend obs;
    auto d = ObsCueType(obs).descriptor();
    bool has_scene = false, has_source = false, has_filter = false, has_hotkey = false;
    for (auto& p : d.properties) {
        if (p.kind == "obs_scene") has_scene = true;
        if (p.kind == "obs_source") { has_source = true; REQUIRE(p.extra["depends_on"] == "scene"); }
        if (p.kind == "obs_filter") { has_filter = true; REQUIRE(p.extra["depends_on"] == "source"); }
        if (p.kind == "obs_hotkey") has_hotkey = true;
    }
    REQUIRE((has_scene && has_source && has_filter && has_hotkey));
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `obs_cue.h` missing.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/obs_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Controls OBS objects (scenes, sources, filters, transport). Unlike the
// control cue-type, it is NOT engine-intercepted: it has a real instance whose
// start() runs the action against the backend and finishes at once.
class ObsCueType : public spectra::CueType {
public:
    explicit ObsCueType(ObsBackend& obs) : obs_(obs) {}
    std::string id() const override { return "obs"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    // Instant action cue: 0, not indefinite (the base default is nullopt).
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the type (descriptor/defaults/validate)**

Create `host/src/obs_cue.cpp` (the instance + `create_instance` land in Task 3; here `create_instance` returns `nullptr` temporarily):

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/obs_cue.h>

#include <array>
#include <string>

namespace spectra::host {

using nlohmann::json;

namespace {
// action -> the param keys it structurally requires.
const std::vector<std::string>* required_keys(const std::string& action) {
    static const std::map<std::string, std::vector<std::string>> table = {
        {"set_scene", {"scene"}},
        {"show_source", {"source"}},   // scene may be blank = current scene
        {"hide_source", {"source"}},
        {"mute", {"source"}},
        {"unmute", {"source"}},
        {"enable_filter", {"source", "filter"}},
        {"disable_filter", {"source", "filter"}},
        {"transition", {"scene"}},
        {"rec_start", {}}, {"rec_stop", {}},
        {"stream_start", {}}, {"stream_stop", {}},
        {"trigger_hotkey", {"hotkey"}},
    };
    auto it = table.find(action);
    return it == table.end() ? nullptr : &it->second;
}
}  // namespace

spectra::PropertyDescriptor ObsCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"action", "Action", "enum",
         {{"values", {"set_scene", "show_source", "hide_source", "mute", "unmute",
                      "enable_filter", "disable_filter", "transition",
                      "rec_start", "rec_stop", "stream_start", "stream_stop",
                      "trigger_hotkey"}}}},
        {"scene", "Scene", "obs_scene",
         {{"show_when", {{"action", {"set_scene", "show_source", "hide_source", "transition"}}}}}},
        {"source", "Source", "obs_source",
         {{"depends_on", "scene"},
          {"show_when", {{"action", {"show_source", "hide_source", "mute", "unmute",
                                     "enable_filter", "disable_filter"}}}}}},
        {"filter", "Filter", "obs_filter",
         {{"depends_on", "source"},
          {"show_when", {{"action", {"enable_filter", "disable_filter"}}}}}},
        {"hotkey", "Hotkey", "obs_hotkey",
         {{"show_when", {{"action", "trigger_hotkey"}}}}},
    };
    return d;
}

nlohmann::json ObsCueType::default_params() const {
    return {{"action", "set_scene"}};
}

bool ObsCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object() || !cue.params.contains("action")) return false;
    const std::string action = cue.params.value("action", "");
    const auto* keys = required_keys(action);
    if (!keys) return false;  // unknown action
    for (const auto& k : *keys)
        if (!cue.params.contains(k) || cue.params[k].get<std::string>().empty()) return false;
    return true;
}

std::unique_ptr<spectra::CueInstance> ObsCueType::create_instance(
    const spectra::Cue&, spectra::CueTypeCallbacks) {
    return nullptr;  // replaced in Task 3
}

}  // namespace spectra::host
```

Add `src/obs_cue.cpp` to **both** source lists in `host/CMakeLists.txt`: the `spectra-host-tests` executable (after `src/control_cue.cpp`, ~line 26) **and** the `spectra-obs` plugin library (after its `src/control_cue.cpp`, ~line 88). Missing the second breaks the plugin link in Task 9.

- [ ] **Step 5: Run to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[obs]"`.
Expected: PASS.

- [ ] **Step 6: Verify params persistence (Global Constraint)**

Confirm `Cue.params` round-trips through `show_io` without a code change: `git grep -n "params" host/src/show_io.cpp`. Expected: `params` is read/written as opaque JSON (`c.params = j.value("params", json::object())` and dumped back). If it is not generic, add a follow-up task; otherwise no change needed.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/obs_cue.h host/src/obs_cue.cpp host/tests/test_obs_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): ObsCueType descriptor, defaults, structural validate"
```

---

### Task 3: ObsCueInstance — action dispatch + instant finish

**Files:**
- Modify: `host/src/obs_cue.cpp`
- Test: `host/tests/test_obs_cue.cpp`

**Interfaces:**
- Consumes: `ObsBackend` setters (Task 1), `ObsCueType::create_instance` (Task 2), `spectra::CueTypeCallbacks`.
- Produces: `create_instance` returning a live `CueInstance` whose `start()` runs the action and fires `on_finished`; `duration()` == `0 ms`.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_obs_cue.cpp`:

```cpp
#include <spectra/cue_type.h>

static bool run(FakeObsBackend& obs, nlohmann::json params, bool& finished) {
    ObsCueType t(obs);
    spectra::CueTypeCallbacks cb;
    cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(obs_cue(std::move(params)), std::move(cb));
    REQUIRE(inst);
    REQUIRE(inst->duration() == spectra::Ms{0});
    return inst->start();
}

TEST_CASE("obs instance dispatches each action to the right backend setter") {
    FakeObsBackend obs; bool fin = false;

    REQUIRE(run(obs, {{"action", "set_scene"}, {"scene", "Cam"}}, fin));
    REQUIRE(fin);
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_program_scene"}, {"scene", "Cam"}}));

    REQUIRE(run(obs, {{"action", "show_source"}, {"scene", "Main"}, {"source", "Cam1"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_source_visible"}, {"scene", "Main"},
                            {"source", "Cam1"}, {"visible", true}}));

    REQUIRE(run(obs, {{"action", "hide_source"}, {"source", "Cam1"}}, fin));  // blank scene = current
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_source_visible"}, {"scene", ""},
                            {"source", "Cam1"}, {"visible", false}}));

    REQUIRE(run(obs, {{"action", "mute"}, {"source", "Mic"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_muted"}, {"source", "Mic"}, {"muted", true}}));

    REQUIRE(run(obs, {{"action", "unmute"}, {"source", "Mic"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_muted"}, {"source", "Mic"}, {"muted", false}}));

    REQUIRE(run(obs, {{"action", "enable_filter"}, {"source", "Cam"}, {"filter", "Blur"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_filter_enabled"}, {"source", "Cam"}, {"filter", "Blur"}, {"enabled", true}}));

    REQUIRE(run(obs, {{"action", "transition"}, {"scene", "Cam"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "trigger_transition"}, {"scene", "Cam"}}));

    REQUIRE(run(obs, {{"action", "rec_start"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_recording"}, {"active", true}}));

    REQUIRE(run(obs, {{"action", "stream_stop"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_streaming"}, {"active", false}}));

    REQUIRE(run(obs, {{"action", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"}}));
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `create_instance` returns `nullptr`, so `REQUIRE(inst)` fails.

- [ ] **Step 3: Implement the instance and dispatch**

In `host/src/obs_cue.cpp`, replace the temporary `create_instance` and add the instance class inside the anonymous namespace:

```cpp
namespace {
class ObsCueInstance : public spectra::CueInstance {
public:
    ObsCueInstance(ObsBackend& obs, json params, spectra::CueTypeCallbacks cb)
        : obs_(obs), params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        // Resolve target strings by value; the real backend copies them into its
        // UI-thread task, so nothing here is captured by the instance's lifetime.
        const std::string action = params_.value("action", "");
        const std::string scene = params_.value("scene", "");
        const std::string source = params_.value("source", "");
        const std::string filter = params_.value("filter", "");
        const std::string hotkey = params_.value("hotkey", "");
        if (action == "set_scene")            obs_.set_program_scene(scene);
        else if (action == "show_source")     obs_.set_source_visible(scene, source, true);
        else if (action == "hide_source")     obs_.set_source_visible(scene, source, false);
        else if (action == "mute")            obs_.set_muted(source, true);
        else if (action == "unmute")          obs_.set_muted(source, false);
        else if (action == "enable_filter")   obs_.set_filter_enabled(source, filter, true);
        else if (action == "disable_filter")  obs_.set_filter_enabled(source, filter, false);
        else if (action == "transition")      obs_.trigger_transition(scene);
        else if (action == "rec_start")       obs_.set_recording(true);
        else if (action == "rec_stop")        obs_.set_recording(false);
        else if (action == "stream_start")    obs_.set_streaming(true);
        else if (action == "stream_stop")     obs_.set_streaming(false);
        else if (action == "trigger_hotkey")  obs_.trigger_hotkey(hotkey);
        else return false;                    // unknown action -> broken (never validated)
        // Fire-and-forget: on_finished is safe synchronously (engine wraps it in
        // marshal_, engine.cpp:210). Errors of the async action go to the
        // EventLogger from the backend, never via cb_.on_error (instance is gone).
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    ObsBackend& obs_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

std::unique_ptr<spectra::CueInstance> ObsCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<ObsCueInstance>(obs_, cue.params, std::move(callbacks));
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[obs]"`.
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/obs_cue.cpp host/tests/test_obs_cue.cpp
git commit -m "feat(host): ObsCueInstance dispatches actions and finishes instantly"
```

---

### Task 4: Bridge — obs_environment serializer + GET route

**Files:**
- Modify: `host/include/spectra_host/bridge_snapshot.h`, `host/src/bridge_snapshot.cpp`
- Modify: `host/include/spectra_host/bridge_routes.h`, `host/src/bridge_routes.cpp`
- Modify: `host/src/bridge_server.cpp`
- Test: `host/tests/test_bridge_snapshot.cpp`, `host/tests/test_bridge_routes.cpp`

**Interfaces:**
- Consumes: `ObsBackend::enumerate_environment()` (Task 1).
- Produces: `nlohmann::json obs_environment_json(ObsBackend&)`; `Route::api_obs_env`; served at `GET /api/obs_environment` (header token, like `/api/snapshot`).

- [ ] **Step 1: Write the failing serializer test**

Append to `host/tests/test_bridge_snapshot.cpp`:

```cpp
TEST_CASE("obs_environment_json serializes the backend environment") {
    FakeObsBackend obs;
    obs.env.scenes = {"Main", "Cam"};
    obs.env.scene_sources = {{"Main", {"Cam1", "Logo"}}};
    obs.env.audio_sources = {"Mic"};
    obs.env.source_filters = {{"Cam1", {"Blur"}}};
    obs.env.hotkeys = {{"OBSBasic.StartRecording", "Start Recording"}};
    auto j = obs_environment_json(obs);
    REQUIRE(j["scenes"] == nlohmann::json::array({"Main", "Cam"}));
    REQUIRE(j["scene_sources"]["Main"] == nlohmann::json::array({"Cam1", "Logo"}));
    REQUIRE(j["audio_sources"] == nlohmann::json::array({"Mic"}));
    REQUIRE(j["source_filters"]["Cam1"] == nlohmann::json::array({"Blur"}));
    REQUIRE(j["hotkeys"][0]["name"] == "OBSBasic.StartRecording");
    REQUIRE(j["hotkeys"][0]["description"] == "Start Recording");
}
```

Append to `host/tests/test_bridge_routes.cpp` (mirror the existing `/api/descriptors` route test):

```cpp
TEST_CASE("GET /api/obs_environment routes with a valid header token") {
    REQUIRE(route_request(req("GET", "/api/obs_environment", {{"x-spectra-token", "T"}}), "T")
            == Route::api_obs_env);
    REQUIRE(route_request(req("GET", "/api/obs_environment", {{"x-spectra-token", "BAD"}}), "T")
            == Route::forbidden);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `obs_environment_json` and `Route::api_obs_env` undefined.

- [ ] **Step 3: Add the serializer**

In `host/include/spectra_host/bridge_snapshot.h`, next to `descriptors_json`:

```cpp
nlohmann::json obs_environment_json(ObsBackend& obs);
```

In `host/src/bridge_snapshot.cpp`:

```cpp
nlohmann::json obs_environment_json(ObsBackend& obs) {
    ObsEnvironment e = obs.enumerate_environment();
    nlohmann::json hk = nlohmann::json::array();
    for (auto& h : e.hotkeys) hk.push_back({{"name", h.name}, {"description", h.description}});
    return {{"scenes", e.scenes},
            {"scene_sources", e.scene_sources},
            {"audio_sources", e.audio_sources},
            {"source_filters", e.source_filters},
            {"hotkeys", hk}};
}
```

- [ ] **Step 4: Add the route**

In `host/include/spectra_host/bridge_routes.h`, add `api_obs_env` to the `Route` enum. In `host/src/bridge_routes.cpp`, after the `/api/descriptors` block:

```cpp
    if (r.path == "/api/obs_environment" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_obs_env : Route::forbidden;
```

- [ ] **Step 5: Handle the route in the server (plugin-only; builds in Task 9)**

`BridgeServer` does **not** hold an `ObsBackend` today (its ctor takes `EngineThread&`, `EventBus&`, `CueTypeRegistry& registry`, `SessionState*`). Add one:

- In `host/src/bridge_server.h`: add `ObsBackend& obs` as a ctor parameter and store `ObsBackend& obs_;` next to `registry_`.
- In `host/src/plugin_main.cpp`: pass the existing global backend `g_backend` where `BridgeServer` is constructed.

Then, in `host/src/bridge_server.cpp`, mirror the `case Route::api_descriptors:` block. Enumeration is any-thread (ref-counted), so it may run directly on the bridge thread:

```cpp
        case Route::api_obs_env:
            sock->write(QByteArray::fromStdString(http_response(
                200, "application/json", obs_environment_json(obs_).dump())));
            break;
```

`bridge_server.{h,cpp}` and `plugin_main.cpp` are plugin-only (not in `spectra-host-tests`), so this change compiles under `BUILD_SPECTRA_PLUGIN` and is verified in Task 9. The unit tests below cover only the serializer and the route function.

- [ ] **Step 6: Run to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[bridge]"`.
Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/bridge_snapshot.h host/src/bridge_snapshot.cpp host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/src/bridge_server.cpp host/src/bridge_server.h host/src/plugin_main.cpp host/tests/test_bridge_snapshot.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(host): serve GET /api/obs_environment"
```

---

### Task 5: UI icons — obs base icon + per-action mapping

**Files:**
- Modify: `host/data/ui/cue_icons.mjs`
- Test: `host/data/ui/cue_icons.test.mjs`

**Interfaces:**
- Produces: `ICONS.obs` (+ variants `obs_show`, `obs_hide`, `obs_mute`, `obs_scene`); `iconForCue` returns a per-action key for `obs` cues, falling back to `"obs"`.

- [ ] **Step 1: Write the failing test**

Append to `host/data/ui/cue_icons.test.mjs`, matching the file's `node:test` + `assert/strict` style (it already imports `test` from `node:test` and `assert` from `node:assert/strict`):

```javascript
test("obs cue maps to a per-action icon, falling back to the base", () => {
  assert.equal(iconForCue({ type: "obs", params: { action: "set_scene" } }), "obs_scene");
  assert.equal(iconForCue({ type: "obs", params: { action: "show_source" } }), "obs_show");
  assert.equal(iconForCue({ type: "obs", params: { action: "hide_source" } }), "obs_hide");
  assert.equal(iconForCue({ type: "obs", params: { action: "rec_start" } }), "obs");
  assert.ok(typeof ICONS.obs === "string" && ICONS.obs.startsWith("<svg"));
});
```

- [ ] **Step 2: Run to verify it fails**

Run: `node --test cue_icons.test.mjs` (from `host/data/ui`)
Expected: the new test fails — `ICONS.obs` undefined / wrong key.

- [ ] **Step 3: Implement**

In `host/data/ui/cue_icons.mjs`, add `"obs"` to `KNOWN`, extend `iconForCue`, and add the SVGs:

```javascript
const KNOWN = new Set(["audio", "video", "image", "control", "obs"]);

const OBS_ACTION_ICON = {
  set_scene: "obs_scene", transition: "obs_scene",
  show_source: "obs_show", hide_source: "obs_hide",
  mute: "obs_mute", unmute: "obs_mute",
};

export function iconForCue(cue, descriptors = {}) {
  const desc = descriptors[cue.type];
  if (desc && desc.icon) return desc.icon;
  if (cue.group_mode && cue.group_mode !== "none") return "group";
  if (cue.type === "obs") {
    const key = OBS_ACTION_ICON[(cue.params || {}).action];
    return key && ICONS[key] ? key : "obs";
  }
  if (KNOWN.has(cue.type)) return cue.type;
  return "unknown";
}
```

Add to the `ICONS` object (Lucide line icons):

```javascript
  obs: svg('<path d="M12 2a10 10 0 1 0 10 10"/><path d="M12 6v6l4 2"/>'),
  obs_scene: svg('<rect width="18" height="18" x="3" y="3" rx="2"/><path d="M3 9h18"/><path d="M9 21V9"/>'),
  obs_show: svg('<path d="M2 12s3-7 10-7 10 7 10 7-3 7-10 7-10-7-10-7Z"/><circle cx="12" cy="12" r="3"/>'),
  obs_hide: svg('<path d="M9.88 9.88a3 3 0 1 0 4.24 4.24"/><path d="M10.73 5.08A10.43 10.43 0 0 1 12 5c7 0 10 7 10 7a13.16 13.16 0 0 1-1.67 2.68"/><path d="M6.61 6.61A13.526 13.526 0 0 0 2 12s3 7 10 7a9.74 9.74 0 0 0 5.39-1.61"/><line x1="2" x2="22" y1="2" y2="22"/>'),
  obs_mute: svg('<polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"/><line x1="22" x2="16" y1="9" y2="15"/><line x1="16" x2="22" y1="9" y2="15"/>'),
```

- [ ] **Step 4: Run to verify it passes**

Run: `node --test cue_icons.test.mjs`
Expected: all tests pass.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/cue_icons.mjs host/data/ui/cue_icons.test.mjs
git commit -m "feat(ui): obs cue icon + per-action mapping"
```

---

### Task 6: UI helper — obs field options + dependency (pure)

**Files:**
- Create: `host/data/ui/obs_fields.mjs`
- Test: `host/data/ui/obs_fields.test.mjs`

**Interfaces:**
- Produces: `obsOptions(env, prop, cue)` → `[{value, label}]`, resolving dynamic values from `env` and honoring `prop.extra.depends_on` against the cue's stored parent param; `stalePresent(env, prop, cue)` → `bool` (a stored value not in the current options); `obsTargetLabel(cue)` → a compact string for the cuelist Target column.

- [ ] **Step 1: Write the failing tests**

Create `host/data/ui/obs_fields.test.mjs` (project style: `node:test` + `assert/strict`):

```javascript
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { obsOptions, stalePresent, obsTargetLabel } from "./obs_fields.mjs";

const env = {
  scenes: ["Main", "Cam"],
  scene_sources: { Main: ["Cam1", "Logo"], Cam: ["Cam1"] },
  audio_sources: ["Mic"],
  source_filters: { Cam1: ["Blur", "Color"] },
  hotkeys: [{ name: "OBSBasic.StartRecording", description: "Start Recording" }],
};

test("obs_scene lists every scene", () => {
  assert.equal(obsOptions(env, { kind: "obs_scene" }, { params: {} }).length, 2);
});

test("obs_source depends on the chosen scene for visibility actions", () => {
  const srcMain = obsOptions(env, { kind: "obs_source", extra: { depends_on: "scene" } },
                             { params: { action: "show_source", scene: "Main" } });
  assert.equal(srcMain.map((o) => o.value).join(), "Cam1,Logo");
});

test("mute/unmute ignore the scene and list audio sources", () => {
  const audio = obsOptions(env, { kind: "obs_source", extra: { depends_on: "scene" } },
                           { params: { action: "mute" } });
  assert.equal(audio.map((o) => o.value).join(), "Mic");
});

test("obs_filter depends on the chosen source", () => {
  const filt = obsOptions(env, { kind: "obs_filter", extra: { depends_on: "source" } },
                          { params: { source: "Cam1" } });
  assert.equal(filt.map((o) => o.value).join(), "Blur,Color");
});

test("obs_hotkey uses description as label, name as value", () => {
  const hk = obsOptions(env, { kind: "obs_hotkey" }, { params: {} });
  assert.equal(hk[0].value, "OBSBasic.StartRecording");
  assert.equal(hk[0].label, "Start Recording");
});

test("stalePresent flags a stored value absent from the options", () => {
  assert.equal(stalePresent(env, { kind: "obs_scene" }, { params: { scene: "Gone" } }), true);
  assert.equal(stalePresent(env, { kind: "obs_scene" }, { params: { scene: "Main" } }), false);
});

test("obsTargetLabel renders the compound target per action", () => {
  assert.equal(obsTargetLabel({ params: { action: "set_scene", scene: "Main" } }), "Main");
  assert.equal(obsTargetLabel({ params: { action: "show_source", scene: "Main", source: "Cam1" } }), "Cam1 @ Main");
  assert.equal(obsTargetLabel({ params: { action: "hide_source", source: "Cam1" } }), "Cam1 @ (current)");
  assert.equal(obsTargetLabel({ params: { action: "mute", source: "Mic" } }), "Mic");
  assert.equal(obsTargetLabel({ params: { action: "enable_filter", source: "Cam1", filter: "Blur" } }), "Blur on Cam1");
  assert.equal(obsTargetLabel({ params: { action: "rec_start" } }), "");
});
```

- [ ] **Step 2: Run to verify it fails**

Run: `node --test obs_fields.test.mjs`
Expected: module not found.

- [ ] **Step 3: Implement the helper**

Create `host/data/ui/obs_fields.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
// Pure resolution of obs_* field options from an obs_environment snapshot.
// No Preact, no DOM. depends_on chains scene -> source -> filter; mute/unmute
// have no scene, so an obs_source with no chosen scene lists audio_sources.

function sourcesForScene(env, scene) {
  if (scene && env.scene_sources && env.scene_sources[scene])
    return env.scene_sources[scene];
  return [];
}

export function obsOptions(env, prop, cue) {
  const e = env || {};
  const params = (cue && cue.params) || {};
  const list = (arr) => (arr || []).map((v) => ({ value: v, label: v }));
  switch (prop.kind) {
    case "obs_scene":
      return list(e.scenes);
    case "obs_source": {
      const action = params.action;
      // audio actions ignore the scene and list every audio source.
      if (action === "mute" || action === "unmute") return list(e.audio_sources);
      return list(sourcesForScene(e, params[prop.extra && prop.extra.depends_on]));
    }
    case "obs_filter": {
      const src = params[prop.extra && prop.extra.depends_on];
      return list((e.source_filters || {})[src]);
    }
    case "obs_hotkey":
      return (e.hotkeys || []).map((h) => ({ value: h.name, label: h.description || h.name }));
    default:
      return [];
  }
}

export function stalePresent(env, prop, cue) {
  const key = prop.kind === "obs_hotkey" ? "hotkey"
    : prop.kind === "obs_scene" ? "scene"
    : prop.kind === "obs_filter" ? "filter" : "source";
  const cur = ((cue && cue.params) || {})[key];
  if (cur == null || cur === "") return false;
  return !obsOptions(env, prop, cue).some((o) => o.value === cur);
}

// Compact label for the cuelist Target column (a compound obs target is not a
// single cue.target string). Empty for actions without a target.
export function obsTargetLabel(cue) {
  const p = (cue && cue.params) || {};
  const scene = p.scene || "(current)";
  switch (p.action) {
    case "set_scene":
    case "transition":
      return p.scene || "";
    case "show_source":
    case "hide_source":
      return p.source ? `${p.source} @ ${scene}` : "";
    case "mute":
    case "unmute":
      return p.source || "";
    case "enable_filter":
    case "disable_filter":
      return p.filter && p.source ? `${p.filter} on ${p.source}` : "";
    case "trigger_hotkey":
      return p.hotkey || "";
    default:
      return "";  // rec/stream start/stop have no target
  }
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `node --test obs_fields.test.mjs`
Expected: all tests pass.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/obs_fields.mjs host/data/ui/obs_fields.test.mjs
git commit -m "feat(ui): pure obs field option/dependency helper"
```

---

### Task 7: Inspector — obs_* field kinds + refresh button

**Files:**
- Modify: `host/data/ui/inspector.js`
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `obsOptions`, `stalePresent` (Task 6); `st.obsEnv` (Task 8); `Dropdown`.
- Produces: `TypeField` handling `obs_scene`/`obs_source`/`obs_filter`/`obs_hotkey`; a refresh control in the `obs` type section.

- [ ] **Step 1: Add the imports and the obs_* cases**

In `host/data/ui/inspector.js`, add to the imports:

```javascript
import { obsOptions, stalePresent } from "/obs_fields.mjs";
```

In `TypeField`, before the `default:` case of the `switch (prop.kind)`, add:

```javascript
    case "obs_scene":
    case "obs_source":
    case "obs_filter":
    case "obs_hotkey": {
      const env = st.obsEnv || {};
      const opts = obsOptions(env, prop, cue);
      const stale = stalePresent(env, prop, cue);
      // Changing the parent (scene/source) does NOT clear a now-invalid child:
      // the stored value is kept and shown as missing until the user re-picks.
      const shown = stale
        ? [{ value: value, label: (value || "") + " " + (S.obs_missing || "(missing)") }, ...opts]
        : opts;
      return html`<label>${prop.label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${value || ""} placeholder=${S.obs_pick || "—"}
        options=${shown} onChange=${set} /></label>`;
    }
```

`value`/`set` already come from the top of `TypeField` (`(cue.params||{})[prop.key]` / `commitParam`) because `obs_*` keys are not `file`/`cue`.

- [ ] **Step 2: Add the refresh button to the obs section**

In `Inspector`, the type `<details>` renders `desc.properties`. After the properties `.map(...)` inside that block, add a refresh control shown only for the obs type:

```javascript
        ${cue.type === "obs" ? html`<button class="obs-refresh"
          onClick=${() => store.refreshObsEnv && store.refreshObsEnv()}>${S.obs_refresh || "Refresh OBS"}</button>` : null}
```

- [ ] **Step 3: Add strings**

In `host/data/ui/strings.json`, add:

```json
  "obs_refresh": "Refresh OBS",
  "obs_pick": "—",
  "obs_missing": "(missing)",
```

- [ ] **Step 4: Verify existing UI tests still pass**

Run: `node --test cue_icons.test.mjs obs_fields.test.mjs` (from `host/data/ui`).
Expected: both pass. (`inspector.js` has no node test; it is exercised by the CDP probe in Task 8.)

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/strings.json
git commit -m "feat(ui): inspector obs_* field kinds + refresh button"
```

---

### Task 8: Store/app wiring + dev_server + offline CDP probe

**Files:**
- Modify: `host/data/ui/store.js`, `host/data/ui/app.js`
- Modify: `host/tools/dev_server.py`
- Create: `host/tools/debug/probe_obs_cue.py`

**Interfaces:**
- Consumes: `GET /api/obs_environment` (Task 4).
- Produces: `getObsEnvironment()` in `api.js`; store state `obsEnv` + `setObsEnv(e)` + `refreshObsEnv()`; `st.obsEnv` populated when an `obs` cue is selected; a canned dev_server route; the probe.

- [ ] **Step 1: Add the fetch helper (mirror getDescriptors)**

`api.js` already has `getDescriptors()` fetching `/api/descriptors` with header `X-Spectra-Token` (`TOKEN = window.SPECTRA_TOKEN`). Add next to it:

```javascript
export async function getObsEnvironment() {
  const res = await fetch("/api/obs_environment", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("obs_environment " + res.status);
  return res.json();
}
```

- [ ] **Step 2: Wire the store (immutable state + notify + setter)**

`store.js` holds `state` in a closure, mutates via `state = { ...state, ... }; notify();`, and exposes setter methods (e.g. `setDescriptors`). Add `obsEnv: {}` to the initial `state`, and a setter + refresh on the returned store object:

```javascript
    setObsEnv(e) { state = { ...state, obsEnv: e }; notify(); },
    async refreshObsEnv() {
      try { this.setObsEnv(await getObsEnvironment()); }
      catch (e) { /* offline / OBS not ready: keep the last snapshot */ }
    },
```

Import `getObsEnvironment` at the top of `store.js` from `/api.js`.

- [ ] **Step 3: Fetch on boot and on selecting an obs cue**

`app.js:758` already does `store.setDescriptors(await getDescriptors())` at boot; add `store.refreshObsEnv();` right after it. Then, in the selection-change path, call `store.refreshObsEnv()` only when the newly selected cue's `type === "obs"` and the previously selected one was not (guard against firing every tick).

- [ ] **Step 4: Show the compound target in the cuelist Target column**

The generic Target column renders `cue.target` (empty for obs cues, whose target lives in params). In `host/data/ui/app.js`, import `obsTargetLabel` from `/obs_fields.mjs` and, in the row's Target cell, use it for obs cues:

```javascript
// where the Target cell text is computed for a row:
const targetText = cue.type === "obs" ? obsTargetLabel(cue) : /* existing target/number·name resolution */;
```

- [ ] **Step 5: Serve a canned environment in dev_server**

In `host/tools/dev_server.py`, add a handler for `GET /api/obs_environment` returning a fixed dict, and make sure `edit_cue` on an obs cue is echoed to `/api/lastpost` (the dev_server already echoes commands there):

```python
OBS_ENV = {
    "scenes": ["Main", "Cam"],
    "scene_sources": {"Main": ["Cam1", "Logo"], "Cam": ["Cam1"]},
    "audio_sources": ["Mic"],
    "source_filters": {"Cam1": ["Blur", "Color"]},
    "hotkeys": [{"name": "OBSBasic.StartRecording", "description": "Start Recording"}],
}
# in do_GET, alongside the /api/descriptors branch:
if self.path.startswith("/api/obs_environment"):
    return self._json(OBS_ENV)
```

Also add an `obs` descriptor to the canned `/api/descriptors` payload (copy the `ObsCueType::descriptor()` shape from Task 2 as JSON) so the palette and inspector render it, and seed one `obs` cue in the fixture show so the probe can select it.

- [ ] **Step 6: Write the probe**

Create `host/tools/debug/probe_obs_cue.py`, following `probe_cue_icons.py` / `probe_active_cues.py` (headless Chrome via CDP, `--window-size 1400,1400`, `Runtime.evaluate` with `awaitPromise:true, returnByValue:true`, fresh `Page.navigate` before each gesture — session 28 traps). Assertions:

1. The add palette shows an `obs` icon (`ICONS.obs` present in a palette button).
2. Selecting the seeded obs cue renders the inspector `Action` dropdown.
3. Setting `action=show_source` reveals the `Scene` and `Source` dropdowns; `action=rec_start` hides both.
4. Choosing `Scene=Main` populates `Source` with `Cam1, Logo`; choosing `Scene=Cam` re-populates it with `Cam1` (dependency).
5. Every dropdown is a `.dropdown` (custom), never a native `<select>`.
6. Committing `action=mute, source=Mic` posts `edit_cue` (assert via `/api/lastpost`).
7. The cue's row Target cell shows `Mic` (via `obsTargetLabel`).

- [ ] **Step 7: Run the probe**

Run: `python host/tools/debug/probe_obs_cue.py`
Expected: all assertions PASS.

- [ ] **Step 8: Commit**

```bash
git add host/data/ui/api.js host/data/ui/store.js host/data/ui/app.js host/tools/dev_server.py host/tools/debug/probe_obs_cue.py
git commit -m "feat(ui): fetch obs_environment; dev_server + CDP probe for the obs cue"
```

---

### Task 9: Register + real backend (libobs) — plugin build

**Files:**
- Modify: `host/src/plugin_main.cpp:131`
- Modify: `host/src/real_obs_backend.h`, `host/src/real_obs_backend.cpp`

**Interfaces:**
- Consumes: everything above. Not unit-tested (plugin-only, gated by `BUILD_SPECTRA_PLUGIN`); verified by the user's smoke in Task 10.

- [ ] **Step 1: Register the cue-type**

In `host/src/plugin_main.cpp`, after the `ControlCueType` registration (line 131):

```cpp
    g_registry.register_type(std::make_shared<ObsCueType>(g_backend));
```

Add `#include <spectra_host/obs_cue.h>` to the includes.

- [ ] **Step 2: Implement the queries in the real backend**

In `real_obs_backend.cpp`, implement `enumerate_environment()` with the libobs enumeration APIs. **Exclusion of spectra internals:** the media/image/visual-scene wrappers are created with `obs_source_create_private` / `obs_scene_create_private` (see `real_obs_backend.cpp:65,87,182`), and libobs does **not** return private sources/scenes from `obs_enum_sources` / `obs_frontend_get_scenes` — they are excluded for free. The **buses are public** (`obs_source_create("spectra_bus", …)`, line 254), so they DO appear in `obs_enum_sources`; filter them out of `audio_sources` by source id: skip any source whose `obs_source_get_unversioned_id(s)` equals `"spectra_bus"`. `is_internal(name)` below is therefore only the bus-id check.

```cpp
ObsEnvironment RealObsBackend::enumerate_environment() {
    ObsEnvironment env;
    // Scenes (obs_frontend_get_scenes returns program scenes only).
    obs_frontend_source_list scenes = {};
    obs_frontend_get_scenes(&scenes);
    for (size_t i = 0; i < scenes.sources.num; ++i) {
        obs_source_t* s = scenes.sources.array[i];
        std::string name = obs_source_get_name(s);
        if (is_internal(name)) continue;               // skip spectra wrappers
        env.scenes.push_back(name);
        std::vector<std::string> items;
        obs_scene_t* scene = obs_scene_from_source(s);
        collect_scene_items(scene, items);             // recursive, groups flattened, internals skipped
        env.scene_sources[name] = items;
    }
    obs_frontend_source_list_free(&scenes);
    // Audio sources: enumerate all sources with the audio output flag.
    obs_enum_sources(&RealObsBackend::enum_audio_cb, &env);
    // Filters per source and hotkeys: fill env.source_filters / env.hotkeys
    // via obs_source_enum_filters and obs_enum_hotkeys respectively.
    return env;
}
```

Provide the helpers `is_internal(name)`, `collect_scene_items(scene, out)` (recursion via `obs_sceneitem_is_group` + `obs_sceneitem_group_enum_items`), the `enum_audio_cb` static (checks `obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO`, skips internals, also fills `source_filters` for that source), and hotkey enumeration (`obs_enum_hotkeys` → `obs_hotkey_get_name` for `name`, `obs_hotkey_get_description` for `description`).

- [ ] **Step 3: Implement the setters, marshalled to the UI thread**

Each setter copies its string args by value into an `obs_queue_task(OBS_TASK_UI, …, false)` lambda so nothing depends on the caller's lifetime:

```cpp
void RealObsBackend::set_program_scene(const std::string& scene) {
    struct Ctx { std::string scene; };
    auto* c = new Ctx{scene};
    obs_queue_task(OBS_TASK_UI, [](void* p) {
        std::unique_ptr<Ctx> c(static_cast<Ctx*>(p));
        obs_source_t* s = obs_get_source_by_name(c->scene.c_str());
        if (s) { obs_frontend_set_current_scene(s); obs_source_release(s); }
        else obs_log(LOG_WARNING, "spectra: obs cue scene missing: %s", c->scene.c_str());
    }, c, false);
}
```

Implement the rest the same way:
- `set_source_visible(scene, source, visible)`: resolve scene (blank → `obs_frontend_get_current_scene`), find the first matching `obs_sceneitem` for `source` (recursive through groups), `obs_sceneitem_set_visible`.
- `set_muted(source, muted)`: `obs_get_source_by_name` → `obs_source_set_muted`.
- `set_filter_enabled(source, filter, enabled)`: `obs_source_get_filter_by_name` → `obs_source_set_enabled`.
- `trigger_transition(preview)`: if `!obs_frontend_preview_program_mode_active()` → warning + return; else set preview scene by name then `obs_frontend_preview_program_trigger_transition()`.
- `set_recording(active)`: read `obs_frontend_recording_active()`; start/stop only if it differs (idempotent). Same for `set_streaming` with `obs_frontend_streaming_active()`.
- `trigger_hotkey(name)`: `obs_enum_hotkeys` to find the id whose `obs_hotkey_get_name` matches (first match), then `obs_hotkey_trigger_routed_callback(id, true)` followed by `(id, false)`.

Route action-failure warnings to `obs_log`/the EventLogger, never back through `cb.on_error`.

- [ ] **Step 4: Build the plugin**

Run (from repo root, CMake on PATH):

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` builds clean.

- [ ] **Step 5: Commit**

```bash
git add host/src/plugin_main.cpp host/src/real_obs_backend.h host/src/real_obs_backend.cpp
git commit -m "feat(host): register obs cue + real libobs environment control"
```

---

### Task 10: Deploy + user smoke

**Files:** none (deploy + verification).

- [ ] **Step 1: Full test sweep**

Run core, host, and node suites:

```
cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe
cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe
node --test host/data/ui/cue_icons.test.mjs host/data/ui/obs_fields.test.mjs
```

Expected: all PASS. Re-run `python host/tools/debug/probe_obs_cue.py` and, as regression, `probe_cue_icons.py` + `probe_cue_add_palette.py`.

- [ ] **Step 2: Deploy the plugin + UI**

Close OBS (the dll is locked while it runs). Copy `spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (back up the existing dll as `spectra-obs.dll.<timestamp>.bak` first) and the changed UI files (`cue_icons.mjs`, `obs_fields.mjs`, `inspector.js`, `store.js`, `app.js`, `strings.json`) to the installed `data\` panel. Relaunch OBS.

- [ ] **Step 3: User smoke**

Ask the user to verify in OBS: add an OBS cue from the palette; each action (set scene, show/hide a source, mute/unmute, enable/disable a filter, transition in studio mode, rec/stream start-stop, trigger a hotkey) does what it says on GO; the inspector dropdowns list the real scenes/sources/filters/hotkeys, the scene→source dependency updates, and the refresh button picks up a scene added in OBS while the inspector is open.

- [ ] **Step 4: Record + commit state.md**

On smoke OK, update `state.md` (TODO point 1 done, History entry) and commit.

---

## Self-Review

**Spec coverage:**
- Identidad/ciclo instantáneo, no interceptada → Tasks 2, 3 (real instance, `on_finished` in `start()`, duration 0).
- Acciones v1 (13 actions) → Task 3 dispatch + Task 2 descriptor/validate.
- Semántica de casos límite (current scene blank, transition studio-mode no-op, rec/stream idempotent, scene-item first match) → real backend Task 9 (queries/setters); fake models the recorded call, real models the resolution.
- Modelo de datos (params keys, cue.target unused, default action) → Task 2 + persistence check Task 2 Step 6.
- Campos dinámicos + dependientes + kinds → Tasks 6, 7; stale value kept + populated from stored parent → Task 6 (`stalePresent`) + Task 7.
- Enumeración (seam queries, exclude internals + buses, GET route) → Tasks 1, 4, 9.
- Hilos (queries any-thread, setters `OBS_TASK_UI`, task captures resolved values) → Task 9 Step 3 + Task 3 comment.
- Validación estructural + existencia blanda → Task 2 (`validate`) + Task 7 (stale shown) + Task 9 (no-op + log at fire).
- Icono base + por acción + alta en paleta → Task 5 (palette is auto-driven by descriptors, `app.js:218/241`).
- Columna Target → `obsTargetLabel` (Task 6) wired into the cuelist row (Task 8 Step 4), asserted by the probe (Task 8 Step 6, assertion 7).
- Testing (core/host/node/probe + persistence) → Tasks 2, 3, 4, 5, 6, 8, 10.
- Hotkey stable name → Task 1 (`ObsHotkeyInfo.name`), Task 6 (value=name), Task 9 (resolve name→id at fire).
- obs_environment refresh button → Task 7 + Task 8.

**Placeholder scan:** no TBD/TODO; every code step carries real code. Real-backend libobs helpers (`collect_scene_items`, `enum_audio_cb`) are described with their exact libobs calls rather than full bodies because they are smoke-verified, not unit-tested — consistent with the codebase's untested real backend.

**Type consistency:** `ObsEnvironment`/`ObsHotkeyInfo` fields, the 9 seam method names, action strings, params keys, `st.obsEnv`, `obsOptions`/`stalePresent`, `obs_environment_json`, and `Route::api_obs_env` are used identically across Tasks 1-9.
