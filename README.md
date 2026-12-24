# spectra-cue-obs

**Native OBS plugin for live show control and cue playback (audio, video, image).**

Spectra Cue for OBS (`spectra-cue-obs`), the Spectra Cue show controller inside OBS Studio, turns it into a cue-based show playback system, in the spirit of QLab.
Cues are organized into lists and fired in sequence or out of order, driven from a browser
panel docked inside OBS. Open source (GPL-3.0).

> **Status:** v0, active development. Windows only. Built against the OBS 31.1.1 SDK; needs OBS 32.1.1 or newer.

## Screenshots

The panel with the example tour (`examples/shows/01-tour.spectra`) loaded.

Cue list, action buttons, lists and sets, and the inspector for the selected cue:

![Cue list and inspector](docs/spectra-cue-obs-main.png)

Waveform clip editor: loop region with the volume and pan automation envelopes:

![Waveform clip editor](docs/spectra-cue-obs-waveform.png)

A cue playing, with its progress in the list and in Active Cues:

![Active cues](docs/spectra-cue-obs-playing.png)

Show settings, audio buses:

![Settings: buses](docs/spectra-cue-obs-settings.png)

## Features

- **Cue types:** audio, video, image, control (fade / start / stop / pause / resume / devamp another
  cue), OBS control (scene switch, source visibility, mute, filters, transitions, recording/streaming,
  hotkeys), and the integration cues below.
- **Audio buses** with multi-bus sends, per-send levels, and L/R balance.
- **Multiple cue lists.**
- **Action buttons & button sets** — grids of triggerable cues.
- **Timeline** with scrubbing/seek and load-to-time.
- **Waveform clip editor** — trim in/out, fades with curves, loop region + devamp, zoom/scroll,
  stereo / N-channel display, and volume/pan automation envelopes.
- **Video corner-pin / keystone** warp.
- **Choke groups** — sampler-style mutual exclusivity.
- **Hotkey transport** — GO / PANIC / pause / cue selection.

### External control

- **Incoming triggers** — fire cues, transport, or action buttons from a MIDI surface (note / CC /
  program change) or from OSC, with a Learn mode to capture the message.
- **Outgoing cues** — `osc`, `midi`, and `http` cue types send to named destinations configured once
  at show level.
- **Feedback** — map show state (a cue, an action button, the transport) to MIDI output, so a
  controller's LEDs track what Spectra is doing.
- **HTTP control surface** — everything the panel does goes through a documented HTTP API, so
  scripts and other show-control systems can drive Spectra too.

## Documentation

- [User manual](documentation/manual/README.md) — installing, the interface, cue types, playback,
  action buttons, external control, files and recovery.
- [Plugin API](documentation/plugin-api.md) — writing a plugin for the panel, with a complete one in
  [`examples/shot-log`](examples/shot-log/README.md).
- [Example shows](examples/shows/README.md) — a guided tour and the integration cues.
- [Control API reference](documentation/control-api.md) — the bridge's HTTP routes, commands, and
  event stream, for driving Spectra from an external tool.

## Repository layout

- `core/` — engine and show model (C++), platform-agnostic, with unit tests. No OBS/Qt dependency.
- `host/` — the layer that drives OBS: cue types, audio buses, the bridge server, and the
  browser-panel UI (`host/data/ui`). Includes unit tests and dev tools.
- `documentation/` — the user manual, the control API reference and the plugin API.
- `examples/` — example shows and a reference plugin.
- `tools/` — debugging and probe tooling.

## Prerequisites (Windows)

- Visual Studio 17 2022
- CMake (may not be on your PATH; typical location `C:\Program Files\CMake\bin`)
- Windows SDK `10.0.22621`

## Building and running the tests

`core` and `host` build without OBS or Qt:

```
cmake -S core -B core/build
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe

cmake -S host -B host/build
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```

The panel's pure UI modules are tested with the Node test runner (Node 18+, no dependencies):

```
cd host/data/ui
node --test *.test.mjs
```

## OBS dependencies (for the plugin build)

The plugin links against libobs and Qt6. Download the prebuilt dependencies from the OBS project
(versions pinned to what this plugin is built against):

- OBS Studio sources `31.1.1` — https://github.com/obsproject/obs-studio (tag `31.1.1`)
- Pre-built obs-deps `2026-07-15` (windows-x64), for FFmpeg 8, the version OBS ships since 32.1.1 — https://github.com/obsproject/obs-deps/releases
- Pre-built Qt6 `2025-07-11` (windows-x64) — https://github.com/obsproject/obs-deps/releases

Place them under `poc/.deps/` (create the folder; it is gitignored) so they match the
`CMAKE_PREFIX_PATH` below.

## Building the plugin

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2026-07-15-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-cue-obs
```

Output: `host/build-plugin/RelWithDebInfo/spectra-cue-obs.dll`

## Installing

`tools\package_plugin.ps1` packages the built plugin under `dist\<date>\`: a Windows installer (when
Inno Setup 6 is present) and a zip with the same files and an `INSTALL.txt`. The installer covers an
installed OBS and a portable one.

By hand, with OBS closed (the dll is locked while OBS runs), the plugin folder is
`%ProgramData%\obs-studio\plugins\spectra-cue-obs\`:

- `spectra-cue-obs.dll` — read by OBS 33 and newer
- `bin\64bit\spectra-cue-obs.dll` — the same file, read by OBS 32
- `data\` — panel, shaders and locale

Then open the panel from OBS's **Docks** menu, as **Spectra Cue**.

The panel is in English and Spanish and follows the language OBS is set to.

## Contributing

Issues and pull requests are welcome. Build from source following the sections above.

## Development notes

- `state.md` is the current state of the project and `state-history.md` what led to it (both in Spanish).
- `docs/` holds the build notes, investigations and design documents (in Spanish).

## License

GPL-3.0. See [LICENSE](LICENSE). Third-party work it includes: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
