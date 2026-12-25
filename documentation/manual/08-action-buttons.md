# Action Buttons

Action Buttons are a grid of pads for firing cues out of sequence — by click or by
keyboard key. They live in the collapsible **Buttons** panel.

## Button sets and the grid

A show can hold several **button sets**; one is active at a time (manage and
switch them in the sidebar's **Lists & Sets** tab). Each set is a grid with a
number of **Rows** and **Columns**, set in Edit mode, and can have several
**pages** (**+**, also in Edit mode, adds one).

![A grid of action buttons, each with its cue number, name and key](../images/buttons.png)

## Edit vs. play

The panel has an **Edit** / **Play** toggle:

- In **Edit**, you arrange the grid — assign, create, move, key, and remove
  buttons.
- In **Play**, clicking a button **fires** its cue and right-clicking stops it.

## Two kinds of button

- **Reference** — points at an existing cue in a cue list. Firing the button
  fires that cue.
- **Owned** — carries its own cue, created directly on the button (**Create
  action**), not present in any list.

## Arranging buttons (Edit mode)

![The grid in Edit mode, with a plus sign on each empty cell](../images/buttons-edit.png)

- **Assign** — drag a cue from the cue list onto a cell (makes a Reference button).
- **Create action** — press the **+** of an empty cell and choose a type (makes an
  Owned button).
- **Move** — drag a button to another cell; dropping onto an occupied cell swaps
  them.
- **Remove** — the **✕** on the button clears the cell.
- **Key** — bind a keyboard key to a button (select the button and press the key
  in its inspector). Keys are unique across the set; assigning a key steals it
  from any other button. Space and Escape are reserved.

Selecting a button shows its cue in the inspector, with an extra section marking
it **Reference** or **Owned** and exposing its **Key** and a Remove control.
