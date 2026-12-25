# Spectra Video + Image Cue-Types Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add `video` and `image` cue-types to the spectra OBS host, sharing playback machinery with the existing audio cue and rendering with geometry (position, scale, rotation, anchor, opacity, fill modes) via a private-scene wrapper.

**Architecture:** Extract `FadeRamp` (pure interpolation) and `MediaPlayback` (channel + source lifecycle + volume) from the audio cue so audio and video reuse them. Add a geometry seam to `ObsBackend` (uniform inner-source handle; the backend hides the private scene / item / opacity filter). Video composes `MediaPlayback` + geometry with coupled opacity+volume fades; image uses an image source + geometry with no media, its on-screen duration driven by the engine's `duration_override`. All logic is tested without OBS against `FakeObsBackend`; only `RealObsBackend` (libobs) and plugin registration go to a manual smoke-test.

**Tech Stack:** C++17, CMake >= 3.28, Catch2 v3 (amalgamated, vendored), nlohmann/json (vendored), libobs + Qt6 (plugin target only).

## Global Constraints

- Every new file starts with `// SPDX-License-Identifier: GPL-3.0` (GPL-3.0 for everything, session-3 decision).
- Host namespace is `spectra::host`; core is `spectra`.
- Build tests: `cmake -S host -B host/build` then `cmake --build host/build --config Debug`; run `host\build\Debug\spectra-host-tests.exe`. CMake is not on PATH — prepend `C:\Program Files\CMake\bin`.
- Every new `.cpp` added to `spectra-host-tests` must ALSO be added to the `spectra-obs` MODULE source list in `host/CMakeLists.txt` (dual lists, lines ~20-27 and ~47-56).
- `GeometryParams` (pure struct) lives in `obs_backend.h` beside `MediaSettings`, so the backend seam never includes `spectra/cue.h`. Only the parser includes `cue.h`.
- Transform math (fit/fill/stretch, anchor) is delegated to OBS in `RealObsBackend`; the testable surface is the parser and the fact that the cue-type passes the right values to the backend.
- Do not regress the audio suite. After Tasks 1-2, `test_audio_cue.cpp` and `test_audio_params.cpp` must stay green.

---

## File Structure

**New (host logic, compiled into both targets):**
- `host/include/spectra_host/fade_ramp.h` — `FadeRamp` value type (header-only).
- `host/include/spectra_host/media_playback.h` + `host/src/media_playback.cpp` — `MediaPlayback` + `effective_media_duration`.
- `host/include/spectra_host/geometry_params.h` + `host/src/geometry_params.cpp` — `geometry_params_from_cue` parser.
- `host/include/spectra_host/video_cue.h` + `host/src/video_cue.cpp` — `VideoCueType`.
- `host/include/spectra_host/image_cue.h` + `host/src/image_cue.cpp` — `ImageCueType`.

**New (tests):**
- `host/tests/test_fade_ramp.cpp`, `test_media_playback.cpp`, `test_geometry_params.cpp`, `test_video_cue.cpp`, `test_image_cue.cpp`.

**New (real backend, plugin target only):** additions inside `host/src/real_obs_backend.{h,cpp}`.

**Modified:**
- `host/include/spectra_host/obs_backend.h` — `GeometryParams`/`Anchor`/`FillMode` + 3 virtuals.
- `host/tests/fake_obs_backend.h` — implement new virtuals, record geometry/opacity, ordering flag.
- `host/src/audio_cue.cpp` — refactor onto `FadeRamp` + `MediaPlayback`.
- `host/src/plugin_main.cpp` — register `VideoCueType` + `ImageCueType`.
- `host/CMakeLists.txt` — new sources in both target lists + new tests.
- `host/data/test-show.spectra` — add a video and an image cue.
- `host/tests/test_bundled_show.cpp` — assert 3 cues, resolve their media.
- New media: `host/data/video/clip.mp4`, `host/data/image/still.png`.
- `docs/archive/smoke-test-video-image.md` — manual checklist.

---

## Task 1: FadeRamp value type

**Files:**
- Create: `host/include/spectra_host/fade_ramp.h`
- Test: `host/tests/test_fade_ramp.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `spectra::Curve`, `spectra::curve_value` (`core/include/spectra/curve.h`), `spectra::Ms` (`spectra/clock.h`).
- Produces: `spectra::host::FadeRamp` with `void arm(double from, double to, const spectra::Curve&, spectra::Ms duration)`, `bool active() const`, `double advance(spectra::Ms engine_now)`, `void reseat()`, `double value() const`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_fade_ramp.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fade_ramp.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("fade ramp interpolates linearly and deactivates at the end") {
    FadeRamp r;
    r.arm(1.0, 0.0, Curve{}, std::chrono::milliseconds{100});
    REQUIRE(r.active());
    REQUIRE(r.advance(std::chrono::milliseconds{0}) == Catch::Approx(1.0));
    REQUIRE(r.advance(std::chrono::milliseconds{50}) == Catch::Approx(0.5).margin(0.01));
    REQUIRE(r.advance(std::chrono::milliseconds{100}) == Catch::Approx(0.0).margin(0.01));
    REQUIRE_FALSE(r.active());
}

TEST_CASE("fade ramp reseat drops the paused gap") {
    FadeRamp r;
    r.arm(0.0, 1.0, Curve{}, std::chrono::milliseconds{100});
    r.advance(std::chrono::milliseconds{0});
    REQUIRE(r.advance(std::chrono::milliseconds{50}) == Catch::Approx(0.5).margin(0.01));
    // Pause: no advance calls between 50 and 130. On resume, reseat so the gap
    // is not counted; the next tick advances from where it left off.
    r.reseat();
    REQUIRE(r.advance(std::chrono::milliseconds{130}) == Catch::Approx(0.5).margin(0.01));
    REQUIRE(r.advance(std::chrono::milliseconds{180}) == Catch::Approx(1.0).margin(0.01));
}
```

- [ ] **Step 2: Add the test + (no source) to CMake, run, verify it fails to compile**

In `host/CMakeLists.txt`, add to the `spectra-host-tests` source list (after `tests/test_audio_cue.cpp`):

```cmake
    tests/test_fade_ramp.cpp
```

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/fade_ramp.h` not found.

- [ ] **Step 3: Write the implementation**

Create `host/include/spectra_host/fade_ramp.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <algorithm>

#include <spectra/clock.h>
#include <spectra/curve.h>

namespace spectra::host {

// Pure interpolation over engine time. Shared by volume (audio, video) and
// opacity (video, image) fades. Freezes across a pause: the owner skips
// advance() while paused and calls reseat() on resume so the gap is dropped.
class FadeRamp {
public:
    void arm(double from, double to, const spectra::Curve& curve, spectra::Ms duration) {
        active_ = true; from_ = from; to_ = to; curve_ = curve; duration_ = duration;
        elapsed_ = spectra::Ms{0}; have_last_ = false; current_ = from;
    }
    bool active() const { return active_; }
    double value() const { return current_; }
    void reseat() { have_last_ = false; }

