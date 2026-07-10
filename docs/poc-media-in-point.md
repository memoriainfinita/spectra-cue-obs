# PoC — media in-point seek (3c-3b, Task 3)

Status: **UNRESOLVED**. The exact seek seam is not yet confirmed. Session 24
(2026-07-10) ran four attempts; a BSOD interrupted the last one.

Environment tested: OBS 32.1.1 (Steam), plugin built against libobs 31.1.1,
RelWithDebInfo. Media: `guitar.mp3` (82 s) audio cue, `clip.mp4` (3 s) video cue.

## Measurement method (objective, no ear)

Drove the running plugin over the bridge, then read the seek result from the SSE
stream — independent of listening:

- Commands: `POST /api/cmd` with header `x-spectra-token: <token>`. Build the show
  with `new_show` -> `add_cue {type}` (returns `data.cue_id`) -> `edit_cue {cue}`
  (full cue json, sets `target` and `params.media_in_ms`) -> `play_cue {cue_id}`.
- Token: read from `TOKEN = "..."` in the index.html served by the bridge.
- Bridge port: from the OBS log line `spectra: bridge on http://127.0.0.1:<port>/`.
- Seek result: `GET /api/events?token=<token>` (SSE); each `cue_progress` frame
  carries `position` = `media_time` (file-time ms). If the seek landed, `position`
  starts near the in-point; if not, it starts near 0 and grows.

## Attempts

1. **Immediate `obs_source_media_set_time` right after attach** (seek_to_start
   called from the cue-type after `attach_to_bus` / `attach_to_channel`).
   Result: NO-OP. audio in=20000 -> position 72->1584; video in=1500 -> 133->1533.
   The ffmpeg_source has not opened the file yet at that instant (~70-250 ms
   open latency; confirms the probe_duration note in the backend).

2. **Defer to the `media_started` signal** (stash target in the source's private
   settings, seek in the handler), with `restart_on_activate` at its default `yes`.
   Result: audio (bus path) REAPED — `cue_finished` ~92 ms after `cue_started`
   (media_ended fired on the bus member when seeking); video did not reap but
   position still started from 0 (a second activation / restart clobbered it).

3. **`restart_on_activate=false` + `media_started` deferred seek.**
   Result: the reap is FIXED (audio no longer finishes early, plays normally).
   BUT `media_started` NEVER fires with `restart_on_activate=false` — confirmed by
   log: `[spectra-poc] seek_media armed ...` logged, `media_started fired` never.
   So the handler never runs and the seek never happens (position still from 0).

4. **Retry `set_time` from the `update()` loop each tick until `media_time`
   reflects the in-point** (built, host Debug tests green, but NOT installed).
   Not validated: a **BSOD** occurred during the session (BugCheck `0x0000000A`
   IRQL_NOT_LESS_OR_EQUAL — a kernel driver fault at DISPATCH_LEVEL) while
   hammering OBS media ops. The per-tick `set_time` storm is exactly that pattern,
   so it was reverted from the working tree as a precaution.

## Leads for next session

- `restart_on_activate=false` stops the spurious reap and is safe for normal
  playback (sources are created fresh per play; a fresh source starts at 0).
- `media_started` does not fire under `restart_on_activate=false`; need another
  "file is open and playing" trigger. Candidates:
  - poll `obs_source_media_get_state()` for `OBS_MEDIA_STATE_PLAYING`, then seek once;
  - try the `media_play` signal instead of `media_started`;
  - a single, one-shot delayed seek once playing — NOT a per-tick loop.
- **Avoid per-tick `set_time` storms** — implicated in the driver crash. Any retry
  must be bounded and low-frequency.

## Plan/spec inaccuracies found (to fix before resuming)

- Command endpoint is `/api/cmd`, not `/api/command`.
- Token header is `x-spectra-token`, not `Authorization: Bearer`.
- Real backend header is `host/src/real_obs_backend.h`, not `host/include/spectra_host/real_obs_backend.h`.

## What is committed on master

- Task 1 (param plumbing) and Task 2 (seam + fake) are complete and green.
- `RealObsBackend::seek_media` exists as a plain `set_time` (so the plugin compiles)
  but the in-point does NOT yet land on the real backend. `MediaPlayback::seek_to_start`
  is the single-call version; the retry loop and `restart_on_activate=false` are NOT
  committed (documented here instead).
