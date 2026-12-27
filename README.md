# Spectra Cue for OBS

**Run a show from inside OBS Studio.** Spectra Cue is a plugin that adds a cue
list to OBS: prepare the sounds, videos, images and scene changes of a performance,
and fire them one by one with a single key. It works in the spirit of QLab, for
theatre, live events and streaming.

Free and open source (GPL-3.0). It collects no data.

![A show running in OBS: the title card, then a storm with its video, sounds and timeline](documentation/images/demo.gif)

> **Status:** version 0, in active development. For Windows, and for macOS 13 or later. Needs OBS
> Studio 32.1.1 or newer. The macOS version is new: it has been tested on one Apple Mac with OBS 32.2.2,
> and not yet on an Intel one.

## Install

### Windows

1. Download the installer from the [releases page](https://github.com/memoriainfinita/spectra-cue-obs/releases).
2. Close OBS and run it. It installs into a regular OBS, a Steam one or a portable copy.
3. Start OBS. If the panel is not on screen, open it with **Docks → Spectra Cue**.

The installer is not signed, so Windows warns about an unknown publisher: **More info → Run
anyway**.

### macOS

The installer for the Mac comes with the first release after 0.1.1. Until then, [build it](BUILDING.md).

1. Download the `.pkg` from the [releases page](https://github.com/memoriainfinita/spectra-cue-obs/releases).
2. Quit OBS and open it. It is not signed by Apple, so macOS blocks it the first time: allow it in
   **System Settings → Privacy & Security → Open Anyway**. It installs for your user only.
3. Start OBS. If the panel is not on screen, open it with **Docks → Spectra Cue**.

For both there is also a zip for copying the files by hand. Details, updating and uninstalling:
[Getting started](documentation/manual/02-getting-started.md).

## First steps

1. In the panel press **Open** and choose `Spectra/example-shows/01-tour.spectra`, in your
   Documents folder.
2. Press **GO**, or the space bar with the panel focused, and work down the list. Each cue's
   name says what to do and what to expect.
3. If you hear nothing, that is OBS's default: audio goes to the recording and the stream, not to
   your speakers. Set the bus to **Monitor and output** in **Settings → Buses**.

Then start your own show with **New**. The [user manual](documentation/manual/README.md) covers the
rest, including [troubleshooting](documentation/manual/12-troubleshooting.md).

## What it does

- **Cues** for audio, video, images, groups, and for controlling other cues: fade, start, stop,
  pause, resume, or let a loop end.
- **OBS cues**: switch scene, show or hide a source, mute, filters, transitions, recording,
  streaming and hotkeys.
- **Several cue lists**, and **grids of action buttons** for whatever has no fixed place in the
  order, by click or by key.
- **Audio buses** with a level per send, balance, OBS tracks and monitoring.
- **Timeline** for the cues of a group.
- **Clip editor**: trim, fades with curves, a loop region, and volume and pan automation.
- **Corner-pin** to fit video and images onto a surface.
- **MIDI, OSC and HTTP**: fire cues from a controller (with a Learn mode), send messages to other
  equipment, and light up the controller's LEDs from the state of the show.
- **From another device**: the panel opens in a browser on the same network.
- **Extensible**: [plugins](documentation/plugin-api.md) for the panel, and an
  [HTTP API](documentation/control-api.md) that does everything the panel does.
- In **English and Spanish**, following the language of OBS, and usable from the keyboard, with
  names for screen readers. The [manual](documentation/manual/02-getting-started.md#without-a-mouse)
  lists what still needs a mouse.

![A show running, with the progress of each cue in the list and in Active Cues](documentation/images/playing.png)

![The clip editor, with a loop region and a volume envelope](documentation/images/waveform.png)

![Action buttons, each with its key](documentation/images/buttons.png)

The screenshots show *The Lighthouse*, a made-up play.

## Documentation

- [User manual](documentation/manual/README.md), also [in Spanish](documentation/manual/es/README.md)
- [Example shows](examples/shows/README.md): a guided tour and the integration cues, in English and Spanish
- [Plugin API](documentation/plugin-api.md), with a complete plugin in [`examples/shot-log`](examples/shot-log/README.md)
- [Control API](documentation/control-api.md): routes, commands and event stream
- [Changelog](CHANGELOG.md)

## Contributing

Issues and pull requests are welcome. [BUILDING.md](BUILDING.md) explains how to build the plugin
and run its tests, and what each folder holds.

## License

GPL-3.0. See [LICENSE](LICENSE). Third-party work it includes: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
