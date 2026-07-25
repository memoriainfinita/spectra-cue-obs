# Volume Envelope Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a per-cue volume automation envelope, edited on the waveform, that multiplies the cue's playback gain over file time and coexists with the existing fades.

**Architecture:** A pure host function `envelope_gain(points, pos)` returns a 0..1 multiplier at a file position. `MediaPlayback::update()` (engine thread, already polling `media_time`) writes `gain = base_volume · envelope_gain(pos)` through the existing `set_source_master`/`set_volume` path, so the envelope layers on top of master + fades without touching `FadeRamp` or `fade_to`. Points live in `cue.params.volume_envelope` (`[[pos_ms, level], …]`), parsed in `audio_params.cpp`. The editor is a `"Volume"` toggle on the waveform panel with draggable point spans; edits commit via the existing generic `edit_cue`.

**Tech Stack:** C++17 (core/host, Catch2 tests), OBS libobs backend, ES-module UI (Preact + htm, `node --test`), Python CDP offline probe against `dev_server.py`.

## Global Constraints

- Every new C++/JS file starts with `// SPDX-License-Identifier: GPL-3.0`.
- No product names (QLab etc.) in code or code comments (docs are fine).
- CMake is not on the session PATH: prepend `C:\Program Files\CMake\bin` to build commands. Use absolute `-S`/`-B` paths.
- Host tests: configure `cmake -S host -B host/build`, build `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- UI node tests: `node --test host/data/ui/<file>.test.mjs`.
- The envelope is host + UI only: `cue.params` is opaque JSON round-tripped by core `show_io`, so **no core change and no `show_io` change** are needed. `dev_server`'s `edit_cue` is already generic (`_replace_cue` swaps the whole cue), so **no `dev_server` change** is needed either.
- Point model everywhere: `pos` in absolute file ms (domain `[0, fileMs]`), `level` in `[0,1]`. Points kept sorted by `pos` ascending.
- Envelope is a multiplier on the base volume, never a replacement: `gain = master · fade_in · fade_out · env`.

---

### Task 1: Pure host module `envelope_gain`

**Files:**
- Create: `host/include/spectra_host/envelope.h`
- Create: `host/src/envelope.cpp`
- Create: `host/tests/test_envelope.cpp`
- Modify: `host/CMakeLists.txt` (add `src/envelope.cpp` to the tests exe and to the plugin lib sources; add `tests/test_envelope.cpp` to the tests exe)

**Interfaces:**
- Produces:
  - `struct spectra::host::EnvPoint { spectra::Ms pos{0}; double level{1.0}; };`
  - `double spectra::host::envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos);`

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_envelope.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/envelope.h>

using spectra::Ms;
using spectra::host::EnvPoint;
using spectra::host::envelope_gain;

TEST_CASE("envelope_gain: empty is unity", "[envelope]") {
    REQUIRE(envelope_gain({}, Ms{0}) == Catch::Approx(1.0));
    REQUIRE(envelope_gain({}, Ms{5000}) == Catch::Approx(1.0));
}

TEST_CASE("envelope_gain: one point is constant everywhere", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{500}, 0.4}};
    REQUIRE(envelope_gain(p, Ms{0}) == Catch::Approx(0.4));
    REQUIRE(envelope_gain(p, Ms{500}) == Catch::Approx(0.4));
    REQUIRE(envelope_gain(p, Ms{9000}) == Catch::Approx(0.4));
}

TEST_CASE("envelope_gain: holds before first and after last", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{1000}, 0.2}, {Ms{2000}, 0.8}};
    REQUIRE(envelope_gain(p, Ms{0}) == Catch::Approx(0.2));      // before first
    REQUIRE(envelope_gain(p, Ms{5000}) == Catch::Approx(0.8));   // after last
}

TEST_CASE("envelope_gain: linear interpolation at the midpoint", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{0}, 1.0}, {Ms{1000}, 0.0}};
    REQUIRE(envelope_gain(p, Ms{500}) == Catch::Approx(0.5));
    REQUIRE(envelope_gain(p, Ms{250}) == Catch::Approx(0.75));
}

TEST_CASE("envelope_gain: coincident positions, later wins", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{1000}, 0.9}, {Ms{1000}, 0.1}, {Ms{2000}, 0.1}};
    REQUIRE(envelope_gain(p, Ms{1000}) == Catch::Approx(0.9));   // exact hit -> first at pos
    REQUIRE(envelope_gain(p, Ms{1500}) == Catch::Approx(0.1));   // segment uses later
}

TEST_CASE("envelope_gain: clamps values outside [0,1]", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{0}, 2.0}, {Ms{1000}, -1.0}};
    REQUIRE(envelope_gain(p, Ms{0}) == Catch::Approx(1.0));
    REQUIRE(envelope_gain(p, Ms{1000}) == Catch::Approx(0.0));
}
```

