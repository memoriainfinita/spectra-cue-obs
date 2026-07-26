# Auto fade-out before the natural end — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Apply a cue's `fade_out` automatically before its natural end (single/finite play, out-point, devamped tail, and timed images), symmetric to the fade-in, composing multiplicatively with the volume envelope.

**Architecture:** A position/time-driven multiplier. Audio/video compute it in `MediaPlayback::update()` from `media_time` vs a file-time anchor; images compute it in `ImageCueInstance::update()` from engine-time elapsed vs `duration_override`. One shared pure function (`fadeout_gain`) maps remaining time to a curved 1→0 factor. Nothing in core, `show_io`, `dev_server`, or the UI changes — the fade-out handles/fields already commit `fade_out`.

**Tech Stack:** C++17, Catch2 (amalgamated) for host tests. Spec: `docs/superpowers/specs/2026-07-26-spectra-auto-fade-out-design.md`.

## Global Constraints

- No product names (QLab etc.) in code or comments; docs may use them.
- C++17. Host tests only (no OBS, no Qt): the `spectra-host-tests` target.
- Build/test (CMake is not on the session PATH — prepend `C:\Program Files\CMake\bin`):
  - Configure: `cmake -S host -B host/build`
  - Build: `cmake --build host/build --config Debug`
  - Run all: `host/build/Debug/spectra-host-tests.exe`
  - Run one: `host/build/Debug/spectra-host-tests.exe "<case name>"`
- Every commit message ends with the two trailers used in this repo (see `git log -1`):
  `Co-Authored-By: Claude Opus 4.8 <noreply@anthropic.com>` and the `Claude-Session:` line.
- The factor MUST equal a `FadeRamp` from 1 to 0 (reuse `spectra::curve_value`), so the
  auto fade-out is shape-identical to `Engine::stop`'s fade-out and matches the drawn curve.

---

### Task 1: Pure `fadeout_gain` function

**Files:**
- Create: `host/include/spectra_host/fadeout.h`
- Test: `host/tests/test_fadeout.cpp`
- Modify: `host/CMakeLists.txt` (add the test source)

**Interfaces:**
- Produces: `double spectra::host::fadeout_gain(long long remaining, long long window, const spectra::Curve& curve)` — `remaining` and `window` in matching units; returns 1.0 before the window, 0.0 at/after the anchor, curved 1→0 inside.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_fadeout.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fadeout.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("fadeout_gain is 1.0 before the window and 0.0 at the anchor") {
    Curve lin{};
    REQUIRE(fadeout_gain(1000, 500, lin) == Catch::Approx(1.0));   // remaining > window
    REQUIRE(fadeout_gain(500, 500, lin) == Catch::Approx(1.0));    // exactly at window start
    REQUIRE(fadeout_gain(0, 500, lin) == Catch::Approx(0.0));      // at the anchor
    REQUIRE(fadeout_gain(-50, 500, lin) == Catch::Approx(0.0));    // past the anchor
}

TEST_CASE("fadeout_gain ramps linearly across the window") {
    Curve lin{};
    REQUIRE(fadeout_gain(250, 500, lin) == Catch::Approx(0.5));    // halfway
    REQUIRE(fadeout_gain(125, 500, lin) == Catch::Approx(0.25));
}

TEST_CASE("fadeout_gain with a zero or negative window is 1.0 (no fade)") {
    Curve lin{};
    REQUIRE(fadeout_gain(100, 0, lin) == Catch::Approx(1.0));
    REQUIRE(fadeout_gain(100, -10, lin) == Catch::Approx(1.0));
}

TEST_CASE("fadeout_gain applies the curve like a FadeRamp from 1 to 0") {
    Curve ease; ease.shape = Curve::Shape::ease_in;
    // At t = 0.5 the factor is 1 - curve_value(ease, 0.5); remaining = window/2.
    double expected = 1.0 - spectra::curve_value(ease, 0.5);
    REQUIRE(fadeout_gain(250, 500, ease) == Catch::Approx(expected));
}
```

Add the test source to `host/CMakeLists.txt` after `tests/test_envelope.cpp` (line ~45):

```cmake
    tests/test_envelope.cpp
    tests/test_fadeout.cpp
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `spectra_host/fadeout.h` not found.

