# Finite Loop-Region Count Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a per-cue `loop_count` so an audio/video loop region repeats a finite number of times and then auto-devamps into the tail, with a real finite duration.

**Architecture:** `loop_count` lives in the cue params, flows through `AudioParams` (shared by audio and video) into `MediaSettings`. `MediaPlayback` counts region passes and drops `vamping_` on the last one; a shared host helper computes the finite duration; the inspector gets a `Loop count` field gated on `Loop` on. Core is untouched — it reuses the s59 `devamp`/`vamping` machinery.

**Tech Stack:** C++17 host (Catch2 amalgamated tests), Python `dev_server.py` + Chrome DevTools Protocol probe for offline UI.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-07-23-spectra-loop-count-design.md`.
- `loop_count` semantics: `0` (default / absent) = infinite (today's behavior); `N ≥ 1` = repeat the region N times then auto-devamp.
- `loop_count` is effective only when `play_count == 0` (Loop on) AND an explicit region is present (`loop_start_ms` and `loop_end_ms` both set, `loop_end > loop_start`). Otherwise it is ignored.
- No schema migration: absent `loop_count` = 0 = unchanged.
- No product names in code comments (English, no "QLab" etc.).
- Build: prepend `C:\Program Files\CMake\bin` to PATH; use absolute `-S`/`-B`. Host tests: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- Run CDP probes in isolation (never chained with `&&`): port 8765 contention (s55/s57).
- Commit after every task.

---

### Task 1: `loop_count` in `AudioParams` + parsing

**Files:**
- Modify: `host/include/spectra_host/audio_params.h` (add field to `AudioParams`)
- Modify: `host/src/audio_params.cpp` (parse `loop_count`)
- Test: `host/tests/test_audio_params.cpp`

**Interfaces:**
- Produces: `AudioParams::loop_count` (int, default 0), populated by `audio_params_from_cue` from the `"loop_count"` param key.

- [ ] **Step 1: Write the failing test**

Add to `host/tests/test_audio_params.cpp`:

```cpp
TEST_CASE("audio params read loop_count, defaulting to 0") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    REQUIRE(audio_params_from_cue(c).loop_count == 0);        // absent = 0
    c.params["loop_count"] = 4;
    REQUIRE(audio_params_from_cue(c).loop_count == 4);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "audio params read loop_count, defaulting to 0"`
Expected: compile error (`loop_count` is not a member of `AudioParams`).

- [ ] **Step 3: Add the field**

In `host/include/spectra_host/audio_params.h`, inside `struct AudioParams`, after the `loop_end` member:

```cpp
    std::optional<spectra::Ms> loop_end{};
    // Finite loop-region repeats. 0 = infinite (vamp until devamp). Only honored
    // with play_count == 0 and an explicit region (loop_start && loop_end).
    int loop_count{0};
```

- [ ] **Step 4: Parse it**

In `host/src/audio_params.cpp`, after the `loop_end_ms` parse line (`if (j.contains("loop_end_ms")) ...`):

```cpp
    p.loop_count = j.value("loop_count", 0);