- [ ] **Step 2: Create the header**

Create `host/include/spectra_host/envelope.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <vector>

#include <spectra/clock.h>   // spectra::Ms

namespace spectra::host {

// One automation point: a 0..1 volume multiplier at an absolute file position.
struct EnvPoint {
    spectra::Ms pos{0};
    double level{1.0};
};

// Evaluate the volume multiplier at file position `pos`. Points are assumed
// sorted by pos ascending. Empty -> 1.0. Before the first / after the last
// point holds that end point's level. Two points sharing a pos: the later one
// wins for the segment after them. Result clamped to [0,1].
double envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos);

}  // namespace spectra::host
```

- [ ] **Step 3: Create the implementation**

Create `host/src/envelope.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/envelope.h>

namespace spectra::host {

static double clamp01(double v) { return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v; }

double envelope_gain(const std::vector<EnvPoint>& p, spectra::Ms pos) {
    if (p.empty()) return 1.0;
    if (pos <= p.front().pos) return clamp01(p.front().level);
    if (pos >= p.back().pos) return clamp01(p.back().level);
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (pos <= p[i].pos) {
            const EnvPoint& a = p[i - 1];
            const EnvPoint& b = p[i];
            long long span = (b.pos - a.pos).count();
            if (span <= 0) return clamp01(b.level);   // coincident -> later wins
            double t = static_cast<double>((pos - a.pos).count()) / static_cast<double>(span);
            return clamp01(a.level + (b.level - a.level) * t);
        }
    }
    return clamp01(p.back().level);
}

}  // namespace spectra::host
```

- [ ] **Step 4: Wire CMake**

In `host/CMakeLists.txt`, add `src/envelope.cpp` next to `src/media_playback.cpp` in BOTH the `add_executable(spectra-host-tests …)` source list (near line 22) and the plugin library source list (near line 88). Add `tests/test_envelope.cpp` next to `tests/test_media_playback.cpp` in the tests exe (near line 43).

- [ ] **Step 5: Configure, build, run — verify the tests pass**

Run:
```bash
"/c/Program Files/CMake/bin/cmake" -S host -B host/build
"/c/Program Files/CMake/bin/cmake" --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "[envelope]"
```
Expected: all `[envelope]` assertions PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/envelope.h host/src/envelope.cpp host/tests/test_envelope.cpp host/CMakeLists.txt
git commit -m "feat(host): pure envelope_gain volume multiplier"
```

---

### Task 2: Parse `volume_envelope` into `AudioParams`

**Files:**
- Modify: `host/include/spectra_host/audio_params.h` (include envelope.h; add the field)
- Modify: `host/src/audio_params.cpp:9-64` (parse the array; sort; clamp)
- Modify: `host/tests/test_audio_params.cpp` (new test)

**Interfaces:**
- Consumes: `EnvPoint`, from Task 1.
- Produces: `std::vector<EnvPoint> AudioParams::volume_envelope;` populated from `cue.params.volume_envelope` (`[[pos_ms, level], …]`), sorted by pos, `level` clamped to `[0,1]`, `pos` floored at 0.

- [ ] **Step 1: Write the failing test**

Add to `host/tests/test_audio_params.cpp`:

```cpp
TEST_CASE("audio_params parses and sorts the volume envelope", "[audio_params]") {
    spectra::Cue cue;
    cue.target = "a.wav";
    cue.params = nlohmann::json{
        {"volume_envelope", {{2000, 0.5}, {0, 1.0}, {1000, -0.3}, {3000, 2.0}}}};
    auto p = spectra::host::audio_params_from_cue(cue);
    REQUIRE(p.volume_envelope.size() == 4);
    REQUIRE(p.volume_envelope[0].pos == spectra::Ms{0});
    REQUIRE(p.volume_envelope[1].pos == spectra::Ms{1000});
    REQUIRE(p.volume_envelope[1].level == Catch::Approx(0.0));   // -0.3 clamped
    REQUIRE(p.volume_envelope[3].level == Catch::Approx(1.0));   // 2.0 clamped
}

