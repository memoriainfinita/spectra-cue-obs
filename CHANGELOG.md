# Changelog

## 0.2.1 (2026-12-28)

For Windows. The Mac version is still 0.2.0.

### Fixed

- In audio and video cues, only the first change of duration was kept: the next ones were
  dropped without a word, and a block trimmed on the timeline could not be made longer again.
- A duration, and a trim from the left edge on the timeline, ignored the speed of the cue.
- **Duration** was always empty in the inspector for audio and video cues, and emptying it
  or the column did not remove the trim.
- A media file replaced by another with the same name kept its old duration until OBS was
  restarted, and its old waveform until the panel was reloaded.
- A **Duration** or **Media out** longer than the file kept an audio cue from ever ending,
  and the fade-out of audio and video cues from being heard.
- Audio cues with a **Speed** other than 1 read their in, out and loop points, their
  automation and their fade-out at the wrong place.
- An audio cue with a **Play count** above 1, or **Loop** with a **Loop count** and no loop
  region, played once. A video cue with a play count and an out-point did too.
- A looping audio cue with a fade-out faded at the end of every pass.
- The progress bar and the waveform playhead of an audio cue with an in-point stood still
  at first. At a speed other than 1, the progress and the seek of audio and video cues
  were off, and a click on the waveform ignored the in-point and the speed.
- A pasted cue lost its target when the target was the cue of an Action Button.
- The new group offered in **Choke group** could be one a cue of an Action Button already had.
- The button that reloads an expired session was red instead of the colour of the others.

## 0.2.0 (2026-12-27)

### Added

- Spectra Cue for macOS 13 or later, on Apple and Intel Macs, with its installer. See
  [Getting started](documentation/manual/02-getting-started.md#on-a-mac).

### Fixed

- Plugging in a MIDI device while MIDI cues were firing could crash OBS.
- On Windows, a MIDI port in use that was unplugged and plugged back in stayed dead, with
  no error, until OBS was restarted.
- A MIDI port that could not be opened, such as one another program had, also left closed
  the ones after it. It is now tried again on its own, and opens once it is free.
- Of two MIDI destinations with the same port, only the first worked on Windows.
- An OSC cue ended as if it had been sent when the system refused to send it. It is
  now an error of the cue.

## 0.1.1 (2026-12-26)

### Added

- The user manual in Spanish, with its own screenshots.
- The example shows in Spanish: `01-recorrido.spectra` and `02-integraciones.spectra`.
- The installer in Spanish. It follows the language of Windows.
- The plugin can be built on macOS from source, see [BUILDING.md](BUILDING.md). There is
  no download for Mac yet.

### Fixed

- An audio cue with a fade in was silent. A volume fade now also stays at its end level,
  and a fade that interrupts another, PANIC included, starts from the level that is sounding.
- The opacity of video and image cues was applied twice, so anything half transparent came
  out too dark. Shows that made up for it with a higher opacity will look brighter.
- The last page of the installer shows how to open the panel, where the example shows
  are and, for a portable OBS, how to remove the plugin. It showed a generic text.

## 0.1.0 (2026-12-25)

The first public version. What Spectra Cue does is in the [README](README.md); the
list below is what changed since the test build of 2026-11-25.

### Added

- The panel, the dock title and the OBS hotkey names in Spanish. The panel follows
  the language OBS is set to; English is the default.
- Settings → General: PANIC fade, autosave interval and default monitoring.
- Settings → Network: OSC input port.
- Keyboard access to the action buttons, lists and sets, groups, palette, panel
  borders, progress bars and warp corners, and names for screen readers.
- Control API: `set_app_settings`, `settings` in `/api/host_status`, `learning` in
  `learn_poll`.
- `LICENSE` and `THIRD_PARTY_NOTICES.md` in the package.
- Plugin API reference: the arguments and events of every capability.
- Manual: screenshots, how to hear the show on the machine that runs it, and a
  troubleshooting chapter.

### Changed

- Triggers and feedback pick their cue from a list instead of by id, and a new
  trigger starts on MIDI channel 1 instead of 0, which never fired.
- "Param to fade" in a control cue is a list instead of free text.
- A MIDI cue whose port is missing names the destination in its error.

### Fixed

- A MIDI output port is found by its name even when Windows numbers it
  (`loopMIDI Port 1`). A saved show lost its controller when that number changed.
- Changing the OBS scene collection with a show open made OBS report an error and
  close.
- OBS could crash on exit with a show loaded.
- Seeking a playing cue could leave its audio out of step.
- In safe mode, a plugin could be enabled but not disabled. The same happened with
  one that failed on start.
- Inspector: the level and the remove button of a send were covered by the next
  field. Settings → Buses: the rows did not fit the dialog.
- White scrollbars, and buttons without the style of the panel.
- Learn stayed armed, and silenced every trigger, when its panel was closed. It
  now disarms by itself after 5 seconds, when its section is left, or on a second
  press.
- Learning a source undid edits made to the same trigger while it was listening.
- Escape did not close a dialog after choosing from a list with the mouse.
- The row of a group was taller than the rest.
