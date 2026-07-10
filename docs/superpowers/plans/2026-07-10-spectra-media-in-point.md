# Media In-point Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let an audio/video cue play a chosen portion of its file: a media in-point (and a derived out-point), editable from the timeline block's left handle AND from Media in / Media out fields in the inspector (session 25 extension — basic feature, prerequisite for future loop work).

**Architecture:** A new `media_in_ms` param flows `cue.params` → `AudioParams.media_in` → `MediaSettings.start_ms` → an **armed one-shot seek**: `MediaPlayback` arms it at start and applies it exactly once from `update()` when `ObsBackend::media_playing()` reports the file open, with a hard deadline (session 24 killed the naive seams: immediate `set_time` no-ops, `media_started` reaps or never fires, unbounded per-tick retries are banned). The file's usable length becomes `probe - media_in`, so the existing duration cascade caps the right-edge (out-point) and progress automatically. UI: the timeline left handle commits `pre_wait_ms`, `duration_ms` and `params.media_in_ms` together (pinned model); the inspector gets `media_in_ms` as a descriptor field plus a derived "Media out" field that commits `duration_ms`. The risk gate (Task 3) is verified in an OBS PoC before the UI is built.

**Tech Stack:** C++17, CMake (Catch2 v3, nlohmann/json vendored). UI: Preact + htm (no build step), ES modules served by the bridge. Offline UI verification: `node --check` and a headless-Chrome CDP probe against `dev_server.py`.

## Global Constraints

- CMake is not on the session PATH: prepend `C:\Program Files\CMake\bin` (PowerShell: `$env:Path = "C:\Program Files\CMake\bin;$env:Path"`).
- Core build: `cmake -S core -B core/build` then `cmake --build core/build --config Debug`; run `core\build\Debug\spectra-core-tests.exe`.
- Host build: `cmake -S host -B host/build` then `cmake --build host/build --config Debug`; run `host\build\Debug\spectra-host-tests.exe`.
- Catch2 filters by test name: `spectra-host-tests.exe "test name here"`.
- No product names (QLab, etc.) in code or code comments; docs may use them.
- License header on every new source file: `// SPDX-License-Identifier: GPL-3.0`.
- Tests are listed explicitly in `CMakeLists.txt` (no globbing). New tests go into existing test files named below, so no CMake edits are needed.
- UI is 100% descriptor/state-driven and has no build step; UI files live under `host/data/ui/` and deploy by copying `data\`.
- v1 has no `rate` awareness in the in-point drag: the in-point is in file-ms, the drag is in timeline-ms; with `rate != 1` the mapping is approximate (documented). Speed defaults to 1.
- Commit after every task (one commit per task).

---

### Task 1: Param plumbing — `media_in_ms` → `MediaSettings.start_ms`

The param reaches the backend's `create_media_source` (recorded by `FakeObsBackend`), but nothing seeks yet. Audio and video both build `MediaSettings` in their `start()`.

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (`MediaSettings`, after line 28)
- Modify: `host/include/spectra_host/audio_params.h` (`AudioParams`, after line 25)
- Modify: `host/src/audio_params.cpp` (`audio_params_from_cue`, before the `return p;` at line 31)
- Modify: `host/src/audio_cue.cpp` (`AudioCueInstance::start`, after line 29)
- Modify: `host/src/video_cue.cpp` (`VideoCueInstance::start`, after line 31)
- Test: `host/tests/test_audio_params.cpp` (append a `TEST_CASE`)
- Test: `host/tests/test_audio_cue.cpp` (append a `TEST_CASE`)

**Interfaces:**
- Produces: `AudioParams::media_in` (`spectra::Ms`), `MediaSettings::start_ms` (`spectra::Ms`).

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_audio_params.cpp`:

```cpp
TEST_CASE("audio params parse media in-point") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"media_in_ms", 1500}};
    REQUIRE(audio_params_from_cue(c).media_in == Ms{1500});

    Cue d = Cue::make("2", "audio");                 // absent -> zero
    REQUIRE(audio_params_from_cue(d).media_in == Ms{0});
}
```

Append to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio cue passes the in-point to the media source settings") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"media_in_ms", 800}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.member()->settings.start_ms == Ms{800});
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `AudioParams` has no member `media_in`; `MediaSettings` has no member `start_ms`.

