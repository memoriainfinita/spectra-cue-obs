# Example shows

**English** · [Español](README.es.md)

Two shows for exercising Spectra by hand, each in English and in Spanish. Open them from the panel's **Open**
button.

| File | What it is |
|------|------------|
| `01-tour.spectra`, in Spanish `01-recorrido.spectra` | A guided tour. Every cue's name says what to do and what to expect; press GO from the top and work down. Everything in it works with nothing but OBS. |
| `02-integrations.spectra`, in Spanish `02-integraciones.spectra` | The cues that talk to something else. They need that something else running. |

Start with the tour.

## What `02-integrations.spectra` needs

Each cue is valid whether or not the other end exists, so nothing shows as
broken: without a receiver the cue simply fires into silence. That is exactly
why these live in their own show — in the tour you have to be able to tell a
working product from a missing one by looking and listening.

| Cue | Needs | Without it |
|-----|-------|------------|
| 1, OSC | A receiver on UDP `127.0.0.1:9000` | The message goes nowhere, with no error |
| 2, HTTP | A server on `http://127.0.0.1:8080` accepting `POST /example` | The request fails asynchronously and reports as a cue error |
| 3, MIDI | A virtual port named `loopMIDI Port` | The destination does not resolve and the cue reports an error |
| 4, OBS | A scene named `Spectra Example` | The scene switch does nothing |

The input trigger and the feedback binding in that show also expect
`loopMIDI Port`.

On a Mac:

- Spectra itself listens for OSC on 9000, and another program on the same Mac cannot open
  that port while OBS runs. For the first cue, change the port of its destination in
  **Settings → OSC**, or Spectra's own in **Settings → Network**.
- The system brings a virtual MIDI port, the **IAC Driver**, switched on in **Audio MIDI
  Setup → Window → Show MIDI Studio**. Put its exact name, such as `IAC Driver Bus 1`, in
  **Settings → MIDI**, and choose it again in the trigger and the feedback.

## Three things worth knowing

- **Opening a show leaves files next to it.** An autosave, and a `.bak` of the
  previous contents on every save. Both are gitignored. You may be asked "A
  newer autosave of this show exists. Restore it?" the next time you open one;
  answering **Open the saved show** keeps the file as it is in git, and saving removes the
  autosave.
- **Saving rewrites the file that is committed**, and media paths are rewritten
  relative to this folder on the way out. If you were only exploring, do not
  save.
- **Opening the tour creates bus sources in your OBS scene collection**, named
  `Spectra Bus: Main`, `Spectra Bus: FX` and `Spectra Bus: Monitor`.

## Regenerating

These files are generated, not hand-written, so a value the parser would
quietly degrade cannot get in: a `group_mode` that does not exist would load as
`none` and leave the cue reading as an unknown cue-type, while the typed struct
the generator uses will not compile. The Spanish shows are the same ones with the
names translated; a name without a translation stops the generator. Edit
`host/tools/make_example_shows.cpp`, then:

```
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe examples/shows
```

Pass the folder, not a file. Regenerating unchanged content produces a
byte-identical result, so `git diff` staying empty is the check that the
committed shows still match the generator.