```

- [ ] **Step 5: Run the test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "audio params read loop_count, defaulting to 0"`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/tests/test_audio_params.cpp
git commit -m "feat(host): loop_count in AudioParams"
```

---

### Task 2: `MediaSettings.loop_count` + region counting and auto-devamp (position path)

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h:25-36` (add `loop_count` to `MediaSettings`)
- Modify: `host/include/spectra_host/media_playback.h` (fields, `setup_region`, `update` position path, `region_consumed()` getter)
- Modify: `host/src/audio_cue.cpp:28-39` and `host/src/video_cue.cpp:31-42` (set `s.loop_count`)
- Test: `host/tests/test_media_playback.cpp`, `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: `AudioParams::loop_count` (Task 1).
- Produces: `MediaSettings::loop_count` (int, default 0); `MediaPlayback::region_consumed()` returning `spectra::Ms`; finite region loops that drop `vamping_` after N passes.

- [ ] **Step 1: Write the failing MediaPlayback tests**

Add to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("finite loop_count repeats the region then auto-devamps into the tail", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms; s.loop_count = 3;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    REQUIRE(mp.vamping());

    obs.rec(h)->time = 6100ms; mp.update(0ms);              // pass 1 -> jump back
    REQUIRE(obs.rec(h)->time == 2000ms);
    REQUIRE(mp.vamping());
    REQUIRE(mp.region_consumed() == 4000ms);

    obs.rec(h)->time = 6100ms; mp.update(0ms);              // pass 2 -> jump back
    REQUIRE(obs.rec(h)->time == 2000ms);
    REQUIRE(mp.region_consumed() == 8000ms);

    obs.rec(h)->time = 6100ms; mp.update(0ms);              // pass 3 -> auto-devamp, no jump
    REQUIRE(obs.rec(h)->time == 6100ms);
    REQUIRE_FALSE(mp.vamping());
    REQUIRE(mp.region_consumed() == 8000ms);                // last pass not accumulated
    REQUIRE(finished == 0);

    obs.rec(h)->time = 9000ms; mp.update(10ms);             // tail ends at the out-point
    REQUIRE(finished == 1);
}

TEST_CASE("loop_count of 1 plays the region once then into the tail", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.out_ms = 9000ms; s.loop_count = 1;
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();
    obs.rec(h)->time = 6100ms; mp.update(0ms);
    REQUIRE(obs.rec(h)->time == 6100ms);                    // no jump back
    REQUIRE_FALSE(mp.vamping());
    REQUIRE(mp.region_consumed() == 0ms);
}

TEST_CASE("loop_count 0 keeps the region infinite (regression)", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms;       // loop_count defaults to 0
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    auto h = mp.handle();
    for (int i = 0; i < 5; ++i) {
        obs.rec(h)->time = 6100ms; mp.update(0ms);
        REQUIRE(obs.rec(h)->time == 2000ms);
    }
    REQUIRE(mp.vamping());
}
```

- [ ] **Step 2: Run to verify they fail**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[media_playback]"`
Expected: compile error (`loop_count` not a member of `MediaSettings`, `region_consumed` not a member).

- [ ] **Step 3: Add `loop_count` to `MediaSettings`**

In `host/include/spectra_host/obs_backend.h`, inside `struct MediaSettings`, after `out_ms`:

```cpp
    std::optional<spectra::Ms> out_ms{};
    int loop_count{0};   // finite loop-region repeats; 0 = infinite (spec 2026-07-23)
```

- [ ] **Step 4: Add MediaPlayback state, getter, and region resolution**

In `host/include/spectra_host/media_playback.h`, add the getter next to `vamping()`:

```cpp
    bool vamping() const { return vamping_; }
    Ms region_consumed() const { return region_consumed_; }
```

Add the private members after `bool has_region_{...};`/`vamping_`/`out_` (near line 167-169):

```cpp
    int loop_count_{0};       // finite region repeats; 0 = infinite
    int region_reps_{0};      // region passes completed (loop_end crossings)
    Ms region_consumed_{0};   // file-time of the closed region passes (monotonic progress)
    bool finite_loop_{false}; // an explicit region with a finite loop_count
```

Extend `setup_region` (after `vamping_ = has_region_;`):

```cpp
        vamping_ = has_region_;
        loop_count_ = s.loop_count;
        finite_loop_ = has_region_ && s.loop_count >= 1 && s.loop_start_ms && s.loop_end_ms;
```

- [ ] **Step 5: Change the position-driven loop in `update()`**

In `host/include/spectra_host/media_playback.h`, replace the `if (vamping_ && *t >= loop_end_)` block (currently `seek_file(loop_start_);`) with:

```cpp
            if (vamping_ && *t >= loop_end_) {
                if (finite_loop_) {
                    ++region_reps_;
                    if (region_reps_ >= loop_count_) {
                        vamping_ = false;                        // auto-devamp: into the tail
                    } else {
                        region_consumed_ += loop_end_ - loop_start_;
                        seek_file(loop_start_);
                    }
                } else {
                    seek_file(loop_start_);                      // infinite region, unchanged
                }
            } else if (!vamping_ && out_ && *t >= *out_ && !done_) {
```

(The `else if` line is the existing out-point branch, kept as-is.)