- [ ] **Step 3: Add the struct fields**

In `host/include/spectra_host/obs_backend.h`, inside `MediaSettings`, after `bool preserve_pitch{true};` (line 28):

```cpp
    spectra::Ms start_ms{0};   // media in-point: start playback from here (spec 3c-3b)
```

In `host/include/spectra_host/audio_params.h`, inside `AudioParams`, after `std::optional<spectra::FadeSpec> fade_in;` (line 25):

```cpp
    spectra::Ms media_in{0};   // in-point into the file (spec 3c-3b)
```

- [ ] **Step 4: Parse and forward the param**

In `host/src/audio_params.cpp`, immediately before `return p;` (line 31, right after `p.fade_in = cue.fade_in;`):

```cpp
    p.media_in = Ms{j.value("media_in_ms", 0)};
```

In `host/src/audio_cue.cpp`, in `AudioCueInstance::start`, after `s.preserve_pitch = params_.preserve_pitch;` (line 29):

```cpp
        s.start_ms = params_.media_in;
```

In `host/src/video_cue.cpp`, in `VideoCueInstance::start`, after `s.preserve_pitch = aparams_.preserve_pitch;` (line 31):

```cpp
        s.start_ms = aparams_.media_in;
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "audio params parse media in-point" && host\build\Debug\spectra-host-tests.exe "audio cue passes the in-point to the media source settings"`
Expected: PASS. Then the full suite: `host\build\Debug\spectra-host-tests.exe`
Expected: all assertions pass.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_audio_params.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): media_in_ms param flows to MediaSettings.start_ms"
```

---

### Task 2: Seek seam — `ObsBackend::seek_media` applied after activation

`MediaPlayback` remembers the in-point from `create`/`create_for_bus` and seeks once, after the source is attached (activated). `FakeObsBackend` models the seek by moving the source's media time.

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (`ObsBackend`, after `media_restart` at line 65)
- Modify: `host/tests/fake_obs_backend.h` (add `seek_media` override)
- Modify: `host/include/spectra_host/media_playback.h` (store `start_ms_`, add `seek_to_start()`)
- Modify: `host/src/media_playback.cpp` (`create`/`create_for_bus` record `start_ms_`)
- Modify: `host/src/audio_cue.cpp` (`start`, after `attach_to_bus` at line 41)
- Modify: `host/src/video_cue.cpp` (`start`, after `attach_to_channel` at line 44)
- Test: `host/tests/test_audio_cue.cpp` (append a `TEST_CASE`)

**Interfaces:**
- Consumes: `MediaSettings::start_ms` (Task 1).
- Produces: `ObsBackend::seek_media(SourceHandle, Ms)`; `MediaPlayback::seek_to_start()`.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio cue seeks the source to the in-point after attaching") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"media_in_ms", 900}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    // Fake models seek_media by setting the source's media time.
    REQUIRE(f.member()->time == Ms{900});
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `ObsBackend` has no member `seek_media` (the fake's `override` won't match), and later `member()->time` is `0`.

- [ ] **Step 3: Declare the seam and implement the fake**

In `host/include/spectra_host/obs_backend.h`, immediately after `virtual void media_restart(SourceHandle) = 0;` (line 65):

```cpp
    // Seek an active media source to an absolute time (media in-point, spec 3c-3b).
    virtual void seek_media(SourceHandle, spectra::Ms) = 0;
```

In `host/tests/fake_obs_backend.h`, next to `media_restart` (after line 57):

```cpp
    void seek_media(SourceHandle h, Ms t) override { if (h) rec(h)->time = t; }
```

- [ ] **Step 4: Remember and apply the in-point in `MediaPlayback`**

In `host/include/spectra_host/media_playback.h`, add a member after `SourceHandle bus_{};` (line 72):

```cpp
    Ms start_ms_{0};   // media in-point, applied once after activation
```

Add a public method after `attach_to_channel()` (line 39):

```cpp
    // Seek to the in-point once the source is active (after attach). No-op at 0.
    void seek_to_start() { if (handle_ && start_ms_ > spectra::Ms{0}) obs_.seek_media(handle_, start_ms_); }
```

In `host/src/media_playback.cpp`, in `create`, after `channel_ = *ch;` is set and the source is created — record the in-point at the end of both `create` and `create_for_bus` before `return`. In `create` (before `return true;` at line 21):

```cpp
    start_ms_ = s.start_ms;