- [ ] **Step 3: Write minimal implementation**

Create `host/include/spectra_host/fadeout.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <algorithm>

#include <spectra/curve.h>

namespace spectra::host {

// Auto fade-out multiplier. `remaining` and `window` share a unit (file-ms or
// engine-ms). window <= 0 -> 1.0 (no fade). Returns 1.0 before the window
// (remaining >= window), ramps 1 -> 0 across it via the fade curve (identical
// to a FadeRamp from 1 to 0), and 0.0 at/after the anchor (remaining <= 0).
inline double fadeout_gain(long long remaining, long long window,
                           const spectra::Curve& curve) {
    if (window <= 0) return 1.0;
    double t = static_cast<double>(window - remaining) / static_cast<double>(window);
    t = std::clamp(t, 0.0, 1.0);
    return 1.0 - spectra::curve_value(curve, t);
}

}  // namespace spectra::host
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build host/build --config Debug && host/build/Debug/spectra-host-tests.exe "fadeout_gain*"`
Expected: PASS (4 cases; the `*` wildcard matches the four `fadeout_gain ...` case names).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/fadeout.h host/tests/test_fadeout.cpp host/CMakeLists.txt
git commit -m "feat(host): pure fadeout_gain (curved 1->0 factor)"
```

---

### Task 2: MediaPlayback fade-out factor + update() gain fix

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (MediaSettings fields)
- Modify: `host/include/spectra_host/media_playback.h` (factor, fields, update)
- Test: `host/tests/test_media_playback.cpp`

**Interfaces:**
- Consumes: `fadeout_gain` (Task 1).
- Produces: `MediaSettings::fade_out_ms`, `MediaSettings::fade_out_curve`, `MediaSettings::natural_end_ms`; `double MediaPlayback::fadeout_factor() const` (last computed factor, 1.0 when inactive).

- [ ] **Step 1: Add the MediaSettings fields**

In `host/include/spectra_host/obs_backend.h`, add the include near the top:

```cpp
#include <spectra/clock.h>  // spectra::Ms
#include <spectra/curve.h>
#include <spectra_host/envelope.h>
```

In `struct MediaSettings`, after `std::vector<EnvPoint> volume_envelope;`:

```cpp
    std::vector<EnvPoint> volume_envelope;   // 0..1 gain multiplier over file ms
    // Auto fade-out before the natural end (spec 2026-07-26). duration 0 = none.
    // Anchor in file-time = out_ms if set, else natural_end_ms (probed file end).
    spectra::Ms fade_out_ms{0};
    spectra::Curve fade_out_curve{};
    std::optional<spectra::Ms> natural_end_ms{};
```

- [ ] **Step 2: Write the failing tests**

Append to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("auto fade-out decays the gain approaching the natural end", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms;
    s.fade_out_ms = 1000ms;                                   // last second fades
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->master = 0.9f;                      // sentinel: prove a write
    obs.rec(mp.handle())->time = 3500ms;                      // 500 before out, half the window
    mp.update(0ms);
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.5f).margin(0.01));  // even with no envelope
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));
}

TEST_CASE("auto fade-out multiplies with the envelope", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms; s.fade_out_ms = 1000ms;
    s.volume_envelope = {{0ms, 0.8}, {10000ms, 0.8}};         // flat 0.8
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->time = 3500ms;                      // factor 0.5
    mp.update(0ms);
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.4f).margin(0.01));  // 0.8 * 0.5
}

TEST_CASE("auto fade-out does not fire on an infinite loop", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;                       // infinite, no region
    s.natural_end_ms = 4000ms; s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    obs.rec(mp.handle())->master = 0.9f;                      // sentinel
    obs.rec(mp.handle())->time = 3500ms;
    mp.update(0ms);
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.9f).margin(0.01));  // untouched
    REQUIRE(mp.fadeout_factor() == Catch::Approx(1.0));
}

TEST_CASE("auto fade-out fires only on the last pass of a finite count", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 2; s.natural_end_ms = 1000ms; s.fade_out_ms = 200ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    auto h = mp.handle();
    obs.rec(h)->time = 900ms;                                 // inside the last-100ms window
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(1.0));       // pass 1: not the last pass
    obs.end_media(h); mp.update(0ms);                         // pass 1 ends -> restart, plays_done 1
    obs.rec(h)->time = 900ms;
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));  // last pass: fading
}

TEST_CASE("auto fade-out fires on the devamped tail", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms;
    s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    auto h = mp.handle();
    REQUIRE(mp.fadeout_factor() == Catch::Approx(1.0));       // vamping: no fade yet (factor stale=1)
    mp.devamp();
    obs.rec(h)->time = 8500ms;                                // 500 before out, half the window
    mp.update(0ms);
    REQUIRE(mp.fadeout_factor() == Catch::Approx(0.5).margin(0.01));
}

TEST_CASE("auto fade-out restores full gain after seeking back out of the window", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 1; s.out_ms = 4000ms; s.fade_out_ms = 1000ms;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    auto h = mp.handle();
    obs.rec(h)->time = 3500ms; mp.update(0ms);                // in window -> 0.5
    REQUIRE(obs.rec(h)->master == Catch::Approx(0.5f).margin(0.01));
    obs.rec(h)->time = 1000ms; mp.update(0ms);                // back out of window
    REQUIRE(obs.rec(h)->master == Catch::Approx(1.0f).margin(0.01));  // restored
}
```

