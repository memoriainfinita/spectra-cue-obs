# Smoke test: audio cue (plan 2)

Manual verification of the libobs-touching parts (`RealObsBackend`, plugin entry)
that carry no automated tests (design §6). Build the `spectra-obs` plugin target
through the obs-plugintemplate flow, install to
`%ProgramData%\obs-studio\plugins\spectra-obs\`, and walk the checklist.

## Setup

- Build recipe: state.md -> Build -> "Plugin OBS (spectra-obs.dll)".
- Close OBS before recopying the built dll (a loaded plugin dll is locked).
- Install layout: `spectra-obs.dll` (+ .pdb) under
  `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\`, and the whole
  `host/data/` tree (`test-show.spectra`, `panel.html`, `audio/`, `locale/`)
  under `...\spectra-obs\data\`.
- Launch OBS Studio 32.1.1.
- Open the "Spectra" dock: it has GO / PAUSE / PANIC buttons. No hotkey binding
  needed (the buttons drive the harness via a localhost server on port 42840).
  Frontend hotkeys "Spectra: GO/PANIC/PAUSE toggle" are also registered as an
  alternative.

## Checklist

Mark pass/fail per line.

- [x] Plugin loads in OBS 32.1.1 with no error in the log ("spectra host loaded").
- [x] The "Spectra" dock appears with GO / PAUSE / PANIC buttons.
- [x] The bundled show loads: log "show loaded, 1 cues, playhead standing by".
- [x] GO fires the audio cue and it is audible (cue monitored to the desktop via
      `monitor_and_output`); log shows `cue_started`.
- [x] GO again retriggers per the restart policy (log `cue_stopped` then
      `cue_started` on rapid re-fire; audible restart).
- [x] Global pause freezes the running loop; resume continues it (log
      `transport_paused` / `transport_resumed`; audible freeze/resume).
- [x] Panic stops all playback with the panic fade (log `panic` then
      `cue_stopped`; audible fade to silence, no abrupt cut).
- [~] Pool exhaustion -> cue broken: covered by the host unit test
      ("audio instance start fails cleanly when the pool is exhausted"); not
      re-exercised in OBS (would need a settings path, plan 3).
- [ ] Cue's displayed duration is non-zero: deferred to plan 3 (no cue list UI
      yet; `probe_duration` against the real SDK is exercised when duration is
      shown).
- [x] OBS closes cleanly across repeated close/relaunch cycles (no hang/crash).

## Results

2026-07-05, OBS Studio 32.1.1 (Steam), Windows 10. Plugin built against the PoC
obs deps (31.1.1) per state.md. Backend endpoints verified from the log; audio
(loop, freeze, fade) confirmed audible by the user. Slice validated: start,
retrigger/restart, global pause, panic fade. Deferred lines require the plan 3 UI.
