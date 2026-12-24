# Changelog

No version has been released yet. This lists what has changed since the build of
2026-11-25.

## Unreleased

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

### Changed

- Triggers and feedback pick their cue from a list instead of by id, and a new
  trigger starts on MIDI channel 1 instead of 0, which never fired.
- "Param to fade" in a control cue is a list instead of free text.
- A MIDI cue whose port is missing names the destination in its error.

### Fixed

- Learn stayed armed, and silenced every trigger, when its panel was closed. It
  now disarms by itself after 5 seconds, when its section is left, or on a second
  press.
- Learning a source undid edits made to the same trigger while it was listening.
- Escape did not close a dialog after choosing from a list with the mouse.
- The row of a group was taller than the rest.