- [ ] **Step 3: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `fadeout_factor` and the new settings members do not exist.

- [ ] **Step 4: Implement the factor and the gain fix**

In `host/include/spectra_host/media_playback.h`, add the `fadeout.h` include next to the existing `envelope.h` include (`fade_ramp.h` and `obs_backend.h` are already included):

```cpp
#include <spectra_host/channel_pool.h>
#include <spectra_host/envelope.h>
#include <spectra_host/fadeout.h>
#include <spectra_host/fade_ramp.h>
#include <spectra_host/obs_backend.h>
```

In `create()` and `create_for_bus()`, next to `envelope_ = s.volume_envelope;`, add:

```cpp
    envelope_ = s.volume_envelope;
    rate_ = s.rate;
    fade_out_ms_ = s.fade_out_ms;
    fade_out_curve_ = s.fade_out_curve;
    natural_end_ = s.natural_end_ms;
```

Add the public accessor next to `bool vamping() const`:

```cpp
    bool vamping() const { return vamping_; }
    // Last auto fade-out multiplier computed in update() (1.0 = not fading).
    // Video reads it to couple opacity with the fade-out.
    double fadeout_factor() const { return last_fadeout_factor_; }
```

Add the private fields next to `std::vector<EnvPoint> envelope_;`:

```cpp
    std::vector<EnvPoint> envelope_;   // volume automation over file ms (empty = none)
    double rate_{1.0};                 // varispeed; sizes the fade-out window in file-time
    Ms fade_out_ms_{0};                // auto fade-out duration (wall-clock); 0 = none
    spectra::Curve fade_out_curve_{};
    std::optional<Ms> natural_end_{};  // probed file-end anchor (out_ takes priority)
    double last_fadeout_factor_{1.0};
    bool was_fading_out_{false};
```

Add the private helper next to `rearm_if_landed()`:

```cpp
    // Auto fade-out factor at the current position (1.0 when not applicable).
    // Active only while heading to the true end: single/last finite pass, or a
    // devamped region tail. Anchor = out_ if set, else the probed file end.
    double compute_fadeout_factor() {
        if (fade_out_ms_ <= Ms{0}) return 1.0;
        std::optional<Ms> anchor = out_ ? out_ : natural_end_;
        if (!anchor) return 1.0;
        bool last_finite = play_count_ != 0 && plays_done_ == play_count_ - 1;
        bool devamped_region = play_count_ == 0 && has_region_ && !vamping_;
        if (!last_finite && !devamped_region) return 1.0;
        auto pos = obs_.media_time(handle_);
        if (!pos) return 1.0;
        long long window = static_cast<long long>(
            static_cast<double>(fade_out_ms_.count()) * rate_);
        long long remaining = (*anchor - *pos).count();
        return fadeout_gain(remaining, window, fade_out_curve_);
    }
```

Replace the gain block at the end of `update()` (currently):

