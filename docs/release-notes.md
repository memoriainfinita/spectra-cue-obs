<!-- The text of the GitHub release v0.1.1. -->

# Spectra Cue for OBS 0.1.1

Spectra Cue adds a cue list to OBS Studio: prepare the sounds, videos, images and scene changes of a
performance and fire them one by one. For theatre, live events and streaming. Free and open source,
and it collects no data.

![OBS with the Spectra Cue dock](https://raw.githubusercontent.com/memoriainfinita/spectra-cue-obs/v0.1.1/documentation/images/obs-window.png)

## What's new

If you have 0.1.0, update: **an audio cue with a fade in was silent**. Also in this version:

- A volume fade stays at the level it ends on, and one that interrupts another, PANIC included, starts
  from the level that is sounding.
- The opacity of video and image cues was applied twice, so anything half transparent came out too
  dark. If a show made up for it with a higher opacity, it will now look brighter.
- The installer, the example shows and the manual are also in Spanish.

The full list is in the [changelog](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.1.1/CHANGELOG.md).

## Download

- `spectra-cue-obs-setup-2026-12-26.exe`: installer, for a regular OBS, a Steam one or a portable copy.
- `spectra-cue-obs-2026-12-26.zip`: the same files, for copying by hand. See `INSTALL.txt` inside.

Windows only. Needs **OBS Studio 32.1.1 or newer**. Close OBS before installing.
To update, run the new installer: it replaces the plugin and keeps your shows and settings.

The installer is not signed, so Windows warns about an unknown publisher: **More info → Run anyway**.

## Start here

Open `Documents\Spectra\example-shows\01-tour.spectra` (`01-recorrido.spectra` in Spanish) from the panel (**Docks → Spectra Cue**) and
press GO from the top. If you hear nothing, set the bus to **Monitor and output** in **Settings →
Buses**: by default OBS sends the audio only to the recording and the stream.

The [manual](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.1.1/documentation/manual/README.md)
covers the rest, with a troubleshooting chapter. It is also
[in Spanish](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.1.1/documentation/manual/es/README.md).

## Good to know

- The panel can be opened from other devices on the same network, **without a password**. Use a
  network you control.
- Tested on Windows 10 with OBS 32.2.2 and 33.0.3.
- Trimming in the waveform, automation points and moving blocks on the timeline need a mouse.
- Error messages from the engine are in English only.

Something not working? Open an [issue](https://github.com/memoriainfinita/spectra-cue-obs/issues).
