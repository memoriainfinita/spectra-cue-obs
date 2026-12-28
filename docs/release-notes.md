<!-- The text of the GitHub release v0.2.1. -->

# Spectra Cue for OBS 0.2.1

Spectra Cue adds a cue list to OBS Studio: prepare the sounds, videos, images and scene changes of a
performance and fire them one by one. For theatre, live events and streaming. Free and open source,
and it collects no data.

![OBS with the Spectra Cue dock](https://raw.githubusercontent.com/memoriainfinita/spectra-cue-obs/v0.2.1/documentation/images/obs-window.png)

## What's new

Fixes for audio and video cues. If you use **Speed**, repeats, loops with a fade-out, or a duration of your
own, update:

- An audio cue with a **Speed** other than 1 read its in, out and loop points, its automation and its fade-out
  at the wrong place.
- An audio cue set to play several times played once. So did a video cue that also had an out-point.
- A looping audio cue with a fade-out faded at the end of every pass, not only the last.
- A duration longer than the file kept an audio cue from ever ending, and the fade-out from being heard.
- Only the first change of a cue's duration was kept.
- The progress bar and the seek on the waveform were off with an in-point or a speed other than 1.
- A media file replaced by another with the same name kept its old duration and waveform.

The full list is in the [changelog](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.1/CHANGELOG.md).

## Download

Needs **OBS Studio 32.1.1 or newer**. Close OBS before installing. To update, run the new installer: it
replaces the plugin and keeps your shows and settings.

**Windows**

- `spectra-cue-obs-setup-2026-12-28.exe`: installer, for a regular OBS, a Steam one or a portable copy.
- `spectra-cue-obs-2026-12-28.zip`: the same files, for copying by hand. See `INSTALL.txt` inside.

The installer is not signed, so Windows warns about an unknown publisher: **More info → Run anyway**.

**macOS**

This version is for Windows only for now. On a Mac, use
[0.2.0](https://github.com/memoriainfinita/spectra-cue-obs/releases/tag/v0.2.0), which does not have these fixes.

## Start here

In the panel (**Docks → Spectra Cue**), open `Spectra/example-shows/01-tour.spectra`, in your Documents folder
(`01-recorrido.spectra` in Spanish), and press GO from the top. If you hear nothing, set the bus to **Monitor and output** in **Settings →
Buses**: by default OBS sends the audio only to the recording and the stream.

The [manual](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.1/documentation/manual/README.md)
covers the rest, with a troubleshooting chapter. It is also
[in Spanish](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.1/documentation/manual/es/README.md).

## Good to know

- The panel can be opened from other devices on the same network, **without a password**. Use a
  network you control.
- This version is tested on Windows 10 with OBS 33.0.3. **Not tested on OBS 32
  for Windows**: the last check there, with 32.2.2, was a test build before 0.1.0. If you use it, tell us how it went.
- MIDI ports that are unplugged and plugged back in have been tested with virtual ports, not with physical devices.
- Trimming in the waveform, automation points and moving blocks on the timeline need a mouse.
- Error messages from the engine are in English only.

Something not working? Open an [issue](https://github.com/memoriainfinita/spectra-cue-obs/issues).
