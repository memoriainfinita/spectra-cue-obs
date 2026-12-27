<!-- The text of the GitHub release v0.2.0. -->

# Spectra Cue for OBS 0.2.0

Spectra Cue adds a cue list to OBS Studio: prepare the sounds, videos, images and scene changes of a
performance and fire them one by one. For theatre, live events and streaming. Free and open source,
and it collects no data.

![OBS with the Spectra Cue dock](https://raw.githubusercontent.com/memoriainfinita/spectra-cue-obs/v0.2.0/documentation/images/obs-window.png)

## What's new

**Spectra Cue now runs on a Mac**, with its own installer. The Windows version is the same one you know,
with these fixes:

- Plugging in a MIDI device while MIDI cues were firing could crash OBS.
- A MIDI device unplugged and plugged back in stayed dead until OBS was restarted. It now comes back
  on its own in a couple of seconds.
- A MIDI port that did not open left the ones after it closed, and two destinations could not share a port.
- An OSC cue that the system refuses to send now shows an error.

The full list is in the [changelog](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.0/CHANGELOG.md).

## Download

Needs **OBS Studio 32.1.1 or newer**. Close OBS before installing. To update, run the new installer: it
replaces the plugin and keeps your shows and settings.

**Windows**

- `spectra-cue-obs-setup-2026-12-27.exe`: installer, for a regular OBS, a Steam one or a portable copy.
- `spectra-cue-obs-2026-12-27.zip`: the same files, for copying by hand. See `INSTALL.txt` inside.

The installer is not signed, so Windows warns about an unknown publisher: **More info → Run anyway**.

**macOS 13 or later**, Apple or Intel

- `spectra-cue-obs-2026-12-27-macos.pkg`: installer, for your user only.
- `spectra-cue-obs-2026-12-27-macos.zip`: the same files, for copying by hand. See `INSTALL.txt` inside.

The installer is not signed by Apple, so macOS blocks it the first time: allow it in **System Settings → Privacy &
Security → Open Anyway**. [Step by step](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.0/documentation/manual/02-getting-started.md#on-a-mac).
From the zip, run the commands in `INSTALL.txt`, the last one included: without it OBS does not load the plugin.

## Start here

In the panel (**Docks → Spectra Cue**), open `Spectra/example-shows/01-tour.spectra`, in your Documents folder
(`01-recorrido.spectra` in Spanish), and press GO from the top. If you hear nothing, set the bus to **Monitor and output** in **Settings →
Buses**: by default OBS sends the audio only to the recording and the stream.

On a Mac, macOS asks whether OBS may read your Documents folder. The panel waits until you answer.

The [manual](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.0/documentation/manual/README.md)
covers the rest, with a troubleshooting chapter. It is also
[in Spanish](https://github.com/memoriainfinita/spectra-cue-obs/blob/v0.2.0/documentation/manual/es/README.md).

## Good to know

- The panel can be opened from other devices on the same network, **without a password**. Use a
  network you control.
- Tested on Windows 10 with OBS 32.2.2 and 33.0.3, and on one Apple Mac with macOS 26 and OBS 32.2.2.
  **Not yet tested on an Intel Mac.** If you try it there, tell us how it went.
- The MIDI fixes have been tested with virtual ports, not with physical devices.
- Trimming in the waveform, automation points and moving blocks on the timeline need a mouse.
- Error messages from the engine are in English only.

Something not working? Open an [issue](https://github.com/memoriainfinita/spectra-cue-obs/issues).
