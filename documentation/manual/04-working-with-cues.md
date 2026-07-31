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

## Grouping

Use **Into group** / **Out of group** to nest cues. A **group** cue holds child
cues and fires them according to its **Group mode** (see
[Cue types in depth](05-cue-types.md)).

## The inspector

Select a cue and open the **Inspector** tab. It has two sections:

- **Cue** — the fields common to every cue (below).
- A **type section** (named after the cue type) — the settings specific to that
  type. Groups show no type section. Third-party or unknown fields are shown
  read-only rather than hidden.

When you inspect an **Action Button**, an extra section shows whether it is a
**Reference** or **Owned** button, its bound **Key**, and a Remove control.

## Common fields (the Cue section)

| Field | Notes |
|-------|-------|
| **Number** | Unique within the show. |
| **Name** | Free text. |
| **Notes** | Free text. |
| **Color** | A colour swatch for the row. |
| **Pre-wait** | Delay before the cue acts. |
| **Duration** | The cue's duration; leaving it empty uses the cue's natural length. |
| **Post-wait** | Delay after the cue, before an auto-continue fires the next cue. |
| **Fade in** / **Fade out** | Fade times; when set, a **curve** selector appears. Not shown for groups or Control cues. |
| **Continue** | How the cue chains to the next one (see below). |
| **Retrigger** | What happens when a running cue is fired again: `restart`, `new_instance`, or `ignore`. |
| **Armed** | Unchecked = **disarmed**; the cue will not fire. Cues are armed by default. |
| **Choke group** | A group number (0 = none). Firing a cue stops other live cues in the same choke group. |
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

For a group cue, **Group mode** selects `timeline`, `start first enter`,
`start first exit`, or `playlist`. A **playlist** group adds **Repeat** and
**Shuffle** toggles. The modes are described in
[Cue types in depth](05-cue-types.md).
