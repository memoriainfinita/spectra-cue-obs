# Audio Clip Editor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a Waveform tab to the bottom panel that shows an audio/video cue's waveform and lets the user trim in/out and set fades by dragging on it.

**Architecture:** Hand-rolled, no waveform library. A new `GET /api/media?cue=<id>` bridge route serves the cue's media bytes; the UI fetches them, decodes with `AudioContext.decodeAudioData`, downsamples to peaks in a pure module, and paints a `<canvas>`. Editing reuses the timeline's pointer-drag + `edit_cue` commit pattern. The host stays the sole playback engine; the waveform only reflects `st.live` for its playhead.

**Tech Stack:** C++17, CMake (Catch2 v3, nlohmann/json vendored), Qt (bridge transport). UI: Preact + htm (no build step, **no hooks in vendor** — canvas draws via a callback `ref`), ES modules served by the bridge. Offline UI verification: `node --test`, `node --check`, headless-Chrome CDP probe against `host/tools/dev_server.py`.

## Global Constraints

- SPDX header on every new file: `// SPDX-License-Identifier: GPL-3.0` (`#`-comment for Python).
- No product names ("QLab" etc.) in code or comments (docs may use them).
- CMake not on PATH: prefix `C:\Program Files\CMake\bin`. Use absolute paths or `-S`/`-B`.
- UI has **no Preact hooks** available (`vendor/` ships only `preact.mjs` + `htm.mjs`). Draw canvas with a callback `ref`, never `useEffect`/`useRef`.
- Pure logic modules end in `.mjs` with a sibling `.test.mjs` (`node --test`); imperative components are `.js`, checked with `node --check` and verified in the CDP probe.
- Commit after each task (frequent commits).

---

### Task 1: Peaks module (pure downsampling)

**Files:**
- Create: `host/data/ui/waveform_peaks.mjs`
- Test: `host/data/ui/waveform_peaks.test.mjs`

**Interfaces:**
- Produces: `mixdown(channels) -> Float32Array` (averages N channel arrays into mono; empty input → empty). `computePeaks(mono, buckets) -> Float32Array` of length `buckets*2`, laid out `[min0,max0,min1,max1,...]`.

- [ ] **Step 1: Write the failing test**

```javascript
// host/data/ui/waveform_peaks.test.mjs
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { mixdown, computePeaks } from "./waveform_peaks.mjs";

test("mixdown: averages channels", () => {
  const l = Float32Array.from([1, -1, 0.5]);
  const r = Float32Array.from([-1, 1, 0.5]);
  assert.deepEqual(Array.from(mixdown([l, r])), [0, 0, 0.5]);
});

test("mixdown: single channel is unchanged", () => {
  const m = Float32Array.from([0.2, -0.4]);
  assert.deepEqual(Array.from(mixdown([m])), [0.2, -0.4]);
});

test("mixdown: empty input -> empty", () => {
  assert.equal(mixdown([]).length, 0);
});

test("computePeaks: min/max per bucket", () => {
  const mono = Float32Array.from([0, 1, -1, 0.5, -0.5, 0.25]);
  const pk = computePeaks(mono, 3);            // 2 samples per bucket
  assert.deepEqual(Array.from(pk), [0, 1, -1, 0.5, -0.5, 0.25]);
});

test("computePeaks: fewer samples than buckets still yields buckets pairs", () => {
  const pk = computePeaks(Float32Array.from([0.5]), 4);
  assert.equal(pk.length, 8);
});

test("computePeaks: empty mono -> all zero pairs", () => {
  const pk = computePeaks(new Float32Array(0), 2);
  assert.deepEqual(Array.from(pk), [0, 0, 0, 0]);
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node --test host/data/ui/waveform_peaks.test.mjs`
Expected: FAIL — cannot find module `./waveform_peaks.mjs`.

- [ ] **Step 3: Write minimal implementation**

