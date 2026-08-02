# Working with cues

## Adding, selecting, and removing

- **Add…** opens the cue-type palette; pick a type and a new cue is appended to
  the active list (and selected). New cues get the next free number.
- Selecting a cue moves the **playhead** to it; the inspector and the contextual
  tabs follow the selection.
- **Delete** removes the selected cue. If it is playing, Spectra asks first.
- **Renumber** renumbers the list from a **Start** number by a **Step**.
- **Undo** / **Redo** cover every edit (add, delete, edit, move, renumber, and
  the bus/button/destination edits).

## Editing in the list

**#**, **Name**, **Pre**, **Duration**, **Post** and **Next** are editable in
place: **double-click** the cell. Editable cells show a text cursor and a dotted
underline as you pass over them. Enter commits, Escape cancels.

Everything else about a cue is edited in the inspector.

## Grouping

Use **Into group** / **Out of group** to nest cues. A **group** cue holds child
cues and fires them according to its **Group mode** (see
[Cue types in depth](05-cue-types.md)).

## The inspector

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
| **Pre-wait** | Delay before the cue acts. |
| **Duration** | The cue's duration; leaving it empty uses the cue's natural length. |
| **Post-wait** | Delay after the cue, before an auto-continue fires the next cue. |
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