TEST_CASE("audio_params: no envelope key -> empty", "[audio_params]") {
    spectra::Cue cue;
    cue.target = "a.wav";
    cue.params = nlohmann::json{{"volume", 1.0}};
    auto p = spectra::host::audio_params_from_cue(cue);
    REQUIRE(p.volume_envelope.empty());
}
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `./host/build/Debug/spectra-host-tests.exe "[audio_params]"`
Expected: FAIL — `volume_envelope` is not a member yet (compile error).

- [ ] **Step 3: Add the field to the header**

In `host/include/spectra_host/audio_params.h`, add the include near the other host includes:

```cpp
#include <spectra_host/envelope.h>
```

and add the field inside `struct AudioParams` after `int loop_count{0};`:

```cpp
    // Volume automation, absolute file ms, 0..1 multiplier of the master
    // (spec 2026-07-25). Empty = flat unity. Sorted by pos ascending.
    std::vector<EnvPoint> volume_envelope;
```

- [ ] **Step 4: Parse in the cpp**

In `host/src/audio_params.cpp`, add before `return p;` (after the loop_count folding block at line 62):

```cpp
    if (j.contains("volume_envelope") && j["volume_envelope"].is_array()) {
        for (const auto& pt : j["volume_envelope"]) {
            if (!pt.is_array() || pt.size() < 2) continue;
            long long ms = pt[0].get<long long>();
            double lv = pt[1].get<double>();
            if (ms < 0) ms = 0;
            lv = lv < 0.0 ? 0.0 : lv > 1.0 ? 1.0 : lv;
            p.volume_envelope.push_back(EnvPoint{Ms{ms}, lv});
        }
        std::sort(p.volume_envelope.begin(), p.volume_envelope.end(),
                  [](const EnvPoint& a, const EnvPoint& b) { return a.pos < b.pos; });
    }
```

(`<algorithm>` is already included in this file.)

- [ ] **Step 5: Build and run — verify pass**

Run:
```bash
"/c/Program Files/CMake/bin/cmake" --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "[audio_params]"
```
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/tests/test_audio_params.cpp
git commit -m "feat(host): parse volume_envelope into AudioParams"
```

---

### Task 3: Compose the envelope into the playback gain

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h:25-37` (add `volume_envelope` to `MediaSettings`)
- Modify: `host/include/spectra_host/media_playback.h` (include envelope.h; store envelope; compose in `update()`)
- Modify: `host/src/media_playback.cpp:40-69` (copy the envelope in `create` and `create_for_bus`)
- Modify: `host/src/audio_cue.cpp:36` (pass `params_.volume_envelope`)
- Modify: `host/src/video_cue.cpp:41` (pass `aparams_.volume_envelope`)
- Modify: `host/tests/test_media_playback.cpp` (new tests)

**Interfaces:**
- Consumes: `EnvPoint`, `envelope_gain` (Task 1); `AudioParams::volume_envelope` (Task 2).
- Produces: `MediaSettings::volume_envelope`. The gain written each tick becomes `base_volume · envelope_gain(volume_envelope, media_time)`; with an empty envelope, behavior is unchanged (writes only while a fade is active).

- [ ] **Step 1: Write the failing tests**

Add to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("envelope multiplies the master gain at the media position", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;
    s.volume_envelope = {{Ms{0}, 1.0}, {Ms{1000}, 0.0}};   // ramp 1 -> 0 over 1s
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(0.8f);
    obs.rec(mp.handle())->time = Ms{500};                  // mid ramp -> env 0.5
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.4f).margin(0.001));  // 0.8 * 0.5
}

TEST_CASE("no envelope: update does not rewrite gain without a fade", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;                        // no volume_envelope
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(0.7f);
    obs.rec(mp.handle())->master = 0.9f;                   // sentinel
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.9f).margin(0.001));  // untouched
}

TEST_CASE("no envelope: a completing fade still writes its final value", "[media_playback]") {
    // Regression guard: the finishing tick clears vol_.active() inside advance(),
    // but the fade's endpoint must still be written (fade-out must reach 0).
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;                        // no volume_envelope
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    mp.set_master(1.0f);
    mp.arm_volume_fade(1.0f, 0.0f, spectra::Curve{}, Ms{100});   // fade to silence
    mp.update(Ms{0});
    mp.update(Ms{100});                                    // completes exactly at the end
    REQUIRE(obs.rec(mp.handle())->master == Catch::Approx(0.0f).margin(0.001));
}
```

- [ ] **Step 2: Run to verify failure**

Run: `./host/build/Debug/spectra-host-tests.exe "[media_playback]"`
Expected: FAIL — `MediaSettings` has no `volume_envelope` (compile error).

- [ ] **Step 3: Add the field to `MediaSettings`**

In `host/include/spectra_host/obs_backend.h`, add the include near the top (with the other includes):

```cpp
#include <spectra_host/envelope.h>
```

and add inside `struct MediaSettings` after `int loop_count{0};`:

```cpp
    std::vector<EnvPoint> volume_envelope;   // 0..1 gain multiplier over file ms
