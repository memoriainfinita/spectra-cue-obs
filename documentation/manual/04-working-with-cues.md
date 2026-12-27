# Working with cues

## Adding, selecting, and removing

- The **palette** at the left of the toolbar has one icon per cue type. Click one
  to append a cue of that type to the active list, or drag it onto the list to
  place it. New cues get the next free number.
- Selecting a cue moves the **playhead** to it; the inspector and the contextual
  tabs follow the selection.
- **Delete** removes the selected cue. If it is playing, Spectra asks first.
- **Renumber** renumbers the list from a **Start** number by a **Step**.
- **Undo** / **Redo** cover every edit (add, delete, edit, move, renumber, and
  the bus/button/destination edits).

## Selecting several cues

| Gesture | Effect |
|---------|--------|
| **Click** | Selects one cue and moves the playhead to it. |
| **Ctrl+click** | Adds a cue to the selection, or removes it. The selection is never left empty. |
| **Shift+click** | Selects the range between the anchor and the cue you click, in the order the list shows them. |
| **Shift+↑ / ↓** | Grows or shrinks the range one row at a time. |
| **Ctrl+A** | Selects every cue in the active list. |

The **anchor** is the cue the playhead sits on. It stays put while a range is
drawn, so shift-clicking again redraws the range from the same end.

**Delete** and dragging act on the whole selection: dragging any selected row
moves the block, and dragging a row that is *not* selected reduces the selection
to that row and moves only it. Deleting asks first if any of them is playing.

Firing a cue with **GO** collapses the selection to the cue that fired. Someone
selecting a cue on another panel does not: your working set is yours.

The selection lasts as long as the panel is open. Reloading the panel loses it,
as it loses the zoom level and the open tab.

## Editing in the list

**#**, **Name**, **Pre**, **Duration**, **Post** and **Next** are editable in
place: **double-click** the cell. Editable cells show a text cursor and a dotted
underline as you pass over them. Enter commits, Escape cancels.

Everything else about a cue is edited in the inspector.

## Grouping

Use **→** (into group) and **←** (out of group) in the toolbar to nest cues, or
drag them onto the group. A **group** cue holds child
cues and fires them according to its **Group mode** (see
[Cue types in depth](05-cue-types.md)).

## The inspector

![The inspector of an audio cue, with the Identity, Audio, Timing and Behavior sections](../images/inspector.png)

Select a cue and open the **Inspector** tab. Its fields are grouped into
collapsible sections, in this order:

| Section | Holds |
|---------|-------|
| **Identity** | Number, Name, Notes, Color. |
| *‹type›* | The settings specific to the cue type, named after it. Groups show no type section. Third-party or unknown fields are shown read-only rather than hidden. |
| **Timing** | Pre-wait, Duration, Post-wait, Fade in / Fade out and their curves. |
| **Behavior** | Continue, Retrigger, Armed, Choke group, and (for groups) Group mode and the playlist toggles. Collapsed by default: these are the fields you set once. |
| **Buttons** | Only when you inspect an **Action Button**: whether it is a **Reference** or **Owned** button, its bound **Key**, and a Remove control. |

Each section remembers whether you left it open or collapsed, between sessions.

## Editing several cues at once

With more than one cue selected, the inspector header counts them instead of
naming one, and editing a field applies it to **all of them as a single undo
step**.

A field the selected cues do not agree on shows a dash (**—**) instead of a
value: a checkbox goes to its indeterminate state, a drop-down shows the dash in
place of a choice, and the structure editors (Sends, OSC arguments, HTTP headers,
MIDI messages) carry the dash on their label. Setting any of them writes your
value to every selected cue.

Two fields stay on the anchor on purpose:

- **Number**, because a number is unique within the show.
- **Name**, because naming a block of cues the same thing is rarely what anyone
  means.

The **type section** appears only when every selected cue is of the same type,
since its fields belong to that type. With a mixed selection the inspector says
so rather than showing the fields of one of them.

Editing one setting of a type does **not** disturb the others: setting the same
volume across five audio cues leaves each one its own file and in-point.

### Two limits worth knowing

- **A field showing a dash cannot be emptied across the selection.** Leaving it
  untouched writes nothing — which is what stops a stray click from wiping the
  value on every selected cue — and that also means there is no way to type
  "nothing" into it. To clear a value, do it one cue at a time.
