# Timeline Editor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a visual editor for `timeline` groups in the bottom panel — horizontal tracks, one block per child positioned by offset (`pre_wait`) with width = duration, drag to move the offset, drag the right edge to shorten, a ruler with zoom, and an animated playhead during playback.

**Architecture:** Two small core additions (a natural-duration query and per-tick progress emission for the timeline-group instance), one host snapshot field (`natural_durations`), and the rest is UI: a tabbed bottom panel (`Buses` / `Timeline`), a Preact `TimelinePanel`, and a pure, node-tested geometry module. Edits go through the existing `edit_cue` command; coherence with the list view and undo/redo come for free.

**Tech Stack:** C++17, CMake (Catch2 v3, nlohmann/json vendored). UI: Preact + htm (no build step), ES modules served by the bridge. Offline UI verification: `node --test`, `node --check`, and a headless-Chrome CDP probe against `dev_server.py`.

## Global Constraints

- CMake is not on the session PATH: prepend `C:\Program Files\CMake\bin` (PowerShell: `$env:Path = "C:\Program Files\CMake\bin;$env:Path"`).
- Core build: `cmake -S core -B core/build` then `cmake --build core/build --config Debug`; run `core\build\Debug\spectra-core-tests.exe`.
- Host build: `cmake -S host -B host/build` then `cmake --build host/build --config Debug`; run `host\build\Debug\spectra-host-tests.exe`.
- Catch2 filters by test name: `spectra-core-tests.exe "test name here"`.
- No product names (QLab, etc.) in code or code comments; docs may use them.
- License header on every new source file: `// SPDX-License-Identifier: GPL-3.0`.
- Tests are listed explicitly in `CMakeLists.txt` (no globbing). New tests go into existing test files named below, so no CMake edits are needed.
- UI is 100% descriptor/state-driven and has no build step; new UI files live under `host/data/ui/` and are deployed by copying `data\`.
- Commit after every task (one commit per task).

---

### Task 1: Core — `Engine::cue_natural_duration`

Intrinsic duration ignoring `duration_override`, so the UI can cap "restore to natural" when a media block has been shortened. Defined as the effective duration of the cue with its override cleared: media returns its probe length, an image (type reports no intrinsic length) returns `nullopt` (free resize), a loop returns `nullopt`.

**Files:**
- Modify: `core/include/spectra/engine.h` (declaration, after `cue_duration` at line 96)
- Modify: `core/src/engine.cpp` (implementation, after `cue_duration` at lines 307-311)
- Test: `core/tests/test_groups.cpp` (append a `TEST_CASE`)

**Interfaces:**
- Produces: `std::optional<spectra::Ms> Engine::cue_natural_duration(const std::string& cue_id) const;`

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_groups.cpp`:

```cpp
TEST_CASE("cue_natural_duration ignores override; unknown when the type is indefinite", "[groups]") {
    Fixture f;
    f.build_group(GroupMode::timeline);
    auto* list = f.engine.show().active_list();
    Cue& plain = list->cues[1];  // cue "2", fake type, duration_of = 1000ms

    REQUIRE(f.engine.cue_natural_duration(plain.id) == Ms{1000});

    plain.duration_override = Ms{400};
    REQUIRE(f.engine.cue_duration(plain.id) == Ms{400});           // effective = override
    REQUIRE(f.engine.cue_natural_duration(plain.id) == Ms{1000});  // natural ignores it

    // image-like: type reports no intrinsic length, the override supplies it
    f.fake->instance_duration = std::nullopt;
    REQUIRE(f.engine.cue_duration(plain.id) == Ms{400});                 // override still drives effective
    REQUIRE_FALSE(f.engine.cue_natural_duration(plain.id).has_value());  // no natural cap -> free resize
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — `cue_natural_duration` is not a member of `Engine`.

- [ ] **Step 3: Declare the method**

In `core/include/spectra/engine.h`, immediately after the `cue_duration` declaration (line 96):

```cpp
    // Intrinsic duration ignoring duration_override (spec 3c-3 §5): media
    // reports its probe length, image/loop report nullopt (no natural cap).
    std::optional<Ms> cue_natural_duration(const std::string& cue_id) const;
```

- [ ] **Step 4: Implement it**

In `core/src/engine.cpp`, immediately after `cue_duration` (after line 311):

```cpp
std::optional<Ms> Engine::cue_natural_duration(const std::string& cue_id) const {
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return std::nullopt;
    Cue bare = *cue;               // effective duration with the override removed
    bare.duration_override.reset();
    return duration_of_cue(bare);
}
```

- [ ] **Step 5: Run test to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "cue_natural_duration ignores override; unknown when the type is indefinite"`
Expected: PASS (all assertions).

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_groups.cpp
git commit -m "feat(core): cue_natural_duration ignoring override"
```

---

### Task 2: Core — timeline-group progress emission

The timeline-group live instance emits `cue_progress` each tick with `progress = elapsed / total`, where `elapsed` is a per-instance accumulator that advances only while the instance is not paused (the transport clock keeps running during pause, `engine.cpp:487-495`, so `timeline_.now()` cannot be used directly). No emission when the group total is indefinite. `total` comes from the instance snapshot, so an edit while playing does not jump the playhead.

**Files:**
- Modify: `core/include/spectra/engine.h` (`Live` struct, after line 129)
- Modify: `core/src/engine.cpp` (`begin_group` timeline case ~line 195; `tick` lines 22-30)
- Test: `core/tests/test_groups.cpp` (append two `TEST_CASE`s)

**Interfaces:**
- Consumes: `Engine::cue_natural_duration` is unrelated here; uses existing `duration_of_cue`, `EventType::cue_progress`, `EventBus::emit`.
- Produces: a `cue_progress` event stream keyed by the group's `cue_id`.

- [ ] **Step 1: Write the failing tests**

Append to `core/tests/test_groups.cpp`:

```cpp
TEST_CASE("timeline group emits progress that freezes on pause", "[groups]") {
    Fixture f;
    std::vector<Event> progress;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress) progress.push_back(e);
    });
    Cue* g = f.build_group(GroupMode::timeline, 100ms);  // total = max(0+1000, 100+1000) = 1100
    std::string gid = g->id;
    f.engine.trigger(gid);

    f.step(300ms);
    double p1 = -1;
    for (auto& e : progress) if (e.cue_id == gid) p1 = e.progress;
    REQUIRE(p1 == Catch::Approx(300.0 / 1100.0).margin(0.01));

    f.engine.pause(gid);
    progress.clear();
    f.step(400ms);   // clock advances but the group is paused: elapsed frozen
    double p2 = p1;
    for (auto& e : progress) if (e.cue_id == gid) p2 = e.progress;
    REQUIRE(p2 == Catch::Approx(300.0 / 1100.0).margin(0.01));

    f.engine.resume(gid);
    progress.clear();
    f.step(200ms);   // resumes: elapsed = 300 + 200 = 500
    double p3 = -1;
    for (auto& e : progress) if (e.cue_id == gid) p3 = e.progress;
    REQUIRE(p3 == Catch::Approx(500.0 / 1100.0).margin(0.01));
}

