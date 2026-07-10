# Media In-point Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let an audio/video cue start from a point inside its file (a media in-point), driven by the timeline block's left handle, so trimming the left edge makes the audio begin advanced instead of always from the start.

**Architecture:** A new `media_in_ms` param flows `cue.params` → `AudioParams.media_in` → `MediaSettings.start_ms` → a `seek_media` seam applied after the source activates. The file's usable length becomes `probe - media_in`, so the existing duration cascade caps the right-edge (out-point) and progress automatically. The timeline left handle is reworked to a "pinned" model that commits `pre_wait_ms`, `duration_ms` and `params.media_in_ms` together. The one uncertain piece — the exact OBS seek seam — is verified in an OBS PoC (Task 3) before the UI is built.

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

### Task 3: Real backend seek + OBS PoC (risk gate)

Implement `seek_media` in the libobs backend and confirm in real OBS that the audio starts cleanly from the in-point. This is the one assumption the fakes cannot verify (the exact seam/timing of `obs_source_media_set_time` on an ffmpeg_source). No unit test (libobs); verified by ear in OBS.

**Files:**
- Modify: `host/src/real_obs_backend.cpp` (add `seek_media`, next to `media_restart` at line 121)
- Create: `docs/poc-media-in-point.md` (record the confirmed mechanism)

- [ ] **Step 1: Implement the primary seek**

In `host/src/real_obs_backend.cpp`, immediately after the `media_restart` one-liner (line 121):

```cpp
void RealObsBackend::seek_media(SourceHandle h, Ms t) {
    if (h) obs_source_media_set_time(src(h), t.count());
}
```

Add the declaration in the backend header (`host/src/real_obs_backend.h` — the header lives under `host/src/`, not `host/include/`) next to the other media overrides (`media_restart`):

```cpp
    void seek_media(SourceHandle, spectra::Ms) override;
```

- [ ] **Step 2: Build the plugin (RelWithDebInfo)**

Run (from the repo root, `<repo>` = absolute repo path):

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` built.

- [ ] **Step 3: Install (OBS closed; archive the previous dll)**

Copy `spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (archive the existing dll to `spectra-obs.dll.<timestamp>.bak` first) and copy `host\data\` over `...\spectra-obs\data\`.

- [ ] **Step 4: Drive the PoC in OBS (audio AND video)**

Launch OBS. Open a show with **both** an audio cue and a video cue, each with a file at least a few seconds long. The audio and video activate through different seams, so the risk gate must exercise both here (not defer video to the smoke, Task 6): audio activates when `attach_to_bus` calls `obs_source_add_active_child`; video activates earlier via `attach_to_channel` (`set_output_channel` on the wrapper scene), and its `seek_to_start()` sits between `attach_to_channel` and the later `attach_to_bus` (`video_cue.cpp:44,49`) — confirm the subsequent `attach_to_bus` does not reset the position. Using the bridge (curl against the running plugin, token from `index.html`), set an in-point and play each cue:

```
# Endpoint is /api/cmd; auth header is x-spectra-token (verified session 24).
# set media_in_ms on the cue (edit_cue takes the full cue via cue_from_json)
curl -s -X POST "http://127.0.0.1:<port>/api/cmd" -H "x-spectra-token: <token>" \
  -d '{"cmd":"edit_cue","cue":{ ...full cue json with "params":{...,"media_in_ms":5000} }}'
# then play it
curl -s -X POST "http://127.0.0.1:<port>/api/cmd" -H "x-spectra-token: <token>" \
  -d '{"cmd":"play_cue","cue_id":"<id>"}'
```

The seek does not land on the real backend with a plain `set_time` (verified
session 24 — see `docs/poc-media-in-point.md`). Task 3 is the risk gate and is
NOT yet passed; design the timing/retry mechanism before Tasks 4-6.

Confirm by ear for the audio cue and by ear (bus audio) for the video cue: playback begins ~5 s into the file, not from the start, with no audible blip from 0. If the audio path is clean but the video path is not (or vice versa), record which and apply the fallback (Step 5) — it lives inside `seek_media`, so it covers both paths.

- [ ] **Step 5: If the primary seek is not clean, apply the fallback**

If the audio starts from 0 (the source had not opened the file when `seek_media` ran), defer the seek to the media-started signal inside `seek_media`: connect a one-shot handler to the source's `media_started` signal that calls `obs_source_media_set_time` and disconnects. Alternatively set `restart_on_activate=false` in `create_media_source`'s settings and seek on activation. Re-run Step 2-4 until the audio starts cleanly from the in-point.

- [ ] **Step 6: Record the confirmed mechanism**

Create `docs/poc-media-in-point.md` documenting: the seam that worked (immediate `set_time` after attach, or the signal-deferred variant), any timing caveat, and the exact OBS build tested. This is what the rest of the plan relies on.

- [ ] **Step 7: Commit**

```bash
git add host/src/real_obs_backend.cpp host/include/spectra_host/real_obs_backend.h docs/poc-media-in-point.md
git commit -m "feat(host): libobs seek_media + in-point PoC results"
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

- The in-point is not a descriptor field: it is set only by the timeline left handle and persists in `cue.params.media_in_ms`. Absent means 0.
- `media_time()` returns file-time; after the seek it starts near the in-point. Progress and the reported position subtract `media_in` so the row bar starts at 0 (Task 4).
- Task 3 is the risk gate: the exact seek seam is confirmed in OBS before the UI (Task 5) is built. If Task 3 needs the signal-deferred fallback, only `RealObsBackend::seek_media` changes — the `seek_media` seam and every other task stay the same.
- Loop + in-point: the in-point applies on start; OBS restarts a looping source from file 0 each loop (accepted v1 limitation, TODO for later).
- The right handle is unchanged; its natural cap already reflects the in-point through Task 4's duration change.
