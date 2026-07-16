# Spectra — Button Sets (slice 2b) design

Multiple named, switchable Action Button grids, mirroring the multi-list work of slice 2.
Fills the Carts section of the sidebar (renamed to Button Sets). Second symmetric axis to
cue lists: independent active pointer, same command mechanics.

## Decisions (user, this session)

- No "cart" terminology (QLab's term). The surface is Action Buttons; each named switchable
  grid is a **Button Set** ("Set N"), sidebar section **Button Sets**. Internal: `button_sets`
  / `active_set_id`.
- **Pages kept per set**: each set carries its own rows/cols/pages. Pages paginate one surface;
  sets are named switchable surfaces. Least disruptive; no removal of a working feature.
- `active_set_id` **independent** of the active list (activating a set only changes which grid
  the middle column shows).
- Changing the active set is **navigation, not dirty** (mirrors active list change).
- **Last set cannot be removed** (guard, like the last list).
- Local button hotkeys scan only the **active set** (today `app.js:626` scans the flat
  `button_layout`).

## Current model (verified in code)

- `Show` (`core/include/spectra/show.h`) holds a flat `std::vector<ButtonSlot> button_layout`
  plus `int button_rows{4}, button_cols{6}, button_pages{1}` — a single implicit grid.
- `ButtonSlot{page,row,col,key,cue_ref,cue}` (unchanged by this slice).
- `Show::find_cue` (both overloads) scans lists **and** `button_layout` owned cues
  (`core/src/show.cpp:45-51`); this is how a button's owned detached cue is triggered
  (`play_cue` → `engine.trigger(id)` → `find_cue`, `bridge_commands.cpp:112-116`,
  `engine.cpp:128-131`). `for_each_cue` (both) also visits owned button cues
  (`show.cpp:53-63`). `erase_cue` scans **lists only** (`show.cpp:75-79`) — owned button
  cues are removed through `SetButtonCommand`, not `erase_cue`.
- Live navigation plumbing (the model to mirror): the active list is exposed **top-level** in
  the snapshot (`EngineSnapshot::active_list_id`, `engine.h:38`, filled at `engine.cpp:927`;
  emitted at `bridge_snapshot.cpp:55`) in addition to living inside the serialized show, and
  the `active_list_changed` event carries `list_id`, which `sse_frame` already serialized
  (`bridge_events.cpp:12`), so the store updates `activeListId` live without a full show resend
  (`store.js:54,102-103`). `set_active_list` emits it (`engine.cpp:118-126`).
- Commands (`core/include/spectra/commands.h`): `SetButtonCommand` (full-replace of
  `button_layout`, reports owned cues lost for the engine to stop) and `SetButtonGridCommand`
  (sets `button_rows/cols/pages`).
- Bridge (`host/src/bridge_commands.cpp:323,386`): `set_button` (actions assign_ref / create /
  remove / set_key / move) and `set_button_grid`.
- Serialization: `show_io.cpp` `to_json`/`from_json` (lines 269-310) writes/reads
  `button_rows/cols/pages` + `button_layout`. The UI snapshot uses the same path
  (`bridge_snapshot.cpp:47` calls `show_to_json`), so persistence and snapshot change in one place.
- UI reads `st.show.button_layout` / `button_rows` directly (`app.js`, `action_buttons.js`).
- Engine seeds default state in its constructor (`core/src/engine.cpp:15-20`: Main list,
  `active_list_id`, Main bus) and normalizes on load (`engine.cpp:797-800`: valid `active_list_id`,
  non-empty buses).

## Data model

New struct in `show.h`, mirroring `CueList`:

```cpp
struct ButtonSet {
    std::string id;
    std::string name;
    int rows{4}, cols{6}, pages{1};
    std::vector<ButtonSlot> layout;
};
```

In `Show`: replace the flat `button_layout` / `button_rows` / `button_cols` / `button_pages`
with `std::vector<ButtonSet> button_sets;` and `std::string active_set_id;`. New helpers
`ButtonSet* find_set(const std::string& id)` and `ButtonSet* active_set()`. `find_cue` (both
overloads) and `for_each_cue` (both) iterate the slots of **every** set instead of the single
`button_layout`. `erase_cue` is unchanged (lists only).

## Migration & default seeding

- `show_io.cpp` `from_json`: if `button_sets` present, load them; else wrap the legacy
  `button_layout` + dims into one set named **"Set 1"**; else (neither) one empty default set.
  Set `active_set_id` from the JSON, falling back to `button_sets.front().id` when absent or
  invalid (so a show loaded without an Engine round-trips valid, as `test_show_json` does).
- `to_json`: serialize `button_sets` + `active_set_id`.
- Engine constructor: seed one default set (generated id, name "Set 1") and set `active_set_id`.
- Engine load normalization (near `engine.cpp:797-800`): if `button_sets` empty, seed a default
  set; if `active_set_id` invalid, fall back to `button_sets.front().id`.

## Core — event, snapshot & commands

Event & snapshot plumbing (unlike `active_list_changed`, which reused the `list_id` that
`sse_frame` already carried, sets need a dedicated field):

- `EventType::active_set_changed` added to the enum and to `event_type_name` (`events.h`).
- New field `std::string set_id;` on `Event` (`events.h`), serialized by `sse_frame` as
  `{"set_id", e.set_id}` (`bridge_events.cpp`).
- `EngineSnapshot::active_set_id` (`engine.h`), filled in `Engine::snapshot()`
  (mirror `engine.cpp:927`), and emitted top-level by `bridge_snapshot.cpp`
  (`j["active_set_id"] = snap.active_set_id`, mirror `:55`).
- `Engine::set_active_set(id)` sets `show_.active_set_id`, emits `active_set_changed` with
  `e.set_id` (navigation, does not mark dirty), mirroring `set_active_list`
  (`engine.cpp:118-126`).
- Four undoable commands mirroring the list commands (`commands.h`):
  - `AddSetCommand(id, name)`: append + activate; revert removes and restores previous active.
  - `RenameSetCommand(id, before, after)`.
  - `ReorderSetCommand(id, to_index)`: move to index, does not touch active.
  - `RemoveSetCommand(set_id, removed_cue_ids)`: reactivate a neighbour by index;
    `cues_removed_on_apply()` returns the removed set's owned button cues so the engine stops
    their instances (as `RemoveListCommand` does).
- `SetButtonCommand` and `SetButtonGridCommand` gain a `set_id` and mutate that set's `layout` /
  dims instead of the flat Show fields.

## Bridge

- Five handlers mirroring the list handlers, with `unique_set_name` ("Set N", no collision) and a
  last-set guard: `add_set`, `rename_set`, `reorder_set`, `set_active_set`, `remove_set`.
  `remove_set` collects the set's owned cue ids (recursive through owned group cues) for the
  command, like `remove_list`.
- `set_button` and `set_button_grid` gain an optional `set_id` (default = active set); they
  read/mutate that set's `layout` / dims (today they read `engine.show().button_layout` /
  `button_rows` at `bridge_commands.cpp:326,387-389`).