TEST_CASE("timeline group with an indefinite child emits no progress", "[groups]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;  // children have no finite duration
    std::vector<Event> progress;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress) progress.push_back(e);
    });
    Cue* g = f.build_group(GroupMode::timeline);
    std::string gid = g->id;
    f.engine.trigger(gid);
    f.step(300ms);
    bool any = false;
    for (auto& e : progress) if (e.cue_id == gid) any = true;
    REQUIRE_FALSE(any);
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[groups]"`
Expected: FAIL — no `cue_progress` events are emitted for the group `cue_id` (the group instance is never ticked).

- [ ] **Step 3: Add accumulator fields to `Live`**

In `core/include/spectra/engine.h`, inside `struct Live`, immediately after `bool paused{false};` (line 129):

```cpp
        Ms elapsed{0};   // timeline group playhead accumulator (spec 3c-3 §5)
        Ms last_now{0};  // last tick time seen, to advance elapsed only when running
```

- [ ] **Step 4: Seed the accumulator when the timeline group begins**

In `core/src/engine.cpp`, in `begin_group`, the `GroupMode::timeline` case (currently lines 195-199), add the seed before starting children:

```cpp
    case GroupMode::timeline:
        // All children start together; each child's pre-wait is its offset.
        live->elapsed = Ms{0};
        live->last_now = timeline_.now();
        live->children_pending = static_cast<int>(g.children.size());
        for (const Cue& child : g.children) start_instance(child, live->serial, live->preview);
        break;
```

- [ ] **Step 5: Emit progress in `tick`**

In `core/src/engine.cpp`, replace `tick` (lines 22-30) with:

```cpp
void Engine::tick() {
    timeline_.tick();
    Ms t = timeline_.now();
    for (auto& l : live_) {
        if (l->media && !l->paused && l->state != CueState::done) {
            l->media->update(t);
        } else if (!l->media && l->snapshot.group_mode == GroupMode::timeline
                   && l->state == CueState::running) {
            // Timeline groups have no media; drive their playhead here. The
            // accumulator advances only while not paused (the transport clock
            // does not freeze on pause). Total comes from the instance
            // snapshot, so a live edit never jumps the playhead (spec 3c-3 §5).
            if (!l->paused) l->elapsed += t - l->last_now;
            l->last_now = t;
            if (auto total = duration_of_cue(l->snapshot); total && total->count() > 0) {
                double p = static_cast<double>(l->elapsed.count()) / total->count();
                if (p > 1.0) p = 1.0;
                Event e;
                e.type = EventType::cue_progress;
                e.cue_id = l->cue_id;
                e.progress = p;
                e.position = l->elapsed;
                e.time = t;
                bus_.emit(e);
            }
        }
    }
    reap();
}
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[groups]"`
Expected: PASS. Also run the full suite to confirm no regression: `core\build\Debug\spectra-core-tests.exe`
Expected: all assertions pass.

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_groups.cpp
git commit -m "feat(core): timeline group emits paused-aware progress"
```

---

### Task 3: Host — `natural_durations` in the snapshot

Add a per-cue natural-duration map alongside `durations`, so the UI can cap resize at the media's real length. Only differs from `durations` when an override is active; reuses the per-file probe cache, so the second pass is cache hits.

**Files:**
- Modify: `host/src/bridge_snapshot.cpp` (add `collect_naturals`; add the map in `snapshot_json` after line 66)
- Test: `host/tests/test_bridge_snapshot.cpp` (append a `TEST_CASE`)

**Interfaces:**
- Consumes: `Engine::cue_natural_duration` (Task 1).
- Produces: snapshot JSON key `natural_durations` (object: `cue_id` -> ms), same shape as `durations`.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_bridge_snapshot.cpp`:

```cpp
TEST_CASE("snapshot carries natural durations ignoring overrides") {
    Fixture f;
    f.obs.probe_table["a.wav"] = Ms{2000};
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    a.duration_override = Ms{800};
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));

    auto j = snapshot_json(f.engine);
    REQUIRE(j["durations"]["c1"] == 800);           // effective = override
    REQUIRE(j["natural_durations"]["c1"] == 2000);  // natural ignores the override
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "snapshot carries natural durations ignoring overrides"`
Expected: FAIL — `j["natural_durations"]` is null (key absent).

- [ ] **Step 3: Add the collector and the map**

In `host/src/bridge_snapshot.cpp`, add a `collect_naturals` as a sibling of `collect_durations` (after `collect_durations` ends at line 29, before the `}  // namespace` — do not nest it inside `collect_durations`):

```cpp
void collect_naturals(spectra::Engine& e, const std::vector<spectra::Cue>& cues,
                      nlohmann::json& out) {
    for (const auto& c : cues) {
        if (auto d = e.cue_natural_duration(c.id)) out[c.id] = d->count();
        collect_naturals(e, c.children, out);
    }
}
```