```

- [ ] **Step 4: Store the envelope in MediaPlayback**

In `host/include/spectra_host/media_playback.h`, add the include near the top:

```cpp
#include <spectra_host/envelope.h>
```

Add a member in the `private:` block after `bool finite_loop_{false};`:

```cpp
    std::vector<EnvPoint> envelope_;   // volume automation over file ms (empty = none)
```

In `host/src/media_playback.cpp`, inside both `create` (after `setup_region(s);`, line 55) and `create_for_bus` (after `setup_region(s);`, line 67) add:

```cpp
    envelope_ = s.volume_envelope;
```

**Note on the extra `media_time` poll:** the loop/out-point block just above already polls `obs_.media_time(handle_)`; the envelope adds a second poll below. Keep it guarded behind `!envelope_.empty()` exactly as written — do NOT touch the loop block (it is the session-64 loop logic, well-tested and delicate). This is safe: every existing test has an empty envelope and returns before the second poll, and the real backend's `media_time` is side-effect-free (only `FakeObsBackend` mutates `seek_countdown` on read, and no test combines an envelope with `seek_latency`).

- [ ] **Step 5: Compose in `update()`**

In `host/include/spectra_host/media_playback.h`, replace the tail of `update()` (the current final block):

```cpp
        if (!vol_.active()) return;
        double v = vol_.advance(engine_now);
        if (!buses_.empty()) obs_.set_source_master(handle_, static_cast<float>(v));
        else obs_.set_volume(handle_, static_cast<float>(v));
        last_volume_ = v;
```

with:

```cpp
        // Base volume = the fade output while a fade runs, else the last set
        // master. The envelope (file-time) multiplies it each tick, so with no
        // fade the gain still tracks the moving position. last_volume_ holds the
        // BASE (pre-envelope), which is what a later fade_to ramps from.
        // fadeTick is sampled BEFORE advance(): advance() clears active_ on the
        // finishing tick, and that tick must still write the fade's final value.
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

- [ ] **Step 6: Pass the envelope from the cue instances**

In `host/src/audio_cue.cpp`, in `start()` after `s.loop_count = params_.loop_count;` (line 36) add:

```cpp
        s.volume_envelope = params_.volume_envelope;
```

In `host/src/video_cue.cpp`, in `start()` after `s.loop_count = aparams_.loop_count;` (line 41) add:

```cpp
        s.volume_envelope = aparams_.volume_envelope;
```

- [ ] **Step 7: Build and run — verify pass**

