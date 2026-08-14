# Smoke test: video + image cue-types

Build: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
(configure per state.md Build). Install to
`%ProgramData%\obs-studio\plugins\spectra-obs\` (bin\64bit + data, OBS closed).
Drive with the dock buttons (GO/PAUSE/PANIC). The bundled show is
`data/test-show.spectra` (audio cue 1, video cue 2, image cue 3).

- [ ] Cue 2 (video) GO: clip appears over program, scaled ~50%, rotated 15 deg,
      ~80% opacity. AUDIO reaches tracks/monitor through the private scene
      (the previously unvalidated assumption). Confirm in the OBS mixer / by ear.
- [ ] Video fade: author/trigger a fade-out (param opacity) or PANIC — opacity
      AND audio fade together to nothing.
- [ ] fade_in: a video cue with fade_in ramps opacity + volume up from zero.
- [ ] PAUSE toggle during the video freezes picture and sound; resume continues.
- [ ] Cue 3 (image) GO with opacity 0.7 (validates color_filter_v2 on
      image_source). After 5 s it auto-removes and fires its next action.
- [ ] Two visuals at once (GO video, then image): both render; the later-fired
      sits on the higher channel (z-order by channel).
- [ ] Full suite still green: `host\build\Debug\spectra-host-tests.exe`.

## Results — 2026-07-05 (session 10)

Plugin built (`RelWithDebInfo/spectra-obs.dll`) and installed; OBS 32.1.1
launched; harness driven via HTTP (127.0.0.1:42840). Source: this session's OBS
log `2026-07-05 20-21-45.txt` / `20-21-46.443`+.

Machine-confirmed from the log (no user perception involved):
- Plugin loads; show loads with 3 cues; playhead stands by on cue 1.
- GO x3 fires `cue_started` for cue 1 (audio), cue 2 (video), cue 3 (image),
  each advancing the playhead. No `cue_broken`/`cue_error`.
- Cue 2 (video) start emits OBS "Attempted to add Scene ... Using default
  canvas" — the private geometry scene was created and routed to the channel.
- Cue 3 (image) `cue_started` 20:22:44.106 -> `cue_finished` 20:22:49.116:
  the engine drove the on-screen end via `duration_override` (5000 ms) to the
  millisecond. Image needs no instance timer.
- Two sources live at once (video loop + image) coexisted on distinct channels
  with no error.
- PAUSE -> `transport_paused`, resume -> `transport_resumed`, PANIC -> `panic`
  then `cue_stopped` for the audio and video loops (clean teardown incl. the
  video's private-scene release). No crash across the run.
- Full suite green: 154 assertions in 30 test cases.

User-confirmed by eye/ear (2026-07-05, user drove the dock in OBS):
- [x] Video clip visibly over program, scaled ~50%, rotated 15 deg, ~80% opacity.
- [x] Video AUDIO audible through the private scene — the key unvalidated
      assumption is now confirmed: media audio routes through the private geometry
      scene to the mixer/monitor.
- [x] Opacity/audio fade together on PANIC.
- [x] PAUSE freezes picture and sound; resume continues.
- [x] Image renders at opacity 0.7 (color_filter_v2 on image_source).
- [x] z-order: the later-fired visual sits above (by channel).

Not exercised (no defect): fade_in coupling — the bundled show authors no
`fade_in`; covered by unit tests (`test_video_cue.cpp`, `test_image_cue.cpp`).
