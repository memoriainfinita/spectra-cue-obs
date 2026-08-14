# spectra-obs GitHub Publish Prep — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Dejar el repo entendible y listo para publicar: README en inglés, y `docs/` + la plantilla `poc/` fuera del tracking (sin borrarse del disco).

**Architecture:** Sin código de producción. Tres commits atómicos: (1) mantenimiento de `state.md` ya en disco; (2) `README.md` nuevo; (3) privatización (`.gitignore` + `git rm --cached`). Reversible vía git.

**Tech Stack:** git, Markdown.

## Global Constraints

- Idioma del README y páginas públicas: inglés.
- Nombre público: `spectra-obs`. Tagline: "Native OBS plugin for live show control and cue playback (audio, video, image)."
- `git rm` SIEMPRE con `--cached` (no borrar del disco). Nunca `git add -A` a ciegas.
- Cada commit se confirma con el usuario antes de ejecutarse (regla animus [BAJO]).
- Mensajes de commit en inglés, atómicos, con footer del harness (Co-Authored-By + Claude-Session).
- Datos con origen verificado: `state.md` (Build/System/Install/Goal/TODO), `poc/buildspec.json` (deps).

---

### Task 1: Commit del mantenimiento de state.md (sesión 68)

Los cambios ya están en disco (recorte de `state.md` + apéndice al archivo del mes), sin commitear.

**Files:**
- Modify (ya en disco): `state.md`, `.archive/state-history-2026-07.md`

Nota: `.archive/` está en `.gitignore` → solo `state.md` entra al commit.

- [ ] **Step 1: Ver qué está sin commitear**

Run: `git status --short`
Expected: ` M state.md` MÁS dos untracked de la fase de diseño (no van en este commit):
`?? docs/superpowers/specs/2026-07-26-spectra-github-publish-design.md` y
`?? docs/superpowers/plans/2026-07-26-spectra-github-publish.md`.
(`.archive/` está gitignoreado → no aparece.)

- [ ] **Step 2: Stagear solo state.md**

```bash
git add state.md
```

- [ ] **Step 3: Verificar el staged**

Run: `git status --short`
Expected: `M  state.md` (staged); los dos `??` de docs/ siguen ahí sin stagear. Nada más staged.

- [ ] **Step 4: Commit**

```bash
git commit -m "docs: trim state.md (session 68 maintenance)

Move History sessions 39-61 to .archive/state-history-2026-07.md; reorganize
TODO into open/closed subsections. state.md 1614 -> 527 lines.

Co-Authored-By: Claude Opus 4.8 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01JYWYy9L4R3ZDcoBqcDQCuA"
```

Expected: 1 file changed.

---

### Task 2: Crear README.md (inglés)

**Files:**
- Create: `README.md` (raíz)

**Interfaces:**
- Consumes: hechos de `state.md` (Goal/System/Build/Install/Features de TODO) y `poc/buildspec.json` (deps).
- Produces: la portada pública del repo.

- [ ] **Step 1: Escribir README.md**

Contenido exacto (copiar tal cual):

````markdown
# spectra-obs

**Native OBS plugin for live show control and cue playback (audio, video, image).**

spectra-obs turns OBS Studio into a cue-based show playback system, in the spirit of QLab.
Cues are organized into lists and fired in sequence or out of order, driven from a browser
panel docked inside OBS. Open source (GPL-3.0).

> **Status:** v0, active development. Windows only. Built against the OBS 31.1.1 SDK; loads in OBS 32.x.

## Features

- **Cue types:** audio, video, image, control (fade / start / stop / pause / resume another cue),
  and OBS control (scene switch, source visibility, mute, filters, transitions, recording/streaming,
  hotkeys).
- **Audio buses** with multi-bus sends, per-send levels, and L/R balance.
- **Multiple cue lists.**
- **Action buttons & button sets** — grids of triggerable cues.
- **Timeline** with scrubbing/seek and load-to-time.
- **Waveform clip editor** — trim in/out, fades with curves, loop region + devamp, zoom/scroll,
  stereo / N-channel display, and volume envelopes.
- **Video corner-pin / keystone** warp.
- **Choke groups** — sampler-style mutual exclusivity.
- **Hotkey transport** — GO / PANIC / pause / cue selection.

## Repository layout

- `core/` — engine and show model (C++), platform-agnostic, with unit tests. No OBS/Qt dependency.
- `host/` — the layer that drives OBS: cue types, audio buses, the bridge server, and the
  browser-panel UI (`host/data/ui`). Includes unit tests and dev tools.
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

## OBS dependencies (for the plugin build)

The plugin links against libobs and Qt6. Download the prebuilt dependencies from the OBS project
(versions pinned to what this plugin is built against):

- OBS Studio sources `31.1.1` — https://github.com/obsproject/obs-studio (tag `31.1.1`)
- Pre-built obs-deps `2025-07-11` (windows-x64) — https://github.com/obsproject/obs-deps/releases
- Pre-built Qt6 `2025-07-11` (windows-x64) — https://github.com/obsproject/obs-deps/releases