- [ ] **Step 6: Wire `loop_count` into the cue settings**

In `host/src/audio_cue.cpp`, in `AudioCueInstance::start()` after `s.out_ms = params_.media_out;`:

```cpp
        s.out_ms = params_.media_out;
        s.loop_count = params_.loop_count;
```

In `host/src/video_cue.cpp`, in `VideoCueInstance::start()` after `s.out_ms = aparams_.media_out;`:

```cpp
        s.out_ms = aparams_.media_out;
        s.loop_count = aparams_.loop_count;
```

- [ ] **Step 7: Write the settings-passthrough test**

Add to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio cue passes loop_count to the media source settings") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"loop_start_ms", 1000}, {"loop_end_ms", 3000}, {"loop_count", 4}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.member()->settings.loop_count == 4);
}
```

- [ ] **Step 8: Run all host tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, including the four new tests and the existing `[media_playback]` region/devamp regressions.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/include/spectra_host/media_playback.h host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_media_playback.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): finite loop_count counting and auto-devamp"
```

---

### Task 3: Region counting at the file end (EOF path)

**Files:**
- Modify: `host/include/spectra_host/media_playback.h` (the `pending_ends_` loop at the top of `update()`)
- Test: `host/tests/test_media_playback.cpp`

**Interfaces:**
- Consumes: `finite_loop_`, `region_reps_`, `region_consumed_`, `loop_count_` (Task 2).
- Produces: a finite region loop whose passes happen via `media_ended` (when `loop_end` is at the file end) still honors `loop_count`.

- [ ] **Step 1: Write the failing test**

