# Auto fade-out before the natural end — design

## Problem

`fade_out` is applied only on `stop()`/panic (`engine.cpp:638`) and never at the
natural end. `handle_finished` (`engine.cpp:577`) does not touch it. `fade_in` is
applied on every start (`audio_cue.cpp:46-62`, `video_cue.cpp:74-79`,
`image_cue.cpp:38-41`). A cue that plays to its natural end never fades out even
when the user set a fade-out with the waveform handle (`waveform.js:351`, commits
`c.fade_out`). The volume envelope (session 66) made the gap visible but is not its
cause.

Guiding rule (user): if the user set a fade with the handle, it must be honored.
Where a natural-end anchor exists, auto-apply it; where none exists (infinite loop),
it stays on stop/devamp as today.

## Scope

Cues with a definite natural-end anchor get an automatic fade-out symmetric to the
fade-in: single play, finite `play_count`, cues with an out-point, and the devamped
tail of a loop region. Infinite/indefinite cues (`play_count 0`, no finite region,
not devamped) get no auto fade-out.

Not in scope: changing core, `show_io`, `dev_server`, or any UI (the handles already
commit `fade_out`). No unification of `fade_in` into the position-driven model
(working code, left as a possible future cleanup).

## Mechanism: position-driven multiplier (approach A)

Rejected alternatives:
- Armed `FadeRamp` symmetric to fade-in (B): misbehaves under scrub, which is
  first-class in spectra (Active Cues position bar, timeline seek, warp preview
  scrub). Seeking into the final window arms a full-duration ramp from that point
  (overshoots the end); seeking back keeps the ramp running toward 0. Fixing it
  means re-deriving the position logic that A has natively.
- Engine-scheduled fade like `stop` (C): breaks under seek/rate and duplicates the
  position knowledge `update()` already has.

A is chosen because spectra is seek-heavy and a position-driven fade is the only one
that stays correct under scrub. Side benefit: it extends the envelope's
position-driven attenuation model rather than adding a scheduling path.

## Data flow

- `fade_out` stays on the `Cue` (core). No model field, no migration; `show_io`
  already serializes it.
- The cue-type passes to `MediaPlayback` at start, via `MediaSettings`:
  - the fade-out `FadeSpec` (duration + curve),
  - the natural-end anchor in file-time: `media_out` if set, else the probed base
    duration (`obs_.probe_duration`, already available in the cue-type).
- `MediaPlayback` stores both alongside `envelope_`. Nothing else crosses the
  core/host boundary.

## Fade-out factor

`MediaPlayback::fadeout_factor()` returns 1.0 except inside the final window:

- Window in file-time = `fade_out.duration × rate` before the anchor. `rate` is
  constant during playback, so the window is fixed and the wall-clock fade lasts the
  intended `duration` ms.
- Inside the window: `factor = curve((anchor − pos) / window)`, ramping 1→0 with the
  fade-out curve, clamped to [0,1].
- Active only when the cue is truly heading to its end, not about to loop again:
  single play, last pass of a finite `play_count`, or a region cue with `!vamping_`
  (devamped tail).

In `update()` the final gain becomes `base · envelope_gain(pos) · fadeout_factor(pos)`
— the same multiply that already composes `base` with the envelope, with one more
factor. `base` (= `last_volume_`, the fade output or the static master) is unchanged.

Seek behavior falls out of the position drive: seeking back out of the window returns
the factor to 1.0 (volume restored) and it re-applies on approach, with no armed
state.

## Video opacity coupling

The fade-in couples opacity + volume from 0 (`video_cue.cpp:74-79`); the auto
fade-out is symmetric.

- `fadeout_factor()` is the single source. `video_cue.update()` reads it each tick
  (it already calls `mp_.media_time()`) and sets the shown opacity =
  `opacity_base · fadeout_factor`, where `opacity_base` is the current opacity (from
  `geom`, or the `opacity_fade_` output while the fade-in still runs).
- `set_opacity` is called only when the effective value changes from the last applied
  (the existing `last_opacity_` pattern). Seeking back restores opacity on its own.
- Audio has no opacity: only the gain multiply in `mp_.update()`.

## Edge cases

- Infinite/indefinite loop: no anchor → factor 1.0 always; fade-out stays on
  stop/panic as today.
- Devamped tail: has an anchor (out or file end) → the factor applies; consistent
  with the guiding rule.
- Finite `play_count > 1`: factor only on the last pass; earlier pass ends restart
  without a fade.
- Clip shorter than fade-in + fade-out: windows overlap; `base` rises via fade-in
  while the factor falls; they multiply, no special case.
- Fade-out longer than the whole clip: the window covers from before the start; the
  factor starts < 1 and clamps; no cut.
- Rate (varispeed): window = `duration × rate`; constant rate → the fade lasts the
  intended wall-clock ms.
- Manual stop during the auto fade: `Engine::stop` arms its own `fade_to(0)` on
  `base`; it multiplies with the factor (both toward 0). No special coordination.

## Verification

- Pure host function `fadeout_gain(anchor, pos, window, curve)`: unit tests — outside
  the window = 1.0; 1→0 at the edges; curve applied; clamp; window scaled by rate;
  anchor = out vs file end.
- `MediaPlayback` (with `FakeObsBackend`): gain in the final window decays; composes
  with the envelope (`base · env · factor`); inactive on infinite loop and non-final
  passes; active on the devamped tail; seek back restores.
- `video_cue`: shown opacity = `opacity_base · factor` in the window; restores after
  seek.
- Core: unchanged → no new core tests.
- No CDP probe (engine behavior, no new UI; the handles already exist). Real OBS
  smoke validated by the user.
- No regression in the existing host suites (audio/video/media_playback/envelope).