- **A fader showing mixed values sits at the anchor's position**, because a
  slider cannot be blank. The dash appears in its dB readout instead. Moving it
  applies that level to the whole selection.

## Copying cues

| Key | Does |
|-----|------|
| **Ctrl+C** | Copies the selection to the panel's clipboard. |
| **Ctrl+X** | Copies it and deletes the originals. |
| **Ctrl+V** | Pastes after the selection, at its level; at the end of the list when nothing is selected. |
| **Ctrl+D** | Duplicates the selection in place. Does **not** touch the clipboard. |

Each of these is a single undo step, however many cues it moved.

**The clipboard belongs to this panel**, not to the show: two panels are two
operators, and one shared clipboard would have you overwriting each other
mid-show. It survives opening another show, so a block can be carried across.
It does not survive reloading the panel.

Copying a **group** takes its children with it. Pasted cues are given new
numbers, counting on from the highest number in the show; the children of a
pasted group are numbered off their new parent. Use **Renumber** afterwards if
you want the block to sit in a particular numbering.

### What happens to references

A cue can point at things: a fade points at another cue, an audio cue sends to
buses, an OSC or MIDI or HTTP cue names a destination. When you paste:

- If the reference points at something **inside the block you copied**, it
  follows the copy. A fade copied together with the cue it fades will fade the
  new copy, not the original.
- If it points **outside**, and that thing is still there, it is kept.
- Buses and destinations are also matched **by name**, which is what makes
  pasting into another show work: the bus called *FX* over there is a different
  bus, but it is the one you meant.
- If nothing matches: a send falls back to the **default bus**, and a target or
  a destination is **cleared** and the cue is marked broken, so you can see it
  and fix it. The panel says how many references it could not keep.

Triggers, feedback and Action Button assignments do not travel with a copied
cue: what is copied is the cue, not its wiring to the outside.

If you cut a cue that is playing, Spectra asks first. Cancelling that leaves the
clipboard loaded — the copy happened, only the delete did not.

## Identity fields

| Field | Notes |
|-------|-------|
| **Number** | Unique within the show. |
| **Name** | Free text. |
| **Notes** | Free text. |
| **Color** | A palette of six colours, plus **None** and a **Custom** picker for any other colour. The colour fills the whole row in the cue list, so a block of cues reads as a block. Applying a colour to a **group** colours the group and all of its children, and a single Undo puts them all back. |

## Timing fields

| Field | Notes |
|-------|-------|
| **Pre-wait (ms)** | Delay before the cue acts. |
| **Duration (ms)** | The cue's duration; leaving it empty uses the cue's natural length. In Audio and Video cues it sets **Media out**; with **Loop** on, it is the length of one pass. |
| **Post-wait (ms)** | Delay after the cue, before an auto-continue fires the next cue. |
| **Fade in** / **Fade out** | Fade times; when set, a **curve** selector appears. Not shown for groups or Control cues. |

## Behavior fields

| Field | Notes |
|-------|-------|
| **Continue** | How the cue chains to the next one (see below). |
| **Retrigger** | What happens when a running cue is fired again: **Restart**, **New instance**, or **Ignore**. |
| **Armed** | Unchecked = **disarmed**; the cue will not fire. Cues are armed by default. |
| **Choke group** | A dropdown: **None**, any choke group already used in the show, or **New group**. Firing a cue stops other live cues in the same choke group, each one honouring its own fade-out. |
| **Group mode** | Groups only (see below). |

### Time entry

Time fields accept `1:23.5` (m:s), `5.25s` (seconds), or a plain number of
milliseconds; they display back in the friendly form. Clearing Duration makes it
indefinite (natural length).

### Fade curves

When a fade time is set, its curve can be **Linear**, **Ease in**, **Ease out**,
or **S-curve**.

### Continue modes

| Mode | Effect |
|------|--------|
| **Do not continue** | The cue does not chain; the next GO fires the next cue. |
| **Auto-continue** | Fires the next cue after this cue's post-wait. |
| **Auto-follow** | Fires the next cue when this cue finishes. |

### Group fields

For a group cue, **Group mode** selects **Timeline**, **Start first, enter
group**, **Start first, exit group**, or **Playlist**. A **Playlist** group adds
**Repeat** and **Shuffle** toggles. The modes are described in
[Cue types in depth](05-cue-types.md).
