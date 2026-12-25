# The interface

The Spectra dock is divided into a transport bar, the cue list, and three
dockable panels you can show, hide, and resize.

![A show running: progress in the cue list and in Active Cues](../images/playing.png)

## Transport bar

Across the top: **GO**, **PANIC**, **Pause** / **Resume**, the show buttons
(**New**, **Open**, **Save**, **Save As**), and **Settings**. It also holds the
toggles for the surrounding panels — **Sidebar**, **Buttons**, and **Bottom
panel** — so you can collapse anything you are not using.

**Open**, **Save** and **Save As** work only from the panel inside OBS: they
open file dialogs on the machine running OBS. From a panel opened over the network
they are drawn disabled, saying so. **New** works from anywhere.

## Cue list

The centre of the panel is the active cue list, one row per cue. Columns:

| Column | Meaning |
|--------|---------|
| *(status)* | A narrow column on the left carrying the cue's live state — see below. |
| *(icon)* | The cue type's icon. |
| **#** | Cue number (unique within the show). |
| **Name** | Cue name. |
| **Pre** | Pre-wait before the cue acts. |
| **Duration** | The cue's duration. |
| **Post** | Post-wait after the cue. |
| **Next** | Continue mode — how the cue chains to the next one. |
| **Target** | What the cue points at (media file, target cue, etc.). |
| *(actions)* | Play / Pause and Stop for that row — see below. |

### Row actions

The last column carries **Play** (**Pause** while the cue runs) and **Stop** for
that one cue, without moving the playhead or firing anything else. They are
always visible, drawn muted, and brighten when you point at them or reach them
with the keyboard. Stop is greyed out while the cue is not playing.

### Toolbar

Above the list, from left to right: the **palette**, one icon per cue type (click
one to add a cue, or drag it to where it goes); **Delete**; **↑** / **↓** to move
the cue; **→** / **←** to put it into a group or take it out; **Renumber**;
**Undo** and **Redo**.

### Row colour and the status column

The row background belongs to **you**: it shows the cue's colour (see
[Working with cues](04-working-with-cues.md)) and nothing else. Everything the
cue is *doing* lives in the status column, so a coloured row never competes with
a state:

| Marker | Meaning |
|--------|---------|
| Playhead pointer | This is the standby cue — the one the next GO fires. The row also carries an outline. |
| Running / paused | The cue has live instances, playing or paused. |
| Broken | The cue cannot play as configured (for example, a missing media file). |
| Disarmed | The cue is set not to fire. |

Text colour is chosen automatically for contrast against the row's colour, so a
pale or a dark cue colour both stay readable.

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

A collapsible panel (toggle: **Bottom panel**) with tabbed editors. Everything
here is about **the selected cue**; settings that belong to the whole show live
in the Settings dialog below. Most tabs are **contextual** — they appear only
when the selected cue supports them:

| Tab | Shows | Available when |
|-----|-------|----------------|
| **Inspector** | All of the selected cue's settings. | Always. |
| **Timeline** | A group's child cues on a timeline. | The selected cue is, or is inside, a group in **Timeline** mode. |
| **Waveform** | The audio clip editor (in/out, loop, fades, automation). | The selected cue is an **audio** or **video** cue. |
| **Warp** | Corner-pin editor. | The selected cue is a **video** or **image** cue. |

When a contextual tab has nothing to show (a timeline with no group, a waveform
with no media), the panel falls back to the Inspector.

## Settings dialog

**Settings** in the transport bar opens a dialog where the show's global objects
are defined. Its navigation is split into two blocks, because they are saved in
different places:

![Settings, General: PANIC fade, autosave interval and default monitoring](../images/settings-general.png)

| Block | Sections | Saved in |
|-------|----------|----------|
| **Show** | **Buses**, **OSC**, **HTTP**, **MIDI**, **Feedback**, **Control** | The `.spectra` show file. |
| **Application** | **General**, **Network**, **Plugins** | This OBS installation, not the show. |

The dividing line is **scope, not topic**: the dialog is where you *define* a
global object (a bus, a named OSC/MIDI/HTTP destination, a trigger, a feedback
binding), while the inspector is where a cue *uses* one (which buses it sends to,
which destination it targets).

**General** holds the length of the PANIC fade, how often the show is autosaved,
and the monitoring used by buses that do not set their own. All three apply at
once, and can only be changed from the panel inside OBS.

**Plugins** lists what is installed with a switch for each; see
[Plugins](11-plugins.md). Like Network, it belongs to the machine, so from a
panel opened over the network its controls are drawn disabled.

Escape closes the dialog and returns focus to the button that opened it. While a
dialog is open the global keyboard shortcuts are inhibited, so Space will not
fire a GO by accident.

## Layout

The three panels remember their size and hidden state between sessions. Drag their
edges to resize; use the transport-bar toggles to hide or show them.
