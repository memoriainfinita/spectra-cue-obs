# Files and recovery

## The show folder

A show lives in **its own folder**, which holds the `.spectra` file and a `media/`
subfolder for imported media. **Save As** creates that folder for you; plain
**Save** writes back to it, keeping the previous version beside it as `.bak`.

## Importing media

When you set a media file on a cue (the **Browse** button on a file field),
Spectra imports it **into the show's media folder** so the show is self-contained.
The show must be saved first — if it is not, Spectra prompts you to Save As before
importing ("Save the show before importing media."). After import you get a notice
telling you the file was copied (or linked).

## Relinking

When you open a show, Spectra automatically **relinks media that has moved**, and
marks the show as changed so you can save the fix. Cues whose media cannot be
found are shown **broken** until you point them at the file again (re-Browse).

## Autosave and recovery

Spectra autosaves a saved show in the background, every minute by default; the
interval is in **Settings → General**. When you **Open** a
show and a **newer autosave** exists, Spectra offers to restore it:

- **Restore autosave** loads the autosave (the recovered, more recent state).
- **Open the saved show** loads the saved file as-is.
- **Cancel** aborts the open.

A restored autosave is marked as changed, so you can review it and save over the
original when you are happy with it.
