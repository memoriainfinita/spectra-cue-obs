# Action Buttons

Action Buttons are a grid of pads for firing cues out of sequence — by click or by
keyboard key. They live in the collapsible **Buttons** panel.

## Button sets and the grid

A show can hold several **button sets**; one is active at a time (manage and
switch them in the sidebar's **Lists & Sets** tab). Each set is a grid with a
number of **Rows** and **Cols**, and can have multiple **pages** (add one with the
**+** control).

## Edit vs. play

The panel has an **Edit** / **Play** toggle:

- In **Edit**, you arrange the grid — assign, create, move, key, and remove
  buttons.
- Otherwise, clicking a button **fires** its cue.

## Two kinds of button

- **Reference** — points at an existing cue in a cue list. Firing the button
  fires that cue.
- **Owned** — carries its own cue, created directly on the button (**Create
  action**), not present in any list.

## Arranging buttons (Edit mode)

- **Assign** an existing cue to a cell (makes a Reference button).
- **Create action** — make an Owned cue of a chosen type in a cell.
- **Move** — drag a button to another cell; dropping onto an occupied cell swaps
  them.
- **Remove** — clear a cell.
- **Key** — bind a keyboard key to a button (select the button and press the key
  in its inspector). Keys are unique across the set; assigning a key steals it
  from any other button. Space and Escape are reserved.

Selecting a button shows its cue in the inspector, with an extra section marking
it **Reference** or **Owned** and exposing its **Key** and a Remove control.