    double advance(spectra::Ms now) {
        if (!active_) return current_;
        if (!have_last_) { last_ = now; have_last_ = true; }
        spectra::Ms delta = now - last_;
        last_ = now;
        if (delta < spectra::Ms{0}) delta = spectra::Ms{0};
        elapsed_ += delta;
        double t = duration_.count() > 0
                       ? std::min(1.0, static_cast<double>(elapsed_.count()) /
                                           static_cast<double>(duration_.count()))
                       : 1.0;
        current_ = from_ + (to_ - from_) * spectra::curve_value(curve_, t);
        if (t >= 1.0) active_ = false;
        return current_;
    }

private:
    bool active_{false};
    bool have_last_{false};
    spectra::Ms last_{0};
    spectra::Ms elapsed_{0};
    spectra::Ms duration_{0};
    double from_{0.0}, to_{0.0}, current_{0.0};
    spectra::Curve curve_{};
};

}  // namespace spectra::host
```

- [ ] **Step 4: Run the tests, verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*fade*"`
Expected: the two new cases PASS (run the full exe with no filter to confirm no regressions).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/fade_ramp.h host/tests/test_fade_ramp.cpp host/CMakeLists.txt
git commit -m "feat(host): FadeRamp value type shared by volume and opacity fades"
```

---

## Task 2: MediaPlayback + refactor the audio cue onto it

**Files:**
- Create: `host/include/spectra_host/media_playback.h`, `host/src/media_playback.cpp`
- Test: `host/tests/test_media_playback.cpp`
- Modify: `host/src/audio_cue.cpp`, `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `FadeRamp` (Task 1), `ObsBackend`/`MediaSettings`/`MonitoringType`/`SourceHandle`, `ChannelPool`, `spectra::Curve`, `spectra::Ms`.
- Produces:
  - `std::optional<spectra::Ms> spectra::host::effective_media_duration(std::optional<spectra::Ms> base, double rate, int play_count)`.
  - `spectra::host::MediaPlayback(ObsBackend&, ChannelPool&)` with:
    `bool create(const std::string& name, const MediaSettings&, float master_volume, std::uint32_t track_mask, MonitoringType, std::function<void()> on_ended)`,
    `SourceHandle handle() const`, `void attach_to_channel()`, `void stop()`, `void pause()`, `void resume()`,
    `void set_volume(float)`, `float volume() const`, `void arm_volume_fade(float from, float to, const spectra::Curve&, spectra::Ms)`,
    `std::optional<spectra::Ms> media_time() const`, `void update(spectra::Ms engine_now)`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_media_playback.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/media_playback.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

TEST_CASE("effective media duration: infinite for loop, scaled by rate otherwise") {
    using ms = std::chrono::milliseconds;
    REQUIRE(effective_media_duration(ms{1000}, 1.0, 1) == ms{1000});
    REQUIRE(effective_media_duration(ms{1000}, 2.0, 1) == ms{500});
    REQUIRE_FALSE(effective_media_duration(ms{1000}, 1.0, 0).has_value());   // loop
    REQUIRE_FALSE(effective_media_duration(std::nullopt, 1.0, 1).has_value());
}

TEST_CASE("media playback: create acquires a channel and configures, attach assigns it") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create("spectra_audio", s, 0.5f, 0x5, MonitoringType::monitor_only, {}));
    REQUIRE(pool.in_use(50));
    REQUIRE_FALSE(obs.channels[50]);            // not attached yet
    mp.attach_to_channel();
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->track_mask == 0x5);
    REQUIRE(obs.rec(h)->monitoring == MonitoringType::monitor_only);
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f));
    mp.stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released);
}

TEST_CASE("media playback: create fails cleanly when the pool is exhausted") {
    FakeObsBackend obs; ChannelPool pool(50, 50);
    (void)pool.acquire();
    MediaPlayback mp(obs, pool);
    REQUIRE_FALSE(mp.create("spectra_audio", MediaSettings{}, 1.0f, 0, MonitoringType::none, {}));
}

TEST_CASE("media playback: volume fade advances and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    MediaPlayback mp(obs, pool);
    REQUIRE(mp.create("spectra_audio", MediaSettings{}, 1.0f, 0, MonitoringType::none, {}));
    mp.attach_to_channel();
    auto h = obs.channels[50];
    mp.arm_volume_fade(1.0f, 0.0f, Curve{}, std::chrono::milliseconds{100});
    mp.update(std::chrono::milliseconds{0});
    mp.update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    mp.pause();
    mp.update(std::chrono::milliseconds{90});          // ignored while paused
    mp.resume();
    mp.update(std::chrono::milliseconds{140});          // reseat: no gap, still 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    mp.update(std::chrono::milliseconds{190});          // +50 -> done
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}
```

- [ ] **Step 2: Register source + test in CMake, run, verify failure**

In `host/CMakeLists.txt` add `src/media_playback.cpp` to BOTH the `spectra-host-tests` list and the `spectra-obs` list, and `tests/test_media_playback.cpp` to the tests list.

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/media_playback.h` not found.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/media_playback.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <optional>
#include <string>

#include <spectra_host/channel_pool.h>
#include <spectra_host/fade_ramp.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Effective duration from a probed base and rate. play_count 0 = infinite loop
// (unknown duration); any other value plays once in this slice (finite N>1 is a
// later task, so duration must not claim N x).
std::optional<spectra::Ms> effective_media_duration(std::optional<spectra::Ms> base,
                                                    double rate, int play_count);

// Channel + media-source lifecycle + volume (with fade). Shared by audio and
// video cue instances. Start is split in two so a video instance can inject
// set_geometry between source creation and channel assignment (ordering
// contract in the geometry seam): call create(), then set geometry on handle(),
// then attach_to_channel().
class MediaPlayback {
public:
    MediaPlayback(ObsBackend& obs, ChannelPool& pool) : obs_(obs), pool_(pool) {}
    ~MediaPlayback() { stop(); }
    MediaPlayback(const MediaPlayback&) = delete;
    MediaPlayback& operator=(const MediaPlayback&) = delete;

    bool create(const std::string& name, const MediaSettings& settings, float master_volume,
                std::uint32_t track_mask, MonitoringType monitoring,
                std::function<void()> on_ended);
    SourceHandle handle() const { return handle_; }
    void attach_to_channel() { if (handle_ && channel_ >= 0) obs_.set_output_channel(channel_, handle_); }

    void stop();
    void pause() { paused_ = true; if (handle_) obs_.pause_backing(handle_); }
    void resume() { paused_ = false; vol_.reseat(); if (handle_) obs_.resume_backing(handle_); }

    void set_volume(float v) { if (handle_) { obs_.set_volume(handle_, v); last_volume_ = v; } }
    float volume() const { return static_cast<float>(last_volume_); }
    void arm_volume_fade(float from, float to, const spectra::Curve& c, spectra::Ms d) {
        vol_.arm(from, to, c, d);
    }
    std::optional<spectra::Ms> media_time() const {
        return handle_ ? obs_.media_time(handle_) : std::nullopt;
    }