Run:
```bash
"/c/Program Files/CMake/bin/cmake" --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "[media_playback]"
```
Expected: PASS. Then run the whole suite to confirm no regression:
```bash
./host/build/Debug/spectra-host-tests.exe
```
Expected: all PASS (fade tests included — `FadeRamp`/`fade_to` untouched).

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): compose volume envelope into playback gain"
```

**Known minor (do not fix here):** `start()` calls `set_master(volume)` which writes the raw master once; the envelope is first composed on the next `update()` tick. A non-fading cue whose envelope opens below 1.0 therefore plays at full master for one engine tick before dropping. Acceptable for v1; a follow-up could compose the initial write against `envelope_gain(pts, start_ms)`. Flag it if the smoke reveals an audible click at trigger.

---

### Task 4: Pure UI module `volume_envelope.mjs`

**Files:**
- Create: `host/data/ui/volume_envelope.mjs`
- Create: `host/data/ui/volume_envelope.test.mjs`

**Interfaces:**
- Produces (all pure, points are `[posMs, level]` arrays sorted by posMs):
  - `parseEnvelope(cue) -> points`
  - `addPoint(points, posMs, level, fileMs) -> points`
  - `movePoint(points, index, posMs, level, fileMs) -> points`
  - `removePoint(points, index) -> points`
  - `pointIndexNear(points, posMs, tolMs) -> number` (-1 if none)

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/volume_envelope.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { parseEnvelope, addPoint, movePoint, removePoint, pointIndexNear }
  from "./volume_envelope.mjs";

test("parseEnvelope: missing -> empty, present -> sorted+clamped", () => {
  assert.deepEqual(parseEnvelope({}), []);
  assert.deepEqual(parseEnvelope({ params: {} }), []);
  const pts = parseEnvelope({ params: { volume_envelope: [[2000, 0.5], [0, 1.4], [1000, -0.2]] } });
  assert.deepEqual(pts, [[0, 1], [1000, 0], [2000, 0.5]]);
});

test("addPoint: inserts sorted and clamps to domain", () => {
  const pts = addPoint([[0, 1], [2000, 0]], 1000, 0.5, 5000);
  assert.deepEqual(pts, [[0, 1], [1000, 0.5], [2000, 0]]);
  assert.deepEqual(addPoint([], 9999, 2, 3000), [[3000, 1]]);   // pos + level clamped
});

test("movePoint: clamps between neighbors, keeps order", () => {
  const base = [[0, 1], [1000, 0.5], [2000, 0]];
  // try to drag the middle point past the right neighbor -> clamped to 2000
  assert.deepEqual(movePoint(base, 1, 9000, 0.9, 5000), [[0, 1], [2000, 0.9], [2000, 0]]);
  // level clamps to [0,1]
  assert.deepEqual(movePoint(base, 0, -500, 5, 5000), [[0, 1], [1000, 0.5], [2000, 0]]);
});

test("removePoint: drops the index", () => {
  assert.deepEqual(removePoint([[0, 1], [1000, 0.5]], 0), [[1000, 0.5]]);
});

test("pointIndexNear: nearest within tolerance, else -1", () => {
  const pts = [[0, 1], [1000, 0.5], [2000, 0]];
  assert.equal(pointIndexNear(pts, 1040, 100), 1);
  assert.equal(pointIndexNear(pts, 1500, 100), -1);
});
```

- [ ] **Step 2: Run to verify failure**

Run: `node --test host/data/ui/volume_envelope.test.mjs`
Expected: FAIL — module not found.

- [ ] **Step 3: Create the module**

Create `host/data/ui/volume_envelope.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Pure volume-envelope point math: no DOM, no Preact. Points are [posMs, level]
// arrays, sorted by posMs ascending, level in [0,1], pos in [0, fileMs].
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const clampMs = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const bySort = (a, b) => a[0] - b[0];

export function parseEnvelope(cue) {
  const raw = cue && cue.params && cue.params.volume_envelope;
  if (!Array.isArray(raw)) return [];
  return raw
    .filter((p) => Array.isArray(p) && p.length >= 2)
    .map((p) => [Math.round(p[0]), clamp01(p[1])])
    .sort(bySort);
}

export function addPoint(points, posMs, level, fileMs) {
  const p = [clampMs(Math.round(posMs), 0, fileMs), clamp01(level)];
  return [...points, p].sort(bySort);
}

// Move point `index`. posMs is clamped between its neighbors so the array stays
// ordered and the index stays valid; level clamped to [0,1].
export function movePoint(points, index, posMs, level, fileMs) {
  if (index < 0 || index >= points.length) return points;
  const lo = index > 0 ? points[index - 1][0] : 0;
  const hi = index < points.length - 1 ? points[index + 1][0] : fileMs;
  const out = points.map((p) => [p[0], p[1]]);
  out[index] = [clampMs(Math.round(posMs), lo, hi), clamp01(level)];
  return out;
}

export function removePoint(points, index) {
  return points.filter((_, i) => i !== index);
}

// Index of the nearest point within tolMs of posMs; -1 if none. Routes a
// double-click to delete (near a point) vs add (empty).
export function pointIndexNear(points, posMs, tolMs) {
  let best = -1, bestD = tolMs;
  for (let i = 0; i < points.length; i++) {
    const d = Math.abs(points[i][0] - posMs);
    if (d <= bestD) { bestD = d; best = i; }
  }
  return best;
}
```

- [ ] **Step 4: Run to verify pass**

