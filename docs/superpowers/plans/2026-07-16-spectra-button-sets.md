# Button Sets (slice 2b) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Turn the single implicit Action Buttons grid into multiple named, switchable Button Sets, mirroring the multi-list work of slice 2.

**Architecture:** Replace `Show`'s flat `button_layout` + `button_rows/cols/pages` with `std::vector<ButtonSet>` + `active_set_id`. Add a live-navigation event (`active_set_changed`) with dedicated `Event::set_id` plumbing, four undoable commands mirroring the list commands, five bridge handlers, and the sidebar's Button Sets section. Independent active pointer; changing the active set is navigation, not a dirty edit.

**Tech Stack:** C++17 core/host (Catch2), Preact/htm UI (node test runner), Python dev_server + CDP probe.

## Global Constraints

- No product names ("QLab" etc.) in code comments; docs may use them.
- Build: prepend `C:\Program Files\CMake\bin` to PATH; use absolute or `-S`/`-B` paths.
- Core tests: `cmake -S core -B core/build` + `cmake --build core/build --config Debug`, run `core\build\Debug\spectra-core-tests.exe`.
- Host tests: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- Do not run two `cmake --build` on the same build dir concurrently (PDB C1041).
- User-facing term is **Button Set** ("Set N"); never "cart". Internal ids `button_sets` / `active_set_id`.
- Verify every interface against the real code before each task (files drift).

---

## File Structure

- `core/include/spectra/show.h` — `ButtonSet` struct; `Show` fields + `find_set`/`active_set`.
- `core/src/show.cpp` — `find_set`/`active_set`; `find_cue`/`for_each_cue` over all sets.
- `core/src/show_io.cpp` — serialize `button_sets`/`active_set_id`; migrate legacy flat.
- `core/include/spectra/commands.h` — `SetButtonCommand`/`SetButtonGridCommand` gain `set_id`; `AddSetCommand`/`RenameSetCommand`/`ReorderSetCommand`/`RemoveSetCommand`.
- `core/src/commands.cpp` — `RemoveSetCommand::apply/revert` out-of-line.
- `core/include/spectra/events.h` — `active_set_changed`; `Event::set_id`.
- `core/include/spectra/engine.h` — `set_active_set`; `EngineSnapshot::active_set_id`.
- `core/src/engine.cpp` — seed default set; `set_active_set`; `load_show` normalization; `snapshot()`.
- `host/src/bridge_events.cpp` — `sse_frame` serializes `set_id`.
- `host/src/bridge_snapshot.cpp` — emit top-level `active_set_id`.
- `host/src/bridge_commands.cpp` — `set_button`/`set_button_grid` target a set; 5 set handlers + `unique_set_name`.
- `host/data/ui/action_buttons.mjs` — `activeSet` helper.
- `host/data/ui/action_buttons.js` — panel reads the active set.
- `host/data/ui/app.js` — hotkey scans active set; Sidebar gets `editingSetId`.
- `host/data/ui/store.js` — `activeSetId` init + `active_set_changed`.
- `host/data/ui/sidebar.js` — Button Sets section (`SetRow`).
- `host/data/ui/strings.json`, `styles.css` — strings + row styles.
- `host/tools/dev_server.py` — reflect set commands; reshape SNAPSHOT.
- `tools/debug/probe_button_sets.py` — offline CDP probe.
- Tests: `core/tests/test_set_commands.cpp` (new); update `test_show_json.cpp`, `test_action_buttons.cpp`, `test_bundled_show.cpp`, `test_bridge_snapshot.cpp`, `test_bridge_commands.cpp`.

---

## Task 1: Model swap — ButtonSet + serialization + all C++ consumers

The Show model change forces every C++ consumer to change together (compile gate). One atomic refactor commit, TDD'd by a migration round-trip test.

**Files:**
- Modify: `core/include/spectra/show.h`, `core/src/show.cpp`, `core/src/show_io.cpp`, `core/include/spectra/commands.h`, `core/src/engine.cpp` (constructor seed + `load_show` normalization), `host/src/bridge_commands.cpp:323-393`
- Test: `core/tests/test_show_json.cpp`, `core/tests/test_action_buttons.cpp`, `host/tests/test_bridge_snapshot.cpp` (`test_bundled_show.cpp` verified clean — no button-field references)

**Interfaces:**
- Produces: `struct ButtonSet { std::string id, name; int rows{4}, cols{6}, pages{1}; std::vector<ButtonSlot> layout; };`
- Produces: `Show::button_sets` (`std::vector<ButtonSet>`), `Show::active_set_id` (`std::string`), `Show::find_set(const std::string&) -> ButtonSet*`, `Show::active_set() -> ButtonSet*`.
- Produces: `SetButtonCommand(std::string set_id, std::string label, std::vector<ButtonSlot> before, std::vector<ButtonSlot> after)`, `SetButtonGridCommand(std::string set_id, int rows, int cols, int pages)`.
- Consumes: `spectra::new_id()`, `spectra::ButtonSlot`.

- [ ] **Step 1: Write the failing migration test** in `core/tests/test_show_json.cpp` (append):

```cpp
TEST_CASE("legacy flat button layout migrates to a single Set 1", "[show_json][sets]") {
    nlohmann::json j = {
        {"name", "Legacy"},
        {"button_rows", 3}, {"button_cols", 5}, {"button_pages", 2},
        {"button_layout", nlohmann::json::array({
            {{"page", 0}, {"row", 1}, {"col", 2}, {"key", "a"}, {"cue_ref", "c1"}}
        })},
    };
    auto res = spectra::show_from_json(j);
    REQUIRE(res.ok);
    const spectra::Show& s = res.show;   // ShowParseResult{ ok, show, error }
    REQUIRE(s.button_sets.size() == 1);
    REQUIRE(s.button_sets[0].name == "Set 1");
    REQUIRE(s.button_sets[0].rows == 3);
    REQUIRE(s.button_sets[0].cols == 5);
    REQUIRE(s.button_sets[0].pages == 2);
    REQUIRE(s.button_sets[0].layout.size() == 1);
    REQUIRE(s.button_sets[0].layout[0].cue_ref == "c1");
    REQUIRE(s.active_set_id == s.button_sets[0].id);
}

TEST_CASE("button_sets round-trip through json", "[show_json][sets]") {
    spectra::Show s;
    spectra::ButtonSet a; a.id = "SA"; a.name = "Set 1"; a.rows = 2; a.cols = 2; a.pages = 1;
    spectra::ButtonSet b; b.id = "SB"; b.name = "Set 2";
    s.button_sets = {a, b}; s.active_set_id = "SB";
    auto res = spectra::show_from_json(spectra::show_to_json(s));
    REQUIRE(res.ok);
    REQUIRE(res.show.button_sets.size() == 2);
    REQUIRE(res.show.button_sets[1].id == "SB");
    REQUIRE(res.show.active_set_id == "SB");
}
```

