# Smoke test: bridge + execution UI (plan 3a)

Build and install per state.md -> Build -> "Plugin OBS (spectra-obs.dll)"; the whole
`host/data/` tree (now including `ui/`) goes under
`%ProgramData%\obs-studio\plugins\spectra-obs\data\`. OBS closed while copying.

- [ ] Plugin loads; log shows "spectra: bridge on http://127.0.0.1:<ephemeral port>/".
- [ ] The Spectra dock shows the UI: transport bar + "No show loaded" + Open.
- [ ] Open -> native dialog -> pick `data\test-show.spectra` -> 3 cues listed,
      durations non-empty (audio/video probed), playhead on cue 1.
- [ ] GO from the UI fires cue 1; row shows running state + progress bar.
- [ ] Space = GO, Escape = PANIC work with the dock focused.
- [ ] Pause button freezes; Resume continues; the button reflects state driven
      by `transport_paused/resumed` events (fire pause via hotkey too: no desync).
- [ ] PANIC stops all live rows.
- [ ] Click a row: playhead moves there (select). Arrow keys move it.
- [ ] Reload the dock (right-click -> refresh, or close/reopen) while a loop
      plays: audio keeps playing, UI reconnects and shows the running cue again.
- [ ] `curl http://127.0.0.1:<port>/api/snapshot` (no token) -> 403.
- [ ] `curl --path-as-is http://127.0.0.1:<port>/../test-show.spectra` -> 404
      (`--path-as-is` or curl normalizes the `..` away before sending).
- [ ] Hover a row: Preview/Stop buttons; Preview fires out of sequence (playhead
      does not move), Stop kills that cue only.
- [ ] Second snapshot (dock reload) logs no new `spectra_probe` source creations
      (probe cache) — check the OBS log.
- [ ] Hotkeys "Spectra: GO/PANIC/PAUSE toggle" still listed in OBS settings and work.
- [ ] OBS closes cleanly (no hang; bridge down before engine).

## Results

Run 2026-07-06, OBS 32.1.1 (Steam), logs `2026-07-06 07-38-10.txt`. The API-side
items were driven with curl against the live bridge (port 51878), extracting the
token from `/` like the dock does; the visual/interactive items were walked in the
OBS window.

Automated (curl + OBS log):

- [x] Plugin loads; log shows `spectra: bridge on http://127.0.0.1:51878/`.
- [x] Cold start confirmed: first snapshot carries an empty show (no auto-load).
- [x] `open_show` with explicit path loads `test-show.spectra`: 3 cues, playhead on
      cue 1 (QLab behavior), durations `{cue-smoke-2: 3000, cue-smoke-3: 5000}`.
      The audio cue has no duration by design (`play_count 0` = loop = infinite).
- [x] GO fires cue 1 (`cue_started` + `playhead_moved` to cue 2 in log and SSE).
- [x] pause/resume: `transport_paused`/`transport_resumed` events; progress freezes.
- [x] PANIC: `panic` + `cue_stopped`, `live` empties in the next snapshot.
- [x] select moves the playhead; preview fires without moving it; stop_cue kills
      only that cue. Verified via snapshot after each command.
- [x] Malformed command -> `{"ok":false,"error":"unknown command"}` + log warning.
- [x] SSE stream carries cue_started/stopped, playhead_moved, transport_*, panic,
      cue_progress throttled to 10 Hz per cue (frame timestamps 100 ms apart).
- [x] `GET /api/snapshot` without token -> 403.
- [x] `curl --path-as-is /../test-show.spectra` -> 404 (confinement).
- [x] Durations survive re-snapshot without re-probing OBS sources: probe now goes
      through avformat directly (see fix below), results cached per file.

Fix found by the smoke test: the plan's probe (`obs_source_media_get_duration` on a
freshly created private ffmpeg_source) always reads 0 — the source only opens its
file on activation. Replaced with a direct `avformat_open_input` probe (same FFmpeg
OBS loads in-process), commit `a128d8b`. The empty-durations symptom also exposed
that both media cues in the fixture were loops (no finite duration by design); the
video cue now plays once so a probed duration is exercised end-to-end.

Manual (user, in the OBS window, 2026-07-06):

- [x] Dock shows the UI; the show loaded via API was already listed on open.
- [x] Open dialog, GO with running row + progress, Space/Escape, pause/resume
      (hotkey included, no desync), row click + arrows, Preview/Stop on hover,
      dock reload while looping, clean close — "funciona todo ok".
- [x] Two findings during the walk, both fixed and re-validated (user + API):
      panic did nothing while the transport was paused (its fade-stop lived in
      timers that the global pause suspended), and GO while paused started a
      cue audibly while the transport stayed paused. Resolved by adopting
      QLab's pause-all semantics in the core (pause running cues per-owner,
      keep the transport clock running; panic hard-cuts paused cues, fades
      running ones, and clears the transport pause state), commit `d380f8e`.
      Core suite 393 -> 408 assertions.