```javascript
// host/data/ui/waveform_peaks.mjs
// SPDX-License-Identifier: GPL-3.0
// Pure waveform downsampling: no Web Audio, no DOM, node-testable.

// Average N channel arrays (Float32Array-like, equal length) into one mono
// array. Empty input -> empty Float32Array.
export function mixdown(channels) {
  if (!channels || channels.length === 0) return new Float32Array(0);
  const len = channels[0].length;
  const out = new Float32Array(len);
  for (const ch of channels)
    for (let i = 0; i < len; i++) out[i] += ch[i];
  const n = channels.length;
  for (let i = 0; i < len; i++) out[i] /= n;
  return out;
}

// Downsample mono samples to `buckets` [min,max] pairs. Returns a Float32Array
// of length buckets*2: [min0,max0,min1,max1,...]. Empty buckets are [0,0].
export function computePeaks(mono, buckets) {
  const out = new Float32Array(buckets * 2);
  if (mono.length === 0 || buckets <= 0) return out;
  const per = mono.length / buckets;
  for (let b = 0; b < buckets; b++) {
    const start = Math.floor(b * per);
    const end = Math.min(mono.length, Math.floor((b + 1) * per));
    let mn = 0, mx = 0, seen = false;
    for (let i = start; i < end; i++) {
      const v = mono[i];
      if (!seen) { mn = mx = v; seen = true; }
      else { if (v < mn) mn = v; if (v > mx) mx = v; }
    }
    out[b * 2] = mn; out[b * 2 + 1] = mx;
  }
  return out;
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node --test host/data/ui/waveform_peaks.test.mjs`
Expected: PASS (6 tests).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform_peaks.mjs host/data/ui/waveform_peaks.test.mjs
git commit -m "feat(ui): pure waveform peaks module (mixdown + computePeaks)"
```

---

### Task 2: Media route + MIME (pure routing)

**Files:**
- Modify: `host/include/spectra_host/bridge_routes.h:11-12` (enum)
- Modify: `host/src/bridge_routes.cpp:19-35` (route_request), `:56-64` (mime_for)
- Test: `host/tests/test_bridge_routes.cpp`

**Interfaces:**
- Produces: `Route::api_media`, returned for `GET /api/media` with a valid `x-spectra-token` header (else `forbidden`); `mime_for` maps audio/video extensions.

- [ ] **Step 1: Write the failing test** — append to `host/tests/test_bridge_routes.cpp`:

```cpp
TEST_CASE("media route requires the header token") {
    REQUIRE(route_request(req("GET", "/api/media", {}, {{"cue", "c1"}}), "T") == Route::forbidden);
    REQUIRE(route_request(req("GET", "/api/media", {{"x-spectra-token", "T"}}, {{"cue", "c1"}}), "T")
            == Route::api_media);
}

TEST_CASE("mime types cover audio/video media") {
    REQUIRE(mime_for("loop.wav") == "audio/wav");
    REQUIRE(mime_for("track.mp3") == "audio/mpeg");
    REQUIRE(mime_for("clip.mp4") == "video/mp4");
}
```

- [ ] **Step 2: Run test to verify it fails**

Run (from repo root):
```bash
cmake -S host -B host/build && cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe
```
Expected: compile error (`Route::api_media` undeclared) or FAIL on the two new cases.

- [ ] **Step 3: Write minimal implementation**

In `bridge_routes.h:11-12`, add `api_media` to the enum:

```cpp
enum class Route { ui_static, api_cmd, api_snapshot, api_events, api_descriptors,
                   api_media, forbidden, not_found };
```

In `bridge_routes.cpp` `route_request`, add before the `if (r.path.rfind("/api/", 0) == 0)` line:

```cpp
    if (r.path == "/api/media" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_media : Route::forbidden;
```

In `bridge_routes.cpp` `mime_for`, add before the final `return`:

```cpp
    if (ext == ".wav") return "audio/wav";
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".m4a" || ext == ".aac") return "audio/mp4";
    if (ext == ".ogg") return "audio/ogg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".mp4" || ext == ".mov") return "video/mp4";
    if (ext == ".mkv") return "video/x-matroska";
    if (ext == ".webm") return "video/webm";
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe`
Expected: PASS (all cases, including the two new ones).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_routes.h host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp
git commit -m "feat(bridge): route + MIME for GET /api/media"
```

---

### Task 3: Media serving (bridge transport, cross-thread)

**Files:**
- Modify: `host/src/bridge_server.h:44-54` (declare `serve_media`, `begin_serve_media`)
- Modify: `host/src/bridge_server.cpp:99-163` (switch), add the two methods

