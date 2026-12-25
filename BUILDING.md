# Building Spectra Cue

For working on the plugin. To use it, see the [README](README.md).

## Repository layout

- `core/` — engine and show model (C++), platform-agnostic, with unit tests. No OBS/Qt dependency.
- `host/` — the layer that drives OBS: cue types, audio buses, the bridge server, and the
  browser-panel UI (`host/data/ui`). Includes unit tests and dev tools.
- `documentation/` — the user manual, the control API reference and the plugin API.
- `examples/` — example shows and a reference plugin.
- `tools/` — packaging, screenshots, debugging, probe tooling and the check of the POSIX code.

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

Both suites also build on Linux. The plugin itself is Windows only for now; its macOS code is
written but has never been built on a Mac. `sh tools/posix_check/run.sh` checks the part of it
that does not need OBS, on macOS or Linux.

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

## Packaging and installing

`tools\package_plugin.ps1` packages the built plugin under `dist\<date>\`: a Windows installer (when
Inno Setup 6 is present) and a zip with the same files and an `INSTALL.txt`. The installer covers an
installed OBS and a portable one.

By hand, with OBS closed (the dll is locked while OBS runs), the plugin folder is
`%ProgramData%\obs-studio\plugins\spectra-cue-obs\`:

- `spectra-cue-obs.dll` — read by OBS 33 and newer
- `bin\64bit\spectra-cue-obs.dll` — the same file, read by OBS 32
- `data\` — panel, shaders and locale

Then open the panel from OBS's **Docks** menu, as **Spectra Cue**.

## Screenshots

`documentation/images` is generated. With the plugin installed in a portable OBS:

```
python tools/screenshots/capture.py "<portable OBS folder>" [name ...]
```

It opens that OBS muted with a temporary profile and scene collection, loads the demo show that
`make_demo_show.py` builds, takes the shots listed in `shots.py`, and restores the OBS configuration. It needs Chrome, `ffmpeg`,
and the Python packages `websocket-client`, `Pillow` and `numpy`.

With `--lang es` before the names, OBS, the panel and the demo show are in Spanish and the
pictures go to `documentation/images/es`, for the manual in `documentation/manual/es`.

`demo.gif` comes from the same script. The installer pages have their own, which walks the
setup and cancels it before anything is installed; run it from an elevated prompt:

```
python tools/screenshots/installer.py "<setup.exe>" "<portable OBS folder>"
```

## Development notes

- `state.md` is the current state of the project and `state-history.md` what led to it (both in Spanish).
- `docs/` holds the build notes and design documents (in Spanish); [`docs/README.md`](docs/README.md) is the index.