In `snapshot_json`, immediately after the `durations` block (after line 66):

```cpp
    j["natural_durations"] = nlohmann::json::object();
    for (const auto& list : engine.show().lists) collect_naturals(engine, list.cues, j["natural_durations"]);
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "snapshot carries natural durations ignoring overrides"`
Expected: PASS. Then run the full suite: `host\build\Debug\spectra-host-tests.exe`
Expected: all assertions pass.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_snapshot.cpp host/tests/test_bridge_snapshot.cpp
git commit -m "feat(host): natural_durations map in the snapshot"
```

---

### Task 4: UI — pure geometry module (`timeline_geom.mjs`)

The tricky math lives in a Preact-free ES module so it can be unit-tested in node: nearest timeline-group ancestor of the selection, ms↔px conversions, offset clamp, duration clamp (with natural cap), and edge snapping. Uses `.mjs` so node imports it as an ES module (same extension the vendored `preact.mjs`/`htm.mjs` use, already served by the bridge).

**Files:**
- Create: `host/data/ui/timeline_geom.mjs`
- Test: `host/data/ui/timeline_geom.test.mjs`

**Interfaces:**
- Produces:
  - `anchoredGroup(show, selectedId) -> cue | null` — nearest ancestor with `group_mode === "timeline"`, inclusive.
  - `liveTimelineGroup(show, liveIds) -> cue | null` — first timeline group in document order whose id is in `liveIds` (playback fallback, spec §1).
  - `timelineContext(show, selectedId, liveIds) -> cue | null` — the group in context: `anchoredGroup(...) || liveTimelineGroup(...)`. Selection wins over playback.
  - `msToPx(ms, pxPerSec) -> number`
  - `pxToMs(px, pxPerSec) -> number`
  - `clampOffset(ms) -> number` — floor at 0.
  - `clampDuration(ms, natural, minMs = 100) -> number` — floor at `minMs`, cap at `natural` when non-null.
  - `snap(ms, edges, tolMs, enabled) -> number` — snap to 0 or any edge within `tolMs`.

- [ ] **Step 1: Write the failing tests**

Create `host/data/ui/timeline_geom.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { anchoredGroup, liveTimelineGroup, timelineContext, msToPx, pxToMs, clampOffset, clampDuration, snap } from "./timeline_geom.mjs";

const show = { lists: [{ id: "L", cues: [
  { id: "plain", group_mode: "none", children: [] },
  { id: "g", group_mode: "timeline", children: [
    { id: "a", group_mode: "none", children: [] },
    { id: "sub", group_mode: "timeline", children: [
      { id: "leaf", group_mode: "none", children: [] },
    ] },
  ] },
] }] };

test("anchoredGroup: child of a timeline group returns that group", () => {
  assert.equal(anchoredGroup(show, "a").id, "g");
});
test("anchoredGroup: the group itself returns itself", () => {
  assert.equal(anchoredGroup(show, "g").id, "g");
});
test("anchoredGroup: a leaf inside a nested timeline returns the nearest (subgroup)", () => {
  assert.equal(anchoredGroup(show, "leaf").id, "sub");
});
test("anchoredGroup: a plain top-level cue returns null", () => {
  assert.equal(anchoredGroup(show, "plain"), null);
});
test("anchoredGroup: no selection returns null", () => {
  assert.equal(anchoredGroup(show, ""), null);
});

test("liveTimelineGroup: first live timeline group in document order", () => {
  assert.equal(liveTimelineGroup(show, ["g"]).id, "g");
  assert.equal(liveTimelineGroup(show, ["sub"]).id, "sub");   // nested, only it is live
  assert.equal(liveTimelineGroup(show, ["g", "sub"]).id, "g"); // parent precedes child
  assert.equal(liveTimelineGroup(show, ["a"]), null);          // "a" is not a timeline group
  assert.equal(liveTimelineGroup(show, []), null);             // nothing live
});
test("timelineContext: selection wins, else live fallback", () => {
  assert.equal(timelineContext(show, "a", []).id, "g");         // selection anchor
  assert.equal(timelineContext(show, "plain", ["g"]).id, "g");  // no anchor -> live fallback
  assert.equal(timelineContext(show, "plain", []), null);       // neither
});

test("ms/px conversions round-trip", () => {
  assert.equal(msToPx(1000, 100), 100);
  assert.equal(pxToMs(100, 100), 1000);
});

test("clampOffset floors at zero", () => {
  assert.equal(clampOffset(-50), 0);
  assert.equal(clampOffset(250), 250);
});

test("clampDuration floors at min and caps at natural when present", () => {
  assert.equal(clampDuration(50, 4000), 100);      // below min
  assert.equal(clampDuration(2500, 4000), 2500);   // within range
  assert.equal(clampDuration(9000, 4000), 4000);   // capped at natural (media)
  assert.equal(clampDuration(9000, null), 9000);   // no cap (image)
});

test("snap picks the nearest edge within tolerance, else leaves the value", () => {
  assert.equal(snap(1990, [2000, 3000], 20, true), 2000);
  assert.equal(snap(1950, [2000, 3000], 20, true), 1950);
  assert.equal(snap(15, [2000], 20, true), 0);       // snaps to zero
  assert.equal(snap(1990, [2000], 20, false), 1990); // disabled
});
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `node --test host/data/ui/timeline_geom.test.mjs`
Expected: FAIL — cannot resolve `./timeline_geom.mjs` (module does not exist yet).

- [ ] **Step 3: Implement the module**