Place them under `poc/.deps/` (create the folder; it is gitignored) so they match the
`CMAKE_PREFIX_PATH` below.

## Building the plugin

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

Output: `host/build-plugin/RelWithDebInfo/spectra-obs.dll`

## Installing

Close OBS first (the DLL is locked while OBS runs). Copy into
`%ProgramData%\obs-studio\plugins\spectra-obs\`:

- `bin\64bit\spectra-obs.dll`
- `data\` (panel HTML, shaders, locale, sample assets)

## Contributing

Issues and pull requests are welcome. Build from source following the sections above.

## Development notes

- `state.md` is the development journal (in Spanish) — a running log of design decisions and sessions.
- Design and process documents are kept private and are not part of this repository.

## License

GPL-3.0. See [LICENSE](LICENSE).
````

- [ ] **Step 2: Verificar que el archivo existe y su tamaño**

Run: `git status --short README.md`
Expected: `?? README.md` (untracked, nuevo).

- [ ] **Step 3: Revisión manual del README**

Comprobar a ojo: nombre y tagline correctos; versiones de deps (`31.1.1`, `2025-07-11`) coinciden con
`poc/buildspec.json`; comando del plugin coincide con `state.md` Build; ruta de install coincide con
`state.md` Install; enlace `[LICENSE](LICENSE)` apunta a un archivo que existe.

- [ ] **Step 4: Commit**

```bash
git add README.md
git commit -m "docs: add English README for public repo

Co-Authored-By: Claude Opus 4.8 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01JYWYy9L4R3ZDcoBqcDQCuA"
```

Expected: 1 file changed, README.md created.

---

### Task 3: Privatizar docs/ y poc/

Sacar del tracking la carpeta `docs/` completa y la plantilla `poc/`, sin borrarlas del disco, y
añadirlas al `.gitignore`.

**Files:**
- Modify: `.gitignore`
- Untrack (no borrar de disco): `docs/**`, `poc/**` (los trackeados)

- [ ] **Step 1: Confirmar qué se va a dejar de trackear**

Run: `git ls-files docs poc | wc -l`
Expected: `172` (docs 79 + poc 93; verificado en sesión 68).

- [ ] **Step 2: Untrack (mantiene los archivos en disco)**

```bash
git rm -r --cached docs poc
```

Expected: lista de `rm 'docs/...'` y `rm 'poc/...'` (los 172 trackeados). Los archivos NO se borran del
disco. La spec y el plan de esta sesión son untracked (nunca commiteados) → `git rm` no los toca; el
`.gitignore` del Step 4 los tapa después. No debe salir error por ellos.

- [ ] **Step 3: Verificar que siguen en disco**

Run: `ls docs/backend.md poc/README.md`
Expected: ambos listados (existen en disco pese al untrack).

- [ ] **Step 4: Añadir docs/ y poc/ al .gitignore**

Añadir al final de `.gitignore`:

```
# Internal-only: design/process docs and the legacy OBS plugin template (kept local, not published)
docs/
poc/
```

- [ ] **Step 5: Verificar el estado**

Run: `git status --short`
Expected: `M .gitignore`, y muchas líneas `D docs/...` / `D poc/...` staged (deletions del index, no
del disco). NO debe aparecer `docs/` ni `poc/` como untracked (el gitignore los tapa).

- [ ] **Step 6: Confirmar el árbol trackeado resultante**

Run: `git ls-files | awk -F/ '{print $1}' | sort -u`
Expected exactamente: `.gitignore`, `LICENSE`, `README.md`, `core`, `host`, `state.md`, `tools`.
(Sin `docs`, sin `poc`.)

- [ ] **Step 7: Commit**

```bash
git add .gitignore
git commit -m "chore: keep docs/ and poc/ template out of the public repo

Untrack the design/process docs and the legacy OBS plugin template; both stay
on disk (gitignored). poc/.deps is unaffected, so the local plugin build is unchanged.

Co-Authored-By: Claude Opus 4.8 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01JYWYy9L4R3ZDcoBqcDQCuA"
```

Expected: `.gitignore` modified + all docs/poc entries removed from index in one commit.

- [ ] **Step 8: Verificación final**

Run: `git status`
Expected: working tree clean.
Run: `git ls-files docs poc`
Expected: vacío (nada trackeado bajo docs/ ni poc/).

---

## Notas de ejecución

- Tras el Task 3, esta spec y este plan (bajo `docs/superpowers/`) dejan de estar trackeados. Es lo
  esperado: son artefactos internos, quedan en disco.
- No se ejecuta `git push` ni se crea el repo en GitHub (fuera de alcance, publicación futura).
- El historial de git conserva los commits antiguos de `docs/` y `poc/` (no se reescribe historial).
