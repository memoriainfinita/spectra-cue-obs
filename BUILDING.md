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

## Prerequisites (macOS)

- macOS 13 or later
- Xcode 16 or later, opened once to accept its license. The Command Line Tools alone are not enough:
  the OBS sources only configure with the Xcode generator.
- CMake 3.28 or later

If `xcode-select -p` points at the Command Line Tools, set this in the shell you build from:

```
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
```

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

Both suites also build on macOS and Linux. On macOS, from the repository root:

```
DEPS="$PWD/poc/.deps"
cmake -S core -B core/build -D CMAKE_BUILD_TYPE=Debug
cmake --build core/build --parallel
core/build/spectra-core-tests

cmake -S host -B host/build -D CMAKE_BUILD_TYPE=Debug -D "CMAKE_PREFIX_PATH=$DEPS/obs-deps-2026-07-15-universal"
cmake --build host/build --parallel
host/build/spectra-host-tests
```

Without `CMAKE_PREFIX_PATH` the `host` suite still passes, but leaves out the tests that need FFmpeg.
Two assertions of that suite are Windows only.

`sh tools/posix_check/run.sh` checks the serial port and child process code of macOS and Linux
without OBS or Qt. On macOS, `sh tools/midi_check/run.sh` does the same for the MIDI output, with
virtual ports.

## OBS dependencies (for the plugin build)

The plugin links against libobs and Qt6. Download the prebuilt dependencies from the OBS project
(versions pinned to what this plugin is built against):

- OBS Studio sources `31.1.1` — https://github.com/obsproject/obs-studio (tag `31.1.1`)
- Pre-built obs-deps `2026-07-15` (windows-x64), for FFmpeg 8, the version OBS ships since 32.1.1 — https://github.com/obsproject/obs-deps/releases
- Pre-built Qt6 `2025-07-11` (windows-x64) — https://github.com/obsproject/obs-deps/releases

Place them under `poc/.deps/` (create the folder; it is gitignored) so they match the
`CMAKE_PREFIX_PATH` below.

### macOS

The same versions, in their `macos-…-universal` packages. From the repository root:

```
mkdir -p poc/.deps && cd poc/.deps
curl -fLO https://github.com/obsproject/obs-deps/releases/download/2026-07-15/macos-deps-2026-07-15-universal.tar.xz
curl -fLO https://github.com/obsproject/obs-deps/releases/download/2025-07-11/macos-deps-qt6-2025-07-11-universal.tar.xz
curl -fLO https://github.com/obsproject/obs-studio/archive/refs/tags/31.1.1.tar.gz
shasum -a 256 -c <<'EOF'
4ecb4c598dfa853168df6c2a0c4e0ffec8495a81fbd1ba051ef88ecd5e0f7e53  macos-deps-2026-07-15-universal.tar.xz
d3f5f04b6ea486e032530bdf0187cbda9a54e0a49621a4c8ba984c5023998867  macos-deps-qt6-2025-07-11-universal.tar.xz
39751f067bacc13d44b116c5138491b5f1391f91516d3d590d874edd21292291  31.1.1.tar.gz
EOF
mkdir obs-deps-2026-07-15-universal obs-deps-qt6-2025-07-11-universal
tar xf macos-deps-2026-07-15-universal.tar.xz -C obs-deps-2026-07-15-universal
tar xf macos-deps-qt6-2025-07-11-universal.tar.xz -C obs-deps-qt6-2025-07-11-universal
tar xf 31.1.1.tar.gz
```

Then build libobs and obs-frontend-api and install them in the same folder. The first step also
downloads the dependencies OBS 31.1.1 asks for itself.

```
DEPS="$PWD"
cmake -S obs-studio-31.1.1 -B obs-studio-31.1.1/build_universal -G Xcode \
  -D "CMAKE_OSX_ARCHITECTURES=arm64;x86_64" -D CMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -D OBS_CMAKE_VERSION=3.0.0 -D OBS_VERSION_OVERRIDE=31.1.1 -D ENABLE_PLUGINS=OFF -D ENABLE_FRONTEND=OFF \
  -D "CMAKE_PREFIX_PATH=$DEPS/obs-deps-2026-07-15-universal;$DEPS/obs-deps-qt6-2025-07-11-universal"
cmake --build obs-studio-31.1.1/build_universal --target obs-frontend-api --config Release --parallel
cmake --install obs-studio-31.1.1/build_universal --component Development --config Release --prefix "$DEPS"
```

## Building the plugin

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2026-07-15-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-cue-obs
```

Output: `host/build-plugin/RelWithDebInfo/spectra-cue-obs.dll`

### macOS

```
DEPS="$PWD/poc/.deps"
cmake -S host -B host/build-plugin -G Xcode -D BUILD_SPECTRA_PLUGIN=ON \
  -D "CMAKE_OSX_ARCHITECTURES=arm64;x86_64" -D CMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -D "CMAKE_PREFIX_PATH=$DEPS/obs-deps-2026-07-15-universal;$DEPS/obs-deps-qt6-2025-07-11-universal;$DEPS" \
  -D "CMAKE_FRAMEWORK_PATH=$DEPS/Frameworks"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-cue-obs --parallel
```

Output: `host/build-plugin/RelWithDebInfo/spectra-cue-obs.plugin`, universal and signed ad hoc. It
carries no copy of Qt or FFmpeg: it uses the ones inside OBS, so it needs an OBS with FFmpeg 8
(32.1.1 or later).

To install it, with OBS closed and no earlier copy in the folder:

```
mkdir -p ~/Library/Application\ Support/obs-studio/plugins
ditto host/build-plugin/RelWithDebInfo/spectra-cue-obs.plugin \
  ~/Library/Application\ Support/obs-studio/plugins/spectra-cue-obs.plugin
```

The macOS version is still being tested.

## Packaging and installing

`tools\package_plugin.ps1` packages the built plugin under `dist\<date>\`: a Windows installer (when
Inno Setup 6 is present) and a zip with the same files and an `INSTALL.txt`. The installer covers an
installed OBS and a portable one.

By hand on Windows, with OBS closed (the dll is locked while OBS runs), the plugin folder is
`%ProgramData%\obs-studio\plugins\spectra-cue-obs\`:

- `spectra-cue-obs.dll` — read by OBS 33 and newer
- `bin\64bit\spectra-cue-obs.dll` — the same file, read by OBS 32
- `data\` — panel, shaders and locale

On a Mac, `tools/package_plugin_mac.sh` does the same: a `.pkg` that installs for the current user,
and a zip with the same files and an `INSTALL.txt`. Its texts are in `tools/macos`. Both are signed ad
hoc, unless `SPECTRA_SIGN_APP` and `SPECTRA_SIGN_PKG` name Developer ID identities; it does not
notarize. To install the result without its window:

```
installer -pkg dist/<date>/spectra-cue-obs-<date>-macos.pkg -target CurrentUserHomeDirectory
```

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

The two pictures of a Mac, `install-mac.jpg` and `obs-window-mac.jpg`, are taken by hand.
`python tools/screenshots/stage_mac.py [--lang es]` sets up the OBS one and restores the configuration.

## Development notes

- `state.md` is the current state of the project and `state-history.md` what led to it (both in Spanish).
- `docs/` holds the build notes and design documents (in Spanish); [`docs/README.md`](docs/README.md) is the index.