Create `host/data/ui/timeline_geom.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Pure geometry for the timeline editor: no Preact, node-testable.

// Nearest timeline-group ancestor of selectedId, inclusive. Returns the cue
// or null. Anchoring to the ancestor (not the raw selection) keeps the editor
// open when a child block is clicked (spec 3c-3 §1, H1).
export function anchoredGroup(show, selectedId) {
  if (!show || !selectedId) return null;
  for (const list of show.lists) {
    const path = [];
    const walk = (cues) => {
      for (const c of cues) {
        path.push(c);
        if (c.id === selectedId) return true;
        if (c.children && c.children.length && walk(c.children)) return true;
        path.pop();
      }
      return false;
    };
    if (walk(list.cues)) {
      for (let i = path.length - 1; i >= 0; i--)
        if (path[i].group_mode === "timeline") return path[i];
      return null;
    }
  }
  return null;
}

// First timeline group in document (pre-order) order whose id is live. The
// playback fallback for the panel context: keeps a playing group visible
// after a transport GO advances the selection past it (spec 3c-3 §1).
export function liveTimelineGroup(show, liveIds) {
  if (!show || !liveIds || !liveIds.length) return null;
  const live = new Set(liveIds);
  let found = null;
  const walk = (cues) => {
    for (const c of cues) {
      if (c.group_mode === "timeline" && live.has(c.id)) { found = c; return true; }
      if (c.children && c.children.length && walk(c.children)) return true;
    }
    return false;
  };
  for (const list of show.lists) if (walk(list.cues)) break;
  return found;
}

// The timeline group in context: the selection's nearest timeline ancestor,
// else the first live timeline group. Selection wins over playback (spec §1).
export function timelineContext(show, selectedId, liveIds) {
  return anchoredGroup(show, selectedId) || liveTimelineGroup(show, liveIds);
}

export function msToPx(ms, pxPerSec) { return (ms / 1000) * pxPerSec; }
export function pxToMs(px, pxPerSec) { return (px / pxPerSec) * 1000; }

export function clampOffset(ms) { return ms < 0 ? 0 : ms; }

// natural = ms cap (media) or null (image / no cap). minMs keeps a grabbable width.
export function clampDuration(ms, natural, minMs = 100) {
  let v = ms < minMs ? minMs : ms;
  if (natural != null && v > natural) v = natural;
  return v;
}

// Snap to 0 or the nearest edge within tolMs. edges are in ms.
export function snap(ms, edges, tolMs, enabled) {
  if (!enabled) return ms;
  let best = ms, bestD = tolMs;
  for (const e of [0, ...edges]) {
    const d = Math.abs(ms - e);
    if (d <= bestD) { best = e; bestD = d; }
  }
  return best;
}
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `node --test host/data/ui/timeline_geom.test.mjs`
Expected: PASS (all tests).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/timeline_geom.mjs host/data/ui/timeline_geom.test.mjs
git commit -m "feat(ui): pure timeline geometry module with node tests"
```

---

### Task 5: UI — bottom-panel tabs and timeline rendering

Wrap the bus panel and a new `TimelinePanel` in a tabbed bottom panel. The `Timeline` tab shows only when the selection has a timeline-group ancestor; otherwise the panel falls back to `Buses`. The panel renders a ruler, one track per direct child, a block per child (positioned by `pre_wait_ms`, width by effective duration; open-ended style when duration is null), zoom buttons, click-to-select, and an animated playhead. Drag editing is Task 6.

**Files:**
- Create: `host/data/ui/timeline.js`
- Modify: `host/data/ui/store.js` (add `naturalDurations`)
- Modify: `host/data/ui/app.js` (imports, `uiState`, `BottomPanel`, `App`, `boot`)
- Modify: `host/data/ui/strings.json` (tab labels)
- Modify: `host/data/ui/styles.css` (tabs, tracks, blocks, ruler, playhead)
- Modify: `host/tools/dev_server.py` (timeline group fixture + `natural_durations` + group progress on SSE)

**Interfaces:**
- Consumes: `timelineContext`, `msToPx` (Task 4); `store` state `show`, `playheads`, `activeListId`, `durations`, `live`.
- Produces:
  - `timeline.js` exports: `TimelinePanel({ st, zoom, setZoom })`, `timelineAvailable(st) -> bool`, `setStrings(s)`.
  - store state gains `naturalDurations` (object `cue_id` -> ms).

- [ ] **Step 1: Add `naturalDurations` to the store**

In `host/data/ui/store.js`, add to the initial state (after line 14, `durations: {}`):

```js
    naturalDurations: {},     // cue_id -> ms, intrinsic length (resize cap)
```

In `applySnapshot`, inside the `state = { ... }` block (after `durations: snap.durations,` at line 55):

```js
        naturalDurations: snap.natural_durations || {},
```

- [ ] **Step 2: Create the timeline component (render only)**

Create `host/data/ui/timeline.js`:

```js
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { timelineContext, msToPx } from "/timeline_geom.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

export function timelineAvailable(st) {
  return !!timelineContext(st.show, st.playheads[st.activeListId], Object.keys(st.live));
}

function Ruler({ pxPerSec, widthPx }) {
  const secs = Math.ceil(widthPx / pxPerSec);
  const ticks = [];
  for (let s = 0; s <= secs; s++) ticks.push(s);
  return html`<div class="tl-ruler" style=${`width:${widthPx}px`}>
    ${ticks.map((s) => html`<span class="tl-tick" style=${`left:${s * pxPerSec}px`}>${s}s</span>`)}
  </div>`;
}

function Track({ cue, st, pxPerSec }) {
  const off = cue.pre_wait_ms || 0;
  const dur = st.durations[cue.id];           // null/undefined = open-ended
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const open = dur == null;
  const resizable = !open && !isGroup;        // groups derive duration; override ignored (spec §2)
  const left = msToPx(off, pxPerSec);
  const width = open ? 40 : Math.max(6, msToPx(dur, pxPerSec));
  const sel = st.playheads[st.activeListId] === cue.id;
  const cls = ["tl-block", open ? "open" : "", sel ? "sel" : ""].join(" ");
  return html`<div class="tl-track">
    <div class=${cls} style=${`left:${left}px;width:${width}px`}
      onClick=${(e) => { e.stopPropagation(); postCmd("select", { cue_id: cue.id }); }}>
      <span class="tl-label">${cue.number} ${cue.name || ""}</span>
      ${resizable ? html`<span class="tl-handle"></span>` : null}
    </div>
  </div>`;
}

export function TimelinePanel({ st, zoom, setZoom }) {
  const group = timelineContext(st.show, st.playheads[st.activeListId], Object.keys(st.live));
  if (!group) return null;
  const children = group.children || [];
  const pxPerSec = zoom;
  const contentMs = Math.max(1000,
    ...children.map((ch) => (ch.pre_wait_ms || 0) + (st.durations[ch.id] || 1000)));
  const widthPx = msToPx(contentMs, pxPerSec) + 40;
  const live = st.live[group.id];
  const total = st.durations[group.id];       // finite total => playhead
  const playheadPx = (live && total != null) ? msToPx(live.progress * total, pxPerSec) : null;
  return html`<div class="timeline">
    <div class="tl-toolbar">
      <span class="tl-title">${group.number} · ${group.name || S.tab_timeline}</span>
      <button title=${S.tl_zoom_out} onClick=${() => setZoom(zoom / 1.5)}>−</button>
      <button title=${S.tl_zoom_in} onClick=${() => setZoom(zoom * 1.5)}>+</button>
    </div>
    <div class="tl-scroll">
      <div class="tl-canvas" style=${`width:${widthPx}px`}>
        <${Ruler} pxPerSec=${pxPerSec} widthPx=${widthPx} />
        <div class="tl-tracks">
          ${children.map((ch) => html`<${Track} cue=${ch} st=${st} pxPerSec=${pxPerSec} />`)}
        </div>
        ${playheadPx != null
          ? html`<div class="tl-playhead" style=${`left:${playheadPx}px`}></div>` : null}
      </div>
    </div>
  </div>`;
}
```

- [ ] **Step 3: Wire the tabbed bottom panel into `app.js`**

In `host/data/ui/app.js`:

Add the import after line 7 (`import { BusPanel, ... } from "/buses.js";`):

```js
import { TimelinePanel, timelineAvailable, setStrings as setTimelineStrings } from "/timeline.js";
```

Replace `uiState` (line 12) and its setter (line 13) with:

```js
const uiState = { renumberOpen: false, bottomTab: "buses", zoom: 100 };
function setRenumberOpen(v) { uiState.renumberOpen = v; draw(store.getState()); }
function setBottomTab(v) { uiState.bottomTab = v; draw(store.getState()); }
function setZoom(z) { uiState.zoom = Math.max(20, Math.min(600, z)); draw(store.getState()); }
```

Add the `BottomPanel` component just above `function App(` (line 251):

```js
function BottomPanel({ st }) {
  const canTimeline = timelineAvailable(st);
  const tab = (uiState.bottomTab === "timeline" && canTimeline) ? "timeline" : "buses";
  return html`<div class="bottom-panel">
    <div class="bottom-tabs">
      <button class=${tab === "buses" ? "active" : ""}
        onClick=${() => setBottomTab("buses")}>${S.tab_buses}</button>
      ${canTimeline ? html`<button class=${tab === "timeline" ? "active" : ""}
        onClick=${() => setBottomTab("timeline")}>${S.tab_timeline}</button>` : null}
    </div>
    ${tab === "timeline"
      ? html`<${TimelinePanel} st=${st} zoom=${uiState.zoom} setZoom=${setZoom} />`
      : html`<${BusPanel} st=${st} />`}
  </div>`;
}
```

In `App` (line 251-263), replace `<${BusPanel} st=${st} />` (line 258) with:

```js
    <${BottomPanel} st=${st} />
```

In `boot` (after `setBusStrings(S);`, line 335):

```js
  setTimelineStrings(S);
```

- [ ] **Step 4: Add strings**

In `host/data/ui/strings.json`, add these keys (keep valid JSON — insert before the closing brace, adding a comma to the previous last entry):

```json
  "tab_buses": "Buses",
  "tab_timeline": "Timeline",
  "tl_zoom_in": "Zoom in",
  "tl_zoom_out": "Zoom out"
```

- [ ] **Step 5: Add styles**

Append to `host/data/ui/styles.css`:

```css
.bottom-tabs { display: flex; gap: 2px; border-bottom: 1px solid #333; }
.bottom-tabs button { background: #222; color: #ccc; border: none; padding: 4px 12px; cursor: pointer; }
.bottom-tabs button.active { background: #333; color: #fff; }
.timeline { display: flex; flex-direction: column; }
.tl-toolbar { display: flex; align-items: center; gap: 6px; padding: 4px; }
.tl-title { flex: 1; font-weight: bold; }
.tl-scroll { overflow-x: auto; overflow-y: auto; max-height: 220px; }
.tl-canvas { position: relative; }
.tl-ruler { position: relative; height: 16px; border-bottom: 1px solid #333; }
.tl-tick { position: absolute; top: 0; font-size: 10px; color: #888; border-left: 1px solid #333; padding-left: 2px; }
.tl-track { position: relative; height: 26px; border-bottom: 1px solid #262626; }
.tl-block { position: absolute; top: 2px; height: 22px; background: #2b6cb0; border-radius: 3px;
  color: #fff; font-size: 11px; overflow: hidden; white-space: nowrap; cursor: grab; user-select: none; }
.tl-block.sel { outline: 2px solid #90cdf4; }
.tl-block.open { background: repeating-linear-gradient(45deg, #2b6cb0, #2b6cb0 6px, #24568c 6px, #24568c 12px); }
.tl-label { padding: 3px 4px; pointer-events: none; }
.tl-handle { position: absolute; right: 0; top: 0; width: 6px; height: 100%; cursor: ew-resize; background: rgba(255,255,255,0.25); }
.tl-playhead { position: absolute; top: 16px; bottom: 0; width: 2px; background: #f56565; pointer-events: none; }
```

- [ ] **Step 6: Extend `dev_server.py` for offline verification**

