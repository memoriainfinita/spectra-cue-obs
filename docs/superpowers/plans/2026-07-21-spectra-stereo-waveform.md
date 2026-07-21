# Stereo/Multichannel Waveform Toggle — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a global, persisted toggle to the Waveform panel that switches between the current mono view (all channels mixed) and a per-channel view (one stacked lane per channel, generalized to N channels).

**Architecture:** UI-only. `waveform_data.js` computes per-channel peaks alongside the mono mix; `layout.mjs` carries a `waveformStereo` flag persisted in localStorage; `waveform.js` paints N stacked bands on the single existing canvas (overlays stay full-height); `app.js` passes the flag + toggle handler as props to `WaveformPanel` (same pattern as `zoom`/`setZoom` for the timeline). No C++, no model change, no dirty flag.

**Tech Stack:** Preact + htm (manual `draw()` render model), Web Audio `decodeAudioData`, Python `http.server` dev_server, Chrome-headless CDP probe.

## Global Constraints

- No product names in code comments (spectra convention; docs may name QLab etc.).
- No emojis anywhere, including generated files.
- Pure modules (`.mjs`) stay DOM-free and node-testable; UI glue (`.js`) is verified by the CDP probe.
- Deploy is UI-only: copy changed `host/data/ui/**` + `host/tools/dev_server.py` is dev-only. Do NOT recompile the dll.
- SPDX header `// SPDX-License-Identifier: GPL-3.0` on every new source file.
- Native `<select>` is banned in the CEF (corrupts Preact commit, session 33); this feature uses a plain button toggle, no select.

---

### Task 1: `channelBands` pure helper (band geometry)

**Files:**
- Modify: `host/data/ui/waveform_peaks.mjs`
- Test: `host/data/ui/waveform_peaks.test.mjs`