    // Advance the volume fade on the engine clock; no-op while paused.
    void update(spectra::Ms engine_now) {
        if (paused_ || !handle_ || !vol_.active()) return;
        double v = vol_.advance(engine_now);
        obs_.set_volume(handle_, static_cast<float>(v));
        last_volume_ = v;
    }

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    int channel_{-1};
    SourceHandle handle_{};
    bool paused_{false};
    double last_volume_{1.0};
    FadeRamp vol_;
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the source**

Create `host/src/media_playback.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/media_playback.h>

namespace spectra::host {

using spectra::Ms;

std::optional<Ms> effective_media_duration(std::optional<Ms> base, double rate, int play_count) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    return Ms{static_cast<long long>(static_cast<double>(base->count()) / rate)};
}

bool MediaPlayback::create(const std::string& name, const MediaSettings& s, float master_volume,
                           std::uint32_t track_mask, MonitoringType monitoring,
                           std::function<void()> on_ended) {
    auto ch = pool_.acquire();
    if (!ch) return false;                        // pool exhausted -> caller marks cue broken
    channel_ = *ch;
    handle_ = obs_.create_media_source(name, s, std::move(on_ended));
    if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
    obs_.set_audio_mixers(handle_, track_mask);
    obs_.set_monitoring(handle_, monitoring);
    obs_.set_volume(handle_, master_volume);
    last_volume_ = master_volume;
    return true;
}

void MediaPlayback::stop() {
    if (channel_ >= 0) {
        obs_.set_output_channel(channel_, SourceHandle{});
        pool_.release(channel_);
        channel_ = -1;
    }
    if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
}

}  // namespace spectra::host
```

- [ ] **Step 5: Refactor `audio_cue.cpp` onto MediaPlayback + FadeRamp**

Replace the whole body of `host/src/audio_cue.cpp` with:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_cue.h>

#include <spectra_host/media_playback.h>

#include <algorithm>
#include <filesystem>

namespace spectra::host {

using spectra::Ms;

namespace {
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(ObsBackend& obs, ChannelPool& pool, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : mp_(obs, pool), params_(std::move(params)), duration_(duration), cb_(std::move(cb)) {}

    ~AudioCueInstance() override { mp_.stop(); }

    bool start() override {
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.looping = params_.play_count == 0;
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        // An infinite loop has no natural end: do not wire on_ended, or OBS's
        // media_ended signal would fire "trigger after end" every loop.
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        float master = master_volume_from_levels(params_.levels);
        if (!mp_.create("spectra_audio", s, master, track_mask_from_levels(params_.levels),
                        params_.monitoring, std::move(on_ended)))
            return false;
        mp_.attach_to_channel();
        // fade_in ramps from silence to the cue-type master volume (design 1b).
        if (params_.fade_in && params_.fade_in->duration > Ms{0}) {
            mp_.set_volume(0.0f);
            mp_.arm_volume_fade(0.0f, master, params_.fade_in->curve, params_.fade_in->duration);
        }
        return true;
    }

    void stop() override { mp_.stop(); }
    void pause() override { paused_ = true; mp_.pause(); }
    void resume() override { paused_ = false; mp_.resume(); }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "volume") return;
        mp_.arm_volume_fade(mp_.volume(), static_cast<float>(value), curve, duration);
    }

    void update(Ms now) override {
        mp_.update(now);
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(pos->count()) /
                                                      static_cast<double>(duration_->count()))
                                  : 0.0;
                cb_.on_progress(prog, *pos);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    MediaPlayback mp_;
    AudioParams params_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    bool paused_{false};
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

bool AudioCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> AudioCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    return effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
}

std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    auto dur = effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
    return std::make_unique<AudioCueInstance>(obs_, pool_, std::move(p), dur, std::move(callbacks));
}

}  // namespace spectra::host
```

- [ ] **Step 6: Build and run the full suite**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS — new MediaPlayback cases plus all existing audio cases green (no regression).

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/tests/test_media_playback.cpp host/src/audio_cue.cpp host/CMakeLists.txt
git commit -m "refactor(host): extract MediaPlayback + effective_media_duration, audio cue reuses them"
```

---

## Task 3: GeometryParams struct + parser

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h`
- Create: `host/include/spectra_host/geometry_params.h`, `host/src/geometry_params.cpp`
- Test: `host/tests/test_geometry_params.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces (in `obs_backend.h`): `enum class Anchor { top_left, top_center, top_right, center_left, center, center_right, bottom_left, bottom_center, bottom_right }`, `enum class FillMode { fit, fill, stretch }`, and `struct GeometryParams { double x{0}, y{0}, scale{1.0}, rotation{0}, opacity{1.0}; Anchor anchor{Anchor::center}; FillMode fill{FillMode::fit}; }`.
- Produces (in `geometry_params.h`): `GeometryParams geometry_params_from_cue(const spectra::Cue& cue)`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_geometry_params.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/geometry_params.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("geometry defaults when the cue carries no geometry section") {
    Cue c = Cue::make("1", "video");
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.x == Catch::Approx(0.0));
    REQUIRE(g.y == Catch::Approx(0.0));
    REQUIRE(g.scale == Catch::Approx(1.0));
    REQUIRE(g.rotation == Catch::Approx(0.0));
    REQUIRE(g.opacity == Catch::Approx(1.0));
    REQUIRE(g.anchor == Anchor::center);
    REQUIRE(g.fill == FillMode::fit);
}

TEST_CASE("geometry parses explicit values including anchor and fill strings") {
    Cue c = Cue::make("1", "video");
    c.params = {{"x", 120.0}, {"y", -40.0}, {"scale", 0.5}, {"rotation", 15.0},
                {"opacity", 0.6}, {"anchor", "top_left"}, {"fill", "stretch"}};
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.x == Catch::Approx(120.0));
    REQUIRE(g.y == Catch::Approx(-40.0));
    REQUIRE(g.scale == Catch::Approx(0.5));
    REQUIRE(g.rotation == Catch::Approx(15.0));
    REQUIRE(g.opacity == Catch::Approx(0.6));
    REQUIRE(g.anchor == Anchor::top_left);
    REQUIRE(g.fill == FillMode::stretch);
}

TEST_CASE("geometry falls back to defaults on unknown enum strings") {
    Cue c = Cue::make("1", "image");
    c.params = {{"anchor", "nonsense"}, {"fill", "nope"}};
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.anchor == Anchor::center);
    REQUIRE(g.fill == FillMode::fit);
}
```

- [ ] **Step 2: Add source + test to CMake, run, verify failure**

Add `src/geometry_params.cpp` to both target lists and `tests/test_geometry_params.cpp` to the tests list in `host/CMakeLists.txt`.

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/geometry_params.h` not found.

- [ ] **Step 3: Add the enums + struct to `obs_backend.h`**

In `host/include/spectra_host/obs_backend.h`, after the `MediaSettings` struct (before the `ObsBackend` class), add:

```cpp
enum class Anchor {
    top_left, top_center, top_right,
    center_left, center, center_right,
    bottom_left, bottom_center, bottom_right
};
enum class FillMode { fit, fill, stretch };

// Pure geometry for a visual cue. Defined here (not in geometry_params.h) so the
// backend seam never includes the core Cue type. x/y are an offset in canvas
// pixels from the anchor; scale multiplies on top of the fill mode.
struct GeometryParams {
    double x{0.0};
    double y{0.0};
    double scale{1.0};
    double rotation{0.0};   // degrees
    double opacity{1.0};    // 0..1
    Anchor anchor{Anchor::center};
    FillMode fill{FillMode::fit};
};
```

- [ ] **Step 4: Write the parser header + source**

Create `host/include/spectra_host/geometry_params.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

GeometryParams geometry_params_from_cue(const spectra::Cue& cue);

}  // namespace spectra::host
```