```

In `create_for_bus` (before `return static_cast<bool>(handle_);` at line 27):

```cpp
    start_ms_ = s.start_ms;
```

- [ ] **Step 5: Call `seek_to_start()` after activation in both cue-types**

In `host/src/audio_cue.cpp`, in `start`, right after `mp_.attach_to_bus(bus, fading ? 0.0f : params_.volume);` (line 41):

```cpp
        mp_.seek_to_start();
```

In `host/src/video_cue.cpp`, in `start`, right after `mp_.attach_to_channel();` (line 44):

```cpp
        mp_.seek_to_start();
```

- [ ] **Step 6: Run test to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "audio cue seeks the source to the in-point after attaching"`
Expected: PASS. Then the full suite: `host\build\Debug\spectra-host-tests.exe`
Expected: all assertions pass.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): seek_media seam, applied after activation"
```

---

### Task 3: Armed one-shot seek + OBS PoC (risk gate) — REWRITTEN after session 24

Session 24 established (see `docs/poc-media-in-point.md`): an immediate `set_time` after attach no-ops (the ffmpeg_source takes ~70-250 ms to open its file); `media_started` reaps the bus audio with `restart_on_activate=yes` and never fires with `restart_on_activate=false`; an unbounded per-tick `set_time` retry is a media-op storm implicated in a driver BSOD and is BANNED.

Mechanism v2 (spec §3): `create_media_source` sets `restart_on_activate=false`; a new cheap read seam `ObsBackend::media_playing()`; `MediaPlayback` arms the seek at start and applies it **exactly once** from `update()` when the source reports PLAYING, with a hard 3000 ms give-up. Total `set_time` budget: 1 per instance (PoC may raise to max 3 attempts spaced >=150 ms if the first lands short — fixed cap, never per-tick unbounded).

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (add `media_playing` virtual next to `seek_media`)
- Modify: `host/tests/fake_obs_backend.h` (`playing` flag per source, default true; `media_playing` override)
- Modify: `host/include/spectra_host/media_playback.h` (`seek_to_start()` -> `arm_seek_to_start()`; pending state + deadline applied in `update()`)
- Modify: `host/src/audio_cue.cpp`, `host/src/video_cue.cpp` (call the renamed `arm_seek_to_start()`)
- Modify: `host/src/real_obs_backend.cpp` (`create_media_source` sets `restart_on_activate=false`; implement `media_playing`)
- Modify: `host/src/real_obs_backend.h` (declare `media_playing` override)
- Modify: `host/tests/test_audio_cue.cpp` (rework the Task 2 seek test to the armed model; add deadline test)
- Modify: `docs/poc-media-in-point.md` (record the confirmed mechanism)

**Interfaces:**
- Produces: `ObsBackend::media_playing(SourceHandle) -> bool`; `MediaPlayback::arm_seek_to_start()`.

- [ ] **Step 1: Write the failing tests (TDD on the fake)**

In `host/tests/test_audio_cue.cpp`, replace the Task 2 test "audio cue seeks the source to the in-point after attaching" with the armed model, and add the deadline case:

```cpp
TEST_CASE("audio cue applies the armed in-point seek once the media is playing") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"media_in_ms", 900}};
    auto inst = type.create_instance(c, {});
    f.obs.default_playing = false;              // file not open yet
    REQUIRE(inst->start());
    REQUIRE(f.member()->time == Ms{0});         // armed, not applied
    inst->update(Ms{10});
    REQUIRE(f.member()->time == Ms{0});         // still not playing
    f.member()->playing = true;
    inst->update(Ms{20});
    REQUIRE(f.member()->time == Ms{900});       // applied exactly once
    f.member()->time = Ms{1200};                // playback advances
    inst->update(Ms{30});
    REQUIRE(f.member()->time == Ms{1200});      // no re-seek
}

TEST_CASE("armed in-point seek gives up after the deadline") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "main"}, {"media_in_ms", 900}};
    auto inst = type.create_instance(c, {});
    f.obs.default_playing = false;
    REQUIRE(inst->start());
    inst->update(Ms{10});                        // arms the deadline (10 + 3000)
    inst->update(Ms{3200});                      // past deadline, still not playing
    f.member()->playing = true;
    inst->update(Ms{3300});
    REQUIRE(f.member()->time == Ms{0});          // disarmed: no late seek
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — no `default_playing`/`playing`/`media_playing`.

