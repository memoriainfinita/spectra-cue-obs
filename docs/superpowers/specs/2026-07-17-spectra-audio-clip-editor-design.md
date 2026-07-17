# Audio Clip Editor — Design

Date: 2026-07-17. Implements the "Editor de clip de audio (inspiración Reaper)" TODO
(annotated session 23, state.md). First slice of a Reaper-style clip editor: the big
waveform plus trim and fades. The audio/video in-point (`params.media_in_ms`) shipped in
slice 3c-3b is the first brick this builds on.

## Scope

In: waveform display + in/out trim + fade in/out editing, for `audio` and `video` cues
(audio track only — no video thumbnails). Fit-to-width, no zoom.

Out (each item is a TODO so it is not lost — see Deferred):

1. Zoom + scroll on the waveform.
2. Loop start / release points on the waveform.
3. Volume/stereo automation keypoints (the full Reaper-style editor).
4. Video thumbnails.
5. Stereo L/R waveform (two stacked tracks).
6. Precomputing peaks at import (only worth it if waveforms are ever wanted in the
   library or in cue-list rows).

## Architecture decision: hand-rolled, no library

Rejected wavesurfer.js v7 (BSD-3, would vendor cleanly) after research. Three properties of
spectra all push the same way:

- **The host is the sole engine.** Playback, state, seek and real fades live in C++; the UI
  reflects the snapshot/SSE and posts `edit_cue`. A waveform library is built to *be* the
  player; even in peaks mode, syncing its cursor to the host playhead every SSE tick is
  permanent live coupling. A hand-rolled canvas receives the host playhead the way
  `timeline.js` already does — nothing to sync.
- **The core model is simple, the library's is rich.** `fade_in`/`fade_out` are
  `{duration_ms}` linear ramps (`inspector.js:78-91`); wavesurfer's Envelope plugin is
  arbitrary volume points. Forcing simple fades onto it is a fragile mapping, and real
  automation would need an envelope model *in the core* anyway.
- **It breaks the project's method.** Every slice is a pure module + node test
  (`timeline_geom.mjs`, `active_cues.mjs`, `layout.mjs`, `dnd_drop.mjs`) plus a CDP probe.
  An imperative canvas library is not testable that way; a pure `waveform_peaks.mjs` is.

Cost accepted: waveform render, zoom and hover are written by hand instead of coming free.
Decode is `decodeAudioData` (what the library uses internally); downsample is a pure module;
peaks→canvas reuses the timeline's geometry and playhead.

## Media route

New route `GET /api/media?cue=<id>` serves the bytes of a cue's media by **cue id, not path**.
Confinement is natural — only files that are the target of a real cue can be served; no
filesystem path travels in the URL, no canonical-root check like `resolve_static`
(`bridge_routes.cpp:37-54`).

- **Routing.** `route_request` (`bridge_routes.cpp:19-35`) gains a `GET /api/media` branch
  guarded by the same `x-spectra-token` header as `/api/cmd`/`/api/snapshot`, returning a new
  `Route::api_media`. `handle()` (`bridge_server.cpp:99-163`) gains a `case Route::api_media`
  in its switch. (A raw `<audio src>` element cannot send custom headers, but this design
  fetches bytes for decode, so header-token is fine; if a direct `src` is ever needed, mirror
  `/api/events` query-token — noted, not built.)
- **Cross-thread lookup.** The show lives in the Engine and is only touched on the engine
  thread. Resolving `cue` → `target` therefore follows the `api_snapshot` pattern
  (`bridge_server.cpp:127-139`): `QPointer<QTcpSocket>` guard + `engine_.post` reads the
  cue's `target` string on the engine thread, then `QMetaObject::invokeMethod` hops back to
  the Qt thread to serve the file. 404 (client gone → drop) when the cue is missing or its
  target is empty/broken.
- **Serving.** Reuse the `serve_static` file path (`bridge_server.cpp:165-185`): `QFile`
  `readAll().toStdString()` → `http_response(200, mime_for(target), body)`. Binary bytes fit
  in the `std::string` body; `Content-Length` already emitted (`bridge_routes.cpp:72-81`).
  Factor a `serve_media(sock, path)` helper so both routes share it.