```cpp
        bool fadeTick = vol_.active();
        double base = last_volume_;
        if (fadeTick) { base = vol_.advance(engine_now); last_volume_ = base; }
        if (!fadeTick && envelope_.empty()) return;   // no fade this tick, no envelope
        double g = base;
        if (!envelope_.empty())
            g = base * envelope_gain(envelope_, obs_.media_time(handle_).value_or(Ms{0}));
        if (!buses_.empty()) obs_.set_source_master(handle_, static_cast<float>(g));
        else obs_.set_volume(handle_, static_cast<float>(g));
```

with:

```cpp
        double fo = compute_fadeout_factor();
        last_fadeout_factor_ = fo;
        bool below = fo < 1.0;
        bool fadeTick = vol_.active();
        double base = last_volume_;
        if (fadeTick) { base = vol_.advance(engine_now); last_volume_ = base; }
        // Skip the write only when nothing shapes the gain: no fade, no envelope,
        // not fading out, and not the tick that returns to full after a seek back.
        if (!fadeTick && envelope_.empty() && !below && !was_fading_out_) return;
        was_fading_out_ = below;
        double g = base;
        if (!envelope_.empty())
            g = base * envelope_gain(envelope_, obs_.media_time(handle_).value_or(Ms{0}));
        g *= fo;
        if (!buses_.empty()) obs_.set_source_master(handle_, static_cast<float>(g));
        else obs_.set_volume(handle_, static_cast<float>(g));
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host/build/Debug/spectra-host-tests.exe "[media_playback]"`
Expected: PASS — the 6 new cases plus every existing `[media_playback]` case (no regression; the "no envelope: update does not rewrite gain" guard still holds because `fade_out_ms_` is 0 there).

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/include/spectra_host/media_playback.h host/tests/test_media_playback.cpp
git commit -m "feat(host): position-driven auto fade-out factor in MediaPlayback"
```

---

### Task 3: Audio cue passes fade-out + file-end anchor

**Files:**
- Modify: `host/include/spectra_host/audio_params.h` (add `fade_out`)
- Modify: `host/src/audio_params.cpp` (map `cue.fade_out`)
- Modify: `host/src/audio_cue.cpp` (ctor `file_end`, MediaSettings, create_instance probe)
- Test: `host/tests/test_audio_params.cpp`, `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: `MediaSettings::fade_out_ms/fade_out_curve/natural_end_ms` (Task 2).
- Produces: `AudioParams::fade_out`; audio cues that set these three settings from the cue's `fade_out` and a probed base duration.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_audio_params.cpp`:

```cpp
TEST_CASE("audio_params carries the cue fade_out") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.fade_out = spectra::FadeSpec{spectra::Ms{750}, {}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.fade_out.has_value());
    REQUIRE(p.fade_out->duration == spectra::Ms{750});
}
```

