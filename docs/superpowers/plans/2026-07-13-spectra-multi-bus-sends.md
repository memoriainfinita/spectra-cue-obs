# Spectra Multi-Bus Sends Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Una cue de audio/vídeo puede enviarse a varios buses a la vez, cada envío con su nivel; el `volume` de la cue actúa de master.

**Architecture:** El envío pasa de "un bus + una ganancia" a una lista `sends: [{bus, level}]` en `params` (JSON opaco), con `volume` como master. En el backend el trim vive por (bus, member): el mismo source se adjunta a N buses (libobs lo refcuenta) con una callback de captura por bus; la mezcla hace `master × trim`. Migración transparente del `bus` único; borrado de bus quita el send (drop).

**Tech Stack:** C++17 (core + host), Catch2 (tests), libobs 31.1.1 (real backend, plugin-only), Preact/htm (UI panel), CMake.

## Global Constraints

- Sin nombres de producto (QLab etc.) en comentarios de código.
- Core y host se testean sin OBS ni Qt (`FakeObsBackend`). `real_obs_backend.*` es plugin-only, nunca en el test target.
- `level` y `volume` son lineales (1.0 = unity). El dB es solo presentación en la UI.
- Build tests: core `cmake --build core/build --config Debug` → `core/build/Debug/spectra-core-tests.exe`; host `cmake --build host/build --config Debug` → `host/build/Debug/spectra-host-tests.exe`. CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`.
- Include de Catch en tests: `#include <catch2/catch_amalgamated.hpp>`.
- Un commit por task (o por par test→impl si el task es grande). Mensajes en inglés.
- Estrategia de seam: **aditiva** — se añaden los métodos nuevos manteniendo `set_member_gain` hasta el task de limpieza, para que el build quede verde en cada task.

---

### Task 1: Params model + migration (`sends`)

**Files:**
- Modify: `host/include/spectra_host/audio_params.h`
- Modify: `host/src/audio_params.cpp`
- Test: `host/tests/test_audio_params.cpp`

**Interfaces:**
- Produces: `struct AudioParams` con `std::vector<Send> sends;` **añadido** junto al `std::string bus;` existente (aditivo — `bus` se elimina en Task 7 para no romper `audio_cue`/`video_cue`, que aún lo leen hasta Tasks 4-5). `struct Send { std::string bus; float level{1.0f}; };`. `audio_params_from_cue(const Cue&) -> AudioParams` puebla `sends` con migración y sigue poblando `bus`.

- [ ] **Step 1: Write the failing test** — añadir a `host/tests/test_audio_params.cpp`:

```cpp
TEST_CASE("sends: explicit list is honored") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 0.5},
                {"sends", {{{"bus", "main"}, {"level", 1.0}},
                           {{"bus", "bus-fx"}, {"level", 0.25}}}}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(0.5f));
    REQUIRE(p.sends.size() == 2);
    REQUIRE(p.sends[0].bus == "main");
    REQUIRE(p.sends[0].level == Catch::Approx(1.0f));
    REQUIRE(p.sends[1].bus == "bus-fx");
    REQUIRE(p.sends[1].level == Catch::Approx(0.25f));
}

TEST_CASE("sends: legacy single bus migrates to one send at unity") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "bus-fx"}, {"volume", 0.4}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(0.4f));      // volume stays the master
    REQUIRE(p.sends.size() == 1);
    REQUIRE(p.sends[0].bus == "bus-fx");
    REQUIRE(p.sends[0].level == Catch::Approx(1.0f));
}

TEST_CASE("sends: no bus and no sends defaults to main") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.sends.size() == 1);
    REQUIRE(p.sends[0].bus == std::string(spectra::kMainBusId));
    REQUIRE(p.sends[0].level == Catch::Approx(1.0f));
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "sends*"`
Expected: compile error — `AudioParams` has no member `sends`.

- [ ] **Step 3: Edit `audio_params.h`** — add `Send` and the `sends` field, **keeping** the existing `bus` field (removed later in Task 7):

```cpp
struct Send {
    std::string bus{spectra::kMainBusId};
    float level{1.0f};   // linear trim into the bus, 1.0 = unity
};

// Routing left the cue (spec 3b §A): monitoring and the level matrix are bus
// properties now. A cue carries its sends and its master volume inside the mix.
struct AudioParams {
    std::string file;
    int play_count{1};        // 0 = infinite loop; otherwise plays once
    double rate{1.0};
    bool preserve_pitch{true};
    std::string bus{spectra::kMainBusId};  // legacy single bus (removed in Task 7)
    std::vector<Send> sends;  // multi-bus sends; each with its own linear trim
    float volume{1.0f};       // master: multiplies every send
    std::optional<spectra::FadeSpec> fade_in;
    spectra::Ms media_in{0};   // in-point into the file (spec 3c-3b)
};
```

- [ ] **Step 4: Edit `audio_params.cpp`** — keep the existing `p.bus = j.value("bus", ...)` line and add sends parsing + migration after it (inside `audio_params_from_cue`, after `p.preserve_pitch`):

```cpp
    // Multi-bus sends (spec 2026-07-13). Migration: an explicit "sends" wins;
    // a legacy single "bus" becomes one send at unity (volume stays the master);
    // neither -> one send to main.
    if (j.contains("sends") && j["sends"].is_array()) {
        for (const auto& s : j["sends"]) {
            Send snd;
            snd.bus = s.value("bus", std::string(spectra::kMainBusId));
            snd.level = static_cast<float>(s.value("level", 1.0));
            p.sends.push_back(snd);
        }
    } else if (j.contains("bus")) {
        p.sends.push_back(Send{j.value("bus", std::string(spectra::kMainBusId)), 1.0f});
    }
    if (p.sends.empty())
        p.sends.push_back(Send{std::string(spectra::kMainBusId), 1.0f});
```