- `mime_for` (`bridge_routes.cpp:56-64`) extended with `.wav`/`.mp3`/`.m4a`/`.aac`/`.ogg`/
  `.flac` → `audio/*`, and the existing video extensions as needed. (`decodeAudioData` reads
  bytes, not the MIME, so the type is correctness/hygiene, not a decode gate.)
- **UI fetch.** The waveform fetch is a GET carrying the `x-spectra-token` header. `api.js`
  today exposes `postCmd` (POST); add a token-carrying GET helper (or fetch with the header
  inline) for `/api/media`.

Note: `http_response` sends no cache headers (state.md build notes); the UI caches peaks
itself (below), so re-fetch cost is not on the hot path.

## Peaks pipeline

- On selecting an `audio`/`video` cue, the UI `fetch`es `/api/media?cue=<id>` →
  `AudioContext.decodeAudioData` → downsample.
- **Assumption to validate early (not a proven fact):** the previous project confirmed
  `decodeAudioData` handles MP4/AAC/WAV, but in a *different* CEF context (obs-websocket
  HTML sources), not this plugin's panel. The probe/smoke must confirm `AudioContext` +
  `decodeAudioData` work in the current OBS CEF before the rest is trusted. Fallback if a
  codec is unsupported: paint "no waveform" (same path as a decode failure).
- Pure module `waveform_peaks.mjs`: `computePeaks(channelData, buckets)` → min/max pair per
  bucket. **Mono mixdown** this slice (average channels before bucketing); stereo L/R is
  deferred. Node-testable, no DOM.
- Cache in memory keyed by **target path** (two cues pointing at the same file share peaks;
  no in-session invalidation — the file does not change; a relink changes the cue's resolved
  target and thus the fetch).
- Errors: video with no audio track, or a decode failure, → panel paints "no waveform"
  instead of throwing.

## Tab structure

New `Waveform` tab in the bottom panel (Inspector | Timeline | Waveform | Buses), contextual
to `cue.type === "audio" || cue.type === "video"`, same sticky mechanism as Timeline.

- `resolveBottomTab` (`layout.mjs:56-60`) today handles only `timeline`/`buses`/`inspector`
  and takes `(chosen, canTimeline)`. It gains a `canWaveform` parameter and a `waveform`
  branch (falls back to `inspector` when `waveform` chosen but the selection is not
  audio/video), mirroring the timeline fallback. Its two call sites (`app.js:502`, plus the
  probe/tests) update to the new arity. `BottomPanel` (`app.js:500-521`) adds the tab button
  and panel branch, gated on `canWaveform`.
- Selection source is `st.playheads[st.activeListId]` (the cuelist selection is always a
  list cue). `canWaveform` resolves it with the existing `findCue(show, id)`
  (`dnd_drop.mjs:4-18`, walks `show.lists`) and checks
  `cue.type === "audio" || cue.type === "video"`.

## Editing interactions

Component `waveform.js` (Preact + canvas), mirroring `timeline.js`: pointer drag with
commit-on-release via `edit_cue` (one gesture, one undo). All handles reuse the timeline's
px↔ms geometry (`timeline_geom.mjs`).

- **Left handle → in-point** (`params.media_in_ms`), pinned model: the out edge stays fixed,
  dragging trims the start of the file. Same math as `timeline.js` `onLeftDown`
  (`timeline.js:114-149`): in-point floors at 0, out held via `duration_ms` adjustment.
- **Right handle → out-point**, derives `duration_ms` (out = in + duration), matching how the
  inspector already treats media out (state.md 3c-3b).
- **Fade-in handle** (top-left corner, DAW style) → `fade_in.duration_ms`; drag inward to
  lengthen the ramp. Empty/zero deletes the key (`inspector.js:82-83,90-91`). Clamp: fade
  length ≤ the cue's `duration_ms` (both fades cannot exceed the playing window).