Create `host/src/geometry_params.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/geometry_params.h>

#include <string>

namespace spectra::host {

static Anchor anchor_parse(const std::string& s) {
    if (s == "top_left") return Anchor::top_left;
    if (s == "top_center") return Anchor::top_center;
    if (s == "top_right") return Anchor::top_right;
    if (s == "center_left") return Anchor::center_left;
    if (s == "center") return Anchor::center;
    if (s == "center_right") return Anchor::center_right;
    if (s == "bottom_left") return Anchor::bottom_left;
    if (s == "bottom_center") return Anchor::bottom_center;
    if (s == "bottom_right") return Anchor::bottom_right;
    return Anchor::center;
}

static FillMode fill_parse(const std::string& s) {
    if (s == "fill") return FillMode::fill;
    if (s == "stretch") return FillMode::stretch;
    return FillMode::fit;
}

GeometryParams geometry_params_from_cue(const spectra::Cue& cue) {
    GeometryParams g;
    const auto& j = cue.params;
    g.x = j.value("x", 0.0);
    g.y = j.value("y", 0.0);
    g.scale = j.value("scale", 1.0);
    g.rotation = j.value("rotation", 0.0);
    g.opacity = j.value("opacity", 1.0);
    g.anchor = anchor_parse(j.value("anchor", std::string()));
    g.fill = fill_parse(j.value("fill", std::string()));
    return g;
}

}  // namespace spectra::host
```

- [ ] **Step 5: Build, run, verify pass; commit**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*geometry*"`
Expected: PASS.

```bash
git add host/include/spectra_host/obs_backend.h host/include/spectra_host/geometry_params.h host/src/geometry_params.cpp host/tests/test_geometry_params.cpp host/CMakeLists.txt
git commit -m "feat(host): GeometryParams struct + geometry_params_from_cue parser"
```

---

## Task 4: Extend the ObsBackend seam + FakeObsBackend

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h`, `host/tests/fake_obs_backend.h`
- Test: fold into `host/tests/test_geometry_params.cpp` (a new case) — no new file.

**Interfaces:**
- Produces (3 new pure virtuals on `ObsBackend`): `virtual SourceHandle create_image_source(const std::string& name, const std::string& file) = 0;`, `virtual void set_geometry(SourceHandle, const GeometryParams&) = 0;`, `virtual void set_opacity(SourceHandle, double) = 0;`.
- Produces (Fake): records `geometry_set`, `geometry`, `opacity`, `is_image` per `SourceRec`; a fake-level `bool bad_geometry_order` set true if `set_geometry` is called on a handle whose channel was already assigned.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_geometry_params.cpp`:

```cpp
#include "fake_obs_backend.h"

TEST_CASE("fake backend records geometry/opacity and flags channel-before-geometry") {
    FakeObsBackend obs;
    SourceHandle img = obs.create_image_source("spectra_image", "still.png");
    REQUIRE(obs.rec(img)->is_image);

    GeometryParams g; g.opacity = 0.6; g.rotation = 15.0;
    obs.set_geometry(img, g);
    obs.set_output_channel(50, img);
    REQUIRE(obs.rec(img)->geometry_set);
    REQUIRE(obs.rec(img)->geometry.rotation == Catch::Approx(15.0));
    REQUIRE(obs.rec(img)->opacity == Catch::Approx(0.6));
    REQUIRE_FALSE(obs.bad_geometry_order);          // geometry preceded channel

    obs.set_opacity(img, 0.2);
    REQUIRE(obs.rec(img)->opacity == Catch::Approx(0.2));

    // Wrong order on a second source trips the flag.
    SourceHandle bad = obs.create_image_source("x", "x.png");
    obs.set_output_channel(51, bad);
    obs.set_geometry(bad, g);
    REQUIRE(obs.bad_geometry_order);
}
```

- [ ] **Step 2: Run, verify failure**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `create_image_source` / `set_geometry` / `set_opacity` not members of `ObsBackend`.

- [ ] **Step 3: Add the virtuals to `ObsBackend`**

In `host/include/spectra_host/obs_backend.h`, inside the `ObsBackend` class after `probe_duration`, add:

```cpp
    // Visual cue-types. The backend wraps the source in a private scene + item
    // + color_filter_v2 for geometry/opacity; the handle stays the inner source.
    // Ordering: set_geometry BEFORE set_output_channel (the wrapper must exist
    // when the channel is assigned).
    virtual SourceHandle create_image_source(const std::string& name, const std::string& file) = 0;
    virtual void set_geometry(SourceHandle, const GeometryParams&) = 0;
    virtual void set_opacity(SourceHandle, double) = 0;
```

- [ ] **Step 4: Implement them in `FakeObsBackend`**

In `host/tests/fake_obs_backend.h`, add to `SourceRec` (after `bool paused{false};`):

```cpp
        bool is_image{false};
        bool geometry_set{false};
        GeometryParams geometry{};
        double opacity{1.0};
        bool channel_assigned{false};
```

Add a public data member after `probe_table`:

```cpp
    bool bad_geometry_order{false};  // set if set_geometry runs after the channel
```

Change `set_output_channel` to mark assignment:

```cpp
    void set_output_channel(int ch, SourceHandle h) override {
        channels[ch] = h;
        if (h) rec(h)->channel_assigned = true;
    }
```

Add the three new overrides (after `probe_duration`):

```cpp
    SourceHandle create_image_source(const std::string& name, const std::string& file) override {
        auto r = std::make_unique<SourceRec>();
        r->name = name; r->settings.file = file; r->is_image = true;
        SourceHandle h{r.get()};
        sources.push_back(std::move(r));
        return h;
    }
    void set_geometry(SourceHandle h, const GeometryParams& g) override {
        if (!h) return;
        if (rec(h)->channel_assigned) bad_geometry_order = true;
        rec(h)->geometry_set = true; rec(h)->geometry = g; rec(h)->opacity = g.opacity;
    }
    void set_opacity(SourceHandle h, double o) override { if (h) rec(h)->opacity = o; }
```

- [ ] **Step 5: Build, run, verify pass; commit**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (full suite; audio unaffected because it never calls set_geometry).

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/tests/test_geometry_params.cpp
git commit -m "feat(host): geometry seam on ObsBackend + FakeObsBackend recording and ordering flag"
```

---

## Task 5: VideoCueType

**Files:**
- Create: `host/include/spectra_host/video_cue.h`, `host/src/video_cue.cpp`
- Test: `host/tests/test_video_cue.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `MediaPlayback`, `effective_media_duration`, `AudioParams`/`audio_params_from_cue`/`track_mask_from_levels`/`master_volume_from_levels`, `GeometryParams`/`geometry_params_from_cue`, `FadeRamp`.
- Produces: `class VideoCueType : public spectra::CueType` with ctor `VideoCueType(ObsBackend&, ChannelPool&, MonitoringType default_monitoring)`, `id()=="video"`, `descriptor().default_fade_param=="opacity"`, `validate` (file exists), `duration_of` (probe), `create_instance`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_video_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/video_cue.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

static Cue make_video(const std::string& file) {
    Cue c = Cue::make("1", "video");
    c.target = file;
    c.params = {{"levels", {{0.0, 0.0}}}, {"opacity", 0.8}, {"rotation", 15.0}};
    return c;
}

TEST_CASE("video cue type identity and descriptor") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::none);
    REQUIRE(type.id() == "video");
    REQUIRE(type.descriptor().default_fade_param == std::string("opacity"));
}