**Interfaces:**
- Consumes: `Route::api_media` (Task 2), `mime_for` (Task 2), `http_response`.
- Produces: serves the selected cue's media bytes; 404 when the cue/target is missing or unreadable.

No unit test: this is Qt/OBS transport, not built by the host test target. It is exercised by the CDP probe (Task 8, via `dev_server`) and the smoke (Task 9). The gate here is that the plugin still **builds** and the switch is exhaustive.

- [ ] **Step 1: Declare the methods** in `bridge_server.h`, after `serve_static` (line 48):

```cpp
    void serve_media(QPointer<QTcpSocket> sock, const std::filesystem::path& path);
    void begin_serve_media(QPointer<QTcpSocket> sock, const HttpRequest& req);
```

- [ ] **Step 2: Add the switch case** in `bridge_server.cpp` `handle()`, inside the `switch`:

```cpp
    case Route::api_media:
        begin_serve_media(QPointer<QTcpSocket>(sock), req);
        return;
```

- [ ] **Step 3: Implement the two methods** in `bridge_server.cpp` (after `serve_static`, before `respond`). Add `#include <spectra/show.h>` near the other core includes if the build complains about `find_cue`:

```cpp
void BridgeServer::begin_serve_media(QPointer<QTcpSocket> sock, const HttpRequest& req) {
    auto it = req.query.find("cue");
    std::string cue_id = it != req.query.end() ? it->second : std::string();
    // The show lives on the engine thread (same hop as api_snapshot). Read the
    // target there, then serve the file back on the Qt thread.
    engine_.post([this, sock, cue_id](spectra::Engine& e) {
        std::string target;
        if (const spectra::Cue* c = e.show().find_cue(cue_id)) target = c->target;
        QMetaObject::invokeMethod(this, [this, sock, target] {
            if (!sock) return;                       // client left
            if (target.empty()) {
                sock->write(QByteArray::fromStdString(
                    http_response(404, "text/plain", "not found")));
                sock->disconnectFromHost();
                return;
            }
            serve_media(sock, std::filesystem::path(target));
        }, Qt::QueuedConnection);
    });
}

void BridgeServer::serve_media(QPointer<QTcpSocket> sock, const std::filesystem::path& path) {
    if (!sock) return;
    QFile f(QString::fromStdString(path.string()));
    if (!f.open(QIODevice::ReadOnly)) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    std::string body = f.readAll().toStdString();   // binary bytes in std::string
    sock->write(QByteArray::fromStdString(http_response(200, mime_for(path), body)));
    sock->disconnectFromHost();
}
```