- [ ] **Step 3: Implement the seam and the armed seek**

In `host/include/spectra_host/obs_backend.h`, after `seek_media`:

```cpp
    // True once the media source has opened its file and is playing (cheap read).
    virtual bool media_playing(SourceHandle) = 0;
```

In `host/tests/fake_obs_backend.h`: add `bool playing{true};` to the source record, `bool default_playing{true};` to the fake (new sources copy it), and:

```cpp
    bool media_playing(SourceHandle h) override { return h && rec(h)->playing; }
```

In `host/include/spectra_host/media_playback.h`: rename `seek_to_start()` to `arm_seek_to_start()` — it only sets `pending_seek_ = start_ms_ > Ms{0}`. Add members `bool pending_seek_{false}; std::optional<spectra::Ms> seek_deadline_;`. In `update(engine_now)`, before the fade logic:

```cpp
        if (pending_seek_ && handle_) {
            if (!seek_deadline_) seek_deadline_ = engine_now + spectra::Ms{3000};
            if (obs_.media_playing(handle_)) {
                obs_.seek_media(handle_, start_ms_);   // one-shot
                pending_seek_ = false;
            } else if (engine_now >= *seek_deadline_) {
                pending_seek_ = false;                 // give up: play from 0
            }
        }
```

In `host/src/audio_cue.cpp` and `host/src/video_cue.cpp`: the `mp_.seek_to_start();` call sites become `mp_.arm_seek_to_start();`.

In `host/src/real_obs_backend.cpp`: in `create_media_source`, alongside the other settings, `obs_data_set_bool(s, "restart_on_activate", false);` (session 24: fixes the bus reap, normal playback unaffected — sources are fresh per play). Implement:

```cpp
bool RealObsBackend::media_playing(SourceHandle h) {
    return h && obs_source_media_get_state(src(h)) == OBS_MEDIA_STATE_PLAYING;
}
```

Declare the override in `host/src/real_obs_backend.h` next to `seek_media`.

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: all assertions pass (including the reworked seek test).

- [ ] **Step 5: Build the plugin (RelWithDebInfo)**

Run (from the repo root, `<repo>` = absolute repo path):

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` built.

- [ ] **Step 6: Install (OBS closed cleanly; archive the previous dll)**

Close OBS via a clean shutdown (`(Get-Process obs64).CloseMainWindow()` or `taskkill /IM obs64.exe` WITHOUT `/F` — killing the process causes the safe-mode prompt on next launch). Copy `spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (archive the existing dll to `spectra-obs.dll.<timestamp>.bak` first) and copy `host\data\` over `...\spectra-obs\data\`.

- [ ] **Step 7: Drive the PoC in OBS (audio AND video, objective SSE measurement)**

Launch OBS. Build the show over the bridge (endpoint `/api/cmd`, header `x-spectra-token`, token from the served index.html, port from the OBS log line `spectra: bridge on http://...`): `new_show` -> `add_cue` -> `edit_cue` (full cue with `target` and `params.media_in_ms`, e.g. 20000 on a long audio, 1500 on a short video) -> `play_cue`. Read `GET /api/events?token=...` (SSE): each `cue_progress` frame carries `position` (file-time ms). PASS = `position` starts at/near the in-point for BOTH the audio cue (bus seam) and the video cue (channel seam); the video's later `attach_to_bus` must not reset it. Also confirm by ear: no audible blip from 0, and the bus audio does NOT reap early (`cue_finished` must not arrive within ~100 ms).

If the one-shot lands short (position lands but below the in-point), apply the bounded retry: verify with `media_time()` on the next `update` and re-seek, max 3 attempts total spaced >=150 ms, then give up. Re-run Steps 4-7. Never an unbounded per-tick retry.

- [ ] **Step 8: Record the confirmed mechanism**

