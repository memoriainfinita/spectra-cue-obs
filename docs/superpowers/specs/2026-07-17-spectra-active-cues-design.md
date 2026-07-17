# Active Cues (sidebar slice 3) — Design

Date: 2026-07-17. Slice 3 of the QLab-style sidebar effort (state.md, designed session 46).
Fills the "Active Cues" tab stub in `host/data/ui/sidebar.js:98-99`.

## Scope

UI-only. No new core, bridge, or persistence work. Everything the tab needs already exists:

- Snapshot `live` array `{cue_id, state, paused}` (`host/src/bridge_snapshot.cpp:48-52`);
  store keeps a `live` map enriched with `progress`/`position` from `cue_progress` events
  (`host/data/ui/store.js:47-95`).
- Per-cue commands: `pause_cue`, `resume_cue`, `stop_cue`, `seek_cue`, `select`
  (`host/src/bridge_commands.cpp`).
- Global commands: `pause`, `resume`, `panic`.
- Durations in `st.durations`; time formatting in `timefmt.mjs`.

## Tab structure

Replaces the `active_cues_soon` stub. Three parts, top to bottom:

### 1. Global header

Buttons Pause All (`pause`), Resume All (`resume`), Stop All (`panic`).
Disabled when `st.live` is empty. Stop All keeps panic semantics: short fade-out,
a second press hard-cuts (`engine.cpp:641-652`) — same as the transport PANIC button.

### 2. Live cue rows (light hierarchy)

- Rows derive from the show tree: walk cues in show order and emit a row for each cue
  present in `st.live`. A live group gets its own row; its live children render indented
  below it, one visual level per real depth.
- The walk covers `show.lists` **and** `show.button_sets` owned cues (button-triggered
  cues can be live too; same traversal as core `find_cue`). In the show JSON each
  slot carries either `cue_ref` (points at a list cue, already covered by the list
  walk — skip) or an embedded `cue` object (`show_io.cpp:254-258`) — those get rows
  after the list rows. Button-set cues appear as ordinary rows.
- Order = show order (stable; rows never jump), not start order.

Each row:

- **Number · name**, state indicator (running/paused, color).
- **Draggable progress bar** — same scrub pattern as the cuelist row bar: commit on
  release via `seek_cue`; loops without finite duration are visual-only, not scrubbable
  (matches the existing `.seektrack.loop` behavior).
- **Remaining time** `m:ss` derived from `progress`/`position` × duration; open-ended
  cues show elapsed time instead.
- **Pause/resume toggle** (⏸/▶ per `paused`) → `pause_cue`/`resume_cue`.
- **Stop** (⏹) → `stop_cue`. On a group row, stop/pause act on the whole subtree
  (verified: `pause_live`/`resume_live`/`stop_now` recurse via `children_of`,
  `core/src/engine.cpp:481-495,587-595`).
- **Click on the row** (outside controls) selects the cue in the cuelist
  (inspector/timeline follow, per slice 1 sticky-tab rules). Two cases the plain
  `select` command does not cover (verified against `engine.cpp:81-84` +
  `app.js:147`):
  - Cue in a **non-active list**: `Engine::select` moves that list's playhead but
    the UI reads `playheads[activeListId]` — invisible. The row click resolves the
    owning list UI-side and posts `set_active_list` first, then `select`.
  - Cue owned by a **button set**: `list_of` is null, `select` no-ops. Row click
    does nothing for these rows (controls still work); no selection affordance.

### 3. Empty state

"No active cues" text when `st.live` is empty.

## Non-behaviors

- No auto-switch of the sidebar tab on GO (consistent with the slice 1 sticky decision);
  the user switches tabs manually.
- No live volume fader per active cue (would need a new backend seam for live instance
  gain; deferred by user decision).

## Components

- Pure helper (new `.mjs` or in `layout.mjs` sibling): flattens `(show, live)` →
  ordered row list `{cue, depth, live}`; covers lists + button sets, show order,
  group nesting. Node-testable without DOM.
- `sidebar.js`: `ActiveCueRow` component + header, wired into the `active` tab branch.
  Strings via `strings.json`; styles in `styles.css`.

## Testing

1. Node tests for the pure helper: show order, hierarchy depth, button-set cues
   included, empty live.
2. `host/tools/dev_server.py` extensions for the probe: today it seeds one live cue
   (`g1b`) and ticks `cue_progress` only for `c1`; it does not reflect
   `pause_cue`/`resume_cue`/`stop_cue` or the globals. Extend: mutate `SNAPSHOT["live"]`
   (set/clear `paused`, remove entry on stop; globals act on all entries) + `GENERATION`
   bump, same pattern as the existing list/set commands. Seed a live group with a live
   child to exercise hierarchy.
   Progress caveat (verified): `applySnapshot` hard-codes `progress: 0` for every
   snapshot live entry (`store.js:50`); bars fill only from `cue_progress` ticks, and
   the dev_server ticks only `c1`. The probe asserts bar **presence** on seeded rows
   and progress **value** only on a ticked cue (extend the ticker to the seeded live
   ids if needed).
3. CDP probe `tools/debug/probe_active_cues.py` (offline, own dev_server): header
   buttons, rows render with hierarchy, pause toggles, stop removes row, click selects,
   empty state, no page errors.
4. Deploy (UI files to installed `data\ui\`) + OBS relaunch + user smoke.