In `host/tools/dev_server.py`, add a timeline group to the fixture. Inside `SNAPSHOT["show"]["lists"][0]["cues"]`, append after the `c2` cue (after line 24, before the closing `]}]}`):

```python
                 ,{"id": "g1", "number": "3", "name": "Scene", "type": "group",
                  "target": "", "pre_wait_ms": 0, "post_wait_ms": 0,
                  "next_action": "do_nothing", "armed": True, "group_mode": "timeline",
                  "params": {}, "children": [
                     {"id": "g1a", "number": "3.1", "name": "Bed", "type": "audio",
                      "target": "audio/loop.wav", "pre_wait_ms": 0, "post_wait_ms": 0,
                      "next_action": "do_nothing", "armed": True, "group_mode": "none",
                      "children": [], "params": {"bus": "main", "volume": 1.0}},
                     {"id": "g1b", "number": "3.2", "name": "Hit", "type": "audio",
                      "target": "audio/loop.wav", "pre_wait_ms": 1000, "post_wait_ms": 0,
                      "next_action": "do_nothing", "armed": True, "group_mode": "none",
                      "children": [], "params": {"bus": "main", "volume": 1.0}}]}
```

In `SNAPSHOT`, preselect the timeline group so the panel renders offline (the dev server does not reflect `select` back — production `Engine::select` emits `playhead_moved`, but this stand-in does not). Change `"playheads": {"L": "c1"}` (line 25) to `"playheads": {"L": "g1"}`.

Then replace the `durations` entry (line 26) and add `natural_durations`:

```python
    "broken": ["c2"], "transport_paused": False,
    "durations": {"c1": 4000, "g1a": 3000, "g1b": 3000, "g1": 4000},
    "natural_durations": {"c1": 4000, "g1a": 3000, "g1b": 3000},
```

In the SSE loop (line 102-104), also emit progress for the group so the playhead renders offline. Replace the single `ev = {...}` with two writes per iteration:

```python
                    for cid in ("c1", "g1"):
                        ev = {"type": "cue_progress", "cue_id": cid, "list_id": "L",
                              "message": "", "progress": (i % 40) / 40.0,
                              "position": i * 100, "time": i * 100}
                        self.wfile.write(f"id: {i}\ndata: {json.dumps(ev)}\n\n".encode())
```

- [ ] **Step 7: Syntax-check the JS**

Run: `node --check host/data/ui/timeline.js && node --check host/data/ui/app.js && node --check host/data/ui/store.js`
Expected: no output (all parse).

- [ ] **Step 8: Create the CDP probe and verify rendering offline**

Create `scratchpad/tl_probe.mjs` (reuses the node CDP client pattern from sessions 16-21; node 24 has global `fetch`/`WebSocket`):

```js
// Headless-Chrome CDP probe: evaluates an expression in the page and prints the result.
// Usage: node tl_probe.mjs "<js expression returning JSON-serialisable value>"
const PORT = 9333;
const expr = process.argv[2];
const list = await (await fetch(`http://127.0.0.1:${PORT}/json`)).json();
const page = list.find((t) => t.type === "page" && t.url.includes("127.0.0.1:8765"));
const ws = new WebSocket(page.webSocketDebuggerUrl);
let id = 0; const pending = new Map();
const send = (method, params) => new Promise((res) => {
  const mid = ++id; pending.set(mid, res);
  ws.send(JSON.stringify({ id: mid, method, params }));
});
ws.onmessage = (m) => { const d = JSON.parse(m.data); if (pending.has(d.id)) { pending.get(d.id)(d); pending.delete(d.id); } };
await new Promise((r) => (ws.onopen = r));
await send("Runtime.enable", {});
// expr is an async IIFE; awaitPromise lets CDP resolve it and returnByValue
// serialises the resolved value. (Wrapping in JSON.stringify(expr) here would
// stringify the *promise* -> "{}", so serialise the resolved value in node.)
const r = await send("Runtime.evaluate",
  { expression: expr, returnByValue: true, awaitPromise: true });
const v = r.result && r.result.result && r.result.result.value;
console.log(typeof v === "string" ? v : JSON.stringify(v));
ws.close();
```

Steps to run:
1. Start the dev server: `python host/tools/dev_server.py` (leave running; port 8765). The fixture preselects the timeline group `g1`, so the Timeline tab is available at load.
2. Launch headless Chrome pointing at it: `chrome --headless=new --remote-debugging-port=9333 http://127.0.0.1:8765` (use the installed Chrome path; give it ~2s to load).
3. Click the Timeline tab and assert the tracks, block position, and playhead render:

```
node scratchpad/tl_probe.mjs "(async()=>{ [...document.querySelectorAll('.bottom-tabs button')].find(b=>b.textContent==='Timeline')?.click(); await new Promise(r=>setTimeout(r,300)); return { tabs: document.querySelectorAll('.bottom-tabs button').length, tracks: document.querySelectorAll('.tl-track').length, blockLeft: document.querySelectorAll('.tl-block')[1]?.style.left, playhead: !!document.querySelector('.tl-playhead') }; })()"
```
Expected: `{"tabs":2,"tracks":2,"blockLeft":"100px","playhead":true}` — the Timeline tab is present (group preselected), two tracks, the second child block sits at `pre_wait 1000ms × 100px/s = 100px`, and the playhead renders. (The "plain cue selected → only the Buses tab" case is covered by the OBS smoke test in Task 7, since the dev server cannot change selection.)

- [ ] **Step 9: Commit**

```bash
git add host/data/ui/timeline.js host/data/ui/store.js host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css host/tools/dev_server.py
git commit -m "feat(ui): tabbed bottom panel with timeline rendering"
```

---

### Task 6: UI — drag to move and resize

Add pointer handlers to the block: dragging the body moves the offset (`pre_wait`), dragging the right handle shortens/extends the duration (`duration_override`). Both move imperatively during the drag and commit a single `edit_cue` on release (one undo entry per gesture). Offset floors at 0; duration floors at a minimum and caps at the natural length for media (free for images, no handle for open-ended blocks). Alt disables snapping.