- [ ] **Step 4: Build the plugin to verify it compiles** (route wired end to end). Configure once if needed (state.md "Plugin OBS" recipe), then:

Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: builds `host/build-plugin/RelWithDebInfo/spectra-obs.dll` with no errors; the `switch` in `handle()` is exhaustive (no `-Wswitch` warning for `api_media`).

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_server.h host/src/bridge_server.cpp
git commit -m "feat(bridge): serve cue media bytes for /api/media"
```

---

### Task 4: `resolveBottomTab` gains `canWaveform`

**Files:**
- Modify: `host/data/ui/layout.mjs:56-60`
- Test: `host/data/ui/layout.test.mjs`

**Interfaces:**
- Produces: `resolveBottomTab(chosen, canTimeline, canWaveform)` — honors `waveform` when `canWaveform`, falls back to `inspector` otherwise; unchanged timeline/buses/inspector behavior.

- [ ] **Step 1: Write the failing test** — append to `host/data/ui/layout.test.mjs`:

```javascript
test("resolveBottomTab: waveform honored when available, else inspector", () => {
  assert.equal(resolveBottomTab("waveform", false, true), "waveform");
  assert.equal(resolveBottomTab("waveform", false, false), "inspector");
  assert.equal(resolveBottomTab("timeline", true, false), "timeline");
  assert.equal(resolveBottomTab("buses", false, false), "buses");
  assert.equal(resolveBottomTab("inspector", false, false), "inspector");
});
```

(If `layout.test.mjs` does not already import `resolveBottomTab`, add it to the existing import from `./layout.mjs`.)

- [ ] **Step 2: Run test to verify it fails**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — `resolveBottomTab("waveform", ...)` returns `"inspector"`.

- [ ] **Step 3: Write minimal implementation** — replace `resolveBottomTab` in `layout.mjs`:

```javascript
// Qué pestaña del panel inferior mostrar. Honra la elegida; cae a "inspector"
// cuando la elegida no tiene contexto (timeline sin grupo, waveform sin media).
export function resolveBottomTab(chosen, canTimeline, canWaveform) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "waveform") return canWaveform ? "waveform" : "inspector";
  if (chosen === "buses") return "buses";
  return "inspector";
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "feat(ui): resolveBottomTab supports a waveform tab"
```

---

### Task 5: Render milestone — waveform paints for the selected media cue

**Files:**
- Create: `host/data/ui/waveform_data.js` (cache + fetch + decode)
- Create: `host/data/ui/waveform.js` (render-only component)
- Modify: `host/data/ui/app.js` (import, tab button + panel branch, `canWaveform`, boot wiring)
- Modify: `host/data/ui/strings.json`, `host/data/ui/styles.css`

**Interfaces:**
- Consumes: `mixdown`/`computePeaks` (Task 1), `resolveBottomTab` (Task 4), `findCue` (`dnd_drop.mjs`).
- Produces: `WaveformPanel({ st })`, `waveformAvailable(st)`, `setStrings(s)` (waveform.js); `requestPeaks(cueId, target) -> { status, peaks, duration }`, `setRedraw(fn)` (waveform_data.js). `status` is `"loading" | "ready" | "error"`; `duration` is file length in ms; `peaks` is the `computePeaks` array.

- [ ] **Step 1: Create `waveform_data.js`**

```javascript
// SPDX-License-Identifier: GPL-3.0
// Fetches a cue's media, decodes it, and caches its peaks. Keyed by target so
// two cues on the same file share one decode. The host stays the player; this
// only produces a static waveform. Redraw is pushed via setRedraw (setStrings
// idiom) because the decode is async and there are no Preact hooks.
import { mixdown, computePeaks } from "/waveform_peaks.mjs";

const TOKEN = window.SPECTRA_TOKEN;
const BUCKETS = 2000;
let redraw = () => {};
export function setRedraw(fn) { redraw = fn; }

let audioCtx = null;
const cache = new Map();   // target -> { status, peaks, duration }

export function requestPeaks(cueId, target) {
  const key = target || "";
  const hit = cache.get(key);
  if (hit) return hit;
  const entry = { status: "loading", peaks: null, duration: 0 };
  cache.set(key, entry);
  decode(cueId, key);
  return entry;
}

async function decode(cueId, key) {
  try {
    const res = await fetch("/api/media?cue=" + encodeURIComponent(cueId),
                            { headers: { "X-Spectra-Token": TOKEN } });
    if (!res.ok) throw new Error("media " + res.status);
    const bytes = await res.arrayBuffer();
    audioCtx = audioCtx || new (window.AudioContext || window.webkitAudioContext)();
    const audio = await audioCtx.decodeAudioData(bytes);
    const channels = [];
    for (let c = 0; c < audio.numberOfChannels; c++) channels.push(audio.getChannelData(c));
    const peaks = computePeaks(mixdown(channels), BUCKETS);
    cache.set(key, { status: "ready", peaks, duration: audio.duration * 1000 });
  } catch (e) {
    cache.set(key, { status: "error", peaks: null, duration: 0 });
  }
  redraw();
}
```

- [ ] **Step 2: Create `waveform.js` (render only)**

```javascript
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { findCue } from "/dnd_drop.mjs";
import { requestPeaks } from "/waveform_data.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// The bottom-panel tab shows for a selected audio or video leaf cue.
export function waveformAvailable(st) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  return !!cue && (cue.type === "audio" || cue.type === "video");
}

// Draw peaks to the canvas. Axis = the file (0..durationMs). The region outside
// [inMs, outMs] is dimmed. Called from a callback ref on every render.
function paint(canvas, pk, inMs, outMs) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const peaks = pk.peaks, n = peaks.length / 2, mid = hgt / 2;
  const pxPerMs = w / pk.duration;
  const inPx = inMs * pxPerMs, outPx = outMs * pxPerMs;
  for (let i = 0; i < n; i++) {
    const x = (i / n) * w;
    const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
    ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";  // dim outside
    ctx.beginPath();
    ctx.moveTo(x, mid - mx * mid);
    ctx.lineTo(x, mid - mn * mid);
    ctx.stroke();
  }
}