TEST_CASE("video start sets geometry before the channel and configures audio") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::monitor_and_output);
    auto inst = type.create_instance(make_video("v.mp4"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(obs.bad_geometry_order);
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->geometry_set);
    REQUIRE(obs.rec(h)->geometry.rotation == Catch::Approx(15.0));
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.8));
    REQUIRE(obs.rec(h)->track_mask == 0x3);       // two file channels on tracks 1+2
    REQUIRE(obs.rec(h)->monitoring == MonitoringType::monitor_and_output);
}

TEST_CASE("video fade_to opacity couples opacity and volume to the same ramp") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::none);
    Cue c = make_video("v.mp4");
    c.params["opacity"] = 1.0;                    // start fully opaque, master vol 1.0
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->fade_to("opacity", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.01));
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{100});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.0).margin(0.01));
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("video fade_to volume leaves opacity untouched") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::none);
    Cue c = make_video("v.mp4");
    c.params["opacity"] = 0.8;
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->fade_to("volume", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{100});
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.8).margin(0.01));   // unchanged
}
```

- [ ] **Step 2: Add source + test to CMake, run, verify failure**

Add `src/video_cue.cpp` to both target lists and `tests/test_video_cue.cpp` to the tests list.

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/video_cue.h` not found.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/video_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/audio_params.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class VideoCueType : public spectra::CueType {
public:
    VideoCueType(ObsBackend& obs, ChannelPool& pool, MonitoringType default_monitoring)
        : obs_(obs), pool_(pool), default_monitoring_(default_monitoring) {}

    std::string id() const override { return "video"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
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

- [ ] **Step 4: Write the source**

Create `host/src/video_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/video_cue.h>

#include <spectra_host/fade_ramp.h>
#include <spectra_host/geometry_params.h>
#include <spectra_host/media_playback.h>

#include <algorithm>
#include <filesystem>

namespace spectra::host {

using spectra::Ms;

namespace {
class VideoCueInstance : public spectra::CueInstance {
public:
    VideoCueInstance(ObsBackend& obs, ChannelPool& pool, AudioParams aparams,
                     GeometryParams geom, std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : obs_(obs), mp_(obs, pool), aparams_(std::move(aparams)), geom_(geom),
          duration_(duration), cb_(std::move(cb)), last_opacity_(geom.opacity) {}

    ~VideoCueInstance() override { mp_.stop(); }

    bool start() override {
        MediaSettings s;
        s.file = aparams_.file;
        s.play_count = aparams_.play_count;
        s.looping = aparams_.play_count == 0;
        s.rate = aparams_.rate;
        s.preserve_pitch = aparams_.preserve_pitch;
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        master_ = master_volume_from_levels(aparams_.levels);
        if (!mp_.create("spectra_video", s, master_, track_mask_from_levels(aparams_.levels),
                        aparams_.monitoring, std::move(on_ended)))
            return false;
        // Geometry BEFORE the channel (ordering contract): the backend wraps the
        // source in a private scene that must exist when the channel is assigned.
        obs_.set_geometry(mp_.handle(), geom_);
        obs_.set_opacity(mp_.handle(), geom_.opacity);
        last_opacity_ = geom_.opacity;
        mp_.attach_to_channel();
        // fade_in couples opacity + volume from 0 (design 1b, user decision).
        if (aparams_.fade_in && aparams_.fade_in->duration > Ms{0}) {
            mp_.set_volume(0.0f);
            obs_.set_opacity(mp_.handle(), 0.0);
            last_opacity_ = 0.0;
            mp_.arm_volume_fade(0.0f, master_, aparams_.fade_in->curve, aparams_.fade_in->duration);
            opacity_fade_.arm(0.0, geom_.opacity, aparams_.fade_in->curve, aparams_.fade_in->duration);
        }
        return true;
    }

    void stop() override { mp_.stop(); }
    void pause() override { paused_ = true; mp_.pause(); }
    void resume() override { paused_ = false; opacity_fade_.reseat(); mp_.resume(); }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param == "volume") {
            mp_.arm_volume_fade(mp_.volume(), static_cast<float>(value), curve, duration);
        } else if (param == "opacity") {
            // Coupled: opacity to `value`, volume to master * value, same ramp.
            opacity_fade_.arm(last_opacity_, value, curve, duration);
            mp_.arm_volume_fade(mp_.volume(), static_cast<float>(master_ * value), curve, duration);
        }
    }

    void update(Ms now) override {
        mp_.update(now);
        if (!paused_ && opacity_fade_.active()) {
            double o = opacity_fade_.advance(now);
            obs_.set_opacity(mp_.handle(), o);
            last_opacity_ = o;
        }
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(pos->count()) /
                                                      static_cast<double>(duration_->count()))
                                  : 0.0;
                cb_.on_progress(prog, *pos);
            }
        }
    }

    std::optional<Ms> duration() const override { return duration_; }

private:
    ObsBackend& obs_;
    MediaPlayback mp_;
    AudioParams aparams_;
    GeometryParams geom_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    bool paused_{false};
    double last_opacity_{1.0};
    double master_{1.0};
    FadeRamp opacity_fade_;
};
}  // namespace

spectra::PropertyDescriptor VideoCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "opacity";
    d.properties = {
        {"file", "Video file", "file", {{"filters", "*.mp4 *.mkv *.mov *.webm"}}},
        {"levels", "Level matrix", "matrix", {}},
        {"monitoring", "Monitoring", "enum",
         {{"values", {"none", "monitor_only", "monitor_and_output"}}}},
        {"play_count", "Play count", "number", {{"min", 0}}},
        {"rate", "Rate", "number", {{"min", 0.03}, {"max", 33.0}}},
        {"preserve_pitch", "Preserve pitch", "bool", {}},
        {"x", "X", "number", {}},
        {"y", "Y", "number", {}},
        {"scale", "Scale", "number", {{"min", 0.0}}},
        {"rotation", "Rotation", "number", {}},
        {"opacity", "Opacity", "number", {{"min", 0.0}, {"max", 1.0}}},
        {"anchor", "Anchor", "enum",
         {{"values", {"top_left", "top_center", "top_right", "center_left", "center",
                      "center_right", "bottom_left", "bottom_center", "bottom_right"}}}},
        {"fill", "Fill mode", "enum", {{"values", {"fit", "fill", "stretch"}}}},
    };
    return d;
}

bool VideoCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::optional<Ms> VideoCueType::duration_of(const spectra::Cue& cue) const {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    return effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
}

std::unique_ptr<spectra::CueInstance> VideoCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue, default_monitoring_);
    GeometryParams g = geometry_params_from_cue(cue);
    auto dur = effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count);
    return std::make_unique<VideoCueInstance>(obs_, pool_, std::move(p), g, dur,
                                              std::move(callbacks));
}

}  // namespace spectra::host
```

- [ ] **Step 5: Build, run, verify pass; commit**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*video*"`
Expected: PASS.

```bash
git add host/include/spectra_host/video_cue.h host/src/video_cue.cpp host/tests/test_video_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): VideoCueType with geometry and coupled opacity+volume fades"
```

---

## Task 6: ImageCueType

**Files:**
- Create: `host/include/spectra_host/image_cue.h`, `host/src/image_cue.cpp`
- Test: `host/tests/test_image_cue.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `ObsBackend`/`ChannelPool`/`GeometryParams`/`geometry_params_from_cue`/`FadeRamp`, `spectra::FadeSpec`.
- Produces: `class ImageCueType : public spectra::CueType` with ctor `ImageCueType(ObsBackend&, ChannelPool&)` (no monitoring — image has no audio), `id()=="image"`, `descriptor().default_fade_param=="opacity"`, `validate`, `create_instance`. Instance `duration()` returns `nullopt` (the engine drives the end via `duration_override`).

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_image_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/image_cue.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

static Cue make_image(const std::string& file) {
    Cue c = Cue::make("1", "image");
    c.target = file;
    c.params = {{"opacity", 0.7}, {"scale", 0.5}};
    return c;
}

TEST_CASE("image cue type identity, descriptor, duration deferred to the engine") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    REQUIRE(type.id() == "image");
    REQUIRE(type.descriptor().default_fade_param == std::string("opacity"));
    auto inst = type.create_instance(make_image("s.png"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(inst->duration().has_value());   // engine uses duration_override
}

TEST_CASE("image start creates an image source with geometry before the channel") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    auto inst = type.create_instance(make_image("s.png"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(obs.bad_geometry_order);
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->is_image);
    REQUIRE(obs.rec(h)->settings.file == "s.png");
    REQUIRE(obs.rec(h)->geometry_set);
    REQUIRE(obs.rec(h)->geometry.scale == Catch::Approx(0.5));
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.7));
    inst->stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released);
}

TEST_CASE("image opacity fade ramps and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->fade_to("opacity", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.01));
    inst->pause();
    inst->update(std::chrono::milliseconds{90});
    inst->resume();
    inst->update(std::chrono::milliseconds{140});   // reseat: no gap
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.01));
    inst->update(std::chrono::milliseconds{190});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.0).margin(0.01));
}
```

- [ ] **Step 2: Add source + test to CMake, run, verify failure**

Add `src/image_cue.cpp` to both target lists and `tests/test_image_cue.cpp` to the tests list.

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/image_cue.h` not found.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/image_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class ImageCueType : public spectra::CueType {
public:
    ImageCueType(ObsBackend& obs, ChannelPool& pool) : obs_(obs), pool_(pool) {}

    std::string id() const override { return "image"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the source**

Create `host/src/image_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/image_cue.h>

#include <spectra_host/fade_ramp.h>
#include <spectra_host/geometry_params.h>

#include <filesystem>

namespace spectra::host {

using spectra::Ms;

namespace {
class ImageCueInstance : public spectra::CueInstance {
public:
    ImageCueInstance(ObsBackend& obs, ChannelPool& pool, std::string file, GeometryParams geom,
                     std::optional<spectra::FadeSpec> fade_in, spectra::CueTypeCallbacks cb)
        : obs_(obs), pool_(pool), file_(std::move(file)), geom_(geom),
          fade_in_(fade_in), cb_(std::move(cb)), last_opacity_(geom.opacity) {}

    ~ImageCueInstance() override { stop(); }

    bool start() override {
        auto ch = pool_.acquire();
        if (!ch) return false;                       // pool exhausted -> cue broken
        channel_ = *ch;
        handle_ = obs_.create_image_source("spectra_image", file_);
        if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
        obs_.set_geometry(handle_, geom_);
        obs_.set_opacity(handle_, geom_.opacity);
        last_opacity_ = geom_.opacity;
        obs_.set_output_channel(channel_, handle_);
        if (fade_in_ && fade_in_->duration > Ms{0}) {
            obs_.set_opacity(handle_, 0.0);
            last_opacity_ = 0.0;
            opacity_fade_.arm(0.0, geom_.opacity, fade_in_->curve, fade_in_->duration);
        }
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

    void pause() override { paused_ = true; }
    void resume() override { paused_ = false; opacity_fade_.reseat(); }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "opacity" || !handle_) return;
        opacity_fade_.arm(last_opacity_, value, curve, duration);
    }

    void update(Ms now) override {
        if (paused_ || !handle_) return;
        if (opacity_fade_.active()) {
            double o = opacity_fade_.advance(now);
            obs_.set_opacity(handle_, o);
            last_opacity_ = o;
        }
    }

    // The engine drives the on-screen end via the cue's duration_override; the
    // instance reports no duration of its own.
    std::optional<Ms> duration() const override { return std::nullopt; }

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    std::string file_;
    GeometryParams geom_;
    std::optional<spectra::FadeSpec> fade_in_;
    spectra::CueTypeCallbacks cb_;
    int channel_{-1};
    SourceHandle handle_{};
    bool paused_{false};
    double last_opacity_{1.0};
    FadeRamp opacity_fade_;
};
}  // namespace

spectra::PropertyDescriptor ImageCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "opacity";
    d.properties = {
        {"file", "Image file", "file", {{"filters", "*.png *.jpg *.jpeg *.bmp *.gif *.webp"}}},
        {"x", "X", "number", {}},
        {"y", "Y", "number", {}},
        {"scale", "Scale", "number", {{"min", 0.0}}},
        {"rotation", "Rotation", "number", {}},
        {"opacity", "Opacity", "number", {{"min", 0.0}, {"max", 1.0}}},
        {"anchor", "Anchor", "enum",
         {{"values", {"top_left", "top_center", "top_right", "center_left", "center",
                      "center_right", "bottom_left", "bottom_center", "bottom_right"}}}},
        {"fill", "Fill mode", "enum", {{"values", {"fit", "fill", "stretch"}}}},
    };
    return d;
}

bool ImageCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::unique_ptr<spectra::CueInstance> ImageCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    GeometryParams g = geometry_params_from_cue(cue);
    return std::make_unique<ImageCueInstance>(obs_, pool_, cue.target, g, cue.fade_in,
                                              std::move(callbacks));
}

}  // namespace spectra::host
```

- [ ] **Step 5: Build, run, verify pass; commit**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (full suite).

```bash
git add host/include/spectra_host/image_cue.h host/src/image_cue.cpp host/tests/test_image_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): ImageCueType (image source + geometry + opacity fade, engine-driven duration)"
```

---

## Task 7: RealObsBackend geometry (libobs; smoke-test only)

**Files:**
- Modify: `host/src/real_obs_backend.h`, `host/src/real_obs_backend.cpp`, `host/CMakeLists.txt`

No automated test — `RealObsBackend` compiles only under `BUILD_SPECTRA_PLUGIN` and is exercised in the manual smoke-test (Task 10). Mechanisms mirror the PoC (`poc/src/plugin-main.cpp:241-272`, `443-451`): `ffmpeg_source`/`image_source`, private scene, `obs_sceneitem_set_pos/scale/rot`, `color_filter_v2`.

**Interfaces:**
- Produces: overrides for `create_image_source`, `set_geometry`, `set_opacity`, plus wrapper-aware `set_output_channel`/`release_source`.

- [ ] **Step 1: Declare the overrides + wrapper store in the header**

In `host/src/real_obs_backend.h`, add includes and members. Replace the class body's channel/release/geometry region so it reads:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>

#include <spectra_host/obs_backend.h>

struct obs_scene;
struct obs_scene_item;   // libobs tag; obs_sceneitem_t = struct obs_scene_item
struct obs_source;

namespace spectra::host {

class RealObsBackend : public ObsBackend {
public:
    SourceHandle create_media_source(const std::string& name, const MediaSettings&,
                                     std::function<void()> on_ended) override;
    SourceHandle create_image_source(const std::string& name, const std::string& file) override;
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
    void set_geometry(SourceHandle, const GeometryParams&) override;
    void set_opacity(SourceHandle, double) override;

private:
    // inner source -> its private-scene wrapper (scene owns the item; the filter
    // lives on the inner source's filter list).
    struct Visual { obs_scene* scene{nullptr}; obs_scene_item* item{nullptr}; obs_source* filter{nullptr}; };
    std::map<obs_source*, Visual> visuals_;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Implement in the source**

In `host/src/real_obs_backend.cpp`, add after the existing `create_media_source`:

```cpp
SourceHandle RealObsBackend::create_image_source(const std::string& name, const std::string& file) {
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "file", file.c_str());
    obs_source_t* source = obs_source_create("image_source", name.c_str(), settings, nullptr);
    obs_data_release(settings);
    if (!source) return SourceHandle{};
    obs_source_set_hidden(source, true);
    return SourceHandle{source};
}
```

Replace `release_source` and `set_output_channel` with wrapper-aware versions:

```cpp
void RealObsBackend::release_source(SourceHandle h) {
    if (!h) return;
    obs_source_t* s = src(h);
    obs_data_t* priv = obs_source_get_private_settings(s);
    auto* ctx = reinterpret_cast<EndedCtx*>(obs_data_get_int(priv, "spectra_ended_ctx"));
    obs_data_release(priv);
    auto it = visuals_.find(s);
    if (it != visuals_.end()) {
        if (it->second.scene) obs_scene_release(it->second.scene);  // drops the item's ref to s
        visuals_.erase(it);
    }
    obs_source_release(s);
    delete ctx;
}