Update `docs/poc-media-in-point.md`: status RESOLVED (or the failure mode found), the mechanism as implemented, measured landing positions from the SSE, and the exact OBS build tested.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/include/spectra_host/media_playback.h host/src/audio_cue.cpp host/src/video_cue.cpp host/src/real_obs_backend.cpp host/src/real_obs_backend.h host/tests/test_audio_cue.cpp docs/poc-media-in-point.md
git commit -m "feat(host): armed one-shot media seek, applied when playing"
```

---

### Task 4: Duration and progress account for the in-point

The usable file length becomes `probe - media_in`, so `effective_media_duration` gains a `media_in` parameter and all four callsites pass it. The live progress uses `pos - media_in` so the row bar starts at 0.

**Files:**
- Modify: `host/include/spectra_host/media_playback.h` (`effective_media_duration` signature, line 16-17)
- Modify: `host/src/media_playback.cpp` (`effective_media_duration` body, line 8-11)
- Modify: `host/src/audio_cue.cpp` (`duration_of` line 109 area; `create_instance` line 115; `update` progress at lines 61-67)
- Modify: `host/src/video_cue.cpp` (`duration_of` line 147; `create_instance` line 154; `update` progress at lines 83-89)
- Test: `host/tests/test_media_playback.cpp` (update existing calls at lines 11-14; append a `TEST_CASE`)

**Interfaces:**
- Consumes: `AudioParams::media_in` (Task 1).
- Produces: `effective_media_duration(base, rate, play_count, media_in)`.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("effective_media_duration subtracts the in-point") {
    using spectra::Ms;
    // 10s file, in-point 4s, rate 1 -> 6s usable
    REQUIRE(effective_media_duration(Ms{10000}, 1.0, 1, Ms{4000}) == Ms{6000});
    // rate 2 halves the timeline length: (10000-4000)/2 = 3000
    REQUIRE(effective_media_duration(Ms{10000}, 2.0, 1, Ms{4000}) == Ms{3000});
    // in-point at/after the end -> unknown (no negative window)
    REQUIRE_FALSE(effective_media_duration(Ms{4000}, 1.0, 1, Ms{4000}).has_value());
    // loop stays infinite regardless of in-point
    REQUIRE_FALSE(effective_media_duration(Ms{10000}, 1.0, 0, Ms{4000}).has_value());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `effective_media_duration` takes 3 arguments, not 4.

- [ ] **Step 3: Change the signature and body**

In `host/include/spectra_host/media_playback.h`, replace the declaration (lines 16-17):

```cpp
std::optional<spectra::Ms> effective_media_duration(std::optional<spectra::Ms> base,
                                                    double rate, int play_count,
                                                    spectra::Ms media_in);
```

In `host/src/media_playback.cpp`, replace `effective_media_duration` (lines 8-11):

```cpp
std::optional<Ms> effective_media_duration(std::optional<Ms> base, double rate, int play_count,
                                           Ms media_in) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    long long usable = base->count() - media_in.count();
    if (usable <= 0) return std::nullopt;                             // in-point past the end
    return Ms{static_cast<long long>(static_cast<double>(usable) / rate)};
}
```

- [ ] **Step 4: Pass `media_in` at all four production callsites**

In `host/src/audio_cue.cpp`, `duration_of` (line 109):

```cpp
    return effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.media_in);
```

In `host/src/audio_cue.cpp`, `create_instance` (line 115):

```cpp
    auto dur = effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.media_in);
```

In `host/src/video_cue.cpp`, `duration_of` (line 147):

```cpp
    return effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.media_in);
```

In `host/src/video_cue.cpp`, `create_instance` (line 154):

```cpp
    auto dur = effective_media_duration(obs_.probe_duration(p.file), p.rate, p.play_count, p.media_in);
```

- [ ] **Step 5: Offset the live progress by the in-point**

In `host/src/audio_cue.cpp`, in `update`, replace the progress block (lines 61-67) with:

```cpp
            if (auto pos = mp_.media_time()) {
                Ms played = *pos - params_.media_in;   // media_time is file-time; row bar starts at 0
                if (played < Ms{0}) played = Ms{0};
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(played.count()) /
                                                      static_cast<double>(duration_->count()))
                                  : 0.0;
                cb_.on_progress(prog, played);
            }
```

In `host/src/video_cue.cpp`, in `update`, replace the progress block (lines 83-89, the full inner `if (auto pos = ...)` including its closing brace) with:

```cpp
            if (auto pos = mp_.media_time()) {
                Ms played = *pos - aparams_.media_in;
                if (played < Ms{0}) played = Ms{0};
                double prog = duration_ && duration_->count() > 0
                                  ? std::min(1.0, static_cast<double>(played.count()) /
                                                      static_cast<double>(duration_->count()))
                                  : 0.0;
                cb_.on_progress(prog, played);
            }