export function WaveformPanel({ st }) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  if (!cue) return null;
  const pk = requestPeaks(cue.id, cue.target);
  if (pk.status === "loading")
    return html`<div class="wf"><div class="wf-empty">${S.wf_loading}</div></div>`;
  if (pk.status !== "ready" || pk.duration <= 0)
    return html`<div class="wf"><div class="wf-empty">${S.wf_none}</div></div>`;
  const inMs = (cue.params && cue.params.media_in_ms) || 0;
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(pk.duration, inMs + durMs);   // clamp to the file axis
  const onCanvas = (node) => { if (node) paint(node, pk, inMs, outMs); };
  return html`<div class="wf">
    <div class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</div>
    <canvas class="wf-canvas" ref=${onCanvas}></canvas>
  </div>`;
}
```

- [ ] **Step 3: Wire into `app.js`**

Add imports near line 8-10:

```javascript
import { WaveformPanel, waveformAvailable, setStrings as setWaveformStrings } from "/waveform.js";
import { setRedraw as setWaveformRedraw } from "/waveform_data.js";
```

In `BottomPanel` (`app.js:500-521`), compute availability, pass it to `resolveBottomTab`, add the tab button and panel branch:

```javascript
function BottomPanel({ st }) {
  const canTimeline = timelineAvailable(st);
  const canWaveform = waveformAvailable(st);
  const tab = resolveBottomTab(uiState.bottomTab, canTimeline, canWaveform);
  const abSel = (uiState.abEdit && !uiState.layout.buttonsHidden) ? uiState.abSelected : null;
  return html`
    <div class="row-divider" onPointerDown=${onBottomResizeDown}></div>
    <div class="bottom-panel">
      <div class="bottom-tabs">
        <button class=${tab === "inspector" ? "active" : ""}
          onClick=${() => setBottomTab("inspector")}>${S.tab_inspector}</button>
        ${canTimeline ? html`<button class=${tab === "timeline" ? "active" : ""}
          onClick=${() => setBottomTab("timeline")}>${S.tab_timeline}</button>` : null}
        ${canWaveform ? html`<button class=${tab === "waveform" ? "active" : ""}
          onClick=${() => setBottomTab("waveform")}>${S.tab_waveform}</button>` : null}
        <button class=${tab === "buses" ? "active" : ""}
          onClick=${() => setBottomTab("buses")}>${S.tab_buses}</button>
      </div>
      ${tab === "timeline"
        ? html`<${TimelinePanel} st=${st} zoom=${uiState.zoom} setZoom=${setZoom} />`
        : tab === "waveform"
        ? html`<${WaveformPanel} st=${st} />`
        : tab === "buses"
        ? html`<${BusPanel} st=${st} />`
        : html`<${Inspector} st=${st} store=${store} abSelected=${abSel} />`}
    </div>`;
}
```

In `boot()` (`app.js:675-686`), after `setSidebarStrings(S);` add `setWaveformStrings(S);`, and after `setDropdownRedraw(...)` add:

```javascript
  setWaveformRedraw(() => draw(store.getState()));
```

- [ ] **Step 4: Add strings** to `host/data/ui/strings.json` (alongside `tab_timeline`):

```json
  "tab_waveform": "Waveform",
  "wf_loading": "Loading waveform…",
  "wf_none": "No waveform",