- **Fade-out handle** (top-right corner) → `fade_out.duration_ms`, same clamp.
- **Click/drag on the waveform → `seek_cue`**, like the timeline ruler
  (`timeline.js:179-199`).
- **Live playhead.** The waveform x-axis is the *file* (0..file duration). `st.live` gives
  `position` = elapsed playback ms (`store.js:82-89`), so the playhead is drawn at
  `media_in_ms + position` (v1: rate 1, no loop — loops are out of scope). Caveat, same as
  Active Cues: the snapshot `live` entry carries no position (`bridge_snapshot.cpp:49-52`;
  `store.js:50` hard-codes 0), so on opening the tab over an already-playing cue the playhead
  sits at the in-point until the first `cue_progress` tick. Nothing to sync otherwise.
- Region outside `[in, out]` is painted dimmed (DAW convention) so the trimmed part is
  visible.
- Volume is not touched this slice (goes with automation); the cue's overall volume stays in
  the inspector.

## Components / files

- `host/data/ui/waveform_peaks.mjs` — pure downsample module (+ `.test.mjs`).
- `host/data/ui/waveform.js` — Preact canvas component (render + handles + fades + scrub).
- `host/data/ui/layout.mjs` — `resolveBottomTab` gains `canWaveform`; `layout.test.mjs`
  updated.
- `host/data/ui/app.js` — Waveform tab button + panel branch, `canWaveform`, decode-on-select
  + peaks cache wiring.
- `host/data/ui/api.js` — token-carrying GET helper for `/api/media`.
- `host/data/ui/strings.json`, `styles.css` — `tab_waveform`, waveform styles.
- `host/include/spectra_host/bridge_routes.h` + `bridge_routes.cpp` — `Route::api_media`,
  `/api/media` branch in `route_request`, `mime_for` extensions.
- `host/src/bridge_server.cpp` — `case Route::api_media` (cross-thread cue→target via
  `engine_.post`) + shared `serve_media(sock, path)` helper (refactored out of
  `serve_static`).
- Host tests: `route_request` returns `api_media`/`forbidden`/`not_found` correctly; cue→target
  resolution and 404.

## Testing

1. Node tests for `waveform_peaks.mjs`: bucketing (min/max per bucket), mono mixdown, edge
   counts (fewer samples than buckets, empty channel).
2. `host/tests` for the media route: `route_request` returns `api_media` for
   `GET /api/media` with a valid token and `forbidden`/`not_found` otherwise; cue-id → target
   resolution and 404 on missing/broken.
3. `host/tools/dev_server.py` extensions: reflect an audio cue selection and serve a small
   fixture file at `/api/media?cue=<id>` so the probe can fetch + decode. Seed a fixture
   audio (or a generated PCM/WAV) small enough to decode headlessly.
4. CDP probe `tools/debug/probe_waveform.py` (offline, own dev_server): Waveform tab appears
   for an audio cue and not for a group; canvas renders; left/right handles commit
   `media_in_ms`/`duration_ms`; fade handles commit `fade_in`/`fade_out`; click seeks; "no
   waveform" state; no page errors. Apply the session-28 CDP traps (double-nested
   `Runtime.evaluate` value; fresh `Page.navigate` before each drag gesture;
   `--window-size 1400,1400`).
   Scope limit (memory "offline pasa, real falla"): the probe runs in **Chrome headless**,
   which has `AudioContext`/`decodeAudioData` — so it validates the trim/fade/seek *logic*
   and canvas rendering, **not** codec support in OBS's CEF. That risk is closed only by the
   real smoke (step 5), or, if it fails, a CDP probe against the live CEF (state.md recipe,
   sessions 16/32: `--remote-debugging-port=9222`, `suppress_origin`).
5. Deploy: the media route touches the plugin binary, so rebuild the dll (RelWithDebInfo) +
   copy UI files to installed `data\ui\` + OBS relaunch + user smoke. Smoke must exercise a
   real audio clip: waveform paints, trim/fades edit and persist, playhead tracks during
   playback — confirming CEF decode.

## Deferred (TODOs to add to state.md)

The six Out-of-scope items above, each as its own TODO line so none is lost.