Keep the existing `volume`/`levels` block unchanged (it still derives the master).

- [ ] **Step 5: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "sends*"`
Expected: PASS (3 cases). The full suite still builds green because `bus` is kept additively — `audio_cue`/`video_cue` still read `p.bus` and compile.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/tests/test_audio_params.cpp
git commit -m "feat(host): AudioParams sends list + migration (bus kept additively)"
```

---

### Task 2: Seam + Fake backend — additive send-gain API

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h`
- Modify: `host/tests/fake_obs_backend.h`
- Modify: `host/src/real_obs_backend.h` (declarations only)
- Modify: `host/src/real_obs_backend.cpp` (impl; plugin-only, not built by tests)
- Test: `host/tests/test_audio_cue.cpp` (new case, additive)

**Interfaces:**
- Produces (seam): `virtual void set_send_gain(SourceHandle bus, SourceHandle member, float gain) = 0;` and `virtual void set_source_master(SourceHandle member, float gain) = 0;`. `set_member_gain` stays for now.
- Produces (fake `SourceRec`): `std::map<void*, float> sends;` (bus ptr → trim), `float master{1.0f};`.

- [ ] **Step 1: Write the failing test** — add to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("fake backend records per-bus send gains and master") {
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    spectra::EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    spectra::Show s;
    s.buses.push_back(spectra::Bus::main());
    spectra::Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    buses.reconcile(s);
    SourceHandle main_h = buses.resolve("main");
    SourceHandle fx_h = buses.resolve("bus-fx");
    SourceHandle m = obs.create_media_source("m", {}, {});
    obs.attach_to_bus(main_h, m);
    obs.attach_to_bus(fx_h, m);
    obs.set_send_gain(main_h, m, 1.0f);
    obs.set_send_gain(fx_h, m, 0.25f);
    obs.set_source_master(m, 0.5f);
    auto* rec = obs.rec(m);
    REQUIRE(rec->sends.at(main_h.ptr) == Catch::Approx(1.0f));
    REQUIRE(rec->sends.at(fx_h.ptr) == Catch::Approx(0.25f));
    REQUIRE(rec->master == Catch::Approx(0.5f));
    obs.detach_from_bus(fx_h, m);
    REQUIRE(rec->sends.count(fx_h.ptr) == 0);
    REQUIRE(rec->sends.count(main_h.ptr) == 1);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: compile error — no `set_send_gain` / `set_source_master`, no `SourceRec::sends`/`master`.

- [ ] **Step 3: Edit `obs_backend.h`** — after the existing `set_member_gain` declaration (line ~103), add:

```cpp
    // Per-(bus,member) send trim inside that bus's mix (multi-bus, spec 2026-07-13).
    // The same member can be attached to several buses; each send reads its own gain.
    virtual void set_send_gain(SourceHandle bus, SourceHandle member, float gain) = 0;
    // The member's master volume (shared across all its sends). Fades ramp this.
    virtual void set_source_master(SourceHandle member, float gain) = 0;
```

- [ ] **Step 4: Edit `fake_obs_backend.h`** — in `SourceRec`, replace `SourceHandle bus{};` and `float member_gain{1.0f};` with:

```cpp
        std::map<void*, float> sends;   // bus ptr -> send trim (multi-bus)
        float master{1.0f};             // source master volume
        SourceHandle bus{};             // last attached bus (single-bus mirror, legacy tests)
        float member_gain{1.0f};        // last send gain (single-bus mirror, legacy tests)
```

Update `attach_to_bus`, `detach_from_bus`, add the two new methods:

```cpp
    void attach_to_bus(SourceHandle bus, SourceHandle member) override {
        if (!member) return;
        rec(member)->sends[bus.ptr] = 1.0f;   // default unity until set_send_gain
        rec(member)->bus = bus;               // mirror
        rec(member)->track_mask = 0;
        rec(member)->monitoring = MonitoringType::none;
    }
    void detach_from_bus(SourceHandle bus, SourceHandle member) override {
        if (!member) return;
        rec(member)->sends.erase(bus.ptr);
        if (rec(member)->bus == bus) rec(member)->bus = SourceHandle{};  // mirror
    }
    void set_member_gain(SourceHandle member, float g) override {
        if (member) { rec(member)->member_gain = g;
                      if (rec(member)->bus) rec(member)->sends[rec(member)->bus.ptr] = g; }
    }
    void set_send_gain(SourceHandle bus, SourceHandle member, float g) override {
        if (member) { rec(member)->sends[bus.ptr] = g; rec(member)->member_gain = g; }
    }
    void set_source_master(SourceHandle member, float g) override {
        if (member) rec(member)->master = g;
    }
```

- [ ] **Step 5: Edit `real_obs_backend.h`** — after the `set_member_gain` declaration (line 54) add:

```cpp
    void set_send_gain(SourceHandle bus, SourceHandle member, float gain) override;
    void set_source_master(SourceHandle member, float gain) override;
```

And in `struct CaptureCtx`, add an atomic gain (audio thread reads it, engine thread writes it):

```cpp
    struct CaptureCtx { RealObsBackend* self; BusState* bus; Member* member; std::atomic<float> gain{1.0f}; };
```

Change the `capture_ctx_` map key to (member, bus):

```cpp
    std::map<std::pair<obs_source*, obs_source*>, std::unique_ptr<CaptureCtx>> capture_ctx_;  // (member,bus) -> ctx