Run: `node --test host/data/ui/volume_envelope.test.mjs`
Expected: all tests PASS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/volume_envelope.mjs host/data/ui/volume_envelope.test.mjs
git commit -m "feat(ui): pure volume_envelope point module"
```

---

### Task 5: Waveform editor integration

**Files:**
- Modify: `host/data/ui/waveform.js` (draw the envelope line; Volume toggle; point spans; add/drag/delete)
- Modify: `host/data/ui/app.js:25-29,38,65-67,615-618,688` (env-mode + live-drag state; wire props)
- Modify: `host/data/ui/styles.css` (`.wf-env-pt`; envelope colour already inline)
- Modify: `host/data/ui/strings.json:89-92` (add `wf_vol`)

**Interfaces:**
- Consumes: `parseEnvelope`, `addPoint`, `movePoint`, `removePoint`, `pointIndexNear` (Task 4); the generic `edit_cue` bridge command with `cue.params.volume_envelope`.
- Produces: user-editable envelope committed to `cue.params.volume_envelope`; canvas exposes `dataset.envPoints` (count) and point spans carry `class="wf-env-pt"` with `data-i` for the probe.

- [ ] **Step 1: Add the string**

In `host/data/ui/strings.json`, after `"wf_channels": "Channels",` (line 90) add:

```json
  "wf_vol": "Volume",
```

- [ ] **Step 2: Add editor state in app.js and wire the props**

In `host/data/ui/app.js`, extend `uiState` (line 25-29) by adding to the object:

```js
                  waveformEnvMode: false, envLive: null,
```

After `function setWaveformView(v) {…}` (line 38) add:

```js
function toggleWaveformEnvMode() { uiState.waveformEnvMode = !uiState.waveformEnvMode; draw(store.getState()); }
let envRaf = 0;
function setEnvLive(v) {
  uiState.envLive = v;
  if (!envRaf) envRaf = requestAnimationFrame(() => { envRaf = 0; draw(store.getState()); });
}
```

Replace the `WaveformPanel` render (lines 616-618) with:

```js
        ? html`<${WaveformPanel} st=${st} stereo=${uiState.layout.waveformStereo}
            onToggleStereo=${toggleWaveformStereo}
            view=${uiState.waveformView} setView=${setWaveformView}
            envMode=${uiState.waveformEnvMode} onToggleEnvMode=${toggleWaveformEnvMode}
            envLive=${uiState.envLive} setEnvLive=${setEnvLive} />`
```

At the selection-change reset (line 688), extend it to also clear the live drag:

```js
  if (wfSel !== uiState.wfSelId) { uiState.wfSelId = wfSel; uiState.waveformView = null; uiState.envLive = null; }
```

- [ ] **Step 3: Add the CSS for point handles**

In `host/data/ui/styles.css`, after the `.wf-loopstart, .wf-loopend { … }` rule (line 326) add:

```css
.wf-env-pt { position: absolute; width: 9px; height: 9px; margin: -5px 0 0 -5px;
  border-radius: 50%; background: #7fe0a0; border: 1px solid #0c1017; z-index: 4;
  cursor: grab; }
