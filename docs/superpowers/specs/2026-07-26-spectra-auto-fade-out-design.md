# Auto fade-out before the natural end — design

## Problem

`fade_out` is applied only on `stop()`/panic (`engine.cpp:638`) and never at the
natural end. `handle_finished` (`engine.cpp:577`) does not touch it. `fade_in` is
applied on every start (`audio_cue.cpp:46-62`, `video_cue.cpp:74-79`,
`image_cue.cpp:38-41`). A cue that plays to its natural end never fades out even
when the user set a fade-out with the waveform handle (`waveform.js:351`, commits
`c.fade_out`) or the inspector fade fields. The volume envelope (session 66) made
the gap visible but is not its cause.

Guiding rule (user): if the user set a fade with the handle, it must be honored.
Where a natural-end anchor exists, auto-apply it; where none exists (infinite loop),
it stays on stop/devamp as today.

## Scope

Cues with a definite natural-end anchor get an automatic fade-out symmetric to the
fade-in:

- Audio/video: single play, finite `play_count` (last pass), out-point, and the
  devamped tail of a loop region.
- Image: a cue with `duration_override` (the engine already schedules its end).

No auto fade-out for: infinite/indefinite audio/video (`play_count 0`, no finite
region, not devamped), and an image with no `duration_override` (never ends on its
own).

Not in scope: changing core, `show_io`, `dev_server`, or any UI (the handles/fields
already commit `fade_out`). No unification of `fade_in` into the position-driven
model (working code, left as a possible future cleanup).

## Mechanism: position/time-driven factor (approach A)

Each cue instance computes a fade-out gain factor in `update()` from its own
position relative to its end anchor, and multiplies it into the gain. Audio/video
use file-time position (`media_time`); image uses engine-time elapsed. One pure
function serves both.

Rejected alternatives:
- Armed `FadeRamp` symmetric to fade-in (B): misbehaves under scrub, which is
  first-class in spectra (Active Cues position bar, timeline seek, warp preview
  scrub). Seeking into the final window arms a full-duration ramp from that point
  (overshoots the end); seeking back keeps the ramp running toward 0. Fixing it
  means re-deriving the position logic A has natively.
- Engine-scheduled fade like `stop` (C): breaks under seek/rate and duplicates the
  position knowledge `update()` already has. (Images are the exception where a
  schedule exists, but they still fit A by computing the factor from engine-time
  elapsed — no engine change.)

A is chosen because spectra is seek-heavy and a position-driven fade is the only one
that stays correct under scrub. Side benefit: it extends the envelope's
position-driven attenuation model rather than adding a scheduling path.

## Pure function

`double fadeout_gain(long long remaining, long long window, const spectra::Curve& c)`
(new, host, tested):

- `remaining` and `window` in matching units (file-ms or engine-ms).
- `window <= 0` → return 1.0 (no fade).
- `t = clamp((window − remaining) / window, 0, 1)` (0 at the window start, 1 at the
  anchor).
- return `1.0 − spectra::curve_value(c, t)`.

This equals a `FadeRamp` from 1 to 0 (`fade_ramp.h:34` uses the same `curve_value`),
so the auto fade-out is shape-identical to `Engine::stop`'s fade-out and matches the
curve the UI draws. `remaining >= window` → t = 0 → 1.0 (before the window);
`remaining <= 0` → t = 1 → 0.0 (at/after the anchor).

Rate cancels: for a wall-clock fade of `dur` at constant `rate`, the file-time window
is `dur × rate` and `remaining_file = anchor − pos`; `remaining/window` in file units
equals `remaining/window` in wall units, so `t` is the same either way.

## Data flow

- `fade_out` stays on the `Cue` (core). No model field, no migration; `show_io`
  already serializes it.
- Audio/video: the cue-type passes to `MediaPlayback` at start, via `MediaSettings`:
  - the fade-out `FadeSpec` (duration + curve),
  - the natural-end anchor in file-time: `media_out` if set, else the probed base
    duration (`obs_.probe_duration`, already available in the cue-type),
  - `rate` (already in `MediaSettings`; `MediaPlayback` must now retain it as `rate_`
    to size the window).
  `MediaPlayback` stores these alongside `envelope_`. Nothing else crosses the
  core/host boundary.
- Image: `ImageCueType::create_instance` passes `cue.fade_out` and
  `cue.duration_override` to `ImageCueInstance` (both already on the cue). No engine
  change; the engine still hard-stops at `duration_override` (`engine.cpp:284`), the
  fade only dims opacity to 0 ahead of that instant.

## Audio/video factor

`MediaPlayback::fadeout_factor()` returns 1.0 except inside the final window, where
it returns `fadeout_gain(anchor − pos, dur × rate, curve)`.