```

- [ ] **Step 6: Edit `real_obs_backend.cpp`** — update `attach_to_bus`, `detach_from_bus`, `destroy_bus`, add new methods, and change the mix. In `attach_to_bus`, the ctx now holds a `std::atomic<float> gain`, so the current aggregate assignment `*ctx = {this, it->second.get(), m.get()};` **will not compile** (atomic is non-copyable). Assign field-by-field, key the ctx by the pair:

```cpp
        ctx->self = this;
        ctx->bus = it->second.get();
        ctx->member = m.get();   // gain stays at its 1.0 default
        // ... clock election unchanged ...
        it->second->members.push_back(std::move(m));
        capture_ctx_[{member, bus_src}] = std::move(ctx);
```

In `detach_from_bus`, find the ctx by the pair:

```cpp
        auto cit = capture_ctx_.find({member, bus_src});
        if (cit != capture_ctx_.end()) { ctx = std::move(cit->second); capture_ctx_.erase(cit); }
```

In `destroy_bus`, when collecting ctxs, key by `{m->source, source}`:

```cpp
            auto cit = capture_ctx_.find({m->source, source});
```

Replace `set_member_gain` body / add new methods:

```cpp
void RealObsBackend::set_member_gain(SourceHandle member, float gain) {
    if (member) obs_source_set_volume(static_cast<obs_source*>(member.ptr), gain);  // legacy path (master)
}
void RealObsBackend::set_send_gain(SourceHandle bus, SourceHandle member, float gain) {
    std::lock_guard<std::mutex> lk(bus_mx_);
    auto it = capture_ctx_.find({static_cast<obs_source*>(member.ptr),
                                 static_cast<obs_source*>(bus.ptr)});
    if (it != capture_ctx_.end()) it->second->gain.store(gain);
}
void RealObsBackend::set_source_master(SourceHandle member, float gain) {
    if (member) obs_source_set_volume(static_cast<obs_source*>(member.ptr), gain);
}
```

In `on_member_audio`, change the gain to `master × send trim`:

```cpp
    auto* ctx = static_cast<CaptureCtx*>(param);
    if (!audio->frames) return;
    float master = muted ? 0.0f : obs_source_get_volume(source);
    float gain = master * ctx->gain.load();
```

- [ ] **Step 7: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "fake backend records*"`
Expected: PASS. The real backend is not built here (plugin-only); it is compiled in Task 10 and the plugin build.

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/src/real_obs_backend.h host/src/real_obs_backend.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): add per-bus set_send_gain + set_source_master seam (additive)"
```

---

### Task 3: MediaPlayback multi-bus

**Files:**
- Modify: `host/include/spectra_host/media_playback.h`
- Modify: `host/src/media_playback.cpp`
- Test: `host/tests/test_media_playback.cpp`

**Interfaces:**
- Consumes: `ObsBackend::set_send_gain`, `set_source_master`, `attach_to_bus`, `detach_from_bus` (Task 2).
- Produces: `MediaPlayback::attach_send(SourceHandle bus, float trim)` (adds a bus to the send list, sets its trim); `MediaPlayback::set_master(float)`; fades ramp the master via `set_source_master`. `attach_to_bus(bus, gain)` is removed; `stop()` detaches every send bus.

- [ ] **Step 1: Write the failing test** — add to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("MediaPlayback attaches to multiple send buses and detaches all on stop") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);                 // bus mode (no channel)
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("spectra_audio", s, {}));
    SourceHandle busA{reinterpret_cast<void*>(0x100)};
    SourceHandle busB{reinterpret_cast<void*>(0x200)};
    // NOTE: use real bus handles from a BusManager in integration; here we only
    // check attach/detach bookkeeping on the created member.
    mp.attach_send(busA, 1.0f);
    mp.attach_send(busB, 0.25f);
    mp.set_master(0.5f);
    auto* rec = obs.sources.back().get();
    REQUIRE(rec->sends.at(busA.ptr) == Catch::Approx(1.0f));
    REQUIRE(rec->sends.at(busB.ptr) == Catch::Approx(0.25f));
    REQUIRE(rec->master == Catch::Approx(0.5f));
    mp.stop();
    REQUIRE(rec->sends.empty());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: compile error — `attach_send`/`set_master` not declared.

- [ ] **Step 3: Edit `media_playback.h`** — replace `SourceHandle bus_{};` with `std::vector<SourceHandle> buses_;`, replace `attach_to_bus` with `attach_send`, add `set_master`, and route the fade to the master. Replace the relevant members/methods:

```cpp
    // Bus mode: attach this member to one send bus with its trim. Call once per send.
    void attach_send(SourceHandle bus, float trim) {
        if (!handle_ || !bus) return;
        buses_.push_back(bus);
        obs_.attach_to_bus(bus, handle_);
        obs_.set_send_gain(bus, handle_, trim);
    }
    // Master volume of the member (multiplies every send). Fades ramp this.
    void set_master(float v) {
        if (!handle_) return;
        obs_.set_source_master(handle_, v);
        last_volume_ = v;
    }
```

Update `set_volume` and the fade `update` to drive the master (they used `set_member_gain` when `bus_`):

```cpp
    void set_volume(float v) {
        if (!handle_) return;
        if (!buses_.empty()) obs_.set_source_master(handle_, v); else obs_.set_volume(handle_, v);
        last_volume_ = v;
    }
