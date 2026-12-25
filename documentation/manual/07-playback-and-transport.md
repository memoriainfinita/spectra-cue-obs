# Playback and transport

## GO and the playhead

The **playhead** marks the standby cue — the one the next GO will fire.

- **GO** fires the playhead cue and advances the playhead to the next cue.
- **Select previous / next cue** (or clicking a row, or the **↑** / **↓** keys
  while the panel has focus) moves the playhead without firing.

A cue's **Continue** mode (see [Working with cues](04-working-with-cues.md)) can
chain the next cue automatically, so one GO can run a whole sequence.

## Firing out of sequence

You do not have to run cues in order:

- **Play** a cue directly from its row — this fires it out of sequence, honouring
  its retrigger policy.
- Fire cues from **Action Buttons** (by click or key) — see
  [Action Buttons](08-action-buttons.md).
- Fire cues from bound **MIDI/OSC** controls — see
  [External control](09-external-control.md).

## Per-cue and whole-transport controls

Per-cue controls act on that cue's live instances only:

- From a cue's **row**: **Play** (fire out of sequence), **Pause** while it runs,
  and **Stop**.
- From **Active Cues** (per running cue): **Pause** / **Resume**, **Devamp**
  (leave a loop and play the tail out — shown while looping), **Stop**, and a
  progress bar you can scrub.

Whole transport: **Pause** / **Resume** affect everything playing; **PANIC**
fades everything out and stops it, over the time set in **Settings → General**
(half a second by default). A second PANIC during that fade cuts at once.

## Active Cues

The **Active Cues** sidebar tab lists everything currently playing, nested under
their groups, and marks cues that are looping (vamping). It has **Pause All**,
**Resume All**, and **Stop All**.

## Timeline and Load to Time

- The **Timeline** tab (for timeline groups) shows the group's children on a time
  ruler; you can scrub and seek within it.
- **Load to Time** arms a stopped cue to a start position: seek the cue while it
  is stopped, and the next time it fires it starts from that point.