**Interfaces:**
- Consumes: nothing.
- Produces: `channelBands(height, n) -> [{ mid, half }, ...]` — splits a canvas height into `n` equal stacked bands, top-to-bottom. `mid` = vertical center of band i; `half` = half-height (amplitude scale). Returns `[]` for `n <= 0` or `height <= 0`. For `n === 1` yields `[{ mid: height/2, half: height/2 }]` (identical to today's mono geometry).

- [ ] **Step 1: Write the failing test**

Append to `host/data/ui/waveform_peaks.test.mjs`:

```javascript
import { mixdown, computePeaks, channelBands } from "./waveform_peaks.mjs";

test("channelBands: single band spans full height (mono geometry)", () => {
  assert.deepEqual(channelBands(200, 1), [{ mid: 100, half: 100 }]);
});

test("channelBands: two stacked bands split the height", () => {
  assert.deepEqual(channelBands(200, 2), [
    { mid: 50, half: 50 },
    { mid: 150, half: 50 },
  ]);
});

test("channelBands: n<=0 or height<=0 -> empty", () => {
  assert.deepEqual(channelBands(200, 0), []);
  assert.deepEqual(channelBands(0, 2), []);
});
```

(The existing `import { mixdown, computePeaks } from "./waveform_peaks.mjs";` line at the top must be replaced by the new one above, or add `channelBands` to it — do not leave two import lines for the same module.)

- [ ] **Step 2: Run test to verify it fails**

Run: `node --test host/data/ui/waveform_peaks.test.mjs`
Expected: FAIL — `channelBands is not a function` (or `undefined`).

- [ ] **Step 3: Write minimal implementation**

Append to `host/data/ui/waveform_peaks.mjs`:

```javascript
// Split a canvas height into `n` equal stacked bands (top-to-bottom). Each band
// carries its vertical center `mid` and half-height `half` (amplitude scale).
// n===1 reproduces the mono geometry (mid=height/2, half=height/2).
export function channelBands(height, n) {
  const out = [];
  if (n <= 0 || height <= 0) return out;
  const bandH = height / n;
  for (let i = 0; i < n; i++) out.push({ mid: bandH * i + bandH / 2, half: bandH / 2 });
  return out;
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node --test host/data/ui/waveform_peaks.test.mjs`
Expected: PASS (all tests, old + new).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform_peaks.mjs host/data/ui/waveform_peaks.test.mjs
git commit -m "feat(ui): channelBands pure helper for stacked waveform lanes"
```

---

### Task 2: `waveformStereo` layout flag

**Files:**
- Modify: `host/data/ui/layout.mjs`
- Test: `host/data/ui/layout.test.mjs`

**Interfaces:**
- Consumes: nothing.
- Produces: `LAYOUT_DEFAULTS.waveformStereo === false`; `parseLayout(raw).waveformStereo` (boolean, `=== true` coercion); `serializeLayout(l)` includes `waveformStereo`.

- [ ] **Step 1: Write the failing test**

Add to `host/data/ui/layout.test.mjs`, and FIX the existing round-trip literal (it deep-equals a full object; the new key must be present or `deepEqual` breaks):

```javascript
test("layout carries waveformStereo, default false", () => {
  assert.equal(parseLayout(null).waveformStereo, false);
  const l = parseLayout(JSON.stringify({ waveformStereo: true }));
  assert.equal(l.waveformStereo, true);
});
```

Replace the existing `serializeLayout round-trips through parseLayout` test's literal with one that includes the new key:

```javascript
test("serializeLayout round-trips through parseLayout", () => {
  const l = { bottomHeight: 300, bottomHidden: false, buttonsWidth: 360, buttonsHidden: false,
              sidebarWidth: 240, sidebarHidden: false, waveformStereo: true };
  assert.deepEqual(parseLayout(serializeLayout(l)), l);
});
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — `waveformStereo` is `undefined` (new test) and the round-trip `deepEqual` mismatch.

- [ ] **Step 3: Write minimal implementation**

In `host/data/ui/layout.mjs`:

Add to `LAYOUT_DEFAULTS` (after `sidebarWidth: 240, sidebarHidden: false,`):

```javascript
  waveformStereo: false,
```

Add to the object returned by `parseLayout` (after `sidebarHidden: o.sidebarHidden === true,`):

```javascript
    waveformStereo: o.waveformStereo === true,
```

Add to the object serialized by `serializeLayout` (after `sidebarWidth: l.sidebarWidth, sidebarHidden: l.sidebarHidden,`):

```javascript
    waveformStereo: l.waveformStereo,
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS (all tests, including the unchanged `parseLayout(null)` deepEqual against `LAYOUT_DEFAULTS`, which now both carry `waveformStereo: false`).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "feat(ui): persist waveformStereo layout flag"
```

---

### Task 3: Per-channel peaks in `waveform_data.js`

**Files:**
- Modify: `host/data/ui/waveform_data.js`

**Interfaces:**
- Consumes: `computePeaks`, `mixdown` from `waveform_peaks.mjs` (already imported).
- Produces: the cache entry gains `channelPeaks` (array of `Float32Array`, one per real channel) and `channels` (integer count). `requestPeaks(cueId, target)` returns `{ status, peaks, channelPeaks, channels, duration }`. Loading/error entries carry `channelPeaks: null, channels: 0`.

No node test (this module uses `fetch`/Web Audio; it is not node-testable — same as when it was first built). Verified by the CDP probe in Task 7.

- [ ] **Step 1: Initialize the new fields on the loading entry**

In `requestPeaks`, replace:

```javascript
  const entry = { status: "loading", peaks: null, duration: 0 };
```

with:

```javascript
  const entry = { status: "loading", peaks: null, channelPeaks: null, channels: 0, duration: 0 };
```

- [ ] **Step 2: Compute and cache per-channel peaks on decode**

In `decode`, replace:

```javascript
    const peaks = computePeaks(mixdown(channels), BUCKETS);
    cache.set(key, { status: "ready", peaks, duration: audio.duration * 1000 });
```

with:

```javascript
    const peaks = computePeaks(mixdown(channels), BUCKETS);
    const channelPeaks = channels.map((ch) => computePeaks(ch, BUCKETS));
    cache.set(key, { status: "ready", peaks, channelPeaks,
                     channels: channels.length, duration: audio.duration * 1000 });
```

And in the `catch`, replace:

```javascript
    cache.set(key, { status: "error", peaks: null, duration: 0 });
```

with:

```javascript
    cache.set(key, { status: "error", peaks: null, channelPeaks: null, channels: 0, duration: 0 });
```

- [ ] **Step 3: Sanity-check the module parses**

Run: `node --check host/data/ui/waveform_data.js`
Expected: no output (valid syntax). (Full behavior is exercised by Task 7's probe.)

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/waveform_data.js
git commit -m "feat(ui): cache per-channel waveform peaks alongside the mono mix"
```

---

### Task 4: Split rendering + header toggle in `waveform.js`

**Files:**
- Modify: `host/data/ui/waveform.js`

**Interfaces:**
- Consumes: `channelBands` from `waveform_peaks.mjs`; cache entry fields `channelPeaks`/`channels` from Task 3; `waveformStereo` value passed as the `stereo` prop and a `onToggleStereo` callback (wired in Task 5).
- Produces: `WaveformPanel({ st, stereo, onToggleStereo })`. The canvas exposes `dataset.view` (`"mono"` | `"split"`) and `dataset.channels` (the file's real channel count) for probe inspection.

Verified by the CDP probe in Task 7 (canvas content is not DOM-inspectable; the geometry itself is covered by Task 1's `channelBands` tests).

- [ ] **Step 1: Import `channelBands`**

Replace:

```javascript
import { findCue } from "/dnd_drop.mjs";
```

with (add the peaks import right after it):

```javascript
import { findCue } from "/dnd_drop.mjs";
import { channelBands } from "/waveform_peaks.mjs";
```

- [ ] **Step 2: Rewrite `paint` to draw N bands + expose dataset**

Replace the whole `paint` function (currently `function paint(canvas, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs, curveIn, curveOut) { ... }`) with:

```javascript
// Draw peaks to the canvas. Axis = the file (0..durationMs). In split mode
// (stereo && >=2 channels) one stacked band per channel is drawn; otherwise a
// single mono band. The region outside [inMs, outMs] is dimmed. The fade
// envelope and playhead are stroked full-height over the stack. Called from a
// callback ref on every render.
function paint(canvas, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs, curveIn, curveOut, split) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const pxPerMs = w / pk.duration;
  const inPx = inMs * pxPerMs, outPx = outMs * pxPerMs;
  const useSplit = split && pk.channels >= 2 && pk.channelPeaks;
  const lanes = useSplit ? pk.channelPeaks : [pk.peaks];
  const bands = channelBands(hgt, lanes.length);
  for (let li = 0; li < lanes.length; li++) {
    const peaks = lanes[li], n = peaks.length / 2;
    const mid = bands[li].mid, half = bands[li].half;
    for (let i = 0; i < n; i++) {
      const x = (i / n) * w;
      const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
      ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";
      ctx.beginPath();
      ctx.moveTo(x, mid - mx * half);
      ctx.lineTo(x, mid - mn * half);
      ctx.stroke();
    }
    if (useSplit && li < lanes.length - 1) {   // thin separator between channels
      ctx.strokeStyle = "#2a323e";
      ctx.beginPath(); ctx.moveTo(0, mid + half); ctx.lineTo(w, mid + half); ctx.stroke();
    }
  }
  const env = envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                               fileMs: pk.duration, width: w, height: hgt });
  if (env.length > 1 && (fadeInMs > 0 || fadeOutMs > 0)) {
    ctx.strokeStyle = ENV_COLOR;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(env[0][0], env[0][1]);
    for (let i = 1; i < env.length; i++) ctx.lineTo(env[i][0], env[i][1]);
    ctx.stroke();
    ctx.lineWidth = 1;
    canvas.dataset.hasEnvelope = "1";
  } else {
    canvas.dataset.hasEnvelope = "0";
  }
  if (playheadMs != null) {
    const px = playheadMs * pxPerMs;
    ctx.strokeStyle = "#ffd479";
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, hgt); ctx.stroke();
  }
  canvas.dataset.view = useSplit ? "split" : "mono";
  canvas.dataset.channels = String(pk.channels);
}
```

- [ ] **Step 3: Accept the new props and pass `split` to `paint`; add the header toggle**

Change the signature:

```javascript
export function WaveformPanel({ st }) {
```

to:

```javascript
export function WaveformPanel({ st, stereo, onToggleStereo }) {
```

Update the `onCanvas` ref (currently passes 9 args) to forward `stereo`:

```javascript
  const onCanvas = (node) => {
    if (node) paint(node, pk, inMs, outMs, playheadMs, fadeInMs, fadeOutMs,
                    cue.fade_in?.curve, cue.fade_out?.curve, stereo);
  };
```

Replace the `wf-title` line in the returned template:

```javascript
    <div class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</div>
```

with a header row carrying the title and the toggle (disabled for mono files):

```javascript
    <div class="wf-head">
      <span class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</span>
      <button class=${"wf-toggle " + (stereo ? "on" : "off")}
        disabled=${pk.channels < 2}
        onClick=${onToggleStereo}>${stereo ? S.wf_channels : S.wf_mono}</button>
    </div>
```

- [ ] **Step 4: Sanity-check the module parses**

Run: `node --check host/data/ui/waveform.js`
Expected: no output (valid syntax).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform.js
git commit -m "feat(ui): stacked per-channel waveform bands + panel toggle"
```

---

### Task 5: Wire the prop from `app.js` + strings + CSS

**Files:**
- Modify: `host/data/ui/app.js:582` (the `WaveformPanel` mount) and add a toggle helper near the other UI setters
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css`

**Interfaces:**
- Consumes: `WaveformPanel({ st, stereo, onToggleStereo })` from Task 4; `setLayout(patch, persist)` (app.js:34, already calls `draw()`); `uiState.layout.waveformStereo` from Task 2.
- Produces: nothing downstream.

Verified by the CDP probe in Task 7.

- [ ] **Step 1: Add the toggle helper**

In `host/data/ui/app.js`, immediately after the `setLayout` function (ends line 38), add:

```javascript
function toggleWaveformStereo() {
  setLayout({ waveformStereo: !uiState.layout.waveformStereo }, true);
}
```

- [ ] **Step 2: Pass the props at the mount**

Replace (app.js:582):

```javascript
        ? html`<${WaveformPanel} st=${st} />`
```

with:

```javascript
        ? html`<${WaveformPanel} st=${st} stereo=${uiState.layout.waveformStereo}
            onToggleStereo=${toggleWaveformStereo} />`
```

- [ ] **Step 3: Add strings**

In `host/data/ui/strings.json`, after the `"wf_none"` entry, add:

```json
  "wf_mono": "Mono",
  "wf_channels": "Channels",
```

(Ensure the preceding line keeps its trailing comma and JSON stays valid.)

- [ ] **Step 4: Add CSS**

In `host/data/ui/styles.css`, replace the `.wf-title` rule:

```css
.wf-title { padding: 4px 8px; font-size: 12px; opacity: 0.8; }
```

with a header row + toggle button styling:

```css
.wf-head { display: flex; align-items: center; justify-content: space-between; padding: 2px 8px; }
.wf-title { font-size: 12px; opacity: 0.8; }
.wf-toggle { font-size: 11px; padding: 1px 8px; border-radius: 3px; cursor: pointer;
  border: 1px solid #3a4353; background: #262c36; color: #cdd3dd; }
.wf-toggle.on { background: #35507a; border-color: #4a6ea0; color: #eaf1fb; }
.wf-toggle:disabled { opacity: 0.4; cursor: default; }
```

- [ ] **Step 5: Validate JSON + commit**

Run: `node -e "JSON.parse(require('fs').readFileSync('host/data/ui/strings.json','utf8')); console.log('ok')"`
Expected: `ok`

```bash
git add host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): wire waveform stereo toggle prop + strings + styles"
```

---

### Task 6: Stereo fixture in `dev_server.py`

**Files:**
- Modify: `host/tools/dev_server.py:12-23` (the `_fixture_wav` generator)

**Interfaces:**
- Consumes: nothing.
- Produces: `FIXTURE_WAV` is now a 2-channel WAV (distinct signal per channel), same 500 ms duration, served for all `/api/media`.

- [ ] **Step 1: Make the fixture stereo**

Replace `_fixture_wav` (lines 12-21) with:

```python
def _fixture_wav(ms=500, hz=8000, freq=220):
    n = int(hz * ms / 1000)
    buf = io.BytesIO()
    w = wave.open(buf, "wb")
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(hz)
    frames = bytearray()
    for i in range(n):
        # Left: base tone. Right: octave up at half amplitude, so the two lanes
        # are visibly different in split view.
        left = int(0.6 * 32767 * math.sin(2 * math.pi * freq * i / hz))
        right = int(0.3 * 32767 * math.sin(2 * math.pi * freq * 2 * i / hz))
        frames += struct.pack("<hh", left, right)
    w.writeframes(bytes(frames))
    w.close()
    return buf.getvalue()
```

- [ ] **Step 2: Verify the fixture decodes to 2 channels**

Run:

```bash
python -c "import io,wave; from host.tools.dev_server import FIXTURE_WAV; w=wave.open(io.BytesIO(FIXTURE_WAV)); print(w.getnchannels(), w.getframerate(), w.getnframes())"
```

(If the import path fails from the repo root, run instead:
`cd host/tools && python -c "import io,wave,dev_server; w=wave.open(io.BytesIO(dev_server.FIXTURE_WAV)); print(w.getnchannels(), w.getframerate(), w.getnframes())"`)
Expected: `2 8000 4000`

- [ ] **Step 3: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(ui): make dev_server media fixture stereo"
```

---

### Task 7: CDP probe + regressions

**Files:**
- Create: `tools/debug/probe_stereo_waveform.py`

**Interfaces:**
- Consumes: the running dev_server (`/api/media` stereo fixture, Task 6), the split render + dataset (Task 4), the toggle wiring (Task 5).
- Produces: a PASS/FAIL probe.

- [ ] **Step 1: Write the probe**

Create `tools/debug/probe_stereo_waveform.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# CDP probe (offline, dev_server) del toggle mono/canales del panel de onda:
#   - select c1 (audio), waveformStereo=false -> canvas.dataset.view == "mono",
#     dataset.channels == "2" (el fixture del dev_server es estereo)
#   - clic en .wf-toggle -> repaint con dataset.view == "split", channels == "2"
#   - el boton .wf-toggle existe y no esta deshabilitado (channels >= 2)
#   - sin errores de pagina
# Arranca su propio dev_server (fixture estereo) y Chrome headless. Perfil y
# puerto propios para no chocar con probe_waveform.
import json, subprocess, time, urllib.request, socket, os, sys
import websocket

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))   # tools/debug -> repo root
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
URL = "http://127.0.0.1:8765/"
PORT = 9341
PROFILE = os.path.join(HERE, "cdp_profile_stereo")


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
    r = send(ws, "Runtime.evaluate", {
        "expression": expr, "awaitPromise": True, "returnByValue": True})
    res = r.get("result", {})
    if "exceptionDetails" in res:
        return {"__exc": res["exceptionDetails"].get("text")}
    return res.get("result", {}).get("value")


def post(cmd):
    urllib.request.urlopen(urllib.request.Request(
        "http://127.0.0.1:8765/api/cmd", data=json.dumps(cmd).encode(),
        headers={"Content-Type": "application/json"}))


def boot(ws, stereo):
    # Set the layout flag in localStorage, select c1 server-side, then load a
    # fresh page so the snapshot carries the selection and the app reads the flag.
    post({"cmd": "select", "cue_id": "c1"})
    ev(ws, f"localStorage.setItem('spectra.layout', JSON.stringify({{waveformStereo:{str(stereo).lower()}}}))")
    send(ws, "Page.reload", {"ignoreCache": True})
    for _ in range(80):
        if ev(ws, "!!document.querySelector('.cuelist tbody tr')"):
            break
        time.sleep(0.1)
    ev(ws, "window.__errs = []; window.addEventListener('error', e => window.__errs.push(String(e.message)));")


def open_wf(ws):
    ev(ws, "[...document.querySelectorAll('.bottom-tabs button')]"
           ".find(b => b.textContent.trim() === 'Waveform').click()")
    for _ in range(80):
        if ev(ws, "document.querySelector('.wf-canvas') && "
                  "document.querySelector('.wf-canvas').dataset.channels === '2'"):
            break
        time.sleep(0.1)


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
        send(ws, "Runtime.enable")
        send(ws, "Page.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})

        out = {}
        errs = []

        # Phase 1: mono view (flag false) over a stereo file.
        boot(ws, False)
        open_wf(ws)
        out["view_mono"] = ev(ws, "document.querySelector('.wf-canvas').dataset.view")
        out["channels_mono"] = ev(ws, "document.querySelector('.wf-canvas').dataset.channels")
        out["toggle_present"] = ev(ws, "!!document.querySelector('.wf-toggle')")
        out["toggle_enabled"] = ev(ws, "!document.querySelector('.wf-toggle').disabled")
        errs += ev(ws, "window.__errs") or []

        # Phase 2: click the toggle -> split view repaints.
        ev(ws, "document.querySelector('.wf-toggle').click()")
        for _ in range(80):
            if ev(ws, "document.querySelector('.wf-canvas').dataset.view") == "split":
                break
            time.sleep(0.1)
        out["view_split"] = ev(ws, "document.querySelector('.wf-canvas').dataset.view")
        out["channels_split"] = ev(ws, "document.querySelector('.wf-canvas').dataset.channels")
        errs += ev(ws, "window.__errs") or []

        out["errors"] = errs
        out["PASS"] = (
            out["view_mono"] == "mono"
            and out["channels_mono"] == "2"
            and out["toggle_present"] is True
            and out["toggle_enabled"] is True
            and out["view_split"] == "split"
            and out["channels_split"] == "2"
            and not errs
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

- [ ] **Step 2: Run the new probe**

Run: `python tools/debug/probe_stereo_waveform.py`
Expected: JSON with `"PASS": true`.

- [ ] **Step 3: Run regressions (stereo fixture must not break the mono probes)**

Run: `python tools/debug/probe_waveform.py`
Expected: `"PASS": true` (duration ~500 ms, 4 handles, drags/seek unchanged — mono view is default).

Run: `python tools/debug/probe_fade_curve.py`
Expected: `"PASS": true` (mono view; envelope unaffected).

- [ ] **Step 4: Run the full node suite**

Run: `node --test host/data/ui/*.test.mjs`
Expected: all pass.

- [ ] **Step 5: Commit**

```bash
git add tools/debug/probe_stereo_waveform.py
git commit -m "test(ui): CDP probe for stereo/mono waveform toggle"
```

---

### Task 8: Deploy + smoke

**Files:**
- Copy (deploy only, no repo change): `waveform_peaks.mjs`, `waveform_data.js`, `layout.mjs`, `waveform.js`, `app.js`, `strings.json`, `styles.css` to the installed plugin.

No dll recompile (all changes are static UI served by path via `bridge_routes.cpp:resolve_static`). `dev_server.py` is dev-only and is NOT deployed.

- [ ] **Step 1: Copy the changed UI files to the installed plugin**

The installed UI lives at `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`. Copy the 7 changed files there (close OBS first only if a file is locked — UI files are not, but OBS caches; force a fresh reload). PowerShell:

```powershell
$dst = "$env:ProgramData\obs-studio\plugins\spectra-obs\data\ui"
$src = "host\data\ui"
foreach ($f in "waveform_peaks.mjs","waveform_data.js","layout.mjs","waveform.js","app.js","strings.json","styles.css") {
  Copy-Item "$src\$f" "$dst\$f" -Force
}
```

- [ ] **Step 2: Relaunch OBS and smoke**

Relaunch OBS (Steam). Ask the user to: select an audio (or video) cue, open the Waveform tab, confirm the Mono/Channels toggle, switch to Channels and see the stacked per-channel lanes, switch back to Mono, and (if a stereo file) confirm the two lanes differ; confirm the toggle is disabled/greyed for a mono file. Also confirm the choice persists after closing/reopening the panel.

- [ ] **Step 3: Update state.md + commit**

Add a History entry for the session and mark diferido nº5 done in the audio-editor TODO. Commit:

```bash
git add state.md
git commit -m "docs: record stereo waveform session"
```

---

## Self-Review

**Spec coverage:**
- A (per-channel peaks) → Task 3.
- B (layout flag + wiring) → Task 2 (flag) + Task 5 (prop from BottomPanel; `setLayout` redraw noted).
- C (split render, single canvas, full-height overlays, separators) → Task 4 (+ Task 1 geometry).
- D (header toggle, disabled on mono, only when ready) → Task 4 (button, `disabled=${pk.channels < 2}`, header only in the ready branch).
- E (strings) → Task 5.
- F (stereo fixture, probe, regressions) → Task 6 + Task 7 (probe_waveform + probe_fade_curve regressions).
- G (deploy UI-only) → Task 8.

**Placeholder scan:** no TBD/TODO/"handle edge cases"; every code step shows full code.

**Type consistency:** `channelBands(height, n) -> [{mid, half}]` defined Task 1, consumed Task 4 (`bands[li].mid`/`.half`). Cache fields `channelPeaks`/`channels` defined Task 3, consumed Task 4 (`pk.channelPeaks`, `pk.channels`). Prop names `stereo`/`onToggleStereo` defined Task 4, supplied Task 5. Strings `wf_mono`/`wf_channels` defined Task 5, used Task 4 (`S.wf_mono`/`S.wf_channels`) — Task 4 commits before Task 5, so the button shows blank until Task 5 lands; acceptable (both land before the Task 7 probe). Dataset keys `view`/`channels` set Task 4, read Task 7.