## UI

- `sidebar.js`: real **Button Sets** section (today a stub). `SetRow` mirrors `ListRow`
  (activate / rename on double-click / drag-reorder / delete, delete disabled when only one set).
  `postCmd` to `add_set` / `rename_set` / `reorder_set` / `set_active_set` / `remove_set`.
- `action_buttons.js`: `ActionButtonsPanel` reads the active set's `layout` and dims
  (`active_set()`), not `st.show.button_layout` / `button_rows`.
- `app.js`: button hotkey lookup scans the active set's layout (`app.js:626`).
- `store.js`: `activeSetId` initial from `snap.active_set_id` (mirror `store.js:54`) and handle
  `active_set_changed` → `{...state, activeSetId: ev.set_id}` (mirror `:102-103`), navigation,
  non-dirty. The panel selects `st.show.button_sets` by `activeSetId`.
- `strings.json`: `section_carts` → "Button Sets", `new_cart` → "New set", drop `carts_soon`;
  add rename/remove strings mirroring the list strings.
- `styles.css`: reuse the list-row styles for set rows.

## Testing

- Core: `core/tests/test_set_commands.cpp` mirroring `test_list_commands.cpp` (add/rename/
  reorder/remove with undo, last-set guard, cues removed on remove). Extend `test_show_json.cpp`
  with legacy→set migration and round-trip of `button_sets` + `active_set_id`.
- Bridge: mirror the list handler tests in `test_bridge_commands.cpp` (auto-name, last-set guard,
  `set_button`/`set_button_grid` targeting a set). Adjust `test_bridge_snapshot.cpp` for the new
  `active_set_id` field and the `button_sets` shape (it asserts the old flat button fields today).
- Adjust `test_action_buttons.cpp` (core) and `test_bundled_show.cpp` — they reference the flat
  `button_layout` / `button_rows`; migrate to `button_sets` / `active_set()`. The bundled
  `host/data/test-show.spectra` can stay in the legacy shape (exercises the migration path); if
  a test asserts its exact serialized form, update it.
- UI node: layout/sidebar tests as in slice 2.
- `host/tools/dev_server.py`: reflect the five new commands (mutate SNAPSHOT + bump GENERATION),
  change the SNAPSHOT's `show` from the flat button fields to `button_sets` + `active_set_id`,
  make `set_button`/`set_button_grid` target a set, and emit `active_set_changed`.
- `tools/debug/probe_button_sets.py`: offline CDP probe mirroring `probe_sidebar_lists.py`
  (structure, add / activate / reorder / remove, active set drives the middle column, no page
  errors).
- Deploy the plugin + UI, user smoke.

## Out of scope

- Cross-references between sets.
- Reorder-drop off-by-one refinement (v1 behaviour inherited from the list reorder).