Add to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("finite loop_count counts region passes at the file end (no tail)", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = 2000ms; s.loop_end_ms = 6000ms; s.loop_count = 2;   // no out: ends at file end
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    obs.end_media(h); mp.update(0ms);     // pass 1 via EOF -> restart
    REQUIRE(finished == 0);
    obs.end_media(h); mp.update(0ms);     // pass 2 via EOF -> finish (no tail)
    REQUIRE(finished == 1);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "finite loop_count counts region passes at the file end (no tail)"`
Expected: FAIL — `finished` stays 0 (the region restarts forever, ignoring `loop_count`).

- [ ] **Step 3: Add region-EOF handling**

In `host/include/spectra_host/media_playback.h`, replace the body of the `for (int n = pending_ends_.exchange(0); ...)` loop with:

```cpp
        for (int n = pending_ends_.exchange(0); n > 0 && handle_ && !done_; --n) {
            ++plays_done_;
            bool finite_done = play_count_ != 0 && plays_done_ >= play_count_;
            bool devamped_end = play_count_ == 0 && has_region_ && !vamping_;
            bool region_eof = finite_loop_ && vamping_;   // region looping via the file end
            if (region_eof) ++region_reps_;
            bool region_eof_done = region_eof && region_reps_ >= loop_count_;
            if (finite_done || devamped_end || region_eof_done) {
                done_ = true;
                if (on_finished_) on_finished_();
            } else {
                if (region_eof) region_consumed_ += loop_end_ - loop_start_;
                obs_.media_restart(handle_);
                apply_in_point();
            }
        }
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[media_playback]"`
Expected: PASS, all `[media_playback]` cases (including the s59 `devamped region cue with no explicit out ends at the file end` regression).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/tests/test_media_playback.cpp
git commit -m "feat(host): honor loop_count when the region loops at the file end"
```

---

### Task 4: Finite duration helper + wire into audio and video

**Files:**
- Modify: `host/include/spectra_host/media_playback.h` (declare `finite_loop_duration`)
- Modify: `host/src/media_playback.cpp` (define it; add `#include <algorithm>`)
- Modify: `host/src/audio_cue.cpp:142-146,151-152` (`duration_of`, `create_instance`)
- Modify: `host/src/video_cue.cpp:181-185,191-192` (`duration_of`, `create_instance`)
- Test: `host/tests/test_media_playback.cpp`, `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: `AudioParams::loop_count`, `loop_start`, `loop_end`, `media_out` (Task 1 + existing).
- Produces: `std::optional<spectra::Ms> finite_loop_duration(std::optional<Ms> base, double rate, int play_count, int loop_count, Ms media_in, std::optional<Ms> media_out, std::optional<Ms> loop_start, std::optional<Ms> loop_end)`.

- [ ] **Step 1: Write the failing helper test**

Add to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("finite_loop_duration adds (N-1) region passes to the window") {
    using ms = std::chrono::milliseconds;
    // base 10s, in 0, out none(->10s), region [2s,6s], loop_count 3 -> 10000 + 2*4000 = 18000
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 3, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{18000});
    // loop_count 1 -> just the window
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 1, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{10000});
    // out at 8s: window 8000 + 2*4000 = 16000
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 0, 3, ms{0}, ms{8000}, ms{2000}, ms{6000}) == ms{16000});
    // rate 2 halves it
    REQUIRE(finite_loop_duration(ms{10000}, 2.0, 0, 3, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{9000});
    // loop_count 0 -> infinite
    REQUIRE_FALSE(finite_loop_duration(ms{10000}, 1.0, 0, 0, ms{0}, std::nullopt, ms{2000}, ms{6000}).has_value());
    // no explicit region -> infinite for play_count 0
    REQUIRE_FALSE(finite_loop_duration(ms{10000}, 1.0, 0, 3, ms{0}, std::nullopt, std::nullopt, std::nullopt).has_value());
    // finite play_count -> falls back to the plain window
    REQUIRE(finite_loop_duration(ms{10000}, 1.0, 1, 3, ms{0}, std::nullopt, ms{2000}, ms{6000}) == ms{10000});
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "finite_loop_duration adds (N-1) region passes to the window"`
Expected: compile error (`finite_loop_duration` not declared).

- [ ] **Step 3: Declare the helper**

In `host/include/spectra_host/media_playback.h`, after the `effective_media_duration` declaration:

```cpp
// Finite duration when a finite loop_count repeats an explicit loop region under
// an infinite play_count: the plain window (out - in) plus (loop_count - 1) extra
// region passes, scaled by rate. Falls back to effective_media_duration when there
// is no such finite region loop.
std::optional<spectra::Ms> finite_loop_duration(
    std::optional<spectra::Ms> base, double rate, int play_count, int loop_count,
    spectra::Ms media_in, std::optional<spectra::Ms> media_out,
    std::optional<spectra::Ms> loop_start, std::optional<spectra::Ms> loop_end);
```

- [ ] **Step 4: Define the helper**

In `host/src/media_playback.cpp`, add `#include <algorithm>` under the existing include, then after `effective_media_duration`:

```cpp
std::optional<Ms> finite_loop_duration(std::optional<Ms> base, double rate, int play_count,
                                       int loop_count, Ms media_in, std::optional<Ms> media_out,
                                       std::optional<Ms> loop_start, std::optional<Ms> loop_end) {
    bool effective = play_count == 0 && loop_count >= 1 && base && rate > 0.0 &&
                     loop_start && loop_end && *loop_end > *loop_start;
    if (!effective)
        return effective_media_duration(base, rate, play_count, media_in, media_out);
    Ms end = (media_out && *media_out < *base) ? *media_out : *base;   // tail end
    long long ls = std::max(loop_start->count(), media_in.count());
    long long le = std::min(loop_end->count(), end.count());
    long long window = end.count() - media_in.count();
    if (window <= 0 || le <= ls)
        return effective_media_duration(base, rate, play_count, media_in, media_out);
    long long total = window + static_cast<long long>(loop_count - 1) * (le - ls);
    return Ms{static_cast<long long>(static_cast<double>(total) / rate)};
}
```

- [ ] **Step 5: Wire it into audio and video**

In `host/src/audio_cue.cpp`, `duration_of` (replace the `return effective_media_duration(...)` at ~line 144):

```cpp
    return finite_loop_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.loop_count,
                                p.media_in, p.media_out, p.loop_start, p.loop_end);
```

In `host/src/audio_cue.cpp`, `create_instance` (replace the `auto dur = effective_media_duration(...)` at ~line 152):

```cpp
    auto dur = finite_loop_duration(base, p.rate, p.play_count, p.loop_count, p.media_in,
                                    p.media_out, p.loop_start, p.loop_end);
```

Make the identical two replacements in `host/src/video_cue.cpp` (`duration_of` ~line 183 and `create_instance` ~line 192), using the same argument order. Leave the `pass` / `pass_ms_` lines unchanged.

- [ ] **Step 6: Write the cue-level duration test**

Add to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("a finite loop_count gives the cue a finite duration") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{10000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"loop_start_ms", 2000}, {"loop_end_ms", 6000}, {"loop_count", 3}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->duration() == ms{18000});   // 10000 + 2*4000
    // loop_count 0 stays infinite
    c.params["loop_count"] = 0;
    REQUIRE(type.create_instance(c, {})->duration() == std::nullopt);
}
```

- [ ] **Step 7: Run all host tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_media_playback.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): finite duration for a counted loop region"
```

