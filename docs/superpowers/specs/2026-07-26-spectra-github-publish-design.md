# spectra-obs — preparación para publicar en GitHub (diseño)

Fecha: 2026-07-26 (sesión 68)

## Objetivo

Dejar el repo listo para hacerse público, entendible al llegar, con el mínimo de ruido.
Publicación futura; esta sesión prepara el estado del repo, no ejecuta el `git push`.

## Decisiones del usuario

- Alcance: repaso completo para publicar.
- Idioma de las páginas públicas: inglés.
- Nombre público: `spectra-obs`.
- Tagline: "Native OBS plugin for live show control and cue playback (audio, video, image)."
- `state.md` se mantiene en git (registro del proceso, transparencia).
- Fuera del repo público: toda la carpeta `docs/` y la plantilla `poc/`.
- Plantilla `poc/` trackeada: sacarla del repo.
- `diseno.md` y `backend.md`: fuera del repo público (arrastran a que todo `docs/` sea privado).

## Alcance

### Repo público resultante

- `README.md` (nuevo, inglés)
- `LICENSE` (GPLv3, existente, sin cambios)
- `core/` (motor + tests)
- `host/` (host C++ + UI + tests + tools)
- `tools/` (según `.gitignore` actual: `tools/debug/cdp_profile*` y `*.log` ya excluidos)
- `state.md` (diario de desarrollo, español)
- `.gitignore`

### Pasa a privado

- Toda la carpeta `docs/` (superpowers, `smoke-test-*.md`, `investigacion-*.md`,
  `plan-investigacion*.md`, `diseno.md`, `backend.md`, `poc-*.md`, `debug-notes-*.md`).
- La plantilla `poc/` (archivos trackeados: README/LICENSE/CI/`src`/`cmake`/`build-aux`/etc.).

## Mecanismo de privatización

- `git rm -r --cached docs poc` — deja de trackear, **no borra del disco**. Reversible.
- Añadir `docs/` y `poc/` a `.gitignore` (raíz).
- `poc/.deps/` no está trackeado hoy (`git ls-files poc/.deps/` vacío); queda intacto en disco.
  El build documentado (`CMAKE_PREFIX_PATH=<repo>/poc/.deps/...`) no cambia.

### Artefactos internos y orden de commits

- Esta spec (y el plan que salga) viven bajo `docs/superpowers/`, que se privatiza. Son artefactos
  internos: **no se commitean por separado** (el `git rm -r --cached docs` los saca del tracking junto
  al resto). Quedan en disco como registro.
- Orden de ejecución sugerido: (1) commit del mantenimiento de `state.md` (sesión 68, ya en disco);
  (2) crear `README.md` + actualizar `.gitignore` + `git rm -r --cached docs poc`, en un commit de
  publicación. Cada commit se confirma con el usuario.

## README.md (inglés)

Secciones:

- Título `spectra-obs` + tagline.
- Estado: v0, en desarrollo activo; Windows; compilado contra OBS 31.1.1, carga en OBS 32.x
  (origen: `state.md` Build/System).
- What it is: playback de cues estilo QLab dentro de OBS, alternativa open source
  (origen: `state.md` Goal).
- Features: tipos de cue audio/vídeo/imagen/control/obs; buses con envíos multi-bus y balance;
  listas de cues múltiples; action buttons / button sets; timeline con seek; editor de onda
  (in/out, fades, loop/devamp, zoom, estéreo/N-canales); corner-pin; envelopes de volumen;
  choke groups (origen: `state.md` TODO/History).
- Repository layout: `core/`, `host/`, `tools/`.
- Prerequisites (origen: `state.md` Build): Visual Studio 17 2022, CMake (nota: puede no estar en el
  PATH; ruta habitual `C:\Program Files\CMake\bin`), Windows SDK `10.0.22621`.
- Building — tests: `core` y `host` compilan sin OBS ni Qt
  (`cmake -S core -B core/build` / `cmake -S host -B host/build`, config Debug; ejecutables
  `spectra-core-tests.exe` / `spectra-host-tests.exe`). Origen: `state.md` Build/Tests.
- Building — plugin: `BUILD_SPECTRA_PLUGIN=ON`, generador VS 2022, `CMAKE_PREFIX_PATH` a las deps;
  target `spectra-obs` (RelWithDebInfo). Origen: `state.md` Build/Plugin OBS.
- Dependencias de OBS (origen: `poc/buildspec.json`, llevadas al README porque `poc/` sale del repo):
  - obs-studio 31.1.1 (sources): `github.com/obsproject/obs-studio` tag `31.1.1`.
  - obs-deps prebuilt `2025-07-11` y Qt6 `2025-07-11`:
    `github.com/obsproject/obs-deps/releases/download` (windows-x64).
  - Compila contra 31.1.1 y carga en OBS 32.x (origen: `state.md` Build).
- Ubicación de las deps para quien clone: colocarlas bajo `poc/.deps/` (crear la carpeta; queda
  gitignoreada) para casar con el `CMAKE_PREFIX_PATH` documentado. Decisión: mantener esa ruta = cero
  cambios en el flujo de build existente del autor (origen: `state.md` Build usa `poc/.deps`).
- Installing: copiar `bin\64bit\spectra-obs.dll` + `data\` a
  `%ProgramData%\obs-studio\plugins\spectra-obs\` (cerrar OBS antes: el dll queda bloqueado con OBS
  abierto). Origen: `state.md` Install.
- Contributing (breve, concreto): issues y PRs bienvenidos; compilar desde fuente según Building;
  aviso de que los docs de diseño y proceso se mantienen privados (no en el repo).
- License: GPL-3.0. Consistencia verificada: `LICENSE` raíz = GPLv3 y el código propio declara
  `SPDX-License-Identifier: GPL-3.0` (`host/src/plugin_main.cpp`). La plantilla `poc/` era GPLv2 pero
  sale del repo.
- Nota: `state.md` es el diario de desarrollo, en español.

## Avisos aceptados por el usuario

- El historial de git no se limpia: `git rm --cached` saca los archivos del HEAD, siguen en
  commits pasados. Sin secretos (docs y notas); se deja así. Scrub de historial = operación aparte.
- `state.md` (público) enlaza a rutas de `docs/` (privado): esos links no resuelven en el repo
  público. Es un diario, no documentación de entrada; asumido.

## Fuera de alcance

- Ejecutar `git push` / crear el repo en GitHub (publicación futura).
- Traducir `diseno.md` / `backend.md` (van a privado).
- Reescritura del historial de git.
- Cambios de estructura de carpetas de código (`core/`/`host/`/`tools/` se mantienen).
- CI de GitHub Actions propia (la de `poc/` era de la plantilla y sale del repo).
- Metadata de GitHub (descripción, topics) — publicación futura.
- Screenshots/GIF en el README — opcional, no en este alcance.
- Revisión legal de compatibilidad de licencias por linkar libobs (GPLv2) desde código GPL-3.0:
  el proyecto ya declara GPL-3.0; no se da asesoría legal aquí. Anotado por si el usuario lo revisa.

## Verificación

- `git status` / `git ls-files` confirman que `docs/` y `poc/` ya no están trackeados y que
  `README.md` sí; el árbol trackeado queda en `README.md` + `LICENSE` + `core/` + `host/` + `tools/`
  + `state.md` + `.gitignore`.
- `README.md` revisado a mano: secciones completas; rutas (`core/`, `host/`, `tools/`) existen;
  versiones de deps y URLs coinciden con `poc/buildspec.json`; comandos de build coinciden con
  `state.md` Build.
- Los archivos de `docs/` y `poc/` siguen presentes en disco tras el `git rm --cached`.
