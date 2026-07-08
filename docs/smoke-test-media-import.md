# Smoke test — 3c-1 media import

Plugin built (RelWithDebInfo), installed in `%ProgramData%`, driven in OBS 32.1.1.

## Results

1. New show (unsaved), add an audio cue, Browse on the file field
   -> confirm modal "Save the show before importing media" with Save only (no Discard). **PASS**
2. Save the show to a fresh folder. Browse again, pick an external .wav
   -> notice "Copied to media: <name>"; the target field shows an absolute path;
      the cue plays (GO); a `media/` folder with the file exists next to the .spectra. **PASS**
3. Save the show, reopen the .spectra in a text editor
   -> the cue target is stored relative (`media/<name>`). **PASS**
4. Browse and pick the file that is already in `media/`
   -> notice "Linked: <name>"; no duplicate copy appears in `media/`. **PASS**
5. Browse and pick a different file whose name already exists in `media/`
   -> a `<name>-1.<ext>` copy appears; the original is untouched. **PASS**
6. Take a cue whose media file is missing so it shows the red "broken" badge;
   Browse and pick a valid file
   -> the badge clears immediately, without reloading the show. **PASS**
7. (Known-limitation check) Non-ASCII filename: recorded as accepted limitation, no fix
   in this slice.

User confirmed all items OK ("todo ok").

## Two issues found and fixed during the smoke

- **Modal reappeared after saving.** `save_show` updated `session->show_path` on the host
  but emitted no resync-triggering event, so the UI store never learned the new path; the
  Browse guard (`if !st.showPath`) fired the save-first modal even after saving. Fix:
  `saveShow` in `app.js` calls `resync()` on save success. Isolated and verified against the
  live CEF via CDP (save via curl left the DOM name stale; clicking the real Save button then
  refreshed it).

- **Save now creates a per-project folder** (user request). Each show owns a folder holding
  the `.spectra` and `media/`, so imported media is self-contained. `show_bundle_path` wraps
  the picked name in a folder of its own name (no double-nesting on re-save); `begin_save_show`
  creates it. Pure helper unit-tested.
