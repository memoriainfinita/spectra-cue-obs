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

New route `GET /api/media?cue=<id>` serves the bytes of a cue's media by **cue id, not path**:

- The host looks up the cue, reads its `target`, and serves the file bytes with a MIME by
  extension. Confinement is natural — only files that are the target of a real cue can be
  served; no filesystem path travels in the URL, no canonical-root check like
  `resolve_static` (`bridge_routes.cpp:37-54`).
- `route_request` (`bridge_routes.cpp:19-35`) gains a `GET /api/media` branch guarded by the
  same `x-spectra-token` header as `/api/cmd`/`/api/snapshot`; the UI already sends that
  header. (A raw `<audio src>` element cannot send custom headers, but this design fetches
  bytes for decode, so header-token is fine; if a direct `src` is ever needed, mirror
  `/api/events` query-token — noted, not built.)
- New `Route::api_media`; the server resolves the `cue` query param against the show, reads
  the file, and responds via `http_response` (binary bytes fit in the `std::string` body;
  `Content-Length` already emitted — `bridge_routes.cpp:72-81`). 404 when the cue is missing
  or its target is broken/absent.
- `mime_for` (`bridge_routes.cpp:56-64`) extended with `.wav`/`.mp3`/`.m4a`/`.aac`/`.ogg`/
  `.flac` → `audio/*`, and the existing video extensions as needed.

Note: `http_response` sends no cache headers (state.md build notes); the UI caches peaks
itself (below), so re-fetch cost is not on the hot path.

## Peaks pipeline

- On selecting an `audio`/`video` cue, the UI `fetch`es `/api/media?cue=<id>` →
  `decodeAudioData` → downsample.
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
  audio/video), mirroring the timeline fallback. `BottomPanel` (`app.js:500-513`) adds the
  tab button gated on `canWaveform(selectedCue)`.
- Selection source is the same as everywhere: `st.playheads[st.activeListId]`.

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
  lengthen the ramp. Empty/zero deletes the key (`inspector.js:82-83,90-91`).
- **Fade-out handle** (top-right corner) → `fade_out.duration_ms`.
- **Click/drag on the waveform → `seek_cue`**, like the timeline ruler
  (`timeline.js:179-199`). The live playhead is painted from the snapshot/SSE (`st.live`),
  nothing to sync.
- Region outside `[in, out]` is painted dimmed (DAW convention) so the trimmed part is
  visible.
- Volume is not touched this slice (goes with automation); the cue's overall volume stays in
  the inspector.

## Components / files

- `host/data/ui/waveform_peaks.mjs` — pure downsample module (+ `.test.mjs`).
- `host/data/ui/waveform.js` — Preact canvas component (render + handles + fades + scrub).
- `host/data/ui/layout.mjs` — `resolveBottomTab` gains `canWaveform`; `layout.test.mjs`
  updated.
- `host/data/ui/app.js` — Waveform tab button, `canWaveform`, decode-on-select + peaks cache
  wiring.
- `host/data/ui/strings.json`, `styles.css` — `tab_waveform`, waveform styles.
- `host/src/bridge_routes.cpp` — `/api/media` route, `Route::api_media`, `mime_for`
  extensions.
- Bridge server dispatch for `api_media` (cue lookup → file bytes) + host tests.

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
5. Deploy (rebuilt dll if the route touches the plugin binary + UI files to installed
   `data\ui\`) + OBS relaunch + user smoke.

## Deferred (TODOs to add to state.md)

The six Out-of-scope items above, each as its own TODO line so none is lost.