```

- [ ] **Step 4: Integrate into waveform.js**

In `host/data/ui/waveform.js`:

(a) Add imports and a colour constant near the top (after the existing imports / after line 11):

```js
import { parseEnvelope, addPoint, movePoint, removePoint, pointIndexNear } from "/volume_envelope.mjs";
```

```js
const ENV_VOL_COLOR = "#7fe0a0";   // volume envelope: green, distinct from fade orange
```

(b) Extend `paint()` to draw the volume envelope. Change its signature to accept the points and mode:

```js
function paint(canvas, pk, target, startMs, endMs, inMs, outMs, playheadMs,
               fadeInMs, fadeOutMs, curveIn, curveOut, split, envPoints, envMode) {
```

Just before the `if (playheadMs != null) {` block (line 90), insert:

```js
  // Volume envelope: a 0..1 multiplier over the file axis. Bright while editing,
  // faint otherwise. Held flat before the first / after the last point.
  const yOfLevel = (lv) => (1 - lv) * hgt;
  if (envPoints && envPoints.length) {
    ctx.strokeStyle = ENV_VOL_COLOR;
    ctx.globalAlpha = envMode ? 1 : 0.35;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(0, yOfLevel(envPoints[0][1]));
    for (let i = 0; i < envPoints.length; i++)
      ctx.lineTo(msToPx(envPoints[i][0]), yOfLevel(envPoints[i][1]));
    ctx.lineTo(w, yOfLevel(envPoints[envPoints.length - 1][1]));
    ctx.stroke();
    ctx.globalAlpha = 1; ctx.lineWidth = 1;
    canvas.dataset.envPoints = String(envPoints.length);
  } else {
    if (envMode) {   // implicit flat unity line to click on
      ctx.strokeStyle = ENV_VOL_COLOR; ctx.lineWidth = 2;
      ctx.beginPath(); ctx.moveTo(0, yOfLevel(1)); ctx.lineTo(w, yOfLevel(1)); ctx.stroke();
      ctx.lineWidth = 1;
    }
    canvas.dataset.envPoints = "0";
  }
```

(c) Change the component signature (line 101) to accept the new props:

```js
export function WaveformPanel({ st, stereo, onToggleStereo, view, setView, envMode, onToggleEnvMode, envLive, setEnvLive }) {
```

(d) Compute the working points from the live-drag state or the cue. Add just after `const playheadMs = …` (line 131):

```js
  const envPoints = (envLive && envLive.cueId === cue.id)
    ? envLive.points : parseEnvelope(cue);
  const withEnv = (pts) => ({ ...cue, params: { ...(cue.params || {}), volume_envelope: pts } });
  const levelFromY = (clientY, rect) => {
    const y = Math.max(0, Math.min(rect.height, clientY - rect.top));
    return 1 - y / rect.height;
  };
```

(e) Guard `onSeek` so it does not fire while editing the envelope. At the top of `onSeek` (line 199) add:

```js
    if (envMode) return;
```

(f) Add the envelope handlers. Insert after `onLoopEnd` (after line 196):

```js
  // Add a point on double-click of empty lane (ignored near an existing point).
  const onEnvAdd = (e) => {
    if (!envMode) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const ms = v.startMs + ((e.clientX - rect.left) / rect.width) * spanMs;
    if (pointIndexNear(envPoints, ms, spanMs * 0.015) >= 0) return;
    const level = levelFromY(e.clientY, rect);
    postCmd("edit_cue", { cue: withEnv(addPoint(envPoints, ms, level, fileMs)) });
  };
  // Drag a point in 2D; redraw locally through envLive, commit on release.
  const onEnvPointDown = (idx) => (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const rect = e.currentTarget.parentElement.getBoundingClientRect();   // .wf-lane
    let pts = envPoints, moved = false;
    const move = (ev) => {
      moved = true;
      const ms = v.startMs + ((ev.clientX - rect.left) / rect.width) * spanMs;
      pts = movePoint(envPoints, idx, ms, levelFromY(ev.clientY, rect), fileMs);
      setEnvLive({ cueId: cue.id, points: pts });
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      setEnvLive(null);
      if (moved) postCmd("edit_cue", { cue: withEnv(pts) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
  // Double-click a point removes it.
  const onEnvPointDelete = (idx) => (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("edit_cue", { cue: withEnv(removePoint(envPoints, idx)) });
  };
```

(g) Pass the new args to `paint` in `onCanvas` (line 219):

```js
  const onCanvas = (node) => {
    if (node) paint(node, pk, cue.target, v.startMs, v.endMs, inMs, outMs, playheadMs,
                    fadeInMs, fadeOutMs, cue.fade_in?.curve, cue.fade_out?.curve, stereo,
                    envPoints, envMode);
  };
```

(h) Add the Volume toggle button in the header, right after the stereo toggle button (after line 269):

```js
        <button class=${"wf-toggle " + (envMode ? "on" : "off")}
          onClick=${onToggleEnvMode}>${S.wf_vol}</button>
```

(i) Add `onDblClick` to the lane and render the point spans. Change the `.wf-lane` opening tag (line 272) to include the double-click handler:

```js
    <div class="wf-lane" onPointerDown=${onSeek} onWheel=${onWheel} onDblClick=${onEnvAdd}>
```

and, inside `.wf-lane`, after the loop-end handle block (after line 283) add:

```js
      ${envMode && envPoints.map((p, i) => html`<span class="wf-env-pt" data-i=${i}
        style=${`left:${pct(p[0])};top:${(1 - p[1]) * 100}%`}
        onPointerDown=${onEnvPointDown(i)} onDblClick=${onEnvPointDelete(i)}></span>`)}
```

- [ ] **Step 5: Verify the module tests still pass and lint-run the app**

Run: `node --test host/data/ui/volume_envelope.test.mjs`
Expected: PASS (no behaviour change to the pure module). The DOM wiring is verified by Task 6's probe.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/waveform.js host/data/ui/app.js host/data/ui/styles.css host/data/ui/strings.json
git commit -m "feat(ui): volume envelope editor on the waveform"
```

---

### Task 6: Offline CDP probe

**Files:**
- Create: `tools/debug/probe_volume_envelope.py`

**Interfaces:**
- Consumes: `dev_server.py` (serves the UI, records the last POST at `/api/lastpost`, reflects `edit_cue` into the snapshot). Model the Chrome-launch + CDP-connect + `eval()` boilerplate on the sibling `tools/debug/probe_corner_pin.py` (same harness, same headless traps noted in `state.md`: `--window-size 1400,1400`, navigate fresh before a drag gesture, read `Runtime.evaluate` results at `msg.result.result.value` with `awaitPromise:true, returnByValue:true`).

- [ ] **Step 1: Write the probe**

Create `tools/debug/probe_volume_envelope.py`, reusing the harness from `probe_corner_pin.py`. It must:

1. Start `host/tools/dev_server.py` and launch headless Chrome at `--window-size 1400,1400` pointed at the server (as `probe_corner_pin.py` does).
2. Select an audio (or video) fixture cue so the waveform tab is available, and open the bottom **Waveform** tab.
3. Assert the `.wf-toggle` labelled `Volume` exists; click it; assert the canvas now reports the implicit flat line: `document.querySelector('.wf-canvas').dataset.envPoints === '0'` and (after the mode is on) no point spans yet: `document.querySelectorAll('.wf-env-pt').length === 0`.
4. Double-click the `.wf-lane` at ~30% width / ~40% height. Poll `/api/lastpost` and assert the last command is `edit_cue` with `cue.params.volume_envelope` a non-empty array. Assert a `.wf-env-pt` span rendered (`querySelectorAll('.wf-env-pt').length === 1`).
5. Add a second point (double-click at ~70% width), assert two spans and `volume_envelope.length === 2` at `/api/lastpost`.
6. Drag the first `.wf-env-pt` (pointerdown → pointermove → pointerup on `window`; navigate fresh first per the headless drag trap). Assert the release posted `edit_cue` whose `volume_envelope[0]` differs from the pre-drag value.
7. Double-click a `.wf-env-pt`; assert `/api/lastpost` is `edit_cue` with one fewer point.
8. Assert no page exceptions were collected (protocol-level `Runtime.exceptionThrown`, as the sibling probes do).
9. Print `PASS` / raise on any failed assertion; exit non-zero on failure.

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_volume_envelope.py`
Expected: `PASS`, exit 0.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_volume_envelope.py
git commit -m "test(ui): offline probe for the volume envelope editor"
```

---

## Deploy (after all tasks pass)

Not a task with tests, but the smoke needs it (see `state.md` → Instalación en OBS):

1. Rebuild the plugin: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs` (prepend CMake bin; configure line in `state.md` → Plugin OBS).
2. Close OBS **gracefully** (not `Stop-Process -Force`; the lesson from session 64), back up the installed dll with a dated `.bak`, copy the new dll to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\`.
3. Copy the changed UI files (`waveform.js`, `app.js`, `styles.css`, `strings.json`, `volume_envelope.mjs`) to the installed `data\ui\`.
4. Relaunch OBS for the user's smoke (drag points on a playing audio cue, confirm the level rides the envelope and still fades in/out; confirm the envelope repeats across a loop).

## Self-Review

- **Spec coverage:** model/persistence → Task 2 (parse) + Global Constraints (no core/show_io change); host evaluation & composition (Vía 1) → Tasks 1+3; per-tick write + base separation + paused + rate → Task 3; editor (pure module, toggle, add/move/delete, flat-unity default, visual distinction, gating to audio/video) → Tasks 4+5 (`waveformAvailable` already gates to audio/video); bridge/dev_server (generic `edit_cue`, no change) → Global Constraints; verification (envelope_gain edges incl. coincident + clamp, composition, module node tests, offline probe) → Tasks 1/3/4/6. No uncovered spec section.
- **Placeholder scan:** none — every code step carries full code; the probe task specifies concrete DOM selectors and assertions rather than "handle edge cases".
- **Type consistency:** `EnvPoint{pos,level}` (C++) and `[posMs, level]` (JS) used consistently; `envelope_gain`, `volume_envelope`, `parseEnvelope/addPoint/movePoint/removePoint/pointIndexNear`, and props `envMode/onToggleEnvMode/envLive/setEnvLive` match across Tasks 3-5; `dataset.envPoints` and `class="wf-env-pt"`/`data-i` match between Task 5 (render) and Task 6 (probe).
