# Smoke test: audio cue (plan 2)

Manual verification of the libobs-touching parts (`RealObsBackend`, plugin entry)
that carry no automated tests (design §6). Build the `spectra-obs` plugin target
through the obs-plugintemplate flow, install to
`%ProgramData%\obs-studio\plugins\spectra\`, and walk the checklist.

## Setup

- Close OBS before recopying the built dll (a loaded plugin dll is locked).
- Install layout: `spectra-obs.dll` under the plugin `bin/`, and the whole
  `host/data/` tree (`test-show.spectra`, `panel.html`, `audio/beep.wav`) under
  the plugin `data/`.
- Launch OBS Studio 32.1.1.
- OBS Settings -> Hotkeys: bind "Spectra: GO" to a key (the harness registers it;
  it has no default binding).

## Checklist

Mark pass/fail per line.

- [ ] Plugin loads in OBS 32.1.1 with no error in the log (look for
      "spectra host loaded").
- [ ] The "Spectra" dock appears and shows the placeholder page.
- [ ] The bundled show loads: no parse error logged; the engine holds the show.
- [ ] Pressing the GO hotkey fires the audio cue and it is audible on an output
      channel (visible in the OBS audio mixer on tracks 1+2).
- [ ] Pressing GO again retriggers per the restart policy (the beep restarts).
- [ ] A cue with a `fade_out` ramps to silence over its duration without clicks.
      (Author a fade_out on the cue, or add a fade cue, to exercise this.)
- [ ] Global pause freezes a running fade; resume continues it from where it
      stopped (no jump).
- [ ] Panic stops all playback with the panic fade (no abrupt cut).
- [ ] Setting the pool range to a single, already-occupied channel makes the cue
      go broken and the show continues (no crash, logged as broken).
- [ ] The cue's displayed duration is non-zero. This verifies `probe_duration`
      returns a real value against the installed SDK; `obs_source_media_get_duration`
      can return 0 until the media is opened, so confirm on the real build.
- [ ] OBS closes cleanly (ordered shutdown; no hang, no crash on unload).

## Results

Record date, OBS build, and pass/fail per line here after running.

[PENDIENTE: ejecutar el smoke test tras construir el target del plugin]