```

- [ ] **Step 6: Update the existing 3-arg test calls**

In `host/tests/test_media_playback.cpp`, the existing calls (around lines 11-14) pass three arguments. Add a fourth `Ms{0}` to each so they compile and keep their meaning, e.g.:

```cpp
    REQUIRE(effective_media_duration(Ms{5000}, 1.0, 1, Ms{0}) == Ms{5000});
```

(Apply the same `, Ms{0}` addition to every existing `effective_media_duration(...)` call in the file.)

- [ ] **Step 7: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "effective_media_duration subtracts the in-point"`
Expected: PASS. Then the full suite: `host\build\Debug\spectra-host-tests.exe`
Expected: all assertions pass.

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): duration and progress account for the media in-point"
```

---

### Task 5: UI — left handle sets the in-point (pinned model)

Rework `onLeftDown` in `timeline.js`: dragging the left edge keeps the right edge fixed and pins the content to the timeline — the block moves later and the in-point advances by the same amount. Commit `pre_wait_ms`, `duration_ms` and `params.media_in_ms` together.

**Files:**
- Modify: `host/data/ui/timeline.js` (`Track`, `onLeftDown`)
- Modify: `host/tools/dev_server.py` (give a timeline child an existing `media_in_ms` so the drag can lower it, and expose it in the fixture)

**Interfaces:**
- Consumes: `pxToMs`, `msToPx` (existing); `postCmd` (existing); `st.naturalDurations`.
- Produces: `edit_cue` commands carrying `pre_wait_ms`, `duration_ms`, and `params.media_in_ms`.

- [ ] **Step 1: Replace `onLeftDown` with the pinned model**

In `host/data/ui/timeline.js`, replace the entire `onLeftDown` handler with:

```js
  // Drag the left handle: set the media in-point, keeping the right edge fixed
  // and the content pinned to the timeline. The block starts later and the file
  // in-point advances by the same amount (v1 assumes rate 1). Commits pre_wait,
  // duration and media_in together (spec 3c-3b §4).
  const onLeftDown = (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    // Only media cues (audio/video) carry an in-point; an image just trims its
    // window (old behaviour, no media_in) (spec 3c-3b §5).
    const isMedia = cue.type === "audio" || cue.type === "video";
    const mediaIn = isMedia ? ((cue.params && cue.params.media_in_ms) || 0) : 0;
    const end = off + dur;                          // right edge stays put
    const minOff = isMedia ? Math.max(0, off - mediaIn) : 0;  // media: in-point >= 0; image: free
    const maxOff = end - 100;                        // keep a min 100ms width
    const startX = e.clientX;
    const el = e.currentTarget.parentElement;
    const edges = siblingEdges(siblings, st, cue.id);
    const clampO = (o) => (o < minOff ? minOff : o > maxOff ? maxOff : o);
    let finalOff = off;
    const move = (ev) => {
      const deltaMs = pxToMs(ev.clientX - startX, pxPerSec);
      let o = clampO(off + deltaMs);
      o = clampO(snap(o, edges, pxToMs(8, pxPerSec), !ev.altKey));
      finalOff = Math.round(o);
      el.style.left = msToPx(finalOff, pxPerSec) + "px";
      el.style.width = Math.max(6, msToPx(end - finalOff, pxPerSec)) + "px";
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (finalOff === off) return;
      const d = finalOff - off;                       // >0 trims in, <0 restores
      const cueOut = isMedia
        ? { ...cue, pre_wait_ms: finalOff, duration_ms: end - finalOff,
            params: { ...(cue.params || {}), media_in_ms: mediaIn + d } }
        : { ...cue, pre_wait_ms: finalOff, duration_ms: end - finalOff };
      postCmd("edit_cue", { cue: cueOut });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
```

- [ ] **Step 2: Syntax-check**

Run: `node --check host/data/ui/timeline.js`
Expected: no output.

- [ ] **Step 3: Give the dev-server fixture an in-point to restore**

In `host/tools/dev_server.py`, in the timeline group's second child `g1b`, add an existing in-point so a left-drag can both advance and restore it. Change `g1b`'s `params` from `{"bus": "main", "volume": 1.0}` to `{"bus": "main", "volume": 1.0, "media_in_ms": 500}`. Keep the rest of the fixture unchanged.

- [ ] **Step 4: Verify the left-drag command offline (CDP)**

Start the dev server (`python host/tools/dev_server.py`, port 8765) and headless Chrome (`chrome --headless=new --remote-debugging-port=9333 http://127.0.0.1:8765`). Reuse `scratchpad/tl_probe.mjs` from slice 3c-3 (it resolves the async IIFE with `awaitPromise` and serialises the result in node). Drag the left handle of the second block right by +60px (= +600ms) and read the recorded command:

```
node scratchpad/tl_probe.mjs "(async()=>{ [...document.querySelectorAll('.bottom-tabs button')].find(b=>b.textContent==='Timeline')?.click(); await new Promise(r=>setTimeout(r,300)); const b=document.querySelectorAll('.tl-block')[1]; const h=b.querySelector('.tl-handle-left'); const r=b.getBoundingClientRect(); const opt=(x)=>({bubbles:true,cancelable:true,clientX:x,clientY:r.top+10}); h.dispatchEvent(new PointerEvent('pointerdown',opt(r.left+3))); window.dispatchEvent(new PointerEvent('pointermove',opt(r.left+63))); window.dispatchEvent(new PointerEvent('pointerup',opt(r.left+63))); await new Promise(r=>setTimeout(r,200)); return await (await fetch('/api/lastpost')).json(); })()"
```
Expected: `"cmd":"edit_cue"` with `cue.pre_wait_ms` ≈ `1600` (1000+600), `cue.duration_ms` ≈ `2400` (end 4000 − 1600), and `cue.params.media_in_ms` ≈ `1100` (500+600). Stop the dev server and Chrome afterward.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/timeline.js host/tools/dev_server.py
git commit -m "feat(ui): left handle sets the media in-point (pinned model)"
```

---

### Task 5b: Inspector — Media in / Media out fields (extension, session 25)

User request: choosing the portion of the file to play is a basic feature and a prerequisite for future loop work, so the cue options must expose in/out directly, not only via the timeline handle. Design in spec §4b: `media_in_ms` becomes a descriptor field (plain param); "Media out" is a **derived** inspector field (no new model data — `duration_override` stays the single truth; out = in + duration×rate).

**Files:**
- Modify: `host/src/audio_cue.cpp` (descriptor: add `media_in_ms` property)
- Modify: `host/src/video_cue.cpp` (descriptor: add `media_in_ms` property)
- Test: `host/tests/test_audio_cue.cpp` (descriptor contains `media_in_ms`; same for video in its existing descriptor test file if present, else here)
- Modify: `host/data/ui/inspector.js` (derived "Media out (ms)" row after the descriptor fields)
- Modify: `host/tools/dev_server.py` (descriptors aligned for offline verification)

**Interfaces:**
- Consumes: `st.naturalDurations` (snapshot, Task 4 makes it in-point-aware), `cue.duration_ms`, `params.rate`.
- Produces: descriptor property `{"media_in_ms", "Media in (ms)", "number", {{"min", 0}}}`; inspector commits `duration_ms` derived from Media out.

- [ ] **Step 1: Write the failing descriptor tests**

Append asserts to the existing descriptor/default_params tests in `host/tests/test_audio_cue.cpp` (and the video equivalent): the descriptor's properties include key `media_in_ms` with kind `number` and `extra.min == 0`; `default_params` does NOT include it (absent = 0).

- [ ] **Step 2: Run tests to verify they fail, then add the descriptor property**

In `host/src/audio_cue.cpp` (descriptor, after the `rate` row) and `host/src/video_cue.cpp` (same position):

```cpp
        {"media_in_ms", "Media in (ms)", "number", {{"min", 0}}},
```

Run the suite: PASS.

- [ ] **Step 3: Derived Media out row in the inspector**

In `host/data/ui/inspector.js`, where the type section renders descriptor fields, after the mapped rows and only when the descriptor has a `media_in_ms` property, render a "Media out (ms)" `Field`:

- Display value: `mediaIn + durTl * rate` where `mediaIn = params.media_in_ms || 0`, `rate = params.rate || 1`, `durTl = cue.duration_ms ?? st.naturalDurations[cue.id]`; empty when neither duration source exists (indefinite/loop).
- Commit: `duration_ms = Math.max(100, Math.round((out - mediaIn) / rate))` posted as a full-cue `edit_cue` (same idiom as the Basics Duration field, `inspector.js:56-63`). Non-numeric input: ignore (no commit).

Syntax-check: `node --check host/data/ui/inspector.js`.

- [ ] **Step 4: Align `dev_server.py` and verify offline (CDP)**

Add `media_in_ms` to the audio/video descriptors served by `host/tools/dev_server.py` (min 0). Against the dev server + headless Chrome (reuse `tl_probe.mjs`): select the audio cue `g1b` (fixture has `media_in_ms: 500`), read the inspector DOM — a "Media in (ms)" input with value 500 and a "Media out (ms)" input present; type a new Media out and confirm `/api/lastpost` records `edit_cue` with the derived `duration_ms`.

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_audio_cue.cpp host/data/ui/inspector.js host/tools/dev_server.py
git commit -m "feat(ui): inspector Media in/out fields for media cues"
```

---

### Task 6: Smoke test in OBS

Build, install, and confirm the full feature end-to-end with real media.

**Files:**
- Create: `docs/smoke-test-media-in-point.md`

- [ ] **Step 1: Build and install**

Build the plugin as in Task 3 Step 2, then install as in Task 3 Step 3 (archive the previous dll, copy the dll and `data\`). OBS must be closed to replace the dll.

- [ ] **Step 2: Write the checklist**

Create `docs/smoke-test-media-in-point.md`:

```markdown
# Smoke test — media in-point (3c-3b)

Prep: a show with a timeline group containing an audio cue (a file several
seconds long) and, ideally, a video cue.

- [ ] Drag an audio block's LEFT edge to the right: the block starts later and shrinks; on release the list pre-wait and duration update.
- [ ] Play the cue: the audio begins advanced (from the in-point), not from the file start, with no blip from 0.
- [ ] Drag the left edge back left: the in-point restores toward 0; at 0 the block cannot move further left via the handle (use the body to move earlier).
- [ ] The right edge (out-point) still caps at the media's real end, now measured from the in-point.
- [ ] Same on a video cue: its audio (through the bus) starts from the in-point.
- [ ] Row progress bar starts at 0 when the cue plays with an in-point (not part-way).
- [ ] Inspector shows "Media in (ms)" for audio/video; typing a value and playing starts from that point; the timeline block reflects it.
- [ ] Inspector "Media out (ms)" shows the file end (in file-time) by default; typing an earlier value shortens the cue (duration updates); the left/right handles and the fields stay coherent.
- [ ] Save, reopen the show: the in-point persists.
```

- [ ] **Step 3: Run OBS and walk the checklist**

Launch OBS, walk the checklist, record pass/fail in `docs/smoke-test-media-in-point.md`. Fix any failure (new task / debugging) before closing the slice.

- [ ] **Step 4: Commit**

```bash
git add docs/smoke-test-media-in-point.md
git commit -m "docs: smoke-test checklist and results for media in-point"
```

---

## Notes for the implementer

- The in-point IS a descriptor field since Task 5b (session 25 extension): editable in the inspector and by the timeline left handle; both persist in `cue.params.media_in_ms`. Absent means 0. "Media out" is derived (commits `duration_ms`), never stored.
- `media_time()` returns file-time; after the seek it starts near the in-point. Progress and the reported position subtract `media_in` so the row bar starts at 0 (Task 4).
- Task 3 is the risk gate: the armed one-shot mechanism is confirmed in OBS before the UI (Tasks 5/5b) is built. Anti-hammering is a hard constraint: `set_time` budget of 1 (at most 3, fixed cap, >=150 ms apart) per instance — never an unbounded per-tick retry (session 24 BSOD).
- Close OBS cleanly for installs (`CloseMainWindow()` / `taskkill` without `/F`); killing obs64 causes the safe-mode prompt on next launch.
- Loop + in-point: the in-point applies on start; OBS restarts a looping source from file 0 each loop (accepted v1 limitation, TODO for later).
- The right handle is unchanged; its natural cap already reflects the in-point through Task 4's duration change.