- `pos = media_time()`; if `nullopt`, return 1.0.
- No anchor (no out-point and no probed base duration): return 1.0.
- Active only when the cue is truly heading to its end, not about to loop again:
  - single play or last pass of a finite count: `play_count_ != 0 && plays_done_ ==
    play_count_ - 1`;
  - devamped region: `play_count_ == 0 && has_region_ && !vamping_`.
  Otherwise (infinite loop, non-final pass, still vamping) return 1.0.

In `update()` the final gain becomes `base · envelope_gain(pos) · factor`. `base`
(= `last_volume_`, the fade output or the static master) is unchanged; the factor
never writes `last_volume_`.

Early-return fix: the current guard `if (!fadeTick && envelope_.empty()) return;`
(`media_playback.h:191`) skips the gain write when there is no active ramp and no
envelope — which would drop the fade-out. It must not return while a fade-out is in
effect, and must write once more when the factor returns to 1.0 (seek back). Track
`was_fading_out_`: run the gain block when `fadeTick || !envelope_.empty() || factor
< 1.0 || was_fading_out_`; set `was_fading_out_ = factor < 1.0`.

Seek behavior falls out of the position drive: seeking back out of the window returns
the factor to 1.0 (volume restored) and it re-applies on approach, with no armed
state.

## Video opacity coupling

The fade-in couples opacity + volume from 0 (`video_cue.cpp:74-79`); the auto
fade-out is symmetric.

- `MediaPlayback::fadeout_factor()` is the single source. `video_cue.update()` reads
  it each tick (it already calls `mp_.media_time()`), computes the shown opacity =
  `opacity_base · factor`, where `opacity_base` is the current opacity (from `geom`,
  or the `opacity_fade_` output while the fade-in still runs).
- Gated on `!paused_`, like the existing opacity/progress work. `set_opacity` is
  called only when the effective value changes from the last applied (the existing
  `last_opacity_` pattern), including the restoring write when the factor returns to
  1.0 after a seek back.
- Audio has no opacity: only the gain multiply in `mp_.update()`.

## Image factor (engine-time)

`ImageCueInstance` (opacity only, no `MediaPlayback`, no scrub):

- Tracks `elapsed_` in `update()`, advancing by `now − last_now_` while `!paused_`
  (mirrors the group elapsed pattern), so pause freezes the fade.
- Anchor = `duration_override`; window = `fade_out.duration`. Each tick, factor =
  `fadeout_gain(duration_override − elapsed_, fade_out.duration, fade_out.curve)`
  (1.0 when no `duration_override` or no `fade_out`).
- Shown opacity = `opacity_base · factor`, written only on change (same rule as
  video); `opacity_base` is `geom.opacity` or the `opacity_fade_` output during the
  fade-in.
- The engine's scheduled hard-stop at `duration_override` fires as the factor reaches
  0, so the source is released at opacity ~0.

## Edge cases

- Infinite/indefinite loop: no anchor → factor 1.0 always; fade-out stays on
  stop/panic as today.
- Devamped tail: has an anchor (out or file end) → the factor applies; consistent
  with the guiding rule.
- Finite `play_count > 1`: factor only on the last pass; earlier pass ends restart
  without a fade.
- Clip shorter than fade-in + fade-out: windows overlap; `base`/opacity rise via
  fade-in while the factor falls; they multiply, no special case.
- Fade-out longer than the whole clip: `remaining < window` from the start; the
  factor starts < 1 and clamps; no cut.
- Rate (varispeed): window = `dur × rate`; constant rate → the fade lasts the
  intended wall-clock ms.
- Manual stop during the auto fade: `Engine::stop` arms its own `fade_to(0)` on
  `base`; it multiplies with the factor (both toward 0). No special coordination.
- Known-minor: on the last pass with no out-point, the file's `media_ended` may fire
  a hair before `pos` reaches the base anchor, cutting at a near-zero (not exactly 0)
  gain — the same small click risk as any fade-to-end. Not addressed.

## Verification

- Pure `fadeout_gain`: unit tests — `remaining >= window` = 1.0; edges 1→0; curve
  applied via `curve_value`; clamp; `window <= 0` = 1.0; `remaining <= 0` = 0.0.
- `MediaPlayback` (with `FakeObsBackend`): gain in the final window decays; composes
  with the envelope (`base · env · factor`); the early-return fix writes the fade-out
  with no envelope and no active ramp; inactive on infinite loop and non-final
  passes; active on the devamped tail; seek back restores full gain.
- `video_cue`: shown opacity = `opacity_base · factor` in the window; restores after
  seek; paused freezes.
- `image_cue`: opacity dims over the last `fade_out` before `duration_override`;
  no `duration_override` or no `fade_out` → no dim; pause freezes `elapsed_`.
- Core: unchanged → no new core tests.
- No CDP probe (engine behavior, no new UI; the handles already exist). Real OBS
  smoke validated by the user.
- No regression in the existing host suites (audio/video/image/media_playback/
  envelope).
