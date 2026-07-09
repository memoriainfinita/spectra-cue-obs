# Smoke test — 3c-3 timeline editor

Result (session 23): walked in OBS 32.1.1, all items pass. The playhead was
initially not visible due to a stale CEF panel cache; it rendered correctly
after the panel refreshed (no code change). Two enhancements added afterward
from user feedback (separate commit): block label falls back to the media file
name when the cue has no name, and a left-edge resize handle trims the start
(keeps the right edge anchored; media floors at its natural length, image free).
Open follow-up (not in this slice): click the ruler to move the playhead
(timeline seek) — needs engine seek support.

Prep: open a show that contains a `timeline` group with 2-3 media children
with different offsets (or build one: add a group · timeline, add audio/video
children into it, set different pre-waits). For the playhead checks, use a
group whose children are all finite (no looping child), or the group total is
indefinite and no playhead renders (H3).

- [x] Select a plain cue (with no timeline group playing): the bottom panel shows only the Buses tab.
- [x] Select the timeline group (or a child): a Timeline tab appears.
- [x] Timeline tab: one track per child, blocks positioned by offset, width by duration.
- [x] Zoom + / −: ruler and blocks scale; horizontal scroll works.
- [x] Drag a block body: the offset changes; releasing updates the list's pre-wait; undo (Ctrl+Z) reverts it.
- [x] Drag a block's right edge left: it shortens; the list duration updates.
- [x] Drag the edge back right: it restores up to the media's natural length and no further.
- [x] A looping child renders as an open-ended block with no resize handle; it can still be moved.
- [x] Click a block: it selects that cue (inspector follows) and the Timeline tab stays.
- [x] Play the group from its row transport (▶): selection stays on the group, the Timeline tab stays, and blocks can be dragged while it plays.
- [x] Playhead: while the group plays, the playhead sweeps left→right; global pause freezes it; resume continues.
- [x] GO the group from the transport: the list playhead advances to the next cue, but the Timeline tab keeps showing the still-playing group with its playhead (live fallback, spec §1).
- [x] Editing an offset while the group plays moves the block but not the running child (expected).