Append to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio cue passes fade_out and the file-end anchor to the media settings") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    f.obs.probe_table["a.wav"] = std::chrono::milliseconds{5000};
    Cue c = make_audio("a.wav");
    c.fade_out = spectra::FadeSpec{spectra::Ms{800}, {}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto& s = f.member()->settings;
    REQUIRE(s.fade_out_ms == std::chrono::milliseconds{800});
    REQUIRE(s.natural_end_ms == std::chrono::milliseconds{5000});
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `AudioParams::fade_out` and `settings.fade_out_ms` wiring not present.

- [ ] **Step 3: Add the AudioParams field and mapping**

In `host/include/spectra_host/audio_params.h`, after `std::optional<spectra::FadeSpec> fade_in;`:

```cpp
    std::optional<spectra::FadeSpec> fade_in;
    std::optional<spectra::FadeSpec> fade_out;
```

In `host/src/audio_params.cpp`, after `p.fade_in = cue.fade_in;`:

```cpp
    p.fade_in = cue.fade_in;  // FadeSpec lives on the Cue, not in params
    p.fade_out = cue.fade_out;
```

- [ ] **Step 4: Wire audio_cue**

In `host/src/audio_cue.cpp`, extend the instance to take and use a probed file end.

Add a `file_end_` member and ctor parameter. Change the ctor signature and initializer list:

```cpp
    AudioCueInstance(ObsBackend& obs, BusManager& buses, AudioParams params,
                     std::optional<Ms> duration, std::optional<Ms> pass_ms,
                     std::optional<Ms> file_end,
                     spectra::CueTypeCallbacks cb, bool startable)
        : mp_(obs), buses_(buses), params_(std::move(params)), duration_(duration),
          pass_ms_(pass_ms), file_end_(file_end), cb_(std::move(cb)), startable_(startable) {}
```

Add the member in the private section (next to `std::optional<Ms> pass_ms_;`):

```cpp
    std::optional<Ms> file_end_;   // probed base duration (file-end anchor)
```

In `start()`, next to `s.volume_envelope = params_.volume_envelope;`:

```cpp
        s.volume_envelope = params_.volume_envelope;
        s.fade_out_ms = params_.fade_out ? params_.fade_out->duration : Ms{0};
        s.fade_out_curve = params_.fade_out ? params_.fade_out->curve : spectra::Curve{};
        s.natural_end_ms = file_end_;
```

In `AudioCueType::create_instance`, `base` is already probed (`auto base = obs_.probe_duration(p.file);`, line ~169). Reuse it as `file_end` — do not re-probe. Change the existing return (currently `std::make_unique<AudioCueInstance>(obs_, buses_, std::move(p), dur, pass, std::move(callbacks), startable)`) to insert `base` between `pass` and `std::move(callbacks)`:

```cpp
    return std::make_unique<AudioCueInstance>(obs_, buses_, std::move(p), dur, pass,
                                              base, std::move(callbacks), startable);
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host/build/Debug/spectra-host-tests.exe "audio cue passes fade_out and the file-end anchor to the media settings" "audio_params carries the cue fade_out"`
Expected: PASS. Then run `host/build/Debug/spectra-host-tests.exe` (full suite) to confirm no regression.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/src/audio_cue.cpp host/tests/test_audio_params.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): audio cue feeds fade_out and the file-end anchor"
```

---

### Task 4: Video cue couples opacity with the fade-out

**Files:**
- Modify: `host/src/video_cue.cpp` (MediaSettings, file-end probe, opacity in update)
- Test: `host/tests/test_video_cue.cpp`

**Interfaces:**
- Consumes: `MediaPlayback::fadeout_factor()` (Task 2), `AudioParams::fade_out` (Task 3).
- Produces: video cues whose shown opacity = `opacity_base · fadeout_factor` near the end.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_video_cue.cpp`:

```cpp
TEST_CASE("video opacity couples with the auto fade-out near the end") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    f.obs.probe_table["v.mp4"] = std::chrono::milliseconds{5000};
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"opacity", 1.0}};
    c.fade_out = spectra::FadeSpec{spectra::Ms{1000}, {}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* m = f.member();
    m->time = std::chrono::milliseconds{4500};        // 500 before the file end, half the window
    inst->update(std::chrono::milliseconds{0});
    REQUIRE(m->opacity == Catch::Approx(0.5).margin(0.02));   // 1.0 * 0.5
    m->time = std::chrono::milliseconds{1000};        // seek back out of the window
    inst->update(std::chrono::milliseconds{10});
    REQUIRE(m->opacity == Catch::Approx(1.0).margin(0.02));   // restored
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug && host/build/Debug/spectra-host-tests.exe "video opacity couples with the auto fade-out near the end"`
Expected: FAIL — opacity stays 1.0 (no coupling yet).

- [ ] **Step 3: Wire the settings and probe**

In `host/src/video_cue.cpp` `start()`, next to `s.volume_envelope = aparams_.volume_envelope;`:

```cpp
        s.volume_envelope = aparams_.volume_envelope;
        s.fade_out_ms = aparams_.fade_out ? aparams_.fade_out->duration : Ms{0};
        s.fade_out_curve = aparams_.fade_out ? aparams_.fade_out->curve : spectra::Curve{};
        s.natural_end_ms = file_end_;
```

Add a `file_end_` member and ctor parameter, mirroring audio. Change the ctor signature and initializer:

```cpp
    VideoCueInstance(ObsBackend& obs, ChannelPool& pool, BusManager& buses, AudioParams aparams,
                     GeometryParams geom, std::optional<Ms> duration, std::optional<Ms> pass_ms,
                     std::optional<Ms> file_end, spectra::CueTypeCallbacks cb, bool startable)
        : obs_(obs), mp_(obs, pool), buses_(buses), aparams_(std::move(aparams)), geom_(geom),
          duration_(duration), pass_ms_(pass_ms), file_end_(file_end), cb_(std::move(cb)),
          last_opacity_(geom.opacity), startable_(startable) {}
```