void RealObsBackend::set_output_channel(int ch, SourceHandle h) {
    obs_source_t* out = nullptr;
    if (h) {
        auto it = visuals_.find(src(h));
        out = (it != visuals_.end() && it->second.scene)
                  ? obs_scene_get_source(it->second.scene)
                  : src(h);
    }
    obs_set_output_source(static_cast<std::uint32_t>(ch), out);
}
```

Add the geometry methods at the end (before the closing namespace):

```cpp
void RealObsBackend::set_geometry(SourceHandle h, const GeometryParams& g) {
    if (!h) return;
    obs_source_t* inner = src(h);
    Visual& v = visuals_[inner];
    if (!v.scene) {
        obs_data_t* fs = obs_data_create();
        obs_data_set_double(fs, "opacity", g.opacity);   // color_filter_v2: float 0..1
        v.filter = obs_source_create("color_filter_v2", "spectra_opacity", fs, nullptr);
        obs_data_release(fs);
        obs_source_filter_add(inner, v.filter);
        obs_source_release(v.filter);                    // filter list keeps its own ref
        v.scene = obs_scene_create_private("spectra_visual_scene");
        v.item = obs_scene_add(v.scene, inner);
    }
    struct obs_video_info ovi;
    obs_get_video_info(&ovi);
    // Fill delegated to OBS bounds; user scale multiplies the bounds box. Pos is
    // an offset from the anchor. Exact composition tuned during the smoke-test.
    obs_bounds_type bt = OBS_BOUNDS_SCALE_INNER;
    if (g.fill == FillMode::fill) bt = OBS_BOUNDS_SCALE_OUTER;
    else if (g.fill == FillMode::stretch) bt = OBS_BOUNDS_STRETCH;
    struct vec2 bounds = {static_cast<float>(ovi.base_width * g.scale),
                          static_cast<float>(ovi.base_height * g.scale)};
    struct vec2 pos = {static_cast<float>(g.x), static_cast<float>(g.y)};
    obs_sceneitem_set_alignment(v.item, anchor_to_align(g.anchor));
    obs_sceneitem_set_bounds_type(v.item, bt);
    obs_sceneitem_set_bounds(v.item, &bounds);
    obs_sceneitem_set_bounds_alignment(v.item, OBS_ALIGN_CENTER);
    obs_sceneitem_set_pos(v.item, &pos);
    obs_sceneitem_set_rot(v.item, static_cast<float>(g.rotation));
}

