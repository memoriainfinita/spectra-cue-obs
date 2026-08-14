# Cue-Add Icon Palette — Design

Date: 2026-07-20. Implements the "paleta de iconos pulsable+arrastrable" TODO (requested
session 55 after the cue-type icons smoke, state.md). Replaces the toolbar's add-cue dropdown
with a palette of type icons that are clickable (add) and draggable into the cue list (add at
a chosen position, reusing the move-cue drop zones).

## Scope

In: a row of 5 type icons (audio, video, image, control, group) in the toolbar, replacing the
`add-cue` `Dropdown`. Click adds a cue of that type; drag onto the cue list adds it at the
dropped position using the existing before/after/into drop zones. UI-only — no C++, no bridge.
`add_cue` already accepts `type` / `mode` / `location`.

Out (deferred):

1. Choosing the group mode at creation time — a group icon adds a `timeline` group; the mode
   is changed in the inspector (which already has the `group_mode` field). The old dropdown
   listed four group modes; the palette collapses them to one icon.
2. Reordering the palette itself.
3. Palette icons for third-party cue-types beyond the generic fallback (extensibility, §7).

## Decisions (from brainstorming, user-approved)

- **Palette replaces the dropdown.** The `add-cue` `Dropdown` (`app.js:178-183`) is removed.
- **Five icons, reusing `cue_icons.mjs` `ICONS`.** audio, video, image, control, group. Each
  with a `title` = the type name. audio/video/image/control come from
  `Object.keys(st.descriptors)` (as the dropdown does today); **group is not a descriptor**
  (`inspector.js:323`), so the palette appends it explicitly — its icon is `ICONS.group` and
  clicking it calls `add("group", "timeline")`.
- **Click = add after the selection.** Same as the current `add()` (`app.js:155-160`):
  `location` is `{list_id, parent_id, index: loc.index + 1}` of the playhead cue, or the list
  end when there is no selection. Group click adds `mode: "timeline"`.
- **Drag = add at the dropped position.** While dragging over the cue list, the same
  before/after/into lines are painted as when moving a cue; on drop the cue is created there
  (`into` = inside a group). Dropping outside any row cancels (no create), like a move.
- **Click vs drag** uses the existing 4px `DRAG_THRESHOLD` (`app.js:40`).

## Interaction detail

The move-cue drag lives in `onRowPointerDown` (`app.js:48-115`): a `pointermove` handler sets
`uiState.drag = {id, overId, zone}` after the threshold, rows paint `drop-<zone>` when
`uiState.drag.overId === cue.id`, and `pointerup` calls `computeMove` + `postCmd("move_cue")`.

The palette adds a parallel gesture `onPalettePointerDown(e, type, mode)`:

- Below threshold on `pointerup` → a click: call `add(type, mode)` (the existing helper).
- Past threshold → a drag: the `pointermove` handler finds the row under the cursor
  (`elementFromPoint` → `closest("tr.cue")`) and its zone (`dropZoneFor`, `app.js:42-46`), and
  sets `uiState.drag = {addType, addMode, overId, zone}` — a variant that carries the type to
  create instead of an existing `id`. Row drop-zone painting is unchanged (it only reads
  `overId`/`zone`). On `pointerup`, if there is an `overId`, resolve the location and
  `postCmd("add_cue", {type: addType, mode?, location})`.

The `add`-variant of `uiState.drag` must not be mistaken for a move: the palette's own
`pointerup` handler owns the drop and posts `add_cue`; the row handler is not involved (the
gesture started on the palette, so only the palette's listeners are attached).

## Location resolution (DRY)

`computeMove` (`dnd_drop.mjs:46-73`) already turns `(overId, zone)` into a location, but layers
move-only guards (take-then-insert off-by-one, self/descendant, no-op) on top. Extract the
shared core:

- `resolveDropTarget(show, overId, zone) → {list_id, parent_id, index} | null` — lines 53-60:
  `into` requires `overCue` be a group; `before`/`after` use the over cue's parent and index.
- `computeMove` calls `resolveDropTarget` then applies its guards.
- The palette drop calls `resolveDropTarget` directly (no move guards — there is no cue being
  removed, and no self/descendant to avoid).

## Components / files (UI-only)

- `host/data/ui/dnd_drop.mjs`: add `resolveDropTarget`; refactor `computeMove` to use it. Pure,
  node-testable.
- `host/data/ui/app.js`: replace the `Dropdown` in `Toolbar` with the palette markup (icons
  from `ICONS`, `title` per type); add `onPalettePointerDown(e, type, mode)` mirroring
  `onRowPointerDown` but posting `add_cue` on drop and calling `add()` on click; extend the
  `uiState.drag` shape with the add variant.
- `host/data/ui/styles.css`: palette layout (clickable icons, hover, drag affordance).
- `host/data/ui/strings.json`: per-type tooltip strings; retire/adjust `add_cue`.

## Verification

- Node tests: `resolveDropTarget` for before/after/into (into only into a group; before/after
  index math); `computeMove` still passes its existing behavior after the refactor.
- CDP probe (offline, dev_server): the palette shows 5 icons; the probe verifies the **posted
  command** via `/api/lastpost` (the dev_server's `add_cue` is canned — it returns
  `{cue_id:"c1"}` and does NOT mutate the snapshot, `dev_server.py:496-497`, so there is no new
  row to observe). Assert: clicking audio posts `add_cue` (type audio) with a location after
  the selection; dragging an icon onto a row with each zone (before / after / into a group)
  posts `add_cue` with the resolved location; dropping outside any row posts no `add_cue`
  (`lastpost` unchanged). Reading `lastpost` after a drag is the pattern `probe_seek_row`
  already uses.
- Deploy + user smoke: click and drag-to-position in the real panel; group adds a timeline
  group; the palette reads clearly.

## Gap-check (2026-07-20)

Spec verified against the live toolbar / D&D / dev_server code:

1. **dev_server `add_cue` is canned (fixed).** `dev_server.py:496-497` returns `{cue_id:"c1"}`
   and does not mutate the snapshot or honor `location`, so the probe cannot observe a new row.
   Rewrote Verification to assert the posted command via `/api/lastpost` (as `probe_seek_row`
   does), not snapshot mutation.
2. **group is not a descriptor (fixed).** `Object.keys(st.descriptors)` yields
   audio/video/image/control only; the palette appends `group` explicitly with `ICONS.group`
   and `add("group","timeline")`. Clarified in Decisions.
3. **`uiState.drag` render safety (verified, no change).** Only `app.js:406` reads it in
   render, and only `overId`/`zone`; the add variant (no `id`) is safe. The move gesture's
   `pointermove`/`pointerup` read `.id` but live entirely inside `onRowPointerDown` — the
   palette gesture has its own handlers, so the two never share a `uiState.drag`.
4. **Click with no selection (verified, no change).** `add()` (`app.js:155-159`) already sends
   no `location` when `loc` is null; the backend appends to the active list. This is existing
   behavior the palette inherits unchanged.