Add the members in the private section (next to `std::optional<Ms> pass_ms_;`):

```cpp
    std::optional<Ms> file_end_;         // probed base duration (file-end anchor)
    double last_shown_opacity_{-1.0};    // last opacity written (sentinel forces first write)
```

In `VideoCueType::create_instance`, `base` is already probed (`auto base = obs_.probe_duration(p.file);`). Pass it as `file_end` in the ctor-matching position (after `pass`, before `std::move(callbacks)`):

```cpp
    return std::make_unique<VideoCueInstance>(obs_, pool_, buses_, std::move(p), g, dur, pass,
                                              base, std::move(callbacks), startable);
```

- [ ] **Step 4: Apply the factor to opacity in update()**

In `VideoCueInstance::update`, replace the opacity block (currently):

```cpp
        mp_.update(now);
        if (!paused_ && opacity_fade_.active()) {
            double o = opacity_fade_.advance(now);
            obs_.set_opacity(mp_.handle(), o);
            last_opacity_ = o;
        }
```

with:

```cpp
        mp_.update(now);
        if (!paused_) {
            double base_op = last_opacity_;
            if (opacity_fade_.active()) { base_op = opacity_fade_.advance(now); last_opacity_ = base_op; }
            double shown = base_op * mp_.fadeout_factor();
            if (shown != last_shown_opacity_) {
                obs_.set_opacity(mp_.handle(), shown);
                last_shown_opacity_ = shown;
            }
        }
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host/build/Debug/spectra-host-tests.exe "video opacity couples with the auto fade-out near the end" ; host/build/Debug/spectra-host-tests.exe`
Expected: PASS — the new case and the existing video cases (the fade-in opacity test still lands on the same values; writing on-change does not alter them).

- [ ] **Step 6: Commit**

```bash
git add host/src/video_cue.cpp host/tests/test_video_cue.cpp
git commit -m "feat(host): couple video opacity with the auto fade-out"
```

---

### Task 5: Image cue fades out before its timed end

**Files:**
- Modify: `host/src/image_cue.cpp` (ctor, elapsed tracking, opacity in update, create_instance)
- Test: `host/tests/test_image_cue.cpp`

**Interfaces:**
- Consumes: `fadeout_gain` (Task 1).
- Produces: image cues that dim opacity over the last `fade_out` before `duration_override`.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_image_cue.cpp`:

```cpp
TEST_CASE("image dims opacity over the last fade_out before duration_override") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    c.duration_override = std::chrono::milliseconds{1000};
    c.fade_out = spectra::FadeSpec{spectra::Ms{200}, {}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{900});     // 100 into the 200ms window -> factor 0.5
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.02));
}

TEST_CASE("image with no duration_override never dims") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    c.fade_out = spectra::FadeSpec{spectra::Ms{200}, {}};   // but no duration_override
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{100000});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(1.0).margin(0.02));
}

TEST_CASE("image fade-out elapsed freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    c.duration_override = std::chrono::milliseconds{1000};
    c.fade_out = spectra::FadeSpec{spectra::Ms{200}, {}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{850});     // 150 into the window -> factor 0.75
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.75).margin(0.02));
    inst->pause();
    inst->update(std::chrono::milliseconds{2000});    // ignored while paused
    inst->resume();
    inst->update(std::chrono::milliseconds{2050});    // reseat: no gap, elapsed still ~850
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.75).margin(0.05));
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — the ctor does not take `fade_out`/`duration_override`.

- [ ] **Step 3: Extend the constructor and create_instance**

In `host/src/image_cue.cpp`, add the includes at the top:

```cpp
#include <spectra_host/corner_pin.h>
#include <spectra_host/fade_ramp.h>
#include <spectra_host/fadeout.h>
#include <spectra_host/geometry_params.h>
```

Change the ctor to take the two extra optionals:

```cpp
    ImageCueInstance(ObsBackend& obs, ChannelPool& pool, std::string file, GeometryParams geom,
                     std::optional<spectra::FadeSpec> fade_in,
                     std::optional<spectra::FadeSpec> fade_out,
                     std::optional<spectra::Ms> duration_override)
        : obs_(obs), pool_(pool), file_(std::move(file)), geom_(geom),
          fade_in_(fade_in), fade_out_(fade_out), duration_override_(duration_override),
          last_opacity_(geom.opacity) {}
```