void RealObsBackend::set_opacity(SourceHandle h, double o) {
    if (!h) return;
    auto it = visuals_.find(src(h));
    if (it == visuals_.end() || !it->second.filter) return;
    obs_data_t* s = obs_source_get_settings(it->second.filter);
    obs_data_set_double(s, "opacity", o);
    obs_source_update(it->second.filter, s);
    obs_data_release(s);
}
```

Add near the top of the anonymous namespace in `real_obs_backend.cpp` (after `src()`), the anchor mapping:

```cpp
std::uint32_t anchor_to_align(Anchor a) {
    switch (a) {
        case Anchor::top_left: return OBS_ALIGN_TOP | OBS_ALIGN_LEFT;
        case Anchor::top_center: return OBS_ALIGN_TOP | OBS_ALIGN_CENTER;
        case Anchor::top_right: return OBS_ALIGN_TOP | OBS_ALIGN_RIGHT;
        case Anchor::center_left: return OBS_ALIGN_CENTER | OBS_ALIGN_LEFT;
        case Anchor::center: return OBS_ALIGN_CENTER;
        case Anchor::center_right: return OBS_ALIGN_CENTER | OBS_ALIGN_RIGHT;
        case Anchor::bottom_left: return OBS_ALIGN_BOTTOM | OBS_ALIGN_LEFT;
        case Anchor::bottom_center: return OBS_ALIGN_BOTTOM | OBS_ALIGN_CENTER;
        case Anchor::bottom_right: return OBS_ALIGN_BOTTOM | OBS_ALIGN_RIGHT;
    }
    return OBS_ALIGN_CENTER;
}
```

- [ ] **Step 3: Confirm the test target still builds (no plugin), then commit**

The plugin target is not built here (`BUILD_SPECTRA_PLUGIN=OFF`); confirm the test build is unaffected:

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (unchanged).

```bash
git add host/src/real_obs_backend.h host/src/real_obs_backend.cpp
git commit -m "feat(host): RealObsBackend image source + private-scene geometry + opacity filter"
```

---

## Task 8: Register video + image cue-types in the plugin

**Files:**
- Modify: `host/src/plugin_main.cpp`, `host/CMakeLists.txt`

Plugin-target only (no automated test); verified in Task 10.

- [ ] **Step 1: Add the includes and registration**

In `host/src/plugin_main.cpp`, add near the other host includes (after `#include <spectra_host/audio_cue.h>`):

```cpp
#include <spectra_host/image_cue.h>
#include <spectra_host/video_cue.h>
```

In `obs_module_post_load`, right after the `AudioCueType` registration, add:

```cpp
    g_registry.register_type(
        std::make_shared<VideoCueType>(g_backend, *g_pool, settings.default_monitoring));
    g_registry.register_type(std::make_shared<ImageCueType>(g_backend, *g_pool));
```

- [ ] **Step 2: Add the new sources to the plugin target**

In `host/CMakeLists.txt`, confirm the `spectra-obs` MODULE list now includes (added incrementally in Tasks 2/3/5/6): `src/media_playback.cpp`, `src/geometry_params.cpp`, `src/video_cue.cpp`, `src/image_cue.cpp`. Add any that are missing.

- [ ] **Step 3: Commit**

```bash
git add host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(host): register video and image cue-types in the plugin"
```

