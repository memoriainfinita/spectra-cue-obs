<!-- Draft of the text for the first GitHub release. Fill in the version and the file names. -->

# Spectra Cue for OBS, first public version

Spectra Cue adds a cue list to OBS Studio: prepare the sounds, videos, images and scene changes of a
performance and fire them one by one. For theatre, live events and streaming. Free and open source,
and it collects no data.

![OBS with the Spectra Cue dock](https://raw.githubusercontent.com/memoriainfinita/spectra-cue-obs/master/documentation/images/obs-window.png)

## Download

- `spectra-cue-obs-setup-<date>.exe`: installer, for a regular OBS, a Steam one or a portable copy.
- `spectra-cue-obs-<date>.zip`: the same files, for copying by hand. See `INSTALL.txt` inside.

Windows only. Needs **OBS Studio 32.1.1 or newer**. Close OBS before installing.

The installer is not signed, so Windows warns about an unknown publisher: **More info → Run anyway**.

## Start here

Open `Documents\Spectra\example-shows\01-tour.spectra` from the panel (**Docks → Spectra Cue**) and
press GO from the top. If you hear nothing, set the bus to **Monitor and output** in **Settings →
Buses**: by default OBS sends the audio only to the recording and the stream.

The [manual](https://github.com/memoriainfinita/spectra-cue-obs/blob/master/documentation/manual/README.md)
covers the rest, with a troubleshooting chapter.

## Good to know

- The panel can be opened from other devices on the same network, **without a password**. Use a
  network you control.
- Tested on Windows 10 with OBS 32.2.2 and 33.0.3.
- Trimming in the waveform, automation points and moving blocks on the timeline need a mouse.
- Error messages from the engine are in English only.

Something not working? Open an [issue](https://github.com/memoriainfinita/spectra-cue-obs/issues).