**Files:**
- Modify: `host/data/ui/timeline.js` (replace `Track`, add drag logic; extend imports)
- Modify: `host/tools/dev_server.py` (record the last POST; serve it for the probe)

**Interfaces:**
- Consumes: `pxToMs`, `clampOffset`, `clampDuration`, `snap` (Task 4); `postCmd` (existing); `st.naturalDurations`.
- Produces: `edit_cue` commands with `pre_wait_ms` (move) or `duration_ms` (resize).

- [ ] **Step 1: Extend the dev server to expose the last command (for the drag assertion)**

In `host/tools/dev_server.py`, add a module-level `LAST_POST = {}` near `TOKEN` (after line 8). In `do_POST`, after `cmd = json.loads(...)` (line 122), add:

```python
        global LAST_POST
        LAST_POST = cmd
```

In `do_GET`, add a branch at the top of the method (before the `/api/snapshot` check, line 91):

```python
        if self.path.startswith("/api/lastpost"):
            self._json(LAST_POST); return
```

- [ ] **Step 2: Write the drag-enabled `Track` (replace the render-only one)**

In `host/data/ui/timeline.js`, extend the geom import:

```js
import { timelineContext, msToPx, pxToMs, clampOffset, clampDuration, snap } from "/timeline_geom.mjs";
```

Replace the entire `Track` function with:

```js
// Sibling block edges (ms), excluding this cue, for snapping.
function siblingEdges(children, st, selfId) {
  const edges = [];
  for (const c of children) {
    if (c.id === selfId) continue;
    const off = c.pre_wait_ms || 0;
    edges.push(off);
    const d = st.durations[c.id];
    if (d != null) edges.push(off + d);
  }
  return edges;
}

function Track({ cue, st, pxPerSec, siblings }) {
  const off = cue.pre_wait_ms || 0;
  const dur = st.durations[cue.id];              // null = open-ended
  const natural = st.naturalDurations[cue.id];   // null = image (free) ; only meaningful when dur != null
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const open = dur == null;
  const resizable = !open && !isGroup;           // groups derive duration; override ignored (spec §2)
  const left = msToPx(off, pxPerSec);
  const width = open ? 40 : Math.max(6, msToPx(dur, pxPerSec));
  const sel = st.playheads[st.activeListId] === cue.id;
  const cls = ["tl-block", open ? "open" : "", sel ? "sel" : ""].join(" ");

  // Drag the body: move the offset. Commit pre_wait_ms on release.
  const onBodyDown = (e) => {
    if (e.target.classList.contains("tl-handle")) return;
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const startX = e.clientX;
    const el = e.currentTarget;
    const edges = siblingEdges(siblings, st, cue.id);
    let finalMs = off;
    const move = (ev) => {
      const deltaMs = pxToMs(ev.clientX - startX, pxPerSec);
      let ms = clampOffset(off + deltaMs);
      ms = snap(ms, edges, pxToMs(8, pxPerSec), !ev.altKey);
      finalMs = Math.round(ms);
      el.style.left = msToPx(finalMs, pxPerSec) + "px";
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (finalMs !== off) postCmd("edit_cue", { cue: { ...cue, pre_wait_ms: finalMs } });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  // Drag the right handle: resize (shorten/extend). Commit duration_ms on release.
  const onHandleDown = (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const startX = e.clientX;
    const el = e.currentTarget.parentElement;
    const base = dur;                              // finite (handle absent when open)
    const edges = siblingEdges(siblings, st, cue.id).map((x) => x - off);  // relative to block start
    let finalMs = base;
    const move = (ev) => {
      const deltaMs = pxToMs(ev.clientX - startX, pxPerSec);
      let ms = clampDuration(base + deltaMs, natural != null ? natural : null);
      ms = snap(ms, edges.filter((x) => x > 0), pxToMs(8, pxPerSec), !ev.altKey);
      ms = clampDuration(ms, natural != null ? natural : null);
      finalMs = Math.round(ms);
      el.style.width = Math.max(6, msToPx(finalMs, pxPerSec)) + "px";
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (finalMs !== base) postCmd("edit_cue", { cue: { ...cue, duration_ms: finalMs } });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  return html`<div class="tl-track">
    <div class=${cls} style=${`left:${left}px;width:${width}px`} onPointerDown=${onBodyDown}>
      <span class="tl-label">${cue.number} ${cue.name || ""}</span>
      ${resizable ? html`<span class="tl-handle" onPointerDown=${onHandleDown}></span>` : null}
    </div>
  </div>`;
}
```

- [ ] **Step 3: Pass siblings from `TimelinePanel` to `Track`**

In `TimelinePanel`, update the children map to pass `siblings`:

```js
          ${children.map((ch) => html`<${Track} cue=${ch} st=${st} pxPerSec=${pxPerSec} siblings=${children} />`)}
```

- [ ] **Step 4: Syntax-check**

Run: `node --check host/data/ui/timeline.js`
Expected: no output.

- [ ] **Step 5: Verify move and resize commit the right `edit_cue` (offline, CDP)**

Restart the dev server and headless Chrome (as in Task 5, Step 8). Then simulate a drag on the second child block via CDP mouse events and read `/api/lastpost`.

Each probe first clicks the Timeline tab (a fresh page load defaults to the Buses tab), then performs the pointer sequence and reads the recorded command.

Drive a body drag (move the offset by +150px = +1500ms from 1000 to ~2500, snapping disabled by not being near an edge) and check the command:

```
node scratchpad/tl_probe.mjs "(async()=>{ [...document.querySelectorAll('.bottom-tabs button')].find(b=>b.textContent==='Timeline')?.click(); await new Promise(r=>setTimeout(r,300)); const b=document.querySelectorAll('.tl-block')[1]; const r=b.getBoundingClientRect(); const opt=(x)=>({bubbles:true,cancelable:true,clientX:x,clientY:r.top+10}); b.dispatchEvent(new PointerEvent('pointerdown',opt(r.left+10))); window.dispatchEvent(new PointerEvent('pointermove',opt(r.left+160))); window.dispatchEvent(new PointerEvent('pointerup',opt(r.left+160))); await new Promise(r=>setTimeout(r,200)); return await (await fetch('/api/lastpost')).json(); })()"
```
Expected: a JSON object with `"cmd":"edit_cue"` and `cue.pre_wait_ms` ≈ `2500` (1000 + 1500; exact value depends on rounding, assert it is > 2000 and the key is `pre_wait_ms`).

Drive a resize (drag the handle left by 100px = −1000ms, from 3000 toward ~2000) and check:

```
node scratchpad/tl_probe.mjs "(async()=>{ [...document.querySelectorAll('.bottom-tabs button')].find(b=>b.textContent==='Timeline')?.click(); await new Promise(r=>setTimeout(r,300)); const b=document.querySelectorAll('.tl-block')[1]; const hnd=b.querySelector('.tl-handle'); const r=b.getBoundingClientRect(); const opt=(x)=>({bubbles:true,cancelable:true,clientX:x,clientY:r.top+10}); hnd.dispatchEvent(new PointerEvent('pointerdown',opt(r.right-3))); window.dispatchEvent(new PointerEvent('pointermove',opt(r.right-103))); window.dispatchEvent(new PointerEvent('pointerup',opt(r.right-103))); await new Promise(r=>setTimeout(r,200)); return await (await fetch('/api/lastpost')).json(); })()"
```
Expected: `"cmd":"edit_cue"` with `cue.duration_ms` ≈ `2000` and, because `natural_durations["g1b"]` is `3000`, never above `3000`.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/timeline.js host/tools/dev_server.py
git commit -m "feat(ui): drag to move offset and resize timeline blocks"
```

---

### Task 7: Smoke test in OBS

Build the plugin, install it, and drive the timeline editor against real media to confirm move, resize/restore, and the animated playhead end-to-end.

**Files:**
- Create: `docs/archive/smoke-test-timeline.md`

- [ ] **Step 1: Build the plugin (RelWithDebInfo)**

Run (from the repo root, `<repo>` = absolute repo path):

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` built.

- [ ] **Step 2: Install (OBS must be closed; archive the previous dll)**

Copy `spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (archive the existing dll to `spectra-obs.dll.<timestamp>.bak` first) and copy `host\data\` over `...\spectra-obs\data\` so the new `timeline.js`, `timeline_geom.mjs`, updated `app.js`/`store.js`/`styles.css`/`strings.json` deploy.

- [ ] **Step 3: Write the checklist**

Create `docs/archive/smoke-test-timeline.md` with these checks (mark results after running):

```markdown
# Smoke test — 3c-3 timeline editor

Prep: open a show that contains a `timeline` group with 2-3 media children
with different offsets (or build one: add a group · timeline, add audio/video
children into it, set different pre-waits). For the playhead checks, use a
group whose children are all finite (no looping child), or the group total is
indefinite and no playhead renders (H3).

- [ ] Select a plain cue (with no timeline group playing): the bottom panel shows only the Buses tab.
- [ ] Select the timeline group (or a child): a Timeline tab appears.
- [ ] Timeline tab: one track per child, blocks positioned by offset, width by duration.
- [ ] Zoom + / −: ruler and blocks scale; horizontal scroll works.
- [ ] Drag a block body: the offset changes; releasing updates the list's pre-wait; undo (Ctrl+Z) reverts it.
- [ ] Drag a block's right edge left: it shortens; the list duration updates.
- [ ] Drag the edge back right: it restores up to the media's natural length and no further.
- [ ] A looping child renders as an open-ended block with no resize handle; it can still be moved.
- [ ] Click a block: it selects that cue (inspector follows) and the Timeline tab stays.
- [ ] Play the group from its row transport (▶): selection stays on the group, the Timeline tab stays, and blocks can be dragged while it plays.
- [ ] Playhead: while the group plays, the playhead sweeps left→right; global pause freezes it; resume continues.
- [ ] GO the group from the transport: the list playhead advances to the next cue, but the Timeline tab keeps showing the still-playing group with its playhead (live fallback, spec §1).
- [ ] Editing an offset while the group plays moves the block but not the running child (expected).
```

- [ ] **Step 4: Run OBS and walk the checklist**

Launch OBS, open/build the timeline show, and record pass/fail for each item in `docs/archive/smoke-test-timeline.md`. Fix any failure (new task / debugging) before closing the slice.

- [ ] **Step 5: Commit**

```bash
git add docs/archive/smoke-test-timeline.md
git commit -m "docs: smoke-test checklist and results for 3c-3 timeline"
```

---

## Notes for the implementer

- The playhead uses `progress` (a 0..1 fraction), not `position`: the store only mirrors `progress` (`store.js`), and `progress × total` is the elapsed offset in ms.
- Group progress rides the bridge's existing per-cue SSE throttle (`bridge_events.cpp` `ProgressThrottle`, keyed by `cue_id`); no bridge change is needed.
- Emitting `cue_progress` for the group also lights the group's row progress bar in the list (`app.js` `CueRow`). That is intended, not a regression.
- Sub-groups appear as a single block and are not resizable (a group's duration is derived and its own override is ignored, `engine.cpp:314-315`); to edit inside one, select it and the timeline re-anchors to it (`anchoredGroup` is inclusive).
- The panel's context group is `timelineContext` = selection anchor, else the first live timeline group. Selection wins, so selecting a group (or a child) always shows that group; the live fallback only kicks in when the selection has no timeline ancestor — e.g. after a transport GO advances the playhead past the group. Row transport (`play_cue` = `trigger direct`) never moves the selection (`trigger` leaves `playhead_cue_id` untouched, `engine.cpp:64-79`), so previewing from a cue's row keeps it selected and editable while it plays.
