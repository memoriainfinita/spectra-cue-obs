# The interface

The Spectra dock is divided into a transport bar, the cue list, and three
dockable panels you can show, hide, and resize.

## Transport bar

Across the top: **GO**, **PANIC**, **Pause** / **Resume**, the show buttons
(**New**, **Open**, **Save**, **Save As**), and **Network**. It also holds the
toggles for the surrounding panels — **Sidebar**, **Buttons**, and **Bottom
panel** — so you can collapse anything you are not using.

## Cue list

The centre of the panel is the active cue list, one row per cue. Columns:

| Column | Meaning |
|--------|---------|
| **#** | Cue number (unique within the show). |
| **Name** | Cue name. |
| **Target** | What the cue points at (media file, target cue, etc.). |
| **Pre** | Pre-wait before the cue acts. |
| **Duration** | The cue's duration. |
| **Post** | Post-wait after the cue. |
| **Next** | Continue mode — how the cue chains to the next one. |

The cue-list toolbar: **Add…** (pick a type from the palette), **Delete**,
**Renumber**, **Undo**, **Redo**, and **Into group** / **Out of group** for
nesting cues inside a group. A row flagged **broken** cannot play as configured
(for example, a missing media file); **disarmed** means the cue is set not to
fire.

## Sidebar

A collapsible panel (toggle: **Sidebar**) with three tabs:

- **Lists & Sets** — manage **Cue Lists** and **Button Sets**: create, rename,
  reorder, remove, and choose which is active.
- **Active Cues** — everything currently playing, with **Pause All**, **Resume
  All**, and **Stop All**.
- **Log** — the most recent show events, newest first: cues starting and
  stopping, standby moves, transport changes, and errors, each with the time it
  arrived. Errors are highlighted. The buffer holds the last 200 events, lives
  in the panel only (nothing is written to disk here) and is emptied by
  **Clear** or by reloading the panel. Playback progress is excluded, so one
  playing cue does not flood it.

## Action Buttons panel

A collapsible grid (toggle: **Buttons**) for firing cues out of sequence by click
or key. Covered in [Action Buttons](08-action-buttons.md).

## Bottom panel

A collapsible panel (toggle: **Bottom panel**) with tabbed editors. Some tabs are
**contextual** — they appear only when the selected cue supports them:

| Tab | Shows | Available when |
|-----|-------|----------------|
| **Inspector** | All of the selected cue's settings. | Always. |
| **Buses** | The show's audio buses. | Always. |
| **OSC** / **MIDI** / **HTTP** | Named output destinations for those cue types. | Always. |
| **Feedback** | Bindings that light up control surfaces from show state. | Always. |
| **Control** | MIDI/OSC input bindings (triggers). | Always. |
| **Timeline** | A group's child cues on a timeline. | The selected cue is, or is inside, a group in **Timeline** mode. |
| **Waveform** | The audio clip editor (in/out, loop, fades, automation). | The selected cue is an **audio** or **video** cue. |
| **Warp** | Corner-pin editor. | The selected cue is a **video** or **image** cue. |

When a contextual tab has nothing to show (a timeline with no group, a waveform
with no media), the panel falls back to the Inspector.

## Layout

The three panels remember their size and hidden state between sessions. Drag their
edges to resize; use the transport-bar toggles to hide or show them.