```

- [ ] **Step 5: Add styles** to `host/data/ui/styles.css`:

```css
.wf { display: flex; flex-direction: column; height: 100%; }
.wf-title { padding: 4px 8px; font-size: 12px; opacity: 0.8; }
.wf-canvas { flex: 1; width: 100%; min-height: 80px; background: #1a1f28; }
.wf-empty { margin: auto; opacity: 0.6; }
```

- [ ] **Step 6: Syntax-check the JS**

Run:
```bash
node --check host/data/ui/waveform_data.js && node --check host/data/ui/waveform.js && node --check host/data/ui/app.js
```
Expected: no output (all parse).

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/waveform_data.js host/data/ui/waveform.js host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): Waveform tab renders the selected cue's waveform"
```

---

### Task 6: Editing — in/out trim, fades, seek, live playhead

**Files:**
- Modify: `host/data/ui/waveform.js`

**Interfaces:**
- Consumes: `postCmd` (`api.js`), `st.durations`, `st.live`, `cue.params.media_in_ms`, `cue.fade_in`/`fade_out`.
- Produces: drag handles that commit `edit_cue`; canvas click commits `seek_cue`; playhead drawn from `st.live[cue.id].position`.

Model mirrors `timeline.js`: pointer drag with commit-on-release via `edit_cue` (one gesture, one undo). Axis is the file; `pxPerMs = canvasWidth / pk.duration`.

- [ ] **Step 1: Add `postCmd` import** to `waveform.js` (top):

```javascript
import { postCmd } from "/api.js";
```

- [ ] **Step 2: Draw the playhead** — extend `paint()` to take and draw the live position. Replace the `paint` signature and add the playhead after the peak loop:

```javascript
function paint(canvas, pk, inMs, outMs, playheadMs) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const peaks = pk.peaks, n = peaks.length / 2, mid = hgt / 2;
  const pxPerMs = w / pk.duration;
  const inPx = inMs * pxPerMs, outPx = outMs * pxPerMs;
  for (let i = 0; i < n; i++) {
    const x = (i / n) * w;
    const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
    ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";
    ctx.beginPath();
    ctx.moveTo(x, mid - mx * mid);
    ctx.lineTo(x, mid - mn * mid);
    ctx.stroke();
  }
  if (playheadMs != null) {
    const px = playheadMs * pxPerMs;
    ctx.strokeStyle = "#ffd479";
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, hgt); ctx.stroke();
  }
}
```

- [ ] **Step 3: Rewrite `WaveformPanel`** with handles, fades, seek, and the playhead. The handles are absolutely-positioned divs over the canvas (like timeline blocks); the canvas fills the panel and carries the click-to-seek:

```javascript
export function WaveformPanel({ st }) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  if (!cue) return null;
  const pk = requestPeaks(cue.id, cue.target);
  if (pk.status === "loading")
    return html`<div class="wf"><div class="wf-empty">${S.wf_loading}</div></div>`;
  if (pk.status !== "ready" || pk.duration <= 0)
    return html`<div class="wf"><div class="wf-empty">${S.wf_none}</div></div>`;

  const fileMs = pk.duration;
  const inMs = (cue.params && cue.params.media_in_ms) || 0;
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(fileMs, inMs + durMs);
  const winMs = outMs - inMs;                 // playing window on the file axis
  const fadeInMs = cue.fade_in ? cue.fade_in.duration_ms : 0;
  const fadeOutMs = cue.fade_out ? cue.fade_out.duration_ms : 0;
  const live = st.live[cue.id];
  const playheadMs = (live && live.position != null) ? inMs + live.position : null;

  const pct = (ms) => (ms / fileMs) * 100 + "%";

  // Drag helper: track pointer, map dx to ms on the file axis, commit on release.
  const drag = (e, onMove) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const track = e.currentTarget.parentElement;    // .wf-lane
    const wPx = track.getBoundingClientRect().width;
    const msPerPx = fileMs / wPx;
    const startX = e.clientX;
    let commit = null;
    const move = (ev) => { commit = onMove((ev.clientX - startX) * msPerPx); };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (commit) postCmd("edit_cue", { cue: commit });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const clampMs = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);

  // Left handle: pinned in-point. Out edge fixed -> duration compensates.
  const onIn = (e) => drag(e, (dMs) => {
    const ni = clampMs(inMs + dMs, 0, outMs - 100);
    return { ...cue, duration_ms: outMs - ni,
             params: { ...(cue.params || {}), media_in_ms: Math.round(ni) } };
  });
  // Right handle: out-point -> duration.
  const onOut = (e) => drag(e, (dMs) => {
    const no = clampMs(outMs + dMs, inMs + 100, fileMs);
    return { ...cue, duration_ms: Math.round(no - inMs) };
  });
  // Fade handles: length clamped to the playing window.
  const onFadeIn = (e) => drag(e, (dMs) => {
    const f = Math.round(clampMs(fadeInMs + dMs, 0, winMs));
    const c = { ...cue }; if (f > 0) c.fade_in = { duration_ms: f }; else delete c.fade_in;
    return c;
  });
  const onFadeOut = (e) => drag(e, (dMs) => {
    const f = Math.round(clampMs(fadeOutMs - dMs, 0, winMs));   // drag left = longer
    const c = { ...cue }; if (f > 0) c.fade_out = { duration_ms: f }; else delete c.fade_out;
    return c;
  });

  // Click/drag on the canvas: seek. Commit absolute file ms on release.
  const onSeek = (e) => {
    if (e.target.classList.contains("wf-handle")) return;
    const lane = e.currentTarget;
    const rect = lane.getBoundingClientRect();
    let ms = 0;
    const move = (ev) => {
      const x = Math.max(0, Math.min(rect.width, ev.clientX - rect.left));
      ms = (x / rect.width) * fileMs;
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: cue.id, position_ms: Math.round(ms) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const onCanvas = (node) => { if (node) paint(node, pk, inMs, outMs, playheadMs); };
  return html`<div class="wf">
    <div class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</div>
    <div class="wf-lane" onPointerDown=${onSeek}>
      <canvas class="wf-canvas" ref=${onCanvas}></canvas>
      <span class="wf-handle wf-in" style=${`left:${pct(inMs)}`} onPointerDown=${onIn}></span>
      <span class="wf-handle wf-out" style=${`left:${pct(outMs)}`} onPointerDown=${onOut}></span>
      <span class="wf-handle wf-fadein" style=${`left:${pct(inMs + fadeInMs)}`} onPointerDown=${onFadeIn}></span>
      <span class="wf-handle wf-fadeout" style=${`left:${pct(outMs - fadeOutMs)}`} onPointerDown=${onFadeOut}></span>
    </div>
  </div>`;
}
```

- [ ] **Step 4: Add handle styles** to `host/data/ui/styles.css`:

```css
.wf-lane { position: relative; flex: 1; }
.wf-lane .wf-canvas { position: absolute; inset: 0; height: 100%; }
.wf-handle { position: absolute; width: 10px; top: 0; bottom: 0; margin-left: -5px;
  cursor: ew-resize; z-index: 2; }
.wf-in, .wf-out { background: rgba(127,176,255,0.5); }
.wf-fadein, .wf-fadeout { top: 0; bottom: 60%; background: rgba(255,212,121,0.6); }
```

(Replace the earlier `.wf-canvas { flex: 1; ... }` rule from Task 5 with the `.wf-lane` layout above; keep `background`/`min-height` on `.wf-canvas`.)

- [ ] **Step 5: Syntax-check**

Run: `node --check host/data/ui/waveform.js`
Expected: no output.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/waveform.js host/data/ui/styles.css
git commit -m "feat(ui): waveform trim, fades, seek and live playhead"
```

---

### Task 7: dev_server serves a media fixture

**Files:**
- Modify: `host/tools/dev_server.py`

**Interfaces:**
- Produces: `GET /api/media?cue=<id>` returns a small in-memory WAV so the probe (Task 8) can fetch + decode. The default fixture (`c1` audio, already selectable via `select`) is unchanged for existing probes.

- [ ] **Step 1: Generate a fixture WAV once at import.** Near the top of `dev_server.py` (after the imports), add:

```python
import io, wave, struct, math

def _fixture_wav(ms=500, hz=8000, freq=220):
    n = int(hz * ms / 1000)
    buf = io.BytesIO()
    w = wave.open(buf, "wb")
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(hz)
    w.writeframes(b"".join(
        struct.pack("<h", int(0.6 * 32767 * math.sin(2 * math.pi * freq * i / hz)))
        for i in range(n)))
    w.close()
    return buf.getvalue()

FIXTURE_WAV = _fixture_wav()
```

- [ ] **Step 2: Serve it in `do_GET`.** Add before the `/api/snapshot` branch:

```python
        if self.path.startswith("/api/media"):
            self.send_response(200)
            self.send_header("Content-Type", "audio/wav")
            self.send_header("Content-Length", str(len(FIXTURE_WAV)))
            self.end_headers()
            self.wfile.write(FIXTURE_WAV)
            return
```

- [ ] **Step 3: Manual smoke of the server**

Run:
```bash
python host/tools/dev_server.py &
sleep 1
curl -s -o /dev/null -w "%{http_code} %{content_type}\n" "http://127.0.0.1:8765/api/media?cue=c1"
kill %1
```
Expected: `200 audio/wav`.

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(ui): dev_server serves a WAV fixture at /api/media"
```

---

### Task 8: CDP probe

**Files:**
- Create: `host/tools/debug/probe_waveform.py`

**Interfaces:**
- Consumes: everything above, via `dev_server` + headless Chrome.

Model the probe on `tools/debug/probe_active_cues.py` (own dev_server, CDP over `:9222`, `--window-size 1400,1400`). Apply the session-28 traps: read `Runtime.evaluate` values from `msg.result.result.value` with `awaitPromise:true, returnByValue:true`; `Page.navigate` fresh before each drag gesture. **Scope limit:** the probe runs in Chrome headless (which has `AudioContext`/`decodeAudioData`), so it validates trim/fade/seek logic and rendering, not OBS-CEF codec support — that is Task 9.

- [ ] **Step 1: Write the probe.** Assertions:
  1. `select` `c1` (audio) → a `Waveform` tab button exists in `.bottom-tabs`; `select` `g1` (group) → no `Waveform` tab.
  2. Click the Waveform tab → after the fetch/decode resolves (poll until `.wf-canvas` exists), `.wf-canvas` is present and the four `.wf-handle` elements render.
  3. Drag `.wf-in` right by ~100px → `GET /api/lastpost` shows `edit_cue` with `cue.params.media_in_ms > 0`.
  4. Drag `.wf-out` left → `edit_cue` with a smaller `cue.duration_ms`.
  5. Drag `.wf-fadein` right → `edit_cue` with `cue.fade_in.duration_ms > 0`.
  6. Click at ~mid-canvas on `.wf-lane` → `seek_cue` with `position_ms > 0`.
  7. `select` `g1` (group) → no `Waveform` tab button. (The "no waveform" error path needs a broken/silent target and is left to the smoke, Task 9 step 4.)
  8. No page errors (collect `Runtime.exceptionThrown`, assert none).

- [ ] **Step 2: Run the probe**

Run: `python host/tools/debug/probe_waveform.py`
Expected: `PASS` with all assertions; exit 0. (It starts its own dev_server and headless Chrome; kill orphans by CommandLine if a run aborts.)

- [ ] **Step 3: Commit**

```bash
git add host/tools/debug/probe_waveform.py
git commit -m "test(ui): CDP probe for the waveform editor"
```

---

### Task 9: Deploy + smoke

**Files:** none (deploy only).

- [ ] **Step 1: Full offline suite green**

Run:
```bash
node --test host/data/ui/waveform_peaks.test.mjs host/data/ui/layout.test.mjs
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe
python host/tools/debug/probe_waveform.py
```
Expected: node PASS, host tests PASS, probe PASS.

- [ ] **Step 2: Build the plugin** (media route is in the dll)

Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` built.

- [ ] **Step 3: Deploy.** Close OBS (dll is locked while running). Back up the installed dll (`spectra-obs.dll.<timestamp>.bak`), copy the new dll to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\`, and copy the changed UI files to `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`: `waveform_peaks.mjs`, `waveform_data.js`, `waveform.js`, `layout.mjs`, `app.js`, `strings.json`, `styles.css`. Relaunch OBS (Steam).

- [ ] **Step 4: User smoke.** Select an audio cue → Waveform tab appears and paints the real clip (confirms CEF `decodeAudioData`). Drag in/out and both fade handles → values persist (reselect the cue; the handles hold). GO the cue → the playhead tracks across the waveform. Select a group → no Waveform tab. Select a video with an audio track → waveform paints; a silent video → "No waveform".

- [ ] **Step 5: Record the session** in `state.md` (mark the editor TODO done for this slice; add the six Deferred items as their own TODO lines) and commit.

---

## Deferred (add as TODO lines in state.md at Task 9)

1. Zoom + scroll on the waveform.
2. Loop start / release points on the waveform.
3. Volume/stereo automation keypoints (full Reaper-style editor).
4. Video thumbnails.
5. Stereo L/R waveform (two stacked tracks).
6. Precompute peaks at import (only if waveforms are wanted in the library or cue-list rows).