```

```cpp
    void update(spectra::Ms engine_now) {
        if (paused_ || !handle_ || !vol_.active()) return;
        double v = vol_.advance(engine_now);
        if (!buses_.empty()) obs_.set_source_master(handle_, static_cast<float>(v));
        else obs_.set_volume(handle_, static_cast<float>(v));
        last_volume_ = v;
    }
```

Change the member declaration: `SourceHandle bus_{};` → `std::vector<SourceHandle> buses_;`.

- [ ] **Step 4: Edit `media_playback.cpp`** — remove `attach_to_bus`, update `stop` to detach all:

```cpp
void MediaPlayback::stop() {
    if (channel_ >= 0) {
        obs_.set_output_channel(channel_, SourceHandle{});
        if (pool_) pool_->release(channel_);
        channel_ = -1;
    }
    if (handle_) {
        for (SourceHandle b : buses_) obs_.detach_from_bus(b, handle_);
        buses_.clear();
    }
    if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
}
```

Delete the old `MediaPlayback::attach_to_bus` definition.

- [ ] **Step 5: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "MediaPlayback attaches*"`
Expected: PASS. (audio_cue/video_cue still call the old API and won't link — fixed in Tasks 4-5.)

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): MediaPlayback multi-send (attach_send/set_master, fade drives master)"
```

---

### Task 4: audio_cue multi-bus start + dedup

**Files:**
- Modify: `host/src/audio_cue.cpp`
- Test: `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: `AudioParams::sends` (Task 1), `MediaPlayback::attach_send`/`set_master` (Task 3), `BusManager::resolve` (existing).

- [ ] **Step 1: Update the existing failing tests** — in `test_audio_cue.cpp`, replace the single-bus assertions with sends/master semantics:

```cpp
TEST_CASE("an audio cue sends to its bus with the master applied") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 0.4},
                {"sends", {{{"bus", "bus-fx"}, {"level", 1.0}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    SourceHandle fx = f.buses.resolve("bus-fx");
    REQUIRE(member->sends.at(fx.ptr) == Catch::Approx(1.0f));   // send trim
    REQUIRE(member->master == Catch::Approx(0.4f));             // master = volume
    REQUIRE_FALSE(member->channel_assigned);
}

TEST_CASE("an audio cue sends to two buses at their own levels") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 1.0},
                {"sends", {{{"bus", "main"}, {"level", 1.0}},
                           {{"bus", "bus-fx"}, {"level", 0.25}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    REQUIRE(member->sends.at(f.buses.resolve("main").ptr) == Catch::Approx(1.0f));
    REQUIRE(member->sends.at(f.buses.resolve("bus-fx").ptr) == Catch::Approx(0.25f));
}

TEST_CASE("two sends to the same resolved bus dedup, last level wins") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 1.0},
                {"sends", {{{"bus", "bus-fx"}, {"level", 0.5}},
                           {{"bus", "bus-fx"}, {"level", 0.2}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    REQUIRE(member->sends.size() == 1);
    REQUIRE(member->sends.at(f.buses.resolve("bus-fx").ptr) == Catch::Approx(0.2f));
}
```

Update the legacy cases: in "an unknown bus falls back to main" use `c.params = {{"sends", {{{"bus", "bus-ghost"}, {"level", 1.0}}}}};` and assert `member->sends.count(f.buses.resolve("main").ptr) == 1`. In "fade_in ramps...", assert on `member->master` (not `member_gain`): after the two `update` calls `REQUIRE(member->master == Catch::Approx(0.8f))`, and initial `REQUIRE(member->master == Catch::Approx(0.0f))`. In "stop detaches...", assert `REQUIRE(f.obs.sources.back()->sends.empty())`.

- [ ] **Step 2: Run to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: compile error — `AudioCueInstance::start` still calls `mp_.attach_to_bus` and reads `params_.bus`.

- [ ] **Step 3: Edit `audio_cue.cpp`** — rewrite the bus/attach section of `start()`:

```cpp
        if (!mp_.create_for_bus("spectra_audio", s, std::move(on_ended)))
            return false;
        bool fading = params_.fade_in && params_.fade_in->duration > Ms{0};
        // Dedup sends by resolved bus (fallback to main can collide); last wins.
        std::vector<std::pair<SourceHandle, float>> resolved;
        for (const auto& snd : params_.sends) {
            SourceHandle bus = buses_.resolve(snd.bus);
            if (!bus) continue;
            bool replaced = false;
            for (auto& r : resolved) if (r.first == bus) { r.second = snd.level; replaced = true; break; }
            if (!replaced) resolved.push_back({bus, snd.level});
        }
        if (resolved.empty()) return false;   // no bus at all -> cue broken
        for (auto& [bus, trim] : resolved) mp_.attach_send(bus, trim);
        mp_.set_master(fading ? 0.0f : params_.volume);
        mp_.apply_in_point();
        if (fading)
            mp_.arm_volume_fade(0.0f, params_.volume, params_.fade_in->curve,
                                params_.fade_in->duration);
        return true;
```

- [ ] **Step 4: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "*audio cue*" "*sends*" "*fade_in*" "stop detaches*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_cue.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): audio cue multi-bus sends with dedup + master"
```

---

### Task 5: video_cue multi-bus start + dedup

**Files:**
- Modify: `host/src/video_cue.cpp`
- Test: `host/tests/test_video_cue.cpp`

**Interfaces:**
- Consumes: same as Task 4; video keeps its channel (video) and sends its audio to the buses.

- [ ] **Step 1: Update the failing test** — in `test_video_cue.cpp`, change the routing case to sends. Replace the `c.params = {{"bus", "bus-fx"}, {"volume", 0.5}, {"scale", 0.5}};` line and its assertion with:

```cpp
    c.params = {{"volume", 0.5}, {"scale", 0.5},
                {"sends", {{{"bus", "bus-fx"}, {"level", 1.0}}}}};