---

### Task 5: Monotonic progress for a finite loop (audio + video)

**Files:**
- Modify: `host/src/audio_cue.cpp:83-90` (progress branch)
- Modify: `host/src/video_cue.cpp:108-114` (progress branch)
- Test: `host/tests/test_audio_cue.cpp`, `host/tests/test_video_cue.cpp`

**Interfaces:**
- Consumes: `MediaPlayback::region_consumed()` (Task 2), the finite `duration_` (Task 4).
- Produces: monotonic `on_progress` for a counted loop region (no sawtooth).

- [ ] **Step 1: Write the failing audio progress test**

Add to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("finite loop_count progress is monotonic across region passes") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{10000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"loop_start_ms", 2000}, {"loop_end_ms", 6000}, {"loop_count", 2}};
    // duration_ = 10000 + (2-1)*(6000-2000) = 14000
    CueTypeCallbacks cb;
    std::vector<double> ps;
    cb.on_progress = [&](double p, Ms) { ps.push_back(p); };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->duration() == ms{14000});
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.set_time(h, ms{4000}); inst->update(ms{10});    // rep 1 mid  -> 4000/14000
    f.obs.set_time(h, ms{6100}); inst->update(ms{20});    // cross -> seek back, consumed 4000
    f.obs.set_time(h, ms{4000}); inst->update(ms{30});    // rep 2 mid  -> (4000+4000)/14000
    f.obs.set_time(h, ms{6100}); inst->update(ms{40});    // cross -> auto-devamp (no seek)
    f.obs.set_time(h, ms{10000}); inst->update(ms{50});   // tail end  -> 14000/14000
    REQUIRE(ps.size() == 5);
    for (size_t i = 1; i < ps.size(); ++i) REQUIRE(ps[i] >= ps[i - 1] - 0.001);   // non-decreasing
    REQUIRE(ps.front() == Catch::Approx(4000.0 / 14000.0).margin(0.02));
    REQUIRE(ps.back() == Catch::Approx(1.0).margin(0.02));
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "finite loop_count progress is monotonic across region passes"`
Expected: FAIL — progress sawtooths (drops when `media_time` jumps back to `loop_start`) because `region_consumed()` is not yet added to `played`.

- [ ] **Step 3: Add the finite-loop progress branch (audio)**

In `host/src/audio_cue.cpp`, replace the finite-duration branch inside `update()` — the block:

```cpp
                if (duration_ && duration_->count() > 0) {
                    // Cumulative across finite passes: per-pass window = duration_/N.
                    int n = params_.play_count < 1 ? 1 : params_.play_count;
                    double per_pass = static_cast<double>(duration_->count()) / n;
                    double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                    prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                    played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                } else if (pass_ms_ && pass_ms_->count() > 0) {
```

with:

```cpp
                if (duration_ && duration_->count() > 0) {
                    if (params_.play_count == 0) {
                        // Finite loop region: accumulate the closed region passes so
                        // the bar is monotonic despite media_time jumping to loop start.
                        played += mp_.region_consumed();
                        prog = std::min(1.0, played.count() / static_cast<double>(duration_->count()));
                    } else {
                        // Cumulative across finite whole-cue passes: window = duration_/N.
                        int n = params_.play_count < 1 ? 1 : params_.play_count;
                        double per_pass = static_cast<double>(duration_->count()) / n;
                        double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                        prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                        played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                    }
                } else if (pass_ms_ && pass_ms_->count() > 0) {
```

- [ ] **Step 4: Run the audio test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "finite loop_count progress is monotonic across region passes"`
Expected: PASS.

- [ ] **Step 5: Mirror the branch in video and add its test**

In `host/src/video_cue.cpp`, `update()`, replace the finite-duration progress block — the block:

```cpp
                if (duration_ && duration_->count() > 0) {
                    int n = aparams_.play_count < 1 ? 1 : aparams_.play_count;
                    double per_pass = static_cast<double>(duration_->count()) / n;
                    double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                    prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                    played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                } else if (pass_ms_ && pass_ms_->count() > 0) {
```

with (uses `aparams_.play_count` instead of `params_.play_count`):

```cpp
                if (duration_ && duration_->count() > 0) {
                    if (aparams_.play_count == 0) {
                        played += mp_.region_consumed();
                        prog = std::min(1.0, played.count() / static_cast<double>(duration_->count()));
                    } else {
                        int n = aparams_.play_count < 1 ? 1 : aparams_.play_count;
                        double per_pass = static_cast<double>(duration_->count()) / n;
                        double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                        prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                        played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                    }
                } else if (pass_ms_ && pass_ms_->count() > 0) {
```

Add to `host/tests/test_video_cue.cpp`:

```cpp
TEST_CASE("video finite loop_count progress is monotonic") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["v.mp4"] = ms{10000};
    Cue c = Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"loop", true}, {"loop_start_ms", 2000}, {"loop_end_ms", 6000}, {"loop_count", 2}};
    CueTypeCallbacks cb;
    std::vector<double> ps;
    cb.on_progress = [&](double p, Ms) { ps.push_back(p); };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->duration() == ms{14000});
    REQUIRE(inst->start());
    SourceHandle h{f.member()};
    f.obs.set_time(h, ms{4000}); inst->update(ms{10});
    f.obs.set_time(h, ms{6100}); inst->update(ms{20});
    f.obs.set_time(h, ms{4000}); inst->update(ms{30});
    f.obs.set_time(h, ms{6100}); inst->update(ms{40});
    f.obs.set_time(h, ms{10000}); inst->update(ms{50});
    for (size_t i = 1; i < ps.size(); ++i) REQUIRE(ps[i] >= ps[i - 1] - 0.001);
    REQUIRE(ps.back() == Catch::Approx(1.0).margin(0.02));
}
```

- [ ] **Step 6: Run all host tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_audio_cue.cpp host/tests/test_video_cue.cpp
git commit -m "feat(host): monotonic progress for a counted loop region"
```

---

### Task 6: `Loop count` inspector field + dev_server + CDP probe

**Files:**
- Modify: `host/src/audio_cue.cpp:118-126` (descriptor), `host/src/video_cue.cpp:146-163` (descriptor)
- Modify: `host/tools/dev_server.py:113-142` (audio + video descriptors)
- Create: `tools/debug/probe_loop_count.py`
- Test: `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: descriptor `show_when` conditional-field rendering (existing).
- Produces: a `Loop count` number field, key `loop_count`, `min` 0, shown only when `loop` is true, in both audio and video.

- [ ] **Step 1: Write the failing descriptor test**

Add to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio descriptor exposes loop_count gated on loop on") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    auto it = std::find_if(d.properties.begin(), d.properties.end(),
                           [](const auto& p) { return p.key == "loop_count"; });
    REQUIRE(it != d.properties.end());
    REQUIRE(it->kind == "number");
    REQUIRE(it->extra.at("min") == 0);
    REQUIRE(it->extra.at("show_when").at("loop") == true);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "audio descriptor exposes loop_count gated on loop on"`
Expected: FAIL — no `loop_count` property.

- [ ] **Step 3: Add the descriptor field (audio + video)**

In `host/src/audio_cue.cpp`, in `descriptor()`, after the `play_count` line:

```cpp
        {"play_count", "Play count", "number", {{"min", 1}, {"show_when", {{"loop", false}}}}},
        {"loop_count", "Loop count", "number", {{"min", 0}, {"show_when", {{"loop", true}}}}},
```

Make the identical insertion in `host/src/video_cue.cpp`, `descriptor()`, after its `play_count` line.

- [ ] **Step 4: Run the descriptor test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "audio descriptor exposes loop_count gated on loop on"`
Expected: PASS.

- [ ] **Step 5: Reflect the field in `dev_server.py`**

In `host/tools/dev_server.py`, add to BOTH the `"audio"` and `"video"` `properties` lists, right after each `play_count` entry:

```python
        {"key": "loop_count", "label": "Loop count", "kind": "number",
         "extra": {"min": 0, "show_when": {"loop": True}}},
```

- [ ] **Step 6: Write the CDP probe**

Create `tools/debug/probe_loop_count.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) of the inspector "Loop count" field:
#   - with Loop off, c1 shows NO "Loop count" field (only "Play count")
#   - with Loop on, c1 shows a "Loop count" number input
#   - typing 3 into it posts edit_cue with cue.params.loop_count == 3
# The dev_server reflects edit_cue so show_when re-renders; the commit is canned,
# so we assert /api/lastpost, not the snapshot.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9346
PROFILE = os.path.join(HERE, "cdp_profile_loop_count")

BASE_C1 = {"id": "c1", "number": "1", "name": "Intro music", "type": "audio",
           "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
           "next_action": "do_nothing", "armed": True, "group_mode": "none",
           "color": 16746496, "children": [],
           "params": {"sends": [{"bus": "main", "level": 1.0}], "volume": 1.0, "loop": False}}
LOOP_C1 = json.loads(json.dumps(BASE_C1))
LOOP_C1["params"]["loop"] = True


def wait_port(host, port, t=10):
    end = time.time() + t
    while time.time() < end:
        try:
            socket.create_connection((host, port), 0.3).close(); return True
        except OSError:
            time.sleep(0.1)
    return False


def cdp():
    targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json"))
    page = next(t for t in targets if t["type"] == "page")
    return websocket.create_connection(page["webSocketDebuggerUrl"], max_size=None)


_id = [0]
def send(ws, method, params=None):
    _id[0] += 1; mid = _id[0]
    ws.send(json.dumps({"id": mid, "method": method, "params": params or {}}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == mid:
            return msg


def ev(ws, expr):
    r = send(ws, "Runtime.evaluate", {"expression": expr, "awaitPromise": True, "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text")}
    return res.get("result", {}).get("value")


def post(cmd):
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


def lastpost():
    return json.load(urllib.request.urlopen("http://127.0.0.1:8765/api/lastpost"))


def nav_fresh(ws, cue):
    post({"cmd": "edit_cue", "cue": json.loads(json.dumps(cue))})
    post({"cmd": "select", "cue_id": cue["id"]})
    send(ws, "Page.reload", {"ignoreCache": True})
    for _ in range(80):
        if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
            break
        time.sleep(0.1)
    ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")
    time.sleep(0.3)


def loop_count_present(ws):
    return ev(ws, """(() => {
      const lab = [...document.querySelectorAll('.inspector label')]
        .find(l => l.textContent.includes('Loop count'));
      return !!(lab && lab.querySelector('input[type="number"]'));
    })()""")


def main():
    server = subprocess.Popen([sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = None
    try:
        assert wait_port("127.0.0.1", 8765), "dev_server did not start"
        chrome = subprocess.Popen([
            CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
            "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
            "--window-size=1400,1400", "--no-first-run", "--no-default-browser-check",
            URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable"); send(ws, "Page.enable")
        send(ws, "Network.enable"); send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})

        out = {}
        nav_fresh(ws, BASE_C1)
        out["hidden_when_loop_off"] = loop_count_present(ws) is False
        nav_fresh(ws, LOOP_C1)
        out["shown_when_loop_on"] = loop_count_present(ws) is True
        ev(ws, """(() => {
          const lab = [...document.querySelectorAll('.inspector label')]
            .find(l => l.textContent.includes('Loop count'));
          const inp = lab.querySelector('input[type="number"]');
          inp.value = "3";
          inp.dispatchEvent(new Event("blur"));
          return true;
        })()""")
        time.sleep(0.3)
        lp = lastpost()
        out["commit_cmd"] = lp.get("cmd")
        out["commit_val"] = (lp.get("cue") or {}).get("params", {}).get("loop_count")
        out["errors"] = ev(ws, "window.__errs") or []
        out["PASS"] = (
            out["hidden_when_loop_off"] and out["shown_when_loop_on"]
            and out["commit_cmd"] == "edit_cue" and out["commit_val"] == 3
            and not out["errors"]
        )
        print(json.dumps(out, indent=2))
        return 0 if out["PASS"] else 1
    finally:
        if chrome is not None:
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(chrome.pid)],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        server.terminate()


if __name__ == "__main__":
    sys.exit(main())
```

- [ ] **Step 7: Run the probe (in isolation)**

Run: `python tools/debug/probe_loop_count.py`
Expected: JSON with `"PASS": true`.

- [ ] **Step 8: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp host/tools/dev_server.py host/tests/test_audio_cue.cpp tools/debug/probe_loop_count.py
git commit -m "feat(ui): Loop count field in the inspector"
```

---

### Task 7: Build the plugin, deploy, smoke

**Files:** none (build + deploy of the existing plugin).

- [ ] **Step 1: Confirm the full host suite is green**

Run: `host\build\Debug\spectra-host-tests.exe`
Expected: PASS (all cases).

- [ ] **Step 2: Build the plugin dll (RelWithDebInfo)**

Run (from repo root, `<repo>` = absolute repo path; recipe from `state.md`):

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

If `host/build-plugin` does not exist yet, configure it first with the `BUILD_SPECTRA_PLUGIN=ON` command from `state.md`.
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` builds clean.

- [ ] **Step 3: Deploy (close OBS first — the dll is locked while OBS runs)**

Back up the installed dll, then copy the new dll + the changed UI files to `%ProgramData%\obs-studio\plugins\spectra-obs\`:
- `bin\64bit\spectra-obs.dll` (back up the existing one as `spectra-obs.dll.<timestamp>.bak`)
- the built panel assets that carry the descriptor change (the plugin serves the descriptor from the dll, so the dll copy is the substantive change; redeploy `data\` panel files only if the build regenerated them).

- [ ] **Step 4: Relaunch OBS and hand off for smoke**

Relaunch OBS (Steam). Ask the user to smoke: an audio cue with Loop on, a loop region, and `Loop count = 3` — it loops three times, then plays the tail to the out on its own; the Active Cues bar advances to the end and an auto-follow after it fires. Repeat with a video cue.

- [ ] **Step 5: Commit (state.md update happens at session close, not here)**

No code commit in this task; the deploy backup is a local artifact.

---

## Self-Review

**Spec coverage:**
- Model (`loop_count` 0=infinite, N≥1) → Tasks 1, 2, 6.
- Position-path counting + auto-devamp → Task 2.
- EOF-path counting + documented limitation → Task 3.
- No `cue_devamped` on auto-devamp → satisfied by construction (auto-devamp lives inside `MediaPlayback`, never calls `Engine::devamp`); no task needed.
- Finite duration in both `duration_of` and `create_instance`, audio + video → Task 4.
- Monotonic progress (`region_consumed_`) audio + video → Task 5.
- Data model / serialization (`AudioParams`, `MediaSettings`, `loop_count` key, no migration) → Tasks 1, 2.
- UI field `show_when loop:true`, `dev_server`, probe → Task 6.
- `MediaSettings.loop_count` seeded in `setup_region` → Task 2.
- Build/deploy (not UI-pure) → Task 7.

**Placeholder scan:** none — every code and test step carries full code; every run step has an exact command and expected result.

**Type consistency:** `finite_loop_duration` signature identical in the declaration (Task 4 Step 3), definition (Step 4), and all four call sites (Step 5). `region_consumed()` returns `Ms`, consumed as `played += mp_.region_consumed()` in Task 5. `loop_count` is `int` in `AudioParams` (Task 1), `MediaSettings` (Task 2), and read as `j.value("loop_count", 0)`. `finite_loop_`/`region_reps_`/`region_consumed_` defined in Task 2 and reused in Task 3.