Add the members in the private section (next to `std::optional<spectra::FadeSpec> fade_in_;`):

```cpp
    std::optional<spectra::FadeSpec> fade_in_;
    std::optional<spectra::FadeSpec> fade_out_;
    std::optional<spectra::Ms> duration_override_;
    Ms elapsed_{0};
    Ms last_now_{0};
    bool have_last_now_{false};
    double last_shown_opacity_{-1.0};
```

Update `resume()` to reseat the elapsed clock too:

```cpp
    void resume() override { paused_ = false; opacity_fade_.reseat(); have_last_now_ = false; }
```

In `ImageCueType::create_instance`, pass the cue's `fade_out` and `duration_override`:

```cpp
    return std::make_unique<ImageCueInstance>(obs_, pool_, cue.target, g, cue.fade_in,
                                              cue.fade_out, cue.duration_override);
```

- [ ] **Step 4: Apply the factor in update()**

Replace `ImageCueInstance::update` (currently):

```cpp
    void update(Ms now) override {
        if (paused_ || !handle_) return;
        if (opacity_fade_.active()) {
            double o = opacity_fade_.advance(now);
            obs_.set_opacity(handle_, o);
            last_opacity_ = o;
        }
    }
```

with:

```cpp
    void update(Ms now) override {
        if (paused_ || !handle_) return;
        if (!have_last_now_) { last_now_ = now; have_last_now_ = true; }
        Ms delta = now - last_now_;
        last_now_ = now;
        if (delta < Ms{0}) delta = Ms{0};
        elapsed_ += delta;
        double base_op = last_opacity_;
        if (opacity_fade_.active()) { base_op = opacity_fade_.advance(now); last_opacity_ = base_op; }
        double fo = 1.0;
        if (fade_out_ && fade_out_->duration > Ms{0} && duration_override_ && *duration_override_ > Ms{0}) {
            long long remaining = (*duration_override_ - elapsed_).count();
            fo = fadeout_gain(remaining, fade_out_->duration.count(), fade_out_->curve);
        }
        double shown = base_op * fo;
        if (shown != last_shown_opacity_) {
            obs_.set_opacity(handle_, shown);
            last_shown_opacity_ = shown;
        }
    }
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host/build/Debug/spectra-host-tests.exe "[image]" ; host/build/Debug/spectra-host-tests.exe`
Expected: PASS — the 3 new cases and the existing image cases (the fade-in ramp test still reaches the same values; `fo` stays 1.0 with no `duration_override`).

- [ ] **Step 6: Commit**

```bash
git add host/src/image_cue.cpp host/tests/test_image_cue.cpp
git commit -m "feat(host): image cue fades out before its timed end"
```

---

## Deploy (after all tasks pass)

Not a task — done once with the user, per the recipe in `state.md` (§ Plugin OBS / Instalación en OBS). The change is host-only C++ (no UI files): rebuild `spectra-obs.dll` (RelWithDebInfo), back up the installed dll with a dated `.bak`, copy it in with OBS closed, relaunch OBS, and run the user's smoke (a cue with a fade-out playing to its natural end fades; a stop still fades; a video fades image + sound; a timed image fades). No probe/UI redeploy.

## Self-Review

- **Spec coverage:** pure function (Task 1); position factor + early-return fix + rate + no-anchor + restoring write (Task 2); audio wiring + file-end anchor (Task 3); video opacity coupling (Task 4); image engine-time fade + pause freeze (Task 5); loops/non-final-pass/devamp/seek edge cases exercised in Task 2 tests. Deploy + smoke noted.
- **Placeholder scan:** none — every step carries the code or the exact command.
- **Type consistency:** `fadeout_gain(long long, long long, const Curve&)` used identically in Tasks 1/2/5; `fadeout_factor()` produced in Task 2, consumed in Task 4; `MediaSettings::{fade_out_ms,fade_out_curve,natural_end_ms}` produced in Task 2, set in Tasks 3/4; `AudioParams::fade_out` produced in Task 3, read in Tasks 3/4; `file_end` ctor arg added in Tasks 3/4; `fade_out`/`duration_override` ctor args added in Task 5.