```

and after `start()`:

```cpp
    auto* member = /* the video source, last created */ f.obs.sources.back().get();
    REQUIRE(member->sends.at(f.buses.resolve("bus-fx").ptr) == Catch::Approx(1.0f));
    REQUIRE(member->master == Catch::Approx(0.5f));
```

(Match the existing fixture's accessor for the member; if `test_video_cue.cpp` has its own fixture, use its bus resolver.)

- [ ] **Step 2: Run to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: compile error — `start()` reads `aparams_.bus` / calls `mp_.attach_to_bus`.

- [ ] **Step 3: Edit `video_cue.cpp`** — replace the audio-bus block in `start()` (the `SourceHandle bus = buses_.resolve(aparams_.bus); ... mp_.attach_to_bus(...)` section) with the dedup + multi-send logic and master:

```cpp
        master_ = aparams_.volume;
        // ... existing create/geometry/channel/apply_in_point ...
        bool fading = aparams_.fade_in && aparams_.fade_in->duration > Ms{0};
        std::vector<std::pair<SourceHandle, float>> resolved;
        for (const auto& snd : aparams_.sends) {
            SourceHandle bus = buses_.resolve(snd.bus);
            if (!bus) continue;
            bool replaced = false;
            for (auto& r : resolved) if (r.first == bus) { r.second = snd.level; replaced = true; break; }
            if (!replaced) resolved.push_back({bus, snd.level});
        }
        if (resolved.empty()) return false;
        for (auto& [bus, trim] : resolved) mp_.attach_send(bus, trim);
        mp_.set_master(fading ? 0.0f : master_);
        // fade_in couples opacity + volume from 0 (design 1b):
        if (fading) {
            obs_.set_opacity(mp_.handle(), 0.0);
            last_opacity_ = 0.0;
            mp_.arm_volume_fade(0.0f, master_, aparams_.fade_in->curve, aparams_.fade_in->duration);
            opacity_fade_.arm(0.0, geom_.opacity, aparams_.fade_in->curve, aparams_.fade_in->duration);
        }
        return true;
```

(Keep the `mp_.create(...)`, `set_geometry`, `attach_to_channel`, `apply_in_point` calls exactly where they are; only the bus block changes.)

- [ ] **Step 4: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "*video*"` and then the full host suite `host\build\Debug\spectra-host-tests.exe`.
Expected: PASS (full suite green now that all callers use the new API).

- [ ] **Step 5: Commit**

```bash
git add host/src/video_cue.cpp host/tests/test_video_cue.cpp
git commit -m "feat(host): video cue multi-bus sends with dedup + master"
```

---

### Task 6: Descriptors + default_params (both cue-types)

**Files:**
- Modify: `host/src/audio_cue.cpp` (descriptor + default_params)
- Modify: `host/src/video_cue.cpp` (descriptor + default_params)
- Modify: `core/include/spectra/cue_type.h` (kinds comment)
- Test: `host/tests/test_audio_cue.cpp` (descriptor + default_params cases)

**Interfaces:**
- Produces: descriptor property `{"sends", "Sends", "sends", {}}` replacing the `"bus"` property; `default_params` carries `{"sends": [{"bus":"main","level":1.0}]}`.

- [ ] **Step 1: Update the failing tests** — in `test_audio_cue.cpp`, rewrite the two descriptor/default cases:

```cpp
TEST_CASE("the descriptor exposes sends and volume, not bus or matrix") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    bool has_sends = false, has_volume = false, has_bus = false, has_matrix = false;
    for (auto& p : d.properties) {
        if (p.key == "sends") { has_sends = true; REQUIRE(p.kind == "sends"); }
        if (p.key == "volume") has_volume = true;
        if (p.key == "bus") has_bus = true;
        if (p.kind == "matrix") has_matrix = true;
    }
    REQUIRE(has_sends); REQUIRE(has_volume);
    REQUIRE_FALSE(has_bus); REQUIRE_FALSE(has_matrix);
}

TEST_CASE("default_params carry a single main send at unity and volume") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto j = type.default_params();
    REQUIRE(j["sends"].is_array());
    REQUIRE(j["sends"].size() == 1);
    REQUIRE(j["sends"][0]["bus"] == std::string(spectra::kMainBusId));
    REQUIRE(j["sends"][0]["level"] == 1.0);
    REQUIRE(j["volume"] == 1.0);
    REQUIRE(j["loop"] == false);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "*descriptor exposes*" "*default_params carry*"`
Expected: FAIL — descriptor still has `"bus"`, default has `bus`.

- [ ] **Step 3: Edit `audio_cue.cpp`** — in `descriptor()`, replace `{"bus", "Audio bus", "bus", {}},` with `{"sends", "Sends", "sends", {}},`. In `default_params()`, replace `{"bus", spectra::kMainBusId}` with:

```cpp
    return {{"loop", false}, {"rate", 1.0},
            {"sends", nlohmann::json::array({{{"bus", spectra::kMainBusId}, {"level", 1.0}}})},
            {"volume", 1.0}};
```

- [ ] **Step 4: Edit `video_cue.cpp`** — same two edits: `{"bus", "Audio bus", "bus", {}},` → `{"sends", "Sends", "sends", {}},`; and in `default_params()` replace `{"bus", spectra::kMainBusId},` with the same `"sends"` array line.

- [ ] **Step 5: Edit `cue_type.h:23`** — extend the kinds comment:

```cpp
    std::string kind;  // "number" | "bool" | "string" | "enum" | "file" | "bus" | "sends"
```

- [ ] **Step 6: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: full host suite PASS.

- [ ] **Step 7: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp core/include/spectra/cue_type.h host/tests/test_audio_cue.cpp
git commit -m "feat(host): sends descriptor property + default_params for audio/video"
```

---

### Task 7: Remove legacy set_member_gain + fake mirrors + AudioParams::bus

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h`
- Modify: `host/tests/fake_obs_backend.h`
- Modify: `host/src/real_obs_backend.h`, `host/src/real_obs_backend.cpp`
- Modify: `host/include/spectra_host/audio_params.h`, `host/src/audio_params.cpp`

**Interfaces:**
- Produces: `set_member_gain` removed from the seam; fake `SourceRec` drops `bus`/`member_gain` mirrors; `AudioParams::bus` field and its parse line removed (nothing reads it after Tasks 4-5).

- [ ] **Step 1: Grep for remaining users**

Run: `grep -rn "member_gain\|set_member_gain\|->bus\b\|\.bus\b" host/ --include=*.cpp --include=*.h`
Expected: only the seam/fake/real definitions and any test still using the mirrors. If a test still references `->bus`/`->member_gain`, it was missed in Tasks 4-5 — fix it to `sends`/`master` first.

- [ ] **Step 2: Remove from seam** — delete the `set_member_gain` pure virtual from `obs_backend.h`.

- [ ] **Step 3: Remove from fake** — in `fake_obs_backend.h` delete the `SourceHandle bus{};` and `float member_gain{1.0f};` fields, the `set_member_gain` override, and the mirror writes in `attach_to_bus`/`detach_from_bus`/`set_send_gain`.

- [ ] **Step 4: Remove from real** — delete `set_member_gain` decl in `real_obs_backend.h` and its definition in `real_obs_backend.cpp`.

- [ ] **Step 5: Remove `AudioParams::bus`** — delete the `std::string bus{...};` field from `audio_params.h` and the `p.bus = j.value("bus", ...)` line from `audio_params.cpp` (the migration reads `j["bus"]` directly, not `p.bus`, so migration is unaffected).

- [ ] **Step 6: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: full host suite PASS.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/src/real_obs_backend.h host/src/real_obs_backend.cpp host/include/spectra_host/audio_params.h host/src/audio_params.cpp
git commit -m "refactor(host): drop legacy set_member_gain, fake mirrors, AudioParams::bus"
```

---

### Task 8: RemoveBusCommand drops sends (core)

**Files:**
- Modify: `core/include/spectra/commands.h` (RemoveBusCommand private state)
- Modify: `core/src/commands.cpp` (apply/revert)
- Test: `core/tests/test_bus_commands.cpp`, `core/tests/test_action_buttons.cpp`

**Interfaces:**
- Produces: `RemoveBusCommand::apply` removes any `sends` entry whose `bus == bus_id_` from every cue (including a button's owned cue), recording `{cue_id, index, entry}` for revert.

- [ ] **Step 1: Update the failing tests** — in `core/tests/test_bus_commands.cpp`, the cues now carry `sends`. Rewrite the setup and assertions of "RemoveBusCommand reassigns routed cues..." to drop semantics:

```cpp
TEST_CASE("RemoveBusCommand drops sends to the removed bus and restores on undo") {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    a.params["sends"] = {{{"bus", "main"}, {"level", 1.0}}, {{"bus", "bus-fx"}, {"level", 0.5}}};
    Cue b = Cue::make("2", "audio"); b.id = "c2";
    b.params["sends"] = {{{"bus", "bus-fx"}, {"level", 0.3}}};   // only send is the removed bus
    s.lists[0].cues = {a, b};
    std::vector<std::string> affected{"c1", "c2"};
    RemoveBusCommand cmd("bus-fx", affected);
    cmd.apply(s);
    // c1 keeps only the main send; c2 becomes empty (silent, honest).
    REQUIRE(s.find_cue("c1")->params["sends"].size() == 1);
    REQUIRE(s.find_cue("c1")->params["sends"][0]["bus"] == "main");
    REQUIRE(s.find_cue("c2")->params["sends"].size() == 0);
    REQUIRE_FALSE(s.find_bus("bus-fx"));
    cmd.revert(s);
    REQUIRE(s.find_cue("c1")->params["sends"].size() == 2);
    REQUIRE(s.find_cue("c2")->params["sends"].size() == 1);
    REQUIRE(s.find_cue("c2")->params["sends"][0]["level"] == 0.3);
    REQUIRE(s.find_bus("bus-fx"));
}
```

In `core/tests/test_action_buttons.cpp`, the "RemoveBusCommand reassigns an owned audio button cue" case: set `own.cue->params["sends"] = {{{"bus","bus-fx"},{"level",1.0}}};` and assert after apply `own1`'s sends is empty, after revert it has one send to bus-fx.

- [ ] **Step 2: Run to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe "*RemoveBusCommand*"`
Expected: FAIL — apply still rewrites `params["bus"]`.

- [ ] **Step 3: Edit `commands.h`** — replace the `reassigned_` member with removed-send records:

```cpp
private:
    std::string bus_id_;
    std::vector<std::string> affected_;
    std::optional<Bus> removed_;
    std::size_t index_{0};
    struct RemovedSend { std::string cue_id; std::size_t index; nlohmann::json entry; };
    std::vector<RemovedSend> removed_sends_;   // sends dropped on apply, for revert
```

- [ ] **Step 4: Edit `commands.cpp`** — rewrite `apply` and `revert`:

```cpp
void RemoveBusCommand::apply(Show& show) {
    removed_sends_.clear();
    show.for_each_cue([this](Cue& c) {
        auto it = c.params.find("sends");
        if (it == c.params.end() || !it->is_array()) return;
        auto& arr = *it;
        for (std::size_t i = arr.size(); i > 0; --i) {
            const auto& s = arr[i - 1];
            if (s.contains("bus") && s["bus"] == bus_id_) {
                removed_sends_.push_back({c.id, i - 1, s});
                arr.erase(arr.begin() + static_cast<std::ptrdiff_t>(i - 1));
            }
        }
    });
    for (std::size_t i = 0; i < show.buses.size(); ++i) {
        if (show.buses[i].id == bus_id_) {
            index_ = i;
            removed_ = show.buses[i];
            show.buses.erase(show.buses.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveBusCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.buses.size());
        show.buses.insert(show.buses.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
    // Reinsert in ascending index order so positions land back correctly.
    std::vector<RemovedSend> asc(removed_sends_.rbegin(), removed_sends_.rend());
    for (const auto& rs : asc) {
        if (Cue* c = show.find_cue(rs.cue_id)) {
            if (!c->params.contains("sends") || !c->params["sends"].is_array())
                c->params["sends"] = nlohmann::json::array();
            auto& arr = c->params["sends"];
            std::size_t at = std::min(rs.index, arr.size());
            arr.insert(arr.begin() + static_cast<std::ptrdiff_t>(at), rs.entry);
        }
    }
}
```

(`apply` erased per cue from the back, so `removed_sends_` is in descending index per cue; reversing gives ascending, safe for reinsertion.)

- [ ] **Step 5: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
Expected: full core suite PASS.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_bus_commands.cpp core/tests/test_action_buttons.cpp
git commit -m "feat(core): RemoveBusCommand drops sends to the removed bus (with undo)"
```

---

### Task 9: bridge remove_bus detects affected by sends

**Files:**
- Modify: `host/src/bridge_commands.cpp`
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `RemoveBusCommand` (Task 8). Produces: affected cue detection scans `params["sends"]` for the removed bus.

- [ ] **Step 1: Update the failing test** — in `test_bridge_commands.cpp`, the "remove_bus reassigns routed cues and stops their instances" case: set the routed cue with `s.lists[0].cues[0].params["sends"] = {{{"bus","bus-fx"},{"level",1.0}}};` and change the post-condition to assert the send is gone (`params["sends"].empty()`), plus the live instance stopped (keep the existing instance-stop assertion). Rename the case to "remove_bus drops sends and stops their instances".

- [ ] **Step 2: Run to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "*remove_bus*"`
Expected: FAIL — detection uses `params["bus"]`.

- [ ] **Step 3: Edit `bridge_commands.cpp`** — replace the affected scan (lines ~234-236):

```cpp
            std::vector<std::string> affected;
            engine.show().for_each_cue([&](const spectra::Cue& c) {
                auto it = c.params.find("sends");
                if (it == c.params.end() || !it->is_array()) return;
                for (const auto& s : *it)
                    if (s.contains("bus") && s["bus"] == id) { affected.push_back(c.id); return; }
            });
```

- [ ] **Step 4: Run tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: full host suite PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): remove_bus detects affected cues by sends array"
```

---

### Task 10: Real backend compile + register (plugin build)

**Files:**
- Verify: `host/src/real_obs_backend.cpp`, `host/src/real_obs_backend.h` (from Tasks 2 and 7)

**Interfaces:** none new — this task only confirms the plugin target compiles with the reworked backend.

- [ ] **Step 1: Configure the plugin build** (if not already):

```bash
"C:/Program Files/CMake/bin/cmake" -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" \
  -D BUILD_SPECTRA_PLUGIN=ON \
  -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
```

- [ ] **Step 2: Build the plugin**

Run: `"C:/Program Files/CMake/bin/cmake" --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: compiles clean. If `on_member_audio` or `capture_ctx_` errors: confirm the pair-key map, the `std::atomic<float> gain` in `CaptureCtx`, and that `set_send_gain`/`set_source_master` are defined. Note `CaptureCtx` now holds a `std::atomic` — it is stored in a `unique_ptr` in the map (non-movable atomic is fine behind the pointer).

- [ ] **Step 3: Commit** (only if any compile fixups were needed)

```bash
git add host/src/real_obs_backend.cpp host/src/real_obs_backend.h
git commit -m "fix(host): real backend compiles with per-bus send ctx"
```

---

### Task 11: UI — sends editor in the inspector

**Files:**
- Modify: `host/data/ui/inspector.js`
- Modify: `host/tools/dev_server.py` (reflect the `sends` property for offline probes)
- Test: CDP offline probe via `tools/debug/probe.py` against `dev_server`

**Interfaces:**
- Consumes: the cue's `params.sends` and `st.show.buses` (already in the snapshot). Produces: a `case "sends"` in `TypeField` that renders one row per send (bus `Dropdown` + dB fader) with add/remove, committing `sends` via the existing `set`/`edit_cue` path.

- [ ] **Step 1: Add the `sends` case to `TypeField` in `inspector.js`** — insert before `default:` (near line 235). Use the custom `Dropdown` (never a native `<select>`), the `fader` helpers already imported (`toDb`, `volToPos`, `posToVol`), and commit the whole array through `set`:

```javascript
    case "sends": {
      const sends = Array.isArray(value) ? value : [];
      const used = new Set(sends.map((s) => s.bus));
      const free = buses.find((b) => !used.has(b.id));
      const commit = (next) => set(next);
      const addRow = () => free && commit([...sends, { bus: free.id, level: 1.0 }]);
      const rmRow = (i) => commit(sends.filter((_, k) => k !== i));
      const setBus = (i, id) => commit(sends.map((s, k) => (k === i ? { ...s, bus: id } : s)));
      const setLvl = (i, v) => commit(sends.map((s, k) => (k === i ? { ...s, level: v } : s)));
      return html`<label>${prop.label}
        <div class="sends">
          ${sends.map((s, i) => html`
            <div class="send-row">
              <${Dropdown} id=${cue.id + ":send:" + i}
                value=${s.bus} placeholder=${S.pick_bus || "Bus"}
                options=${buses.map((b) => ({ value: b.id, label: b.name }))}
                onChange=${(id) => setBus(i, id)} />
              <span class="fader-field">
                <input type="range" min="0" max="1" step="0.005"
                  value=${volToPos(s.level)}
                  onInput=${(e) => { const d = e.target.nextElementSibling;
                    if (d) d.textContent = toDb(posToVol(parseFloat(e.target.value))); }}
                  onChange=${(e) => setLvl(i, posToVol(parseFloat(e.target.value)))} />
                <span class="fader-db">${toDb(s.level)}</span>
              </span>
              <button class="send-rm" title="Remove send" onClick=${() => rmRow(i)}>x</button>
            </div>`)}
          <button class="send-add" disabled=${!free} onClick=${addRow}>+ send</button>
        </div>
      </label>`;
    }
```

(If `Dropdown`'s `options` prop shape differs from `{value,label}`, match the shape used by `case "cue"` — see `cueOptions`. Confirm `S.pick_bus` exists in strings; if not, use a literal `"Bus"` and add the string in a follow-up.)

- [ ] **Step 2: Extend `dev_server.py`** — ensure the served descriptor for audio/video carries the `sends` property and that `edit_cue` round-trips a `sends` array in params (mirror how it already reflects `bus`/`volume`). Follow the existing snapshot-mutation pattern in `dev_server.py` for `set_button`/`edit_cue`.

- [ ] **Step 3: Probe offline (CDP)** — start `dev_server`, run `tools/debug/probe.py` (or a small ad-hoc probe following the session-28 CDP recipe in `state.md`): select an audio cue, add a send (`+ send`), change its bus via the `Dropdown`, drag the fader, and read back the `edit_cue` payload. Verify `params.sends` is `[{bus, level}, ...]` with the edited values, and that removing a row drops it.
Expected: the `edit_cue` body carries the correct `sends` array; no Preact commit corruption (custom `Dropdown`, not native select).

- [ ] **Step 4: Add minimal CSS** — if the panel stylesheet needs `.send-row`/`.sends` layout, add flex rules next to the existing fader styles (row: dropdown + fader + remove button inline). Keep it consistent with the buses panel.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/tools/dev_server.py
git commit -m "feat(ui): multi-bus sends editor in the inspector (custom dropdown + faders)"
```

---

### Task 12: Deploy + real-OBS smoke

**Files:** none (deploy + manual verification).

- [ ] **Step 1: Rebuild the plugin**

Run: `"C:/Program Files/CMake/bin/cmake" --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` produced.

- [ ] **Step 2: Archive + deploy** — close OBS (the dll is locked while OBS runs), back up the installed dll with a timestamp suffix, copy the new dll and the updated `data/ui/inspector.js` into `%ProgramData%\obs-studio\plugins\spectra-obs\`, relaunch OBS.

- [ ] **Step 3: Smoke** — in a real show: create/select an audio cue, add a second send to a different bus at a lower level, GO. Verify audio reaches both buses at their trims; move the master ("Volume") and confirm both sends scale together; add a fade-in and confirm both ramp from silence. Remove a bus that a cue sends to and confirm the send drops (the cue keeps its other sends; the inspector shows it gone). Repeat once with a video cue that has audio.
Expected: both sends audible at their levels; master/fade affect both; bus removal drops the send without rerouting to main.

- [ ] **Step 4: Update state.md** — add a History entry for the session and tick gap-check nº6 + the "cues a más de un bus" TODO as closed (both folded into this slice).

---

## Self-Review

**Spec coverage:**
- Data model (`sends` + master) → Task 1. Migration → Task 1. Bus removal drop (core) → Task 8; host detection → Task 9. Backend seam/real/fake → Tasks 2, 7, 10. MediaPlayback multi-send → Task 3. Cue instances audio/video + dedup + fade-drives-master → Tasks 4, 5. Descriptors/default_params both cue-types + kind comment → Task 6. UI sends editor with custom Dropdown + unity fader → Task 11. Bridge/snapshot (no new command; sends ride in params) → covered implicitly (Tasks 4-5 commit via edit_cue; snapshot already carries `show`). Testing (core/host/UI/integration) → distributed per task + Task 12 smoke.
- Every spec section maps to a task. No gaps.

**Placeholder scan:** No TBD/TODO left as work-in-plan; every code step shows the code. Task 11 Step 2/4 (dev_server + CSS) reference the existing patterns to follow rather than inventing new ones — acceptable as they mirror established code, but the implementer must read the current `dev_server.py` and panel CSS first.

**Type consistency:** `Send{bus,level}`, `AudioParams::sends`, `set_send_gain(bus,member,gain)`, `set_source_master(member,gain)`, `MediaPlayback::attach_send/set_master`, `CaptureCtx::gain (atomic)`, `RemoveBusCommand::removed_sends_` — names match across Tasks 1-11. The `sends` descriptor kind string matches the UI `case "sends"`.
