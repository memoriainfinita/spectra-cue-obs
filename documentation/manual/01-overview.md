# What Spectra is

Spectra turns OBS into a show-control system in the mould of QLab: instead of
switching scenes by hand, you prepare a list of **cues** and fire them in order
during a performance. It runs entirely inside OBS as a dock — no separate
application, no external websocket bridge.

![OBS with the Spectra Cue dock beside the preview: transport bar, cue list, action buttons and a timeline](../images/obs-window.png)

## Core concepts

- **Show** — the document you build and save (a `.spectra` file inside its own
  folder, which also holds imported media). A show holds everything below.
- **Cue** — one action in the show. Every cue has a unique **number**, a name,
  and a **type** that decides what it does. Cues carry timing (pre-wait, duration,
  post-wait), a continue mode, and type-specific settings in the inspector.
- **Cue list** — an ordered list of cues you step through with GO. A show can hold
  several lists; one is active at a time.
- **Bus** — an audio mixing destination. Audio (and video-with-audio) cues play
  into a bus; buses have level, mute, and L/R balance. Every show has a default
  bus.
- **Button set** — a grid of **Action Buttons** for firing cues out of sequence,
  by click or keyboard key. A show can hold several sets.

## Cue types

| Type | What it does |
|------|--------------|
| **Audio** | Play a sound file into a bus, with fades, looping, and volume/pan automation. |
| **Video** | Play video to the program output, with geometry and corner-pin warp. |
| **Image** | Show a still image over the program. |
| **Control** | Act on another cue — fade, start, stop, pause, resume it, or let it out of its loop. Carries no media of its own. |
| **Group** | Hold child cues and fire them together, as a timeline, or as a playlist. |
| **OBS** | Drive OBS itself — scene, source visibility, mute, filter, transition, recording/streaming, hotkey. |
| **OSC** | Send an OSC message to a named destination. |
| **MIDI** | Send MIDI messages to a named output port. |
| **HTTP** | Send an HTTP request to a named destination. |

## How you work

1. Open or start a show.
2. Add cues, set their targets and timing in the inspector, and arrange them in
   lists (and, optionally, on button grids).
3. Run the show live: **GO** fires the standby cue and advances; **PANIC** fades
   everything out. You can also fire any cue directly, or from an Action Button or a
   bound MIDI/OSC control.

The next pages walk through the interface and each of these steps.