---

## Task 9: Extend the bundled smoke-test show + its guard test

**Files:**
- Modify: `host/data/test-show.spectra`, `host/tests/test_bundled_show.cpp`
- Create: `host/data/video/clip.mp4`, `host/data/image/still.png`

**Interfaces:**
- Consumes: `spectra::load_show` (`spectra/show_io.h`), the `video`/`image` cue-type param keys from Tasks 5-6.

- [ ] **Step 1: Add media files**

Place a short test clip at `host/data/video/clip.mp4` and a still at `host/data/image/still.png`. Any small valid files work (the smoke test plays them). Confirm they exist:

Run: `ls host/data/video/clip.mp4 host/data/image/still.png`
Expected: both listed.

- [ ] **Step 2: Update the guard test to expect three cues**

Replace the body of the `TEST_CASE` in `host/tests/test_bundled_show.cpp` with:

```cpp
TEST_CASE("bundled smoke-test show parses and resolves its media") {
    std::filesystem::path show = std::filesystem::path(SPECTRA_HOST_DATA_DIR) / "test-show.spectra";
    REQUIRE(std::filesystem::exists(show));

    auto res = load_show(show);
    REQUIRE(res.ok);
    REQUIRE(res.show.lists.size() == 1);
    REQUIRE(res.show.lists[0].cues.size() == 3);

    const auto& cues = res.show.lists[0].cues;
    REQUIRE(cues[0].type == "audio");
    REQUIRE(cues[1].type == "video");
    REQUIRE(cues[2].type == "image");
    for (const Cue& c : cues) {
        REQUIRE(c.armed);
        REQUIRE_FALSE(c.target.empty());
        REQUIRE(std::filesystem::exists(c.target));   // resolved next to the show
    }
    REQUIRE(cues[2].duration_override.has_value());   // image on-screen duration
}
```

- [ ] **Step 3: Run, verify it fails (fixture still has one cue)**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*bundled*"`
Expected: FAIL — `cues.size() == 3` assertion fails.

- [ ] **Step 4: Extend the fixture**

In `host/data/test-show.spectra`, add two cues to the `cues` array after the existing audio cue (media in subdirs — a bare filename is not path-like and `is_path_like` rejects it, so it would not resolve):

```json
        {
          "id": "cue-smoke-2",
          "number": "2",
          "name": "Clip",
          "notes": "",
          "color": 0,
          "type": "video",
          "target": "video/clip.mp4",
          "pre_wait_ms": 0,
          "post_wait_ms": 0,
          "next_action": "do_nothing",
          "retrigger": "restart",
          "armed": true,
          "group_mode": "none",
          "children": [],
          "params": {
            "levels": [[0.0, 0.0]],
            "play_count": 0,
            "rate": 1.0,
            "preserve_pitch": true,
            "monitoring": "monitor_and_output",
            "scale": 0.5,
            "rotation": 15.0,
            "opacity": 0.8,
            "anchor": "center",
            "fill": "fit"
          }
        },
        {
          "id": "cue-smoke-3",
          "number": "3",
          "name": "Still",
          "notes": "",
          "color": 0,
          "type": "image",
          "target": "image/still.png",
          "duration_ms": 5000,
          "pre_wait_ms": 0,
          "post_wait_ms": 0,
          "next_action": "do_nothing",
          "retrigger": "restart",
          "armed": true,
          "group_mode": "none",
          "children": [],
          "params": {
            "scale": 0.5,
            "opacity": 0.7,
            "anchor": "center",
            "fill": "fit"
          }
        }
```

- [ ] **Step 5: Run, verify pass; commit**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (full suite).

```bash
git add host/data/test-show.spectra host/data/video/clip.mp4 host/data/image/still.png host/tests/test_bundled_show.cpp
git commit -m "test(host): extend bundled show with video + image cues and guard three-cue fixture"
```

---

## Task 10: Manual smoke-test in OBS

**Files:**
- Create: `docs/archive/smoke-test-video-image.md`

Build and install the plugin per state.md (Build section), then run the checklist. This is the only validation for Tasks 7-8 and confirms the video-audio-through-scene assumption.

- [ ] **Step 1: Write the checklist**

Create `docs/archive/smoke-test-video-image.md`:

```markdown
# Smoke test: video + image cue-types

Build: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
(configure per state.md Build). Install to
`%ProgramData%\obs-studio\plugins\spectra-obs\` (bin\64bit + data, OBS closed).
Drive with the dock buttons (GO/PAUSE/PANIC). The bundled show is
`data/test-show.spectra` (audio cue 1, video cue 2, image cue 3).

- [ ] Cue 2 (video) GO: clip appears over program, scaled ~50%, rotated 15 deg,
      ~80% opacity. AUDIO reaches tracks/monitor through the private scene
      (the previously unvalidated assumption). Confirm in the OBS mixer / by ear.
- [ ] Video fade: author/trigger a fade-out (param opacity) or PANIC — opacity
      AND audio fade together to nothing.
- [ ] fade_in: a video cue with fade_in ramps opacity + volume up from zero.
- [ ] PAUSE toggle during the video freezes picture and sound; resume continues.
- [ ] Cue 3 (image) GO with opacity 0.7 (validates color_filter_v2 on
      image_source). After 5 s it auto-removes and fires its next action.
- [ ] Two visuals at once (GO video, then image): both render; the later-fired
      sits on the higher channel (z-order by channel).
- [ ] Full suite still green: `host\build\Debug\spectra-host-tests.exe`.
```

- [ ] **Step 2: Build, install, run the checklist**

Follow state.md Build + install steps; walk the checklist above in OBS 32.1.1. Record results (pass/fail per item) at the bottom of the doc.

- [ ] **Step 3: Commit**

```bash
git add docs/archive/smoke-test-video-image.md
git commit -m "docs: video + image smoke-test checklist and results"
```

---

## Self-Review

**Spec coverage:**
- FadeRamp / MediaPlayback extraction → Tasks 1-2. GeometryParams struct + parser → Task 3. Geometry seam (create_image_source/set_geometry/set_opacity, ordering contract, Fake recording) → Task 4. Fill delegated to OBS bounds + defaults → Tasks 3 (defaults) + 7 (bounds). Video cue with coupled opacity+volume fade, fade_in coupling, volume-only fade → Task 5. Image via duration_override, no instance timer → Task 6 (+ verified engine path). RealObsBackend → Task 7. Registration → Task 8. Bundled show + test_bundled_show update + subdir media → Task 9. Smoke-test incl. the video-audio-through-scene assumption first → Task 10. Inherited preserve_pitch/play_count limitation → carried unchanged (MediaSettings), noted in spec. GPL-3.0 headers + namespace → Global Constraints. All spec sections map to a task.
- **Not implemented on purpose:** live geometry animation beyond opacity (spec out-of-scope); user-controllable z-order (spec: later plan); wiring `preserve_pitch` into libobs (spec: inherited debt, out of 2b scope).

**Placeholder scan:** No TBD/TODO/"handle edge cases"; every code and test step carries full content.

**Type consistency:** `effective_media_duration`, `MediaPlayback` method names, `GeometryParams` fields, `Anchor`/`FillMode` enums, and the three new `ObsBackend` virtuals are used identically across Tasks 2-8. `default_fade_param` is `"opacity"` for video/image and `"volume"` for audio, matching each `fade_to` implementation.