- [ ] **Step 2: Run to verify it fails** (won't compile — `button_sets` unknown):

Run: `cmake --build core/build --config Debug`
Expected: FAIL (no member `button_sets`).

- [ ] **Step 3: Add the `ButtonSet` struct and swap `Show` fields** in `show.h`. After the `CueList` struct add:

```cpp
struct ButtonSet {
    std::string id;
    std::string name;
    int rows{4}, cols{6}, pages{1};
    std::vector<ButtonSlot> layout;
};
```

In `Show`, replace the four flat button fields:

```cpp
    std::vector<ButtonSet> button_sets;
    std::string active_set_id;
```

Add declarations next to `find_list`/`active_list`:

```cpp
    ButtonSet* find_set(const std::string& id);
    ButtonSet* active_set();
```

- [ ] **Step 4: Implement helpers and update cue scans** in `show.cpp`. Add:

```cpp
ButtonSet* Show::find_set(const std::string& id) {
    for (ButtonSet& s : button_sets)
        if (s.id == id) return &s;
    return nullptr;
}
ButtonSet* Show::active_set() { return find_set(active_set_id); }
```

In `find_cue` replace the `button_layout` loop with:

```cpp
    for (auto& set : button_sets)
        for (auto& s : set.layout)
            if (s.cue && s.cue->id == id) return &*s.cue;
```

In `for_each_cue(non-const)` replace the `button_layout` loop with:

```cpp
    for (auto& set : button_sets)
        for (auto& s : set.layout) if (s.cue) fn(*s.cue);
```

Seed a default set so `active_set()` is never null on a live engine (the engine-based test fixes in Step 8 rely on it). In `engine.cpp`, at the end of the constructor (after line 20, `show_.buses.push_back(Bus::main());`):

```cpp
    ButtonSet set0;
    set0.id = new_id();
    set0.name = "Set 1";
    show_.button_sets.push_back(set0);
    show_.active_set_id = show_.button_sets.front().id;
```

And in `load_show`, after the active-list normalization (after line 798):

```cpp
    if (show_.button_sets.empty()) {
        ButtonSet set0; set0.id = new_id(); set0.name = "Set 1";
        show_.button_sets.push_back(set0);
    }
    if (!show_.find_set(show_.active_set_id))
        show_.active_set_id = show_.button_sets.front().id;
```

- [ ] **Step 5: Update `SetButtonCommand`/`SetButtonGridCommand`** in `commands.h` to target a set:

```cpp
class SetButtonGridCommand : public Command {
public:
    SetButtonGridCommand(std::string set_id, int rows, int cols, int pages)
        : set_id_(std::move(set_id)), rows_(rows), cols_(cols), pages_(pages) {}
    void apply(Show& show) override {
        if (ButtonSet* s = show.find_set(set_id_)) {
            br_ = s->rows; bc_ = s->cols; bp_ = s->pages;
            s->rows = rows_; s->cols = cols_; s->pages = pages_;
        }
    }
    void revert(Show& show) override {
        if (ButtonSet* s = show.find_set(set_id_)) {
            s->rows = br_; s->cols = bc_; s->pages = bp_;
        }
    }
    std::string label() const override { return "Set button grid"; }
private:
    std::string set_id_;
    int rows_, cols_, pages_;
    int br_{0}, bc_{0}, bp_{0};
};
```

`SetButtonCommand`: add a leading `std::string set_id_;`, take it in the ctor first, and target the set's layout:

```cpp
    SetButtonCommand(std::string set_id, std::string label,
                     std::vector<ButtonSlot> before, std::vector<ButtonSlot> after)
        : set_id_(std::move(set_id)), label_(std::move(label)),
          before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override { if (ButtonSet* s = show.find_set(set_id_)) s->layout = after_; }
    void revert(Show& show) override { if (ButtonSet* s = show.find_set(set_id_)) s->layout = before_; }
```

(`owned_lost` and the `cues_removed_*` overrides stay unchanged — they diff `before_`/`after_`.)

- [ ] **Step 6: Update serialization** in `show_io.cpp`. Factor slot json helpers (place near the top of the anonymous namespace, before `show_to_json`):

```cpp
nlohmann::json slot_to_json(const ButtonSlot& s) {
    nlohmann::json js = {{"page", s.page}, {"row", s.row}, {"col", s.col}, {"key", s.key}};
    if (!s.cue_ref.empty()) js["cue_ref"] = s.cue_ref;
    else if (s.cue) js["cue"] = cue_to_json(*s.cue);
    return js;
}
ButtonSlot slot_from_json(const nlohmann::json& js) {
    ButtonSlot slot;
    slot.page = js.value("page", 0);
    slot.row = js.value("row", 0);
    slot.col = js.value("col", 0);
    slot.key = js.value("key", "");
    slot.cue_ref = js.value("cue_ref", "");
    if (js.contains("cue")) slot.cue = cue_from_json(js["cue"]);
    return slot;
}
```

Replace the `to_json` button block (lines ~269-279) with:

```cpp
    j["active_set_id"] = show.active_set_id;
    j["button_sets"] = nlohmann::json::array();
    for (const ButtonSet& set : show.button_sets) {
        nlohmann::json js = {{"id", set.id}, {"name", set.name},
                             {"rows", set.rows}, {"cols", set.cols}, {"pages", set.pages}};
        js["layout"] = nlohmann::json::array();
        for (const ButtonSlot& s : set.layout) js["layout"].push_back(slot_to_json(s));
        j["button_sets"].push_back(std::move(js));
    }
```

Replace the `from_json` button block (lines ~299-311) with:

```cpp
        if (j.contains("button_sets") && j["button_sets"].is_array()) {
            for (const auto& js : j["button_sets"]) {
                ButtonSet set;
                set.id = js.value("id", new_id());
                set.name = js.value("name", "");
                set.rows = js.value("rows", 4);
                set.cols = js.value("cols", 6);
                set.pages = js.value("pages", 1);
                for (const auto& jslot : js.value("layout", nlohmann::json::array()))
                    set.layout.push_back(slot_from_json(jslot));
                s.button_sets.push_back(std::move(set));
            }
        } else {
            ButtonSet set;
            set.id = new_id();
            set.name = "Set 1";
            set.rows = j.value("button_rows", 4);
            set.cols = j.value("button_cols", 6);
            set.pages = j.value("button_pages", 1);
            for (const auto& jslot : j.value("button_layout", nlohmann::json::array()))
                set.layout.push_back(slot_from_json(jslot));
            s.button_sets.push_back(std::move(set));
        }
        s.active_set_id = j.value("active_set_id", "");
        if (!s.find_set(s.active_set_id) && !s.button_sets.empty())
            s.active_set_id = s.button_sets.front().id;
```

- [ ] **Step 7: Update the bridge** in `bridge_commands.cpp`. In `set_button` (from line 323) resolve the set first and target its layout:

```cpp
        if (cmd == "set_button") {
            const std::string action = body.value("action", std::string());
            int page = body.value("page", 0), row = body.value("row", 0), col = body.value("col", 0);
            std::string set_id = body.value("set_id", engine.show().active_set_id);
            spectra::ButtonSet* set = engine.show().find_set(set_id);
            if (!set) return {false, "no such set"};
            std::vector<spectra::ButtonSlot> before = set->layout;
            std::vector<spectra::ButtonSlot> layout = before;   // mutated below
```

(the `at`/`erase_at` lambdas and the action branches are unchanged.) Replace the final execute:

```cpp
            engine.execute_command(std::make_unique<spectra::SetButtonCommand>(
                set_id, label, std::move(before), std::move(layout)));
            return {true, {}};
```

In `set_button_grid` (line 386):

```cpp
        if (cmd == "set_button_grid") {
            std::string set_id = body.value("set_id", engine.show().active_set_id);
            spectra::ButtonSet* set = engine.show().find_set(set_id);
            if (!set) return {false, "no such set"};
            int rows = body.value("rows", set->rows);
            int cols = body.value("cols", set->cols);
            int pages = body.value("pages", set->pages);
            engine.execute_command(
                std::make_unique<spectra::SetButtonGridCommand>(set_id, rows, cols, pages));
            return {true, {}};
        }
```

- [ ] **Step 8: Fix the existing tests** that reference the flat fields. Grep first:

Run: `grep -rn "button_layout\|button_rows\|button_cols\|button_pages\|SetButtonCommand\|SetButtonGridCommand" core/tests host/tests`
Expected hits: `core/tests/test_action_buttons.cpp` (many) and `host/tests/test_bridge_snapshot.cpp:165`. `test_bundled_show.cpp` has none.

Two mechanical rules:
- **Reads:** `show.button_layout` → `show.active_set()->layout`; `show.button_rows/cols/pages` → `show.active_set()->rows/cols/pages`. Where the show comes from an `Engine`, `active_set()` is non-null (the constructor seeding from Step 4); for a bare hand-built `Show`, seed one first: `ButtonSet bs; bs.id = "S1"; s.button_sets = {bs}; s.active_set_id = "S1";` (put the initial `layout`/dims on `bs`).
- **Commands:** both take `set_id` first now. A bare-`Show` unit test must seed a set and pass its id:
  - `SetButtonGridCommand(3, 10, 4)` → `SetButtonGridCommand("S1", 3, 10, 4)`, and assert `s.find_set("S1")->rows/cols/pages`.
  - `SetButtonCommand("Assign button", before, after)` → `SetButtonCommand("S1", "Assign button", before, after)`, and assert `s.find_set("S1")->layout`.
  - The `SetButtonCommand cmd(...)` cases that only call `cues_removed_on_apply/revert()` still need the `set_id` first arg (any string) — the diff logic ignores it.
  - In the engine cases (`removing an owned button stops its live instance`, `validate_all marks a broken owned button cue`), `engine.show().button_layout.push_back(own)` → `engine.show().active_set()->layout.push_back(own)`, `before = engine.show().button_layout` → `= engine.show().active_set()->layout`, and pass `engine.show().active_set_id` as the command's `set_id`.
- `test_bridge_snapshot.cpp:165` (`snapshot reports duration for an owned button cue`): `f.engine.show().button_layout.push_back(own)` → `f.engine.show().active_set()->layout.push_back(own)`.

- [ ] **Step 9: Build core + host tests, verify pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Then: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (including the two new `[sets]` cases).

- [ ] **Step 10: Commit**

```bash
git add core host
git commit -m "refactor(core): Show button_sets replaces flat button layout

ButtonSet{id,name,rows,cols,pages,layout} vector + active_set_id;
find_set/active_set; find_cue/for_each_cue over all sets; engine seeds
a default Set 1 + normalizes on load; SetButton* commands target a set;
show_io migrates legacy flat -> Set 1; bridge set_button/set_button_grid
target the active set."
```

---

## Task 2: Core event — active_set_changed + set_active_set + snapshot field

**Files:**
- Modify: `core/include/spectra/events.h`, `core/include/spectra/engine.h`, `core/src/engine.cpp`
- Test: `core/tests/test_set_commands.cpp` (new file, first cases)

**Interfaces:**
- Produces: `EventType::active_set_changed`, `Event::set_id` (`std::string`), `Engine::set_active_set(const std::string&)`, `EngineSnapshot::active_set_id` (`std::string`).
- Consumes: `Show::find_set`, `Show::active_set_id`.

- [ ] **Step 1: Write the failing test** — create `core/tests/test_set_commands.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show.h>
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct SetFixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};   // seeds one default set "Set 1"
    SetFixture() {
        ButtonSet s2; s2.id = "S2"; s2.name = "Second";
        engine.show().button_sets.push_back(s2);
    }
};
}  // namespace

TEST_CASE("engine seeds one default button set", "[sets]") {
    SetFixture f;
    REQUIRE(f.engine.show().button_sets.size() == 2);   // default + S2
    REQUIRE(f.engine.show().active_set()->name == "Set 1");
    REQUIRE(!f.engine.show().active_set_id.empty());
}

TEST_CASE("set_active_set emits active_set_changed for an existing set", "[sets]") {
    SetFixture f;
    std::vector<Event> seen;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_set_changed) seen.push_back(e);
    });
    f.engine.set_active_set("S2");
    REQUIRE(seen.size() == 1);
    REQUIRE(seen[0].set_id == "S2");
    REQUIRE(f.engine.show().active_set_id == "S2");
}

TEST_CASE("set_active_set on an unknown set emits nothing", "[sets]") {
    SetFixture f;
    std::string before = f.engine.show().active_set_id;
    int count = 0;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_set_changed) ++count;
    });
    f.engine.set_active_set("nope");
    REQUIRE(count == 0);
    REQUIRE(f.engine.show().active_set_id == before);
}

TEST_CASE("snapshot exposes active_set_id", "[sets]") {
    SetFixture f;
    f.engine.set_active_set("S2");
    REQUIRE(f.engine.snapshot().active_set_id == "S2");
}
```

Add `tests/test_set_commands.cpp` to the `add_executable(spectra-core-tests ...)` source list in `core/CMakeLists.txt` (right after `tests/test_list_commands.cpp`, line ~54).

- [ ] **Step 2: Run to verify it fails**

Run: `cmake -S core -B core/build && cmake --build core/build --config Debug`
Expected: FAIL (no `active_set_changed` / `set_active_set` / `active_set_id`).

- [ ] **Step 3: Add the event type** in `events.h`: add `active_set_changed,` after `active_list_changed,` in the enum, and `case EventType::active_set_changed: return "active_set_changed";` in `event_type_name`. Add `std::string set_id;` to `Event` after `std::string list_id;`.

- [ ] **Step 4: Declare and implement the engine bits.** (The default-set seeding in the constructor and `load_show` was already done in Task 1 Step 4.) In `engine.h`: add `void set_active_set(const std::string& set_id);` near `set_active_list`, and `std::string active_set_id;` to `EngineSnapshot` after `active_list_id`.

Add `set_active_set` after `set_active_list` (mirror lines 118-126):

```cpp
void Engine::set_active_set(const std::string& set_id) {
    if (!show_.find_set(set_id)) return;
    show_.active_set_id = set_id;
    Event e;
    e.type = EventType::active_set_changed;
    e.set_id = set_id;
    e.time = timeline_.now();
    bus_.emit(e);
}
```

In `snapshot()` after line 927 (`snap.active_list_id = ...`) add:

```cpp
    snap.active_set_id = show_.active_set_id;
```

- [ ] **Step 5: Build and run**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add core
git commit -m "feat(core): active_set_changed event + set_active_set + snapshot field

Dedicated Event::set_id (sets can't reuse list_id). Engine seeds a
default Set 1 and normalizes on load; snapshot exposes active_set_id."
```

---

## Task 3: Host wiring — sse_frame set_id + snapshot active_set_id

**Files:**
- Modify: `host/src/bridge_events.cpp:9-21`, `host/src/bridge_snapshot.cpp:55`
- Test: `host/tests/test_bridge_snapshot.cpp` (or the SSE frame test if one exists — grep `sse_frame`)

**Interfaces:**
- Consumes: `Event::set_id`, `EngineSnapshot::active_set_id`.
- Produces: SSE frames carry `"set_id"`; snapshot json carries top-level `"active_set_id"`.

- [ ] **Step 1: Write/extend the failing test.** In `test_bridge_snapshot.cpp`, in the `snapshot carries show, playheads, transport and durations` test, after the `REQUIRE(j["active_list_id"] == "L");` line (~50) add:

```cpp
    REQUIRE(j.contains("active_set_id"));
    REQUIRE(j["active_set_id"] == f.engine.show().active_set_id);
```

(The fixture loads the show via `f.engine.load_show(...)`, so the engine's seeded default set gives a non-empty `active_set_id`.)

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: FAIL (no `active_set_id` in json).

- [ ] **Step 3: Implement.** In `bridge_events.cpp` add to the `sse_frame` json (after the `list_id` line):

```cpp
        {"set_id", e.set_id},
```

In `bridge_snapshot.cpp` after line 55 (`j["active_list_id"] = snap.active_list_id;`):

```cpp
    j["active_set_id"] = snap.active_set_id;
```

- [ ] **Step 4: Build and run**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src
git commit -m "feat(host): sse_frame carries set_id; snapshot emits active_set_id"
```

---

## Task 4: Core commands — Add/Rename/Reorder/RemoveSetCommand

**Files:**
- Modify: `core/include/spectra/commands.h`, `core/src/commands.cpp`
- Test: `core/tests/test_set_commands.cpp` (append)

**Interfaces:**
- Produces: `AddSetCommand(std::string id, std::string name)`, `RenameSetCommand(std::string id, std::string before, std::string after)`, `ReorderSetCommand(std::string id, std::size_t to_index)`, `RemoveSetCommand(std::string set_id, std::vector<std::string> removed_cue_ids)`.

- [ ] **Step 1: Write the failing tests** — append to `test_set_commands.cpp` (mirror `test_list_commands.cpp`):

```cpp
TEST_CASE("AddSetCommand appends an empty set and activates it, undoable", "[sets]") {
    Show s;
    ButtonSet a; a.id = "S1"; a.name = "One"; s.button_sets = {a}; s.active_set_id = "S1";
    UndoStack st;
    st.execute(std::make_unique<AddSetCommand>("Sx", "Two"), s);
    REQUIRE(s.button_sets.size() == 2);
    REQUIRE(s.find_set("Sx") != nullptr);
    REQUIRE(s.find_set("Sx")->layout.empty());
    REQUIRE(s.active_set_id == "Sx");
    st.undo(s);
    REQUIRE(s.find_set("Sx") == nullptr);
    REQUIRE(s.active_set_id == "S1");
    st.redo(s);
    REQUIRE(s.active_set_id == "Sx");
}

TEST_CASE("RenameSetCommand swaps the name, undoable", "[sets]") {
    Show s;
    ButtonSet a; a.id = "S1"; a.name = "One"; s.button_sets = {a}; s.active_set_id = "S1";
    UndoStack st;
    st.execute(std::make_unique<RenameSetCommand>("S1", "One", "Renamed"), s);
    REQUIRE(s.find_set("S1")->name == "Renamed");
    st.undo(s);
    REQUIRE(s.find_set("S1")->name == "One");
}

TEST_CASE("ReorderSetCommand moves a set and restores order on undo", "[sets]") {
    Show s;
    ButtonSet a; a.id = "A"; ButtonSet b; b.id = "B"; ButtonSet c; c.id = "C";
    s.button_sets = {a, b, c}; s.active_set_id = "A";
    UndoStack st;
    st.execute(std::make_unique<ReorderSetCommand>("C", 0), s);
    REQUIRE(s.button_sets[0].id == "C");
    REQUIRE(s.active_set_id == "A");
    st.undo(s);
    REQUIRE(s.button_sets[0].id == "A");
    REQUIRE(s.button_sets[2].id == "C");
}

TEST_CASE("RemoveSetCommand removes an active set, reactivates neighbour, undoable", "[sets]") {
    Show s;
    ButtonSet a; a.id = "A"; ButtonSet b; b.id = "B";
    ButtonSlot slot; slot.cue = Cue::make("1", "audio"); slot.cue->id = "own1"; b.layout = {slot};
    ButtonSet d; d.id = "D";
    s.button_sets = {a, b, d}; s.active_set_id = "B";
    UndoStack st;
    st.execute(std::make_unique<RemoveSetCommand>("B", std::vector<std::string>{"own1"}), s);
    REQUIRE(s.find_set("B") == nullptr);
    REQUIRE(s.active_set_id == "A");
    st.undo(s);
    REQUIRE(s.find_set("B") != nullptr);
    REQUIRE(s.button_sets[1].id == "B");
    REQUIRE(s.active_set_id == "B");
}

TEST_CASE("RemoveSetCommand reports removed owned cue ids", "[sets]") {
    RemoveSetCommand cmd("B", {"own1", "own2"});
    REQUIRE(cmd.cues_removed_on_apply() == std::vector<std::string>{"own1", "own2"});
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL (commands undefined).

- [ ] **Step 3: Add the commands** in `commands.h` (after `RemoveListCommand`). `AddSetCommand`, `RenameSetCommand`, `ReorderSetCommand` inline (mirror the list versions, substituting `button_sets`/`active_set_id`/`find_set`/`ButtonSet`):

```cpp
class AddSetCommand : public Command {
public:
    AddSetCommand(std::string id, std::string name)
        : id_(std::move(id)), name_(std::move(name)) {}
    void apply(Show& show) override {
        prev_active_ = show.active_set_id;
        ButtonSet s; s.id = id_; s.name = name_;
        show.button_sets.push_back(std::move(s));
        show.active_set_id = id_;
    }
    void revert(Show& show) override {
        show.button_sets.erase(std::remove_if(show.button_sets.begin(), show.button_sets.end(),
                                   [this](const ButtonSet& s) { return s.id == id_; }),
                               show.button_sets.end());
        show.active_set_id = prev_active_;
    }
    std::string label() const override { return "Add set " + name_; }
private:
    std::string id_, name_, prev_active_;
};

class RenameSetCommand : public Command {
public:
    RenameSetCommand(std::string id, std::string before, std::string after)
        : id_(std::move(id)), before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override { if (ButtonSet* s = show.find_set(id_)) s->name = after_; }
    void revert(Show& show) override { if (ButtonSet* s = show.find_set(id_)) s->name = before_; }
    std::string label() const override { return "Rename set " + after_; }
private:
    std::string id_, before_, after_;
};

class ReorderSetCommand : public Command {
public:
    ReorderSetCommand(std::string id, std::size_t to_index)
        : id_(std::move(id)), to_(to_index) {}
    void apply(Show& show) override { move_to(show, to_, from_, true); }
    void revert(Show& show) override { std::size_t dummy; move_to(show, from_, dummy, false); }
    std::string label() const override { return "Reorder sets"; }
private:
    void move_to(Show& show, std::size_t dest, std::size_t& record_from, bool record) {
        auto& v = show.button_sets;
        auto it = std::find_if(v.begin(), v.end(),
                               [this](const ButtonSet& s) { return s.id == id_; });
        if (it == v.end()) return;
        if (record) record_from = static_cast<std::size_t>(it - v.begin());
        ButtonSet moved = std::move(*it);
        v.erase(it);
        std::size_t at = std::min(dest, v.size());
        v.insert(v.begin() + static_cast<std::ptrdiff_t>(at), std::move(moved));
    }
    std::string id_;
    std::size_t to_{0}, from_{0};
};

class RemoveSetCommand : public Command {
public:
    RemoveSetCommand(std::string set_id, std::vector<std::string> removed_cue_ids)
        : set_id_(std::move(set_id)), removed_(std::move(removed_cue_ids)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove set"; }
    std::vector<std::string> cues_removed_on_apply() const override { return removed_; }
private:
    std::string set_id_;
    std::vector<std::string> removed_;
    std::optional<ButtonSet> removed_set_;
    std::size_t index_{0};
    std::string prev_active_;
};
```

- [ ] **Step 4: Implement `RemoveSetCommand` out-of-line** in `commands.cpp` (after `RemoveListCommand::revert`, mirror lines 51-72):

```cpp
void RemoveSetCommand::apply(Show& show) {
    prev_active_ = show.active_set_id;
    for (std::size_t i = 0; i < show.button_sets.size(); ++i) {
        if (show.button_sets[i].id != set_id_) continue;
        index_ = i;
        removed_set_ = show.button_sets[i];
        if (show.active_set_id == set_id_ && show.button_sets.size() > 1) {
            std::size_t n = i > 0 ? i - 1 : 1;
            show.active_set_id = show.button_sets[n].id;
        }
        show.button_sets.erase(show.button_sets.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
}

void RemoveSetCommand::revert(Show& show) {
    if (!removed_set_) return;
    std::size_t at = std::min(index_, show.button_sets.size());
    show.button_sets.insert(show.button_sets.begin() + static_cast<std::ptrdiff_t>(at), *removed_set_);
    show.active_set_id = prev_active_;
}
```

- [ ] **Step 5: Build and run**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add core
git commit -m "feat(core): AddSet/RenameSet/ReorderSet/RemoveSet commands"
```

---

## Task 5: Bridge handlers — add/rename/reorder/set_active/remove_set

**Files:**
- Modify: `host/src/bridge_commands.cpp` (helpers ~48-56; handler block ~267-309)
- Test: `host/tests/test_bridge_commands.cpp` (append; mirror the list handler tests — grep `add_list` there)

**Interfaces:**
- Produces: commands `add_set` (returns `{set_id, name}`), `rename_set`, `reorder_set`, `set_active_set`, `remove_set`.
- Consumes: `unique_set_name(const Show&)`, `collect_cue_ids`, `Engine::set_active_set`, the Task 4 commands.

- [ ] **Step 1: Write the failing tests** in `test_bridge_commands.cpp` (mirror the list handler tests; use the file's existing bridge fixture — grep how `add_list` is driven):

```cpp
TEST_CASE("add_set appends a uniquely-named set and activates it", "[bridge][sets]") {
    // ... build ctx/engine as the add_list test does ...
    auto r = apply_command(ctx, {{"cmd", "add_set"}});
    REQUIRE(r.ok);
    REQUIRE(engine.show().button_sets.size() == 2);   // default + new
    REQUIRE(r.data["name"] == "Set 2");
    REQUIRE(engine.show().active_set_id == r.data["set_id"]);
}

TEST_CASE("remove_set refuses the last set", "[bridge][sets]") {
    // engine has exactly one default set
    auto r = apply_command(ctx, {{"cmd", "remove_set"}, {"set_id", engine.show().active_set_id}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(engine.show().button_sets.size() == 1);
}

TEST_CASE("set_button targets a named set", "[bridge][sets]") {
    apply_command(ctx, {{"cmd", "add_set"}});   // Set 2 now active
    std::string s2 = engine.show().active_set_id;
    auto r = apply_command(ctx, {{"cmd", "set_button"}, {"action", "create"},
        {"type", "audio"}, {"page", 0}, {"row", 0}, {"col", 0}, {"set_id", s2}});
    REQUIRE(r.ok);
    REQUIRE(engine.show().find_set(s2)->layout.size() == 1);
}
```

(Match the file's actual bridge fixture and result-type field names — the exact `r.data` access mirrors the `add_list` test.)

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL (unknown commands).

- [ ] **Step 3: Add `unique_set_name`** in the anonymous namespace (after `unique_list_name`, ~line 56):

```cpp
std::string unique_set_name(const spectra::Show& show) {
    for (int n = 1; ; ++n) {
        std::string cand = "Set " + std::to_string(n);
        bool taken = false;
        for (const auto& s : show.button_sets)
            if (s.name == cand) { taken = true; break; }
        if (!taken) return cand;
    }
}
```

- [ ] **Step 4: Add the five handlers** after the `remove_list` block (~line 309):

```cpp
        if (cmd == "add_set") {
            std::string id = spectra::new_id();
            std::string name = unique_set_name(engine.show());
            engine.execute_command(std::make_unique<spectra::AddSetCommand>(id, name));
            CommandResult r{true, {}};
            r.data = {{"set_id", id}, {"name", name}};
            return r;
        }
        if (cmd == "rename_set") {
            std::string id = body.value("set_id", std::string());
            spectra::ButtonSet* s = engine.show().find_set(id);
            if (!s) return {false, "no such set"};
            std::string name = body.value("name", s->name);
            engine.execute_command(std::make_unique<spectra::RenameSetCommand>(id, s->name, name));
            return {true, {}};
        }
        if (cmd == "reorder_set") {
            std::string id = body.value("set_id", std::string());
            if (!engine.show().find_set(id)) return {false, "no such set"};
            std::size_t index = body.value("index", std::size_t{0});
            engine.execute_command(std::make_unique<spectra::ReorderSetCommand>(id, index));
            return {true, {}};
        }
        if (cmd == "set_active_set") {
            std::string id = body.value("set_id", std::string());
            if (!engine.show().find_set(id)) return {false, "no such set"};
            engine.set_active_set(id);
            return {true, {}};
        }
        if (cmd == "remove_set") {
            std::string id = body.value("set_id", std::string());
            if (engine.show().button_sets.size() <= 1)
                return {false, "a show keeps at least one set"};
            spectra::ButtonSet* s = engine.show().find_set(id);
            if (!s) return {false, "no such set"};
            std::vector<std::string> ids;
            for (const auto& slot : s->layout)
                if (slot.cue) { ids.push_back(slot.cue->id); collect_cue_ids(slot.cue->children, ids); }
            engine.execute_command(std::make_unique<spectra::RemoveSetCommand>(id, std::move(ids)));
            return {true, {}};
        }
```

- [ ] **Step 5: Build and run**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host
git commit -m "feat(host): bridge add/rename/reorder/set_active/remove_set handlers"
```

---

## Task 6: UI panel — active set drives the buttons column + hotkeys + store

**Files:**
- Modify: `host/data/ui/action_buttons.mjs`, `host/data/ui/action_buttons.js:55-96`, `host/data/ui/app.js:618-632`, `host/data/ui/store.js:10,54,102-103`
- Test: `host/data/ui/action_buttons.test.mjs` (append)

**Interfaces:**
- Produces: `activeSet(show, activeSetId) -> ButtonSet | null` (pure).
- Consumes: `st.activeSetId` from the store; `st.show.button_sets`.

- [ ] **Step 1: Write the failing test** — append to `action_buttons.test.mjs` (the file uses `node:test` + `node:assert/strict`). Add `activeSet` to the existing top import from `./action_buttons.mjs` (line 4-5), then append:

```js
test("activeSet selects by id, falls back to first, null when empty", () => {
  const show = { button_sets: [{ id: "A" }, { id: "B" }], active_set_id: "B" };
  assert.equal(activeSet(show, "B").id, "B");
  assert.equal(activeSet(show, "zzz").id, "A");   // fallback to first
  assert.equal(activeSet({ button_sets: [] }, "x"), null);
});
```

- [ ] **Step 2: Run to verify it fails**

Run: `node --test host/data/ui/action_buttons.test.mjs`
Expected: FAIL (`activeSet` not exported).

- [ ] **Step 3: Add the helper** to `action_buttons.mjs`:

```js
export function activeSet(show, activeSetId) {
  const sets = (show && show.button_sets) || [];
  return sets.find((s) => s.id === activeSetId) || sets[0] || null;
}
```

- [ ] **Step 4: Wire the panel** in `action_buttons.js`. At the top of `ActionButtonsPanel` replace the flat reads (lines 58-60, 70):

```js
  const set = activeSet(show, st.activeSetId);
  if (!set) return html`<div class="ab-panel empty">${S.no_show || ""}</div>`;
  const page = Math.min(ui.abPage || 0, (set.pages || 1) - 1);
  const rows = set.rows || 4, cols = set.cols || 6;
  const layout = set.layout || [];
```

and `const pages = set.pages || 1;` (was line 70). Add `activeSet` to the import from `/action_buttons.mjs` (line 5). Thread `set.id` into the two posters so edits target the shown set:

```js
  const postGrid = (patch) => postCmd("set_button_grid", { set_id: set.id, rows, cols, pages, ...patch });
```

and in every `postCmd("set_button", {...})` call inside `cell(...)` add `set_id: set.id`. Pass `set` (or its id) into `cell` — extend the `cell` signature with a trailing `setId` arg and include `set_id: setId` in its three `set_button` posts (create/remove/move). Update the `cells.push(cell(...))` call and `onCellPointerDown`'s move post accordingly.

- [ ] **Step 5: Wire the hotkey** in `app.js` (lines 624-626): replace

```js
      const page = Math.min(uiState.abPage || 0, (st.show.button_pages || 1) - 1);
      const slot = (st.show.button_layout || []).find((s) => s.page === page && s.key === e.key);
```

with

```js
      const set = activeSet(st.show, st.activeSetId);
      if (!set) return;
      const page = Math.min(uiState.abPage || 0, (set.pages || 1) - 1);
      const slot = (set.layout || []).find((s) => s.page === page && s.key === e.key);
```

Import `activeSet` alongside `resolveButtonCue` at the top of `app.js` (line 11).

- [ ] **Step 6: Wire the store** in `store.js`: add `activeSetId: ""` to the initial state (near line 10); `activeSetId: snap.active_set_id` in the snapshot reducer (near line 54); and a case (near line 102):

```js
        case "active_set_changed":
          state = { ...state, activeSetId: ev.set_id }; notify(); return;
```

- [ ] **Step 7: Run node tests**

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS (whole UI suite).

- [ ] **Step 8: Commit**

```bash
git add host/data/ui
git commit -m "feat(ui): action buttons panel reads the active set; hotkeys + store"
```

---

## Task 7: UI sidebar — Button Sets section

**Files:**
- Modify: `host/data/ui/sidebar.js`, `host/data/ui/app.js:565-566` (Sidebar props), `host/data/ui/strings.json`, `host/data/ui/styles.css`
- Test: covered by the probe (Task 9); no new node test (sidebar rows mirror list rows already tested)

**Interfaces:**
- Consumes: `st.show.button_sets`, `st.activeSetId`, `postCmd`.

- [ ] **Step 1: Add `SetRow` and render the section** in `sidebar.js`. Add a `SetRow` mirroring `ListRow` (posts `set_active_set` / `rename_set` / `reorder_set` / `remove_set`, keys `set_id`, drag `text/set`):

```js
function setName(s) { return s.name && s.name.length ? s.name : "Set"; }

function SetRow({ s, active, editing, setEditingSetId }) {
  const activate = () => { if (!editing) postCmd("set_active_set", { set_id: s.id }); };
  const commit = (el, cancelled) => {
    if (el.dataset.done) return;
    el.dataset.done = "1";
    const v = el.value;
    setEditingSetId(null);
    if (!cancelled && v !== s.name) postCmd("rename_set", { set_id: s.id, name: v });
  };
  return html`<div class=${"list-row" + (active ? " active" : "")}
      draggable=${!editing}
      onClick=${activate}
      onDblClick=${(e) => { e.stopPropagation(); setEditingSetId(s.id); }}
      onDragStart=${(e) => { e.dataTransfer.setData("text/set", s.id); }}
      onDragOver=${(e) => e.preventDefault()}
      onDrop=${(e) => {
        e.preventDefault();
        const src = e.dataTransfer.getData("text/set");
        if (src && src !== s.id) postCmd("reorder_set", { set_id: src, index: s.index });
      }}>
    ${editing
      ? html`<input class="list-edit" size="1" defaultValue=${s.name}
          ref=${(el) => { if (el && !el.dataset.focused) { el.dataset.focused = "1"; el.focus(); el.select(); } }}
          onClick=${(e) => e.stopPropagation()}
          onBlur=${(e) => commit(e.target, e.target.dataset.cancel === "1")}
          onKeyDown=${(e) => {
            if (e.key === "Enter") commit(e.target, false);
            else if (e.key === "Escape") { e.target.dataset.cancel = "1"; commit(e.target, true); }
          }} />`
      : html`<span class="list-name">${setName(s)}</span>`}
    <button class="list-del" title=${S.remove_set} disabled=${!s.removable}
      onClick=${(e) => { e.stopPropagation();
        if (s.removable) postCmd("remove_set", { set_id: s.id }); }}>✕</button>
  </div>`;
}
```

Extend the `Sidebar` signature to accept `editingSetId, setEditingSetId` and replace the Carts stub block (lines 68-70) with the real section:

```js
          <div class="sidebar-section-label">${S.section_sets}</div>
          ${sets.map((s, i) => html`<${SetRow}
            s=${{ ...s, index: i, removable: sets.length > 1 }}
            active=${s.id === st.activeSetId}
            editing=${editingSetId === s.id}
            setEditingSetId=${setEditingSetId} />`)}
          <button class="sidebar-new" onClick=${() => postCmd("add_set")}>${S.new_set}</button>
```

with `const sets = (st.show && st.show.button_sets) || [];` added near the top of `Sidebar`.

- [ ] **Step 2: Thread state through `app.js`.** Add `editingSetId: null` to the `uiState` object (line ~22, alongside `editingListId: null`) and the setter after `setEditingListId` (line ~28):

```js
function setEditingSetId(v) { uiState.editingSetId = v; draw(store.getState()); }
```

Pass both to `<Sidebar ...>` (lines 565-566):

```js
          <${Sidebar} st=${st} tab=${uiState.sidebarTab} setTab=${setSidebarTab}
            editingListId=${uiState.editingListId} setEditingListId=${setEditingListId}
            editingSetId=${uiState.editingSetId} setEditingSetId=${setEditingSetId} />
```

- [ ] **Step 3: Strings.** In `strings.json` (current values verified): `"section_carts": "Carts"` → key `"section_sets": "Button Sets"`; `"new_cart": "+ New Cart"` → `"new_set": "+ New Set"` (keep the `+` to match `"new_list": "+ New List"`); remove `"carts_soon": "Carts — coming soon"`; change `"tab_lists": "Lists & Carts"` → `"Lists & Sets"`; add `"remove_set": "Remove set"`. Grep `section_carts\|new_cart\|carts_soon` across `host/data/ui` and repoint every reference to the new keys (`sidebar.js` uses `S.section_sets`/`S.new_set`/`S.remove_set`).

- [ ] **Step 4: CSS.** `SetRow` reuses `.list-row` / `.list-name` / `.list-edit` / `.list-del` — no new rules needed. If the Carts stub had dedicated rules (`carts_soon`), remove the now-dead ones. Grep `carts` in `styles.css`.

- [ ] **Step 5: Sanity-run the UI suite** (nothing should regress)

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui
git commit -m "feat(ui): sidebar Button Sets section (add/activate/rename/reorder/remove)"
```

---

## Task 8: dev_server — reflect set commands + reshape SNAPSHOT

**Files:**
- Modify: `host/tools/dev_server.py` (SNAPSHOT ~17-65; `apply_set_button`/`apply_set_button_grid` ~157-217; command dispatch ~294-381)

**Interfaces:**
- Produces: the offline server mirrors `add_set`/`rename_set`/`reorder_set`/`set_active_set`/`remove_set` and serves `button_sets` + `active_set_id`.

- [ ] **Step 1: Reshape the SNAPSHOT `show`.** Replace the flat `button_rows/cols/pages` + `button_layout` (lines 18-...) with a `button_sets` array and `active_set_id`, e.g.:

```python
    "show": {"format_version": 3, "name": "Dev Show", "active_list_id": "L",
             "active_set_id": "SET1",
             "button_sets": [
                 {"id": "SET1", "name": "Set 1", "rows": 4, "cols": 6, "pages": 2,
                  "layout": [ <the existing slot dicts> ]},
             ],
             "lists": [ ... ]},
```

Add top-level `"active_set_id": "SET1"` next to the existing top-level `"active_list_id": "L"` (line 65).

- [ ] **Step 2: Point `apply_set_button`/`apply_set_button_grid` at a set.** Resolve the target set (default = `SNAPSHOT["active_set_id"]`, override with `cmd.get("set_id")`) and mutate `set["layout"]` / `set["rows"|"cols"|"pages"]` instead of `show["button_layout"]` / `show["button_rows"]`. Helper:

```python
def _active_set(cmd):
    show = SNAPSHOT["show"]
    sid = cmd.get("set_id") or show.get("active_set_id")
    for s in show.get("button_sets", []):
        if s["id"] == sid: return s
    return show["button_sets"][0]
```

Use `s = _active_set(cmd); layout = s.get("layout", [])` and write back to `s["layout"]` / `s["rows"]` etc.

- [ ] **Step 3: Add the five set commands** in the dispatch (mirror the `add_list`/`rename_list`/`reorder_list`/`remove_list`/`set_active_list` blocks at 326-381), operating on `SNAPSHOT["show"]["button_sets"]` and `active_set_id` at both top level and inside `show`. `add_set` auto-names "Set N" and returns `{"set_id": ..., "name": ...}`; `remove_set` reactivates a neighbour by index and refuses the last set; `set_active_set` sets both `active_set_id` slots. Bump `GENERATION` on each mutating command.

- [ ] **Step 4: Smoke the server by hand.** Start it and curl a couple of commands:

Run (background): `python host/tools/dev_server.py`
Then: `curl -s -XPOST localhost:8765/cmd -d '{"cmd":"add_set"}'` and `curl -s localhost:8765/snapshot | python -m json.tool | grep -A3 button_sets`
Expected: a second set appears; `active_set_id` follows it. Kill the server (by CommandLine) when done.

- [ ] **Step 5: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(ui): dev_server reflects button set commands + button_sets snapshot"
```

---

## Task 9: CDP probe — probe_button_sets.py

**Files:**
- Create: `tools/debug/probe_button_sets.py` (mirror `tools/debug/probe_sidebar_lists.py`)

**Interfaces:**
- Consumes: the dev_server (Task 8), the sidebar (Task 7), the panel (Task 6).

- [ ] **Step 1: Copy `probe_sidebar_lists.py` to `probe_button_sets.py`** and retarget it. Read `probe_sidebar_lists.py` first (do not rewrite from scratch — reuse its dev_server bootstrap, Chrome headless launch with `--window-size 1400,1400`, `awaitPromise:true`+`returnByValue:true` eval, cache-disabled reload, and `finally` cleanup with a `chrome` guard). Adapt the assertions to Button Sets:
  - the Button Sets section renders with the seeded "Set 1";
  - `add_set` adds a row and it becomes active;
  - clicking a set row posts `set_active_set` and the Action Buttons panel switches to that set's grid (assert the panel's row/col count or an owned button reflects the active set);
  - `remove_set` removes a row; the last set's ✕ is disabled;
  - reorder via drag posts `reorder_set`;
  - no page errors (protocol-level `Runtime.exceptionThrown`).
  Wait for readiness on `.list-row` inside the Button Sets section after the show loads (the static tabs render before the show).

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_button_sets.py`
Expected: `PASS` with all assertions. (Restart its dev_server between runs — the SNAPSHOT mutates.)

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_button_sets.py
git commit -m "test(ui): CDP probe for button set management"
```

---

## Task 10: Deploy + smoke

**Files:** none (build + install + run).

- [ ] **Step 1: Recompile the plugin** (RelWithDebInfo, the config from state.md Build). Close OBS first (the dll is locked while OBS runs — authorized to close/relaunch OBS).

Run the plugin configure+build from `state.md` → "Plugin OBS", target `spectra-obs`.
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll`.

- [ ] **Step 2: Back up and deploy.** Back up the installed dll (`spectra-obs.dll.YYYYMMDD-HHMMSS.bak`) under `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\`, copy the new dll, and copy the changed UI files to the installed `data\ui\`: `action_buttons.js`, `action_buttons.mjs`, `app.js`, `store.js`, `sidebar.js`, `strings.json`, `styles.css`.

- [ ] **Step 3: Relaunch OBS (Steam)** and hand off to the user for smoke.

- [ ] **Step 4: On user OK**, mark the slice 2b TODO done in `state.md`, add a History entry (session number, commits, tropiezos), and note slice 3 (Active Cues) is next. Commit `docs: record slice 2b execution`.

---

## Self-Review

**Spec coverage:**
- Data model (ButtonSet + fields + helpers) → Task 1. ✓
- Migration & default seeding → Task 1 (show_io) + Task 2 (engine seed/normalize). ✓
- Event/snapshot plumbing (active_set_changed, set_id, active_set_id) → Task 2 (core) + Task 3 (host). ✓
- find_cue/for_each_cue over all sets → Task 1. ✓
- Commands (Add/Rename/Reorder/RemoveSet) → Task 4. ✓
- SetButton*/set_button/set_button_grid targeting a set → Task 1. ✓
- Bridge handlers + unique_set_name + last-set guard → Task 5. ✓
- UI panel/hotkey/store → Task 6; sidebar section + strings + css → Task 7. ✓
- dev_server → Task 8; probe → Task 9; deploy+smoke → Task 10. ✓
- Test updates (test_action_buttons/test_bundled_show/test_bridge_snapshot/test_show_json) → Task 1 + Task 3. ✓

**Placeholder scan:** no TODOs. Task 5's bridge tests and Task 9's probe are written against fixtures/scaffolds the executor adapts to the real files (flagged inline), not code placeholders.

**Type consistency:** `active_set_id`, `button_sets`, `find_set`, `active_set`, `set_id` (Event/bridge param), `activeSetId` (store/UI), `activeSet(show, activeSetId)` used consistently across tasks. `add_set` returns `{set_id, name}` (not `list_id`) — the dev_server and bridge agree.
