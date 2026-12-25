# Smoke test — media in-point (3c-3b)

Build: spectra-obs.dll RelWithDebInfo (2026-07-10, session 25), installed in
`%ProgramData%` with `data\` (includes the regenerated `video/clip.mp4`: 10 s,
keyframe every 15 frames — the old 3 s clip had a single keyframe and could not
in-point at all; see `docs/archive/poc-media-in-point.md`).

Prep: a show with an audio cue (a file several seconds long) and a video cue.

## API-verified (session 25, driven over the bridge + SSE against live OBS)

- [x] Audio with `media_in_ms: 20000` (guitar.mp3, 82 s): playback lands at
  20112 file-time; SSE `position` (played) starts at 0 and advances; no reap.
- [x] Video with `media_in_ms: 5000` (clip 10 s): lands at the previous keyframe
  (4800); progress runs over the trimmed duration; the later bus attach does not
  reset the position.
- [x] Duration cascade: `natural_durations` report probe − in-point
  (82104 → 62104; 10000 → 5000), so the timeline right-handle cap adjusts.
- [x] No in-point → pause/seek/resume choreography skipped, playback unchanged.
- [x] Save, new_show, open_show: `media_in_ms` persists on both cues.
- [x] Offline (CDP against dev_server): left handle commits
  pre_wait/duration/media_in together (pinned model), restores toward 0, floors
  at in-point 0; inspector shows Media in (500) and derived Media out (3500);
  committing Media out 2500 posts `duration_ms: 2000` leaving media_in intact.

## Manual walk (user, by ear/eye in the OBS panel)

- [ ] Drag an audio block's LEFT edge right: the block starts later and
  shrinks; on release the pre-wait/duration/Media in update coherently.
- [ ] Play it: the audio begins advanced (from the in-point), with **no blip
  from the file start** (the seek happens paused; nothing from 0 should sound).
- [ ] Drag the left edge back: the in-point restores toward 0; at 0 the handle
  stops (move earlier with the block body).
- [ ] Inspector: type a Media in value on an audio/video cue and play — starts
  there; Media out shows the file end by default; typing an earlier value
  shortens the cue; fields and handles stay coherent.
- [ ] Video cue with in-point: picture starts advanced (keyframe granularity)
  and its audio through the bus starts with it.
- [ ] Row progress bar starts at 0 when playing with an in-point.
- [ ] Save, reopen the show from the UI: the in-point persists.

Results: [PENDIENTE: pasada manual del usuario]
