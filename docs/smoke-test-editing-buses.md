<!-- SPDX-License-Identifier: GPL-3.0 -->
# Smoke test — plan 3b (edición + buses)

Build + install per state.md §Build (close OBS before copying the dll; deploy copies
`data\` → ui files travel). Launch the Steam OBS 32.1.1, open the Spectra dock.

## Migración v1 + buses
- [ ] Open show → `test-show.spectra` (v1). Loads without errors; log shows no cue_broken.
- [ ] "Spectra Bus: Main" appears in the OBS Audio Mixer as ONE entry. No per-cue
      entries appear (members invisible).
- [ ] GO on cue 1 (audio loop): sound plays THROUGH the bus (mute the bus in OBS → silence).
- [ ] GO on cue 2 (video): image on program, its audio also through the bus.
- [ ] 2 cues sounding at once: single mixer entry, both audible, no artifacts
      (pump mix). If artifacts: fall back to the PoC clock-member scheme (Task 13 note).

## Espejo del fader
- [ ] Move the Main fader in the OBS mixer → the bus panel fader in the dock follows.
- [ ] Move the fader in the dock → OBS mixer follows. Mute button both ways.
- [ ] Moving a fader marks the show modified (dot appears).

## Edición end-to-end
- [ ] Add… → audio: cue appears selected, number = max+1, broken badge (no file).
- [ ] Inspector → Browse: pick a wav → badge clears after show_edited resync.
- [ ] Edit volume + bus in the inspector; GO respects them.
- [ ] Move up/down; into/out of a group; renumber 10/10.
- [ ] Ctrl+Z undoes each step (tooltips show labels); Ctrl+Shift+Z redoes.
- [ ] Delete a playing cue → confirm dialog → sound stops, cue gone.

## Buses estructurales
- [ ] Add bus "FX"; assign a cue to it in the inspector; GO → audible through FX entry.
- [ ] Rename FX → the OBS mixer entry renames too; undo restores both names.
- [ ] Remove FX while its cue plays → cue stops first, cue reassigned to Main; undo
      restores the bus (not the playback).
- [ ] Tracks checkboxes and monitoring select on the bus panel apply to the mixer entry.
- [ ] Move a fader in OBS, close and reopen the dock (reconnect) → the panel shows the
      REAL current level (`bus_levels` in the snapshot), not the persisted one.

## Ciclo de archivo
- [ ] New (dirty) → confirm modal; Save and continue works; Discard works; Cancel aborts.
- [ ] Save on a new show → native Save As dialog; file created; dot clears.
- [ ] Move a bus fader → Save → reopen the show → fader position restored.
- [ ] Save As to a second file; transport shows the show name from the session path.
- [ ] Open with unsaved changes → confirm modal, then engine guard never trips (log clean).

## Autosave y recovery
- [ ] Edit, wait one autosave interval → `.autosave` file appears next to the show.
- [ ] Kill OBS (task manager), relaunch, Open the show → recovery dialog; Restore →
      recovered edits present and show born dirty (dot on).
- [ ] Open the same show choosing "No" → saved state, no dirty dot.

## Settings
- [ ] First run created `settings.json` under the plugin config dir with defaults.
- [ ] Edit `autosave_interval_ms` to 10000, restart OBS → autosave every 10 s.
- [ ] `panic_fade_ms` change is honored by PANIC.

## Robustez
- [ ] Set `pool_lo`/`pool_hi` to a 1-channel range, open a show with 2 buses → warning
      in log, show keeps running, cues on the dead bus fall back per design.
- [ ] PANIC with cues on two buses fades everything; teardown leaves no mixer ghosts.
- [ ] Unload/reload OBS: no crash on exit (pump thread joins, buses destroyed).
- [ ] Known limitation (documented, no fix in 3b): changing OBS's audio sample rate /
      channels with live buses leaves the mix at the old rate; OBS itself asks for a
      restart on that change. Verify nothing crashes if attempted.
- [ ] Fader positions match between the dock and the OBS mixer at several levels
      (cubic mapping), and the espejo works both ways at those positions.

## Resultados

Sesión 15 (2026-07-07). Plugin construido (RelWithDebInfo) e instalado en `%ProgramData%`;
OBS Steam 32.1.1 lanzado. Carga limpia: `spectra host loaded`, `settings.json` escrito con
defaults en primer arranque, bridge en `127.0.0.1:64079`. Parte conducida por API (curl con
token extraído del index) + confirmación a oído del usuario; el resto queda a validación
visual/manual.

Verificado por API + log (sin crashes ni deadlocks; el hilo bomba aguantó audio sonando +
operaciones de bus concurrentes):
- [x] Arranque en frío: 403 sin token, show vacío con bus `main` por defecto.
- [x] Open `test-show.spectra` (v1) → migra a `format_version 2`, bus `main` reconciliado
      como source-bus (`bus_levels` poblado), 3 cues audio/vídeo/imagen, `broken: []`,
      playhead a la primera, `show_path` fijado.
- [x] GO cue 1 → `live` running, playhead avanza. **Audio audible confirmado por el usuario
      ("suena")** a través del bus.
- [x] `set_bus_level main 0.4` → `bus_levels` refleja 0.4 y el show pasa a `modified: True`
      (espejo del fader marca dirty).
- [x] add_cue audio → número 4 (max+1 sobre todo el show), `default_params` con bus/volume,
      seleccionada, `undo_label` "Add cue 4".
- [x] edit_cue: número duplicado rechazado ("duplicate cue number"); edición válida
      (name/volume) aplicada; retype audio→video rechazado ("cue type is immutable").
- [x] undo deshace el add; "nothing to undo" correcto (set_bus_level no es undoable).
- [x] add_bus FX → aparece como source-bus; edit_bus routing (tracks 3 / monitor_only) +
      rename FX2 aplicados; remove main rechazado ("the default bus cannot be removed");
      remove_bus FX2 → teardown del source-bus; undo restaura FX2.
- [x] PANIC → `live: []` (todo detenido).
- [x] save_show a fichero de prueba → `modified: False`, en disco `format_version 2` con
      main a 0.4 (fader nativo leído por `sync_native_to_show`); reabrir → fader main
      restaurado a 0.4 en el source-bus, `modified: False`.
- [x] Log limpio: los `cmd failed` son rechazos provocados a propósito (guards); el
      `cue_broken` es la cue añadida sin archivo (badge broken esperado).

Pendiente de validación manual (audio/visual, diálogos nativos, temporizado):
- [ ] Mixer: "Spectra Bus: Main" como entrada única, miembros invisibles; mute → silencio.
- [ ] 2 cues a la vez por un bus sin artefactos (mezcla del pump).
- [ ] Espejo del fader OBS-mixer → dock (arrastrar en el mixer de OBS) y viceversa a varios
      niveles (mapping cúbico, posiciones coinciden).
- [ ] Rename de bus renombra la entrada del mixer visualmente.
- [ ] Browse (pick_file) abre diálogo nativo y rellena la ruta.
- [ ] Delete de cue sonando → modal de confirmación.
- [ ] Ciclo de archivo con diálogos nativos (Save As, Open) y modales New/Open dirty.
- [ ] Autosave: `.autosave` aparece tras el intervalo; recovery tras matar OBS (Restore /
      No).
- [ ] Settings: editar `autosave_interval_ms`/`panic_fade_ms` y reiniciar OBS.
- [ ] Robustez: pool de 1 canal con 2 buses (warning + fallback); PANIC en dos buses sin
      ghosts; unload/reload sin crash; cambio de sample rate.
