# PoC — media in-point seek (3c-3b, Task 3)

Status: **RESOLVED** (session 25, 2026-07-10). Mechanism: pause → seek → resume,
synchronous in the cue's `start()` (`MediaPlayback::apply_in_point`).

Environment tested: OBS 32.1.1 (Steam), plugin built against libobs 31.1.1,
RelWithDebInfo. Measurement: SSE `cue_progress.position` (= `media_time`,
file-time ms) over the bridge; commands via `POST /api/cmd` with header
`x-spectra-token`.

## The mechanism (v3, verified)

In `create_media_source`: `restart_on_activate=false`. Side effects (from
obs-studio 31.1.1 `obs-ffmpeg-source.c` `ffmpeg_source_update`): with the flag
off, `ffmpeg_source_start` runs at source creation, so `mp_media` is active
(and its `m->active` guards pass) before the cue attaches; activation no longer
restarts playback (which reaped bus members mid-seek in session 24).

In the cue's `start()`, after attach (`attach_to_bus` / `attach_to_channel`),
if `media_in > 0`:

1. `pause_backing` — `obs_source_media_play_pause(true)`;
2. `seek_media` — `obs_source_media_set_time(media_in)`;
3. `resume_backing` — `obs_source_media_play_pause(false)`.

Why paused: the media thread loop (`shared/media-playback/media.c`) handles the
seek request in its own branch and only runs its EOF detector (`mp_media_eof`)
in the active/unpaused block. A seek on a PLAYING source flushes the decoders
mid-flight and can trip that detector — `stopping` → `stop_cb` →
`media_ended` → the bus member reaps the cue (~50 ms after start, reproduced).
Paused, the seek is honored and the refill happens before the next EOF check.
No sound from position 0 is ever produced (the pre-seek variant leaked
~100-200 ms of audio from 0).

## Measured (SSE positions)

| Media | in-point | Landed | Notes |
|---|---|---|---|
| guitar.mp3 (82 s, embedded cover art) | 20000 | 20112, advances | the hard case: reaped with every session-24 seam and with the PLAYING-gated one-shot |
| long_tone.wav (30 s) | 20000 | 20185, advances | with the intermediate PLAYING-gated variant; v3 is strictly safer |
| clip10.mp4 (10 s, keyframe every 15 frames) | 5000 | 4840, advances | video seek lands at the previous keyframe (`AVSEEK_FLAG_BACKWARD`) |
| clip.mp4 (3 s, single keyframe at 0) | 1500 | 0 (full play) | not a bug: only keyframe is 0, backward seek can only land there |
| any, media_in absent/0 | — | plays from 0 | choreography skipped entirely |

## Limitations (v1, documented)

- **Video seek granularity = keyframe interval** of the file. Audio-only files
  seek near-exactly. A video with one keyframe (short generated clips, some
  screen recordings) cannot in-point at all. Frame-accurate video seek would
  need decode-forward after the keyframe (out of scope; future slice).
- Loop + in-point: each loop pass restarts from file 0 (`looping` is native
  ffmpeg_source; accepted v1, TODO loop-from-in-point).
- The `restart_on_activate=false` start-at-creation means a source begins
  decoding a few ms before attach; inaudible/invisible (nothing flows until
  attach) and position error is ~ms.

## Dead ends (session 24 + 25, for the record)

1. `set_time` right after attach: no-op (file not open yet, ~70-250 ms).
2. `media_started` signal + `restart_on_activate=yes`: activation restart fires
   `media_ended` on bus members → reap.
3. `restart_on_activate=false` + `media_started`: signal never fires.
4. Unbounded per-tick `set_time` retry: media-op storm, implicated in a driver
   BSOD (session 24). BANNED.
5. One-shot `set_time` gated on `PLAYING && media_time > 0` (this session):
   lands on wav/mp4 but leaks ~100-200 ms of audio from 0, and still reaps
   mp3-with-cover-art (the flushed one-frame attached-pic stream can starve the
   EOF check). Superseded by v3.
