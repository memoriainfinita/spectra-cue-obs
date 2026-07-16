# Sidebar + Multi Cue-Lists (slice 2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a right-hand sidebar that manages multiple cue-lists (create, rename, reorder, remove, switch active) with full undo, backed by new core commands, bridge commands, and a new `active_list_changed` event.

**Architecture:** Core gains four undoable commands (Add/Rename/Reorder/Remove list) mirroring the bus commands, plus a navigation-only `set_active_list` that now emits an event. The bridge exposes five commands. The UI adds a third `main-row` column (`sidebar.js`), a store event handler, and sidebar layout persistence. Carts and Active Cues are stubbed for later slices.

**Tech Stack:** C++17 (core + host, Catch2 tests), Preact+htm ES modules (UI, `node --test` for pure modules), Python `dev_server.py` + CDP probe for offline UI verification.

## Global Constraints

- No product names (QLab etc.) in code or comments; docs may mention them.
- Core commands never touch OBS/Qt; all edits go through `UndoStack` via `Engine::execute_command`.
- `set_active_list` is navigation, NOT undoable, and does NOT mark the show modified (user decision).
- List removal leaves dangling button `cue_ref`/control-cue targets as-is (consistent with single-cue delete today); no ref pruning in this slice.
- Auto list name is "Cue List N" with N the smallest integer not colliding with an existing list name.
- CMake: `cmake -S core -B core/build && cmake --build core/build --config Debug`, run `core\build\Debug\spectra-core-tests.exe`. Host: `cmake -S host -B host/build && cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`. Prepend `C:\Program Files\CMake\bin` to PATH; use absolute paths.
- UI node tests: `node --test host/data/ui/` from the repo root.

---

### Task 1: Core — `active_list_changed` event + `set_active_list` emits it

**Files:**
- Modify: `core/include/spectra/events.h` (enum + name)
- Modify: `core/src/engine.cpp:118-120` (`set_active_list`)
- Create: `core/tests/test_list_commands.cpp`
- Modify: `core/CMakeLists.txt` (register the new test file)

**Interfaces:**
- Produces: `EventType::active_list_changed`; `Engine::set_active_list(const std::string&)` now emits an `Event{type=active_list_changed, list_id=<id>}` when the list exists.

- [ ] **Step 1: Register the new test file in CMake**

In `core/CMakeLists.txt`, after `tests/test_action_buttons.cpp` (line 53), add:

```cmake
  tests/test_list_commands.cpp
```

- [ ] **Step 2: Write the failing test**

Create `core/tests/test_list_commands.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show.h>
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct EngineFixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    // Engine's constructor seeds one default list "Main" (engine.cpp:15-19).
    Engine engine{clock, registry, bus};
    EngineFixture() {
        CueList l2; l2.id = "L2"; l2.name = "Second";
        engine.show().lists.push_back(l2);
    }
};
}  // namespace

TEST_CASE("set_active_list emits active_list_changed for an existing list", "[lists]") {
    EngineFixture f;
    std::vector<Event> seen;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_list_changed) seen.push_back(e);
    });
    f.engine.set_active_list("L2");
    REQUIRE(seen.size() == 1);
    REQUIRE(seen[0].list_id == "L2");
    REQUIRE(f.engine.show().active_list_id == "L2");
}

TEST_CASE("set_active_list on an unknown list emits nothing", "[lists]") {
    EngineFixture f;
    std::string before = f.engine.show().active_list_id;
    int count = 0;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_list_changed) ++count;
    });
    f.engine.set_active_list("nope");
    REQUIRE(count == 0);
    REQUIRE(f.engine.show().active_list_id == before);
}
```

- [ ] **Step 3: Run the test to verify it fails**

Run: `cmake -S core -B core/build && cmake --build core/build --config Debug`
Expected: FAIL to compile — `active_list_changed` is not a member of `EventType`.

- [ ] **Step 4: Add the enum value and its name**

In `core/include/spectra/events.h`, add after `cue_armed,` (line 24) in the enum:

```cpp
    active_list_changed,   // the active cue list changed (navigation, not an edit)
```

And in `event_type_name`, after the `cue_armed` case (line 45):

```cpp
    case EventType::active_list_changed: return "active_list_changed";
```

- [ ] **Step 5: Make `set_active_list` emit the event**

Replace `core/src/engine.cpp:118-120`:

```cpp
void Engine::set_active_list(const std::string& list_id) {
    if (!show_.find_list(list_id)) return;
    show_.active_list_id = list_id;
    Event e;
    e.type = EventType::active_list_changed;
    e.list_id = list_id;
    e.time = timeline_.now();
    bus_.emit(e);
}
```

- [ ] **Step 6: Run the tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[lists]"`
Expected: PASS (2 test cases).

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/events.h core/src/engine.cpp core/tests/test_list_commands.cpp core/CMakeLists.txt
git commit -m "feat(core): active_list_changed event on set_active_list"
```

---

### Task 2: Core — `AddListCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (new inline class near the bus commands, after `RemoveBusCommand`, line ~219)
- Modify: `core/tests/test_list_commands.cpp` (append)

**Interfaces:**
- Produces: `AddListCommand(std::string id, std::string name)` — undoable; `apply` appends an empty `CueList{id,name}` and sets it active; `revert` removes it and restores the previous active list.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_list_commands.cpp`:

```cpp
TEST_CASE("AddListCommand appends an empty list and activates it, undoable", "[lists]") {
    Show s;
    CueList l1; l1.id = "L1"; l1.name = "One"; s.lists = {l1}; s.active_list_id = "L1";
    UndoStack st;
    st.execute(std::make_unique<AddListCommand>("Lx", "Two"), s);
    REQUIRE(s.lists.size() == 2);
    REQUIRE(s.find_list("Lx") != nullptr);
    REQUIRE(s.find_list("Lx")->cues.empty());
    REQUIRE(s.active_list_id == "Lx");
    st.undo(s);
    REQUIRE(s.find_list("Lx") == nullptr);
    REQUIRE(s.active_list_id == "L1");
    st.redo(s);
    REQUIRE(s.find_list("Lx") != nullptr);
    REQUIRE(s.active_list_id == "Lx");
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — `AddListCommand` undeclared.

- [ ] **Step 3: Implement the command**

In `core/include/spectra/commands.h`, after the `RemoveBusCommand` class (line ~219), add:

```cpp
class AddListCommand : public Command {
public:
    AddListCommand(std::string id, std::string name)
        : id_(std::move(id)), name_(std::move(name)) {}
    void apply(Show& show) override {
        prev_active_ = show.active_list_id;
        CueList l; l.id = id_; l.name = name_;
        show.lists.push_back(std::move(l));
        show.active_list_id = id_;
    }
    void revert(Show& show) override {
        show.lists.erase(std::remove_if(show.lists.begin(), show.lists.end(),
                             [this](const CueList& l) { return l.id == id_; }),
                         show.lists.end());
        show.active_list_id = prev_active_;
    }
    std::string label() const override { return "Add list " + name_; }

private:
    std::string id_, name_, prev_active_;
};
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[lists]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_list_commands.cpp
git commit -m "feat(core): AddListCommand"
```

---

### Task 3: Core — `RenameListCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (after `AddListCommand`)
- Modify: `core/tests/test_list_commands.cpp` (append)

**Interfaces:**
- Produces: `RenameListCommand(std::string id, std::string before, std::string after)` — swaps `find_list(id)->name`.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_list_commands.cpp`:

```cpp
TEST_CASE("RenameListCommand swaps the name, undoable", "[lists]") {
    Show s;
    CueList l1; l1.id = "L1"; l1.name = "One"; s.lists = {l1}; s.active_list_id = "L1";
    UndoStack st;
    st.execute(std::make_unique<RenameListCommand>("L1", "One", "Renamed"), s);
    REQUIRE(s.find_list("L1")->name == "Renamed");
    st.undo(s);
    REQUIRE(s.find_list("L1")->name == "One");
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — `RenameListCommand` undeclared.

- [ ] **Step 3: Implement the command**

In `core/include/spectra/commands.h`, after `AddListCommand`:

```cpp
class RenameListCommand : public Command {
public:
    RenameListCommand(std::string id, std::string before, std::string after)
        : id_(std::move(id)), before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (CueList* l = show.find_list(id_)) l->name = after_;
    }
    void revert(Show& show) override {
        if (CueList* l = show.find_list(id_)) l->name = before_;
    }
    std::string label() const override { return "Rename list " + after_; }

private:
    std::string id_, before_, after_;
};
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[lists]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_list_commands.cpp
git commit -m "feat(core): RenameListCommand"
```

---

### Task 4: Core — `ReorderListCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (after `RenameListCommand`)
- Modify: `core/tests/test_list_commands.cpp` (append)

**Interfaces:**
- Produces: `ReorderListCommand(std::string id, std::size_t to_index)` — moves the list to `to_index`; `revert` returns it to its original index. Does not touch `active_list_id`.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_list_commands.cpp`:

```cpp
TEST_CASE("ReorderListCommand moves a list and restores order on undo", "[lists]") {
    Show s;
    CueList a; a.id = "A"; CueList b; b.id = "B"; CueList c; c.id = "C";
    s.lists = {a, b, c}; s.active_list_id = "A";
    UndoStack st;
    st.execute(std::make_unique<ReorderListCommand>("C", 0), s);   // C to front
    REQUIRE(s.lists[0].id == "C");
    REQUIRE(s.lists[1].id == "A");
    REQUIRE(s.lists[2].id == "B");
    REQUIRE(s.active_list_id == "A");   // active unaffected
    st.undo(s);
    REQUIRE(s.lists[0].id == "A");
    REQUIRE(s.lists[1].id == "B");
    REQUIRE(s.lists[2].id == "C");
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — `ReorderListCommand` undeclared.

- [ ] **Step 3: Implement the command**

In `core/include/spectra/commands.h`, after `RenameListCommand`:

```cpp
class ReorderListCommand : public Command {
public:
    ReorderListCommand(std::string id, std::size_t to_index)
        : id_(std::move(id)), to_(to_index) {}
    void apply(Show& show) override { move_to(show, to_, from_, true); }
    void revert(Show& show) override { std::size_t dummy; move_to(show, from_, dummy, false); }
    std::string label() const override { return "Reorder lists"; }

private:
    void move_to(Show& show, std::size_t dest, std::size_t& record_from, bool record) {
        auto& v = show.lists;
        auto it = std::find_if(v.begin(), v.end(),
                               [this](const CueList& l) { return l.id == id_; });
        if (it == v.end()) return;
        if (record) record_from = static_cast<std::size_t>(it - v.begin());
        CueList moved = std::move(*it);
        v.erase(it);
        std::size_t at = std::min(dest, v.size());
        v.insert(v.begin() + static_cast<std::ptrdiff_t>(at), std::move(moved));
    }
    std::string id_;
    std::size_t to_{0}, from_{0};
};
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[lists]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_list_commands.cpp
git commit -m "feat(core): ReorderListCommand"
```

---

### Task 5: Core — `RemoveListCommand`

**Files:**
- Modify: `core/include/spectra/commands.h` (declaration after `ReorderListCommand`)
- Modify: `core/src/commands.cpp` (out-of-line `apply`/`revert`, like `RemoveBusCommand`)
- Modify: `core/tests/test_list_commands.cpp` (append)

**Interfaces:**
- Produces: `RemoveListCommand(std::string list_id, std::vector<std::string> removed_cue_ids)` — `cues_removed_on_apply()` returns `removed_cue_ids` (so `Engine::execute_command` stops their instances); `apply` removes the list and, if it was active, activates the neighbour; `revert` reinserts the list at its index and restores the previous active list.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_list_commands.cpp`:

```cpp
TEST_CASE("RemoveListCommand removes an active list, reactivates neighbour, undoable", "[lists]") {
    Show s;
    CueList a; a.id = "A"; a.name = "A";
    CueList b; b.id = "B"; b.name = "B";
    Cue c1 = Cue::make("1", "audio"); c1.id = "b1";
    Cue g = Cue::make("2", "group"); g.id = "bg";
    Cue c2 = Cue::make("2.1", "audio"); c2.id = "b2"; g.children = {c2};
    b.cues = {c1, g};
    CueList d; d.id = "D"; d.name = "D";
    s.lists = {a, b, d}; s.active_list_id = "B";
    UndoStack st;
    st.execute(std::make_unique<RemoveListCommand>("B", std::vector<std::string>{"b1", "bg", "b2"}), s);
    REQUIRE(s.find_list("B") == nullptr);
    REQUIRE(s.active_list_id == "A");   // neighbour = previous by index
    st.undo(s);
    REQUIRE(s.find_list("B") != nullptr);
    REQUIRE(s.lists[1].id == "B");       // restored at original index
    REQUIRE(s.active_list_id == "B");
}

TEST_CASE("RemoveListCommand reports removed cue ids and removing the first activates the new front", "[lists]") {
    RemoveListCommand cmd("B", {"b1", "b2"});
    REQUIRE(cmd.cues_removed_on_apply() == std::vector<std::string>{"b1", "b2"});
    Show s;
    CueList a; a.id = "A"; CueList b; b.id = "B";
    s.lists = {a, b}; s.active_list_id = "A";
    RemoveListCommand first("A", {});
    first.apply(s);
    REQUIRE(s.active_list_id == "B");   // removed the first & active -> new front
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — `RemoveListCommand` undeclared.

- [ ] **Step 3: Declare the command**

In `core/include/spectra/commands.h`, after `ReorderListCommand`:

```cpp
class RemoveListCommand : public Command {
public:
    RemoveListCommand(std::string list_id, std::vector<std::string> removed_cue_ids)
        : list_id_(std::move(list_id)), removed_(std::move(removed_cue_ids)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove list"; }
    std::vector<std::string> cues_removed_on_apply() const override { return removed_; }

private:
    std::string list_id_;
    std::vector<std::string> removed_;
    std::optional<CueList> removed_list_;
    std::size_t index_{0};
    std::string prev_active_;
};
```

- [ ] **Step 4: Implement `apply`/`revert`**

In `core/src/commands.cpp`, after `RemoveBusCommand::revert` (line 49), add:

```cpp
void RemoveListCommand::apply(Show& show) {
    prev_active_ = show.active_list_id;
    for (std::size_t i = 0; i < show.lists.size(); ++i) {
        if (show.lists[i].id != list_id_) continue;
        index_ = i;
        removed_list_ = show.lists[i];
        if (show.active_list_id == list_id_ && show.lists.size() > 1) {
            // Neighbour: the previous by index; the new front if we removed the first.
            std::size_t n = i > 0 ? i - 1 : 1;
            show.active_list_id = show.lists[n].id;
        }
        show.lists.erase(show.lists.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
}

void RemoveListCommand::revert(Show& show) {
    if (!removed_list_) return;
    std::size_t at = std::min(index_, show.lists.size());
    show.lists.insert(show.lists.begin() + static_cast<std::ptrdiff_t>(at), *removed_list_);
    show.active_list_id = prev_active_;
}
```

- [ ] **Step 5: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[lists]"`
Expected: PASS (all `[lists]` cases).

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_list_commands.cpp
git commit -m "feat(core): RemoveListCommand"
```

---

### Task 6: Bridge — `add_list`, `rename_list`, `reorder_list`, `set_active_list`

**Files:**
- Modify: `host/src/bridge_commands.cpp` (anon-namespace helper + four handlers)
- Modify: `host/tests/test_bridge_commands.cpp` (append)

**Interfaces:**
- Consumes: `AddListCommand`, `RenameListCommand`, `ReorderListCommand` (Tasks 2-4); `Engine::set_active_list` (Task 1).
- Produces: bridge commands `add_list` (returns `{list_id, name}`), `rename_list {list_id, name}`, `reorder_list {list_id, index}`, `set_active_list {list_id}`.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_bridge_commands.cpp`. This file already defines `struct EngineFixture` (with members `engine` and `ctx`) and a `static Show two_cue_show()` (one list `"L"` with an empty name); tests load a show via `f.engine.load_show(...)` before issuing commands (see the existing `select` test). Follow that pattern:

```cpp
TEST_CASE("add_list creates an active list with a unique auto name") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_list"}});
    REQUIRE(r.ok);
    std::string id = r.data.value("list_id", std::string());
    REQUIRE_FALSE(id.empty());
    REQUIRE(f.engine.show().find_list(id) != nullptr);
    REQUIRE(f.engine.show().active_list_id == id);
    // The seeded list has an empty name, so the first auto name is "Cue List 1".
    REQUIRE(r.data.value("name", std::string()) == "Cue List 1");
}

TEST_CASE("rename_list changes the name; set_active_list switches; reorder_list moves") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string first = f.engine.show().active_list_id;   // "L"
    auto added = apply_command(f.ctx, {{"cmd", "add_list"}});
    std::string second = added.data.value("list_id", std::string());

    REQUIRE(apply_command(f.ctx, {{"cmd", "rename_list"}, {"list_id", second}, {"name", "Effects"}}).ok);
    REQUIRE(f.engine.show().find_list(second)->name == "Effects");

    REQUIRE(apply_command(f.ctx, {{"cmd", "set_active_list"}, {"list_id", first}}).ok);
    REQUIRE(f.engine.show().active_list_id == first);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_active_list"}, {"list_id", "ghost"}}).ok);

    REQUIRE(apply_command(f.ctx, {{"cmd", "reorder_list"}, {"list_id", second}, {"index", 0}}).ok);
    REQUIRE(f.engine.show().lists[0].id == second);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "rename_list"}, {"list_id", "ghost"}, {"name", "X"}}).ok);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL — `add_list` returns `{false, ...}` (unknown command), assertions fail.

- [ ] **Step 3: Add the helper**

In `host/src/bridge_commands.cpp`, inside the anonymous namespace (after `next_auto_number`, line ~39), add:

```cpp
std::string unique_list_name(const spectra::Show& show) {
    for (int n = 1; ; ++n) {
        std::string cand = "Cue List " + std::to_string(n);
        bool taken = false;
        for (const auto& l : show.lists)
            if (l.name == cand) { taken = true; break; }
        if (!taken) return cand;
    }
}
```

- [ ] **Step 4: Add the four handlers**

In `host/src/bridge_commands.cpp`, after the `set_active_list`-less block (place them next to the bus commands, e.g. after the `remove_bus` handler, line ~249):

```cpp
        if (cmd == "add_list") {
            std::string id = spectra::new_id();
            std::string name = unique_list_name(engine.show());
            engine.execute_command(std::make_unique<spectra::AddListCommand>(id, name));
            CommandResult r{true, {}};
            r.data = {{"list_id", id}, {"name", name}};
            return r;
        }
        if (cmd == "rename_list") {
            std::string id = body.value("list_id", std::string());
            spectra::CueList* l = engine.show().find_list(id);
            if (!l) return {false, "no such list"};
            std::string name = body.value("name", l->name);
            engine.execute_command(
                std::make_unique<spectra::RenameListCommand>(id, l->name, name));
            return {true, {}};
        }
        if (cmd == "reorder_list") {
            std::string id = body.value("list_id", std::string());
            if (!engine.show().find_list(id)) return {false, "no such list"};
            std::size_t index = body.value("index", std::size_t{0});
            engine.execute_command(
                std::make_unique<spectra::ReorderListCommand>(id, index));
            return {true, {}};
        }
        if (cmd == "set_active_list") {
            std::string id = body.value("list_id", std::string());
            if (!engine.show().find_list(id)) return {false, "no such list"};
            engine.set_active_list(id);
            return {true, {}};
        }
```

- [ ] **Step 5: Run to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[bridge]"` (or run the whole suite if the tags differ)
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(bridge): add_list/rename_list/reorder_list/set_active_list"
```

---

### Task 7: Bridge — `remove_list` (last-list guard + recursive cue collection)

**Files:**
- Modify: `host/src/bridge_commands.cpp` (helper + handler)
- Modify: `host/tests/test_bridge_commands.cpp` (append)

**Interfaces:**
- Consumes: `RemoveListCommand` (Task 5).
- Produces: bridge command `remove_list {list_id}` — rejects when only one list remains; collects the list's cue ids recursively for the engine to stop instances.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_bridge_commands.cpp`:

```cpp
TEST_CASE("remove_list rejects the last list and removes an extra one") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string only = f.engine.show().active_list_id;
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_list"}, {"list_id", only}}).ok);

    auto added = apply_command(f.ctx, {{"cmd", "add_list"}});
    std::string second = added.data.value("list_id", std::string());
    REQUIRE(f.engine.show().lists.size() == 2);

    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_list"}, {"list_id", second}}).ok);
    REQUIRE(f.engine.show().find_list(second) == nullptr);
    REQUIRE(f.engine.show().lists.size() == 1);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_list"}, {"list_id", "ghost"}}).ok);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `remove_list` unknown, first `REQUIRE_FALSE` passes but the successful-remove assertions fail.

- [ ] **Step 3: Add the recursive-collect helper**

In `host/src/bridge_commands.cpp`, inside the anonymous namespace (near `unique_list_name`), add:

```cpp
void collect_cue_ids(const std::vector<spectra::Cue>& cues, std::vector<std::string>& out) {
    for (const auto& c : cues) {
        out.push_back(c.id);
        collect_cue_ids(c.children, out);
    }
}
```

- [ ] **Step 4: Add the handler**

In `host/src/bridge_commands.cpp`, after the `set_active_list` handler:

```cpp
        if (cmd == "remove_list") {
            std::string id = body.value("list_id", std::string());
            if (engine.show().lists.size() <= 1)
                return {false, "a show keeps at least one list"};
            spectra::CueList* l = engine.show().find_list(id);
            if (!l) return {false, "no such list"};
            std::vector<std::string> ids;
            collect_cue_ids(l->cues, ids);
            engine.execute_command(
                std::make_unique<spectra::RemoveListCommand>(id, std::move(ids)));
            return {true, {}};
        }
```

- [ ] **Step 5: Run to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS (full suite green).

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(bridge): remove_list with last-list guard"
```

---

### Task 8: UI — sidebar layout persistence (`layout.mjs`)

**Files:**
- Modify: `host/data/ui/layout.mjs`
- Modify: `host/data/ui/layout.test.mjs`

**Interfaces:**
- Produces: `LAYOUT_DEFAULTS.sidebarWidth` (240), `LAYOUT_DEFAULTS.sidebarHidden` (false), `clampSidebarWidth(w)` (180..480), and `parseLayout`/`serializeLayout` carrying both.

- [ ] **Step 1: Write the failing tests**

In `host/data/ui/layout.test.mjs`, update the import line (line 4) to add `clampSidebarWidth`:

```javascript
import { LAYOUT_DEFAULTS, clampBottomHeight, clampButtonsWidth, clampSidebarWidth, parseLayout, serializeLayout, resolveBottomTab } from "./layout.mjs";
```

Update the round-trip test (lines 27-30) so its object includes the new fields:

```javascript
test("serializeLayout round-trips through parseLayout", () => {
  const l = { bottomHeight: 300, bottomHidden: false, buttonsWidth: 360, buttonsHidden: false,
              sidebarWidth: 240, sidebarHidden: false };
  assert.deepEqual(parseLayout(serializeLayout(l)), l);
});
```

Append new tests:

```javascript
test("layout carries sidebar width and hidden with defaults", () => {
  const d = parseLayout(null);
  assert.equal(d.sidebarWidth, 240);
  assert.equal(d.sidebarHidden, false);
  assert.equal(clampSidebarWidth(50), 180);
  assert.equal(clampSidebarWidth(2000), 480);
  assert.equal(clampSidebarWidth(300), 300);
});
test("parseLayout: sidebarHidden true survives", () => {
  const l = parseLayout(JSON.stringify({ sidebarHidden: true, sidebarWidth: 400 }));
  assert.equal(l.sidebarHidden, true);
  assert.equal(l.sidebarWidth, 400);
});
```

- [ ] **Step 2: Run to verify it fails**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — `clampSidebarWidth` is not exported.

- [ ] **Step 3: Implement**

In `host/data/ui/layout.mjs`:

Extend `LAYOUT_DEFAULTS` (lines 5-8):

```javascript
export const LAYOUT_DEFAULTS = {
  bottomHeight: 220, bottomHidden: false,
  buttonsWidth: 360, buttonsHidden: false,
  sidebarWidth: 240, sidebarHidden: false,
};
```

Add the clamp constants and function (after line 11):

```javascript
const SIDEBAR_MIN = 180, SIDEBAR_MAX = 480;

export function clampSidebarWidth(w) {
  const v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.sidebarWidth;
  return Math.max(SIDEBAR_MIN, Math.min(SIDEBAR_MAX, v));
}
```

In `parseLayout` (return object, lines 29-34) add:

```javascript
    sidebarWidth: clampSidebarWidth(o.sidebarWidth),
    sidebarHidden: o.sidebarHidden === true,
```

In `serializeLayout` (lines 38-41) add:

```javascript
    sidebarWidth: l.sidebarWidth, sidebarHidden: l.sidebarHidden,
```

- [ ] **Step 4: Run to verify it passes**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/layout.mjs host/data/ui/layout.test.mjs
git commit -m "feat(ui): sidebar width/hidden in layout persistence"
```

---

### Task 9: UI — Sidebar component, store handler, app wiring, strings, CSS

**Files:**
- Create: `host/data/ui/sidebar.js`
- Modify: `host/data/ui/store.js` (`active_list_changed` case)
- Modify: `host/data/ui/app.js` (import, third column, transport toggle, `uiState.sidebarTab`, `setSidebarStrings`)
- Modify: `host/data/ui/strings.json` (new strings)
- Modify: `host/data/ui/styles.css` (sidebar styles)

**Interfaces:**
- Consumes: bridge commands from Tasks 6-7; `active_list_changed` event (Task 1); `clampSidebarWidth` (Task 8).
- Produces: `Sidebar({ st, tab, setTab, editingListId, setEditingListId })` exported from `sidebar.js`; `setStrings` export.

- [ ] **Step 1: Add the store event handler**

In `host/data/ui/store.js`, inside `applyEvent`'s `switch`, after the `playhead_moved` case (line 101), add:

```javascript
        case "active_list_changed":
          state = { ...state, activeListId: ev.list_id }; notify(); return;
```

- [ ] **Step 2: Create the Sidebar component**

Create `host/data/ui/sidebar.js`:

```javascript
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

function listName(l) { return l.name && l.name.length ? l.name : "Cue List"; }

function ListRow({ l, active, editing, setEditingListId }) {
  const activate = () => { if (!editing) postCmd("set_active_list", { list_id: l.id }); };
  const commit = (el, cancelled) => {
    if (el.dataset.done) return;
    el.dataset.done = "1";
    const v = el.value;
    setEditingListId(null);
    if (!cancelled && v !== l.name) postCmd("rename_list", { list_id: l.id, name: v });
  };
  return html`<div class=${"list-row" + (active ? " active" : "")}
      draggable=${!editing}
      onClick=${activate}
      onDblClick=${(e) => { e.stopPropagation(); setEditingListId(l.id); }}
      onDragStart=${(e) => { e.dataTransfer.setData("text/list", l.id); }}
      onDragOver=${(e) => e.preventDefault()}
      onDrop=${(e) => {
        e.preventDefault();
        const src = e.dataTransfer.getData("text/list");
        if (src && src !== l.id) postCmd("reorder_list", { list_id: src, index: l.index });
      }}>
    ${editing
      ? html`<input class="list-edit" size="1" defaultValue=${l.name}
          ref=${(el) => { if (el && !el.dataset.focused) { el.dataset.focused = "1"; el.focus(); el.select(); } }}
          onClick=${(e) => e.stopPropagation()}
          onBlur=${(e) => commit(e.target, e.target.dataset.cancel === "1")}
          onKeyDown=${(e) => {
            if (e.key === "Enter") commit(e.target, false);
            else if (e.key === "Escape") { e.target.dataset.cancel = "1"; commit(e.target, true); }
          }} />`
      : html`<span class="list-name">${listName(l)}</span>`}
    <button class="list-del" title=${S.remove_list} disabled=${!l.removable}
      onClick=${(e) => { e.stopPropagation();
        if (l.removable) postCmd("remove_list", { list_id: l.id }); }}>✕</button>
  </div>`;
}

export function Sidebar({ st, tab, setTab, editingListId, setEditingListId }) {
  const lists = (st.show && st.show.lists) || [];
  const removable = lists.length > 1;
  return html`<div class="sidebar">
    <div class="sidebar-tabs">
      <button class=${tab === "lists" ? "active" : ""}
        onClick=${() => setTab("lists")}>${S.tab_lists}</button>
      <button class=${tab === "active" ? "active" : ""}
        onClick=${() => setTab("active")}>${S.tab_active}</button>
    </div>
    ${tab === "active"
      ? html`<div class="sidebar-body sidebar-empty">${S.active_cues_soon}</div>`
      : html`<div class="sidebar-body">
          <div class="sidebar-section-label">${S.section_cue_lists}</div>
          ${lists.map((l, i) => html`<${ListRow}
            l=${{ ...l, index: i, removable }}
            active=${l.id === st.activeListId}
            editing=${editingListId === l.id}
            setEditingListId=${setEditingListId} />`)}
          <button class="sidebar-new" onClick=${() => postCmd("add_list")}>${S.new_list}</button>
          <div class="sidebar-section-label">${S.section_carts}</div>
          <div class="sidebar-empty">${S.carts_soon}</div>
          <button class="sidebar-new" disabled>${S.new_cart}</button>
        </div>`}
  </div>`;
}
```

Known v1 behaviour (not a bug): drop reorders to the target row's index. Because `ReorderListCommand` removes the dragged list before inserting, dragging a list downward past others can land it one slot off from the drop point. Acceptable for this slice; the smoke exercises real reordering.

- [ ] **Step 3: Add the strings**

In `host/data/ui/strings.json`, insert these keys right after the existing `"toggle_buttons"` key (line 78) — that line already ends with a comma, so add:

```json
  "toggle_sidebar": "Sidebar",
  "tab_lists": "Lists & Carts",
  "tab_active": "Active Cues",
  "section_cue_lists": "Cue Lists",
  "section_carts": "Carts",
  "new_list": "+ New List",
  "new_cart": "+ New Cart",
  "remove_list": "Remove list",
  "active_cues_soon": "Active Cues — coming soon",
  "carts_soon": "Carts — coming soon",
```

(These land mid-object, so the trailing comma is correct here. Do not introduce a duplicate key and keep the file valid JSON.)

- [ ] **Step 4: Wire the sidebar into `app.js`**

In `host/data/ui/app.js`:

Add the import (after the `action_buttons.js` import, line 8):

```javascript
import { Sidebar, setStrings as setSidebarStrings } from "/sidebar.js";
```

Add `clampSidebarWidth` to the `layout.mjs` import (line 11):

```javascript
import { LAYOUT_KEY, LAYOUT_DEFAULTS, parseLayout, serializeLayout, clampBottomHeight, clampButtonsWidth, clampSidebarWidth, resolveBottomTab } from "/layout.mjs";
```

Extend `uiState` (line 19-20) with sidebar UI state:

```javascript
const uiState = { renumberOpen: false, bottomTab: "inspector", zoom: 100, editing: null,
                  layout: { ...LAYOUT_DEFAULTS }, drag: null, abEdit: false, abPage: 0,
                  sidebarTab: "lists", editingListId: null };
```

Add setters (near `setBottomTab`, line 24):

```javascript
function setSidebarTab(v) { uiState.sidebarTab = v; draw(store.getState()); }
function setEditingListId(v) { uiState.editingListId = v; draw(store.getState()); }
```

Add a resize handler (near `onButtonsResizeDown`, line 515). The divider sits on the LEFT edge of the sidebar, so dragging left GROWS it:

```javascript
function onSidebarResizeDown(e) {
  e.preventDefault();
  const startX = e.clientX, startW = uiState.layout.sidebarWidth;
  const move = (ev) => setLayout({ sidebarWidth: clampSidebarWidth(startW + (startX - ev.clientX)) }, false);
  const up = () => {
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    localStorage.setItem(LAYOUT_KEY, serializeLayout(uiState.layout));
  };
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}
```

In `Transport`, add a third toggle inside the `view-group` span (after the `bottom` toggle, line 262):

```javascript
      <button class=${"view-toggle " + (uiState.layout.sidebarHidden ? "off" : "on")}
        title=${S.toggle_sidebar}
        onClick=${() => setLayout({ sidebarHidden: !uiState.layout.sidebarHidden }, true)}>${S.toggle_sidebar}</button>
```

In `App`, add the sidebar column at the end of `main-row` (after the buttons column, line 540) and feed `--sidebar-w`:

```javascript
function App({ st }) {
  const L = uiState.layout;
  return html`<div class="app" style=${`--bottom-h:${L.bottomHeight}px;--buttons-w:${L.buttonsWidth}px;--sidebar-w:${L.sidebarWidth}px`}>
    <${Transport} st=${st} />
    <div class="main-row">
      <${CueList} st=${st} />
      ${L.buttonsHidden ? null : html`
        <div class="col-divider" onPointerDown=${onButtonsResizeDown}></div>
        <div class="buttons-col">
          <${ActionButtonsPanel} st=${st} ui=${uiState} setUi=${setUi} />
        </div>`}
      ${L.sidebarHidden ? null : html`
        <div class="col-divider" onPointerDown=${onSidebarResizeDown}></div>
        <div class="sidebar-col">
          <${Sidebar} st=${st} tab=${uiState.sidebarTab} setTab=${setSidebarTab}
            editingListId=${uiState.editingListId} setEditingListId=${setEditingListId} />
        </div>`}
    </div>
    ${uiState.layout.bottomHidden ? null : html`<${BottomPanel} st=${st} />`}
    <${ConfirmModal} st=${st} />
    <${RenumberModal} />
    <${Notice} st=${st} />
  </div>`;
}
```

Register the sidebar strings at boot. The other panels register in the boot block at `app.js:645-649` (`S = await loadStrings(); setInspectorStrings(S); setBusStrings(S); setTimelineStrings(S); setABStrings(S);`). Add after `setABStrings(S);`:

```javascript
  setSidebarStrings(S);
```

- [ ] **Step 5: Add the CSS**

In `host/data/ui/styles.css`, append:

```css
.sidebar-col { width: var(--sidebar-w); flex: none; display: flex; flex-direction: column; overflow: hidden; }
.sidebar { display: flex; flex-direction: column; height: 100%; border-left: 1px solid #333; }
.sidebar-tabs { display: flex; }
.sidebar-tabs button { flex: 1; background: #222; color: #ccc; border: none; padding: 6px; cursor: pointer; }
.sidebar-tabs button.active { background: #333; color: #fff; }
.sidebar-body { flex: 1; overflow-y: auto; padding: 4px; }
.sidebar-section-label { font-size: 11px; text-transform: uppercase; color: #888; margin: 8px 4px 2px; }
.sidebar-empty { color: #777; font-size: 12px; padding: 8px 4px; }
.list-row { display: flex; align-items: center; gap: 4px; padding: 4px 6px; cursor: pointer; border-radius: 3px; }
.list-row:hover { background: #2a2a2a; }
.list-row.active { background: #3a5; color: #fff; }
.list-name { flex: 1; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.list-edit { flex: 1; }
.list-del { background: none; border: none; color: #999; cursor: pointer; }
.list-del:disabled { opacity: 0.3; cursor: default; }
.sidebar-new { width: 100%; margin-top: 4px; background: #2a2a2a; color: #ccc; border: 1px solid #444; padding: 5px; cursor: pointer; }
.sidebar-new:disabled { opacity: 0.4; cursor: default; }
```

- [ ] **Step 6: Verify the module loads (syntax check) and node tests still pass**

Run: `node --check host/data/ui/sidebar.js && node --test host/data/ui/`
Expected: no syntax error; all UI node tests PASS (46+ from before, unchanged count plus the sidebar layout tests).

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/sidebar.js host/data/ui/store.js host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): right sidebar with cue-list management"
```

---

### Task 10: dev_server — reflect list commands offline

**Files:**
- Modify: `host/tools/dev_server.py`

**Interfaces:**
- Produces: `dev_server` mutates its `SNAPSHOT` for `add_list`/`rename_list`/`reorder_list`/`remove_list`/`set_active_list` and bumps `GENERATION` (emitting `show_edited` over SSE, which drives the resync path offline).

- [ ] **Step 1: Add the handlers**

In `host/tools/dev_server.py`, inside `do_POST`'s `with LOCK:` block (after the `seek_cue` branch, line ~325), add:

```python
            elif cmd.get("cmd") == "add_list":
                show = SNAPSHOT["show"]
                n = 1
                names = {l.get("name") for l in show["lists"]}
                while f"Cue List {n}" in names:
                    n += 1
                new_id = f"list_{len(show['lists']) + 1}"
                show["lists"].append({"id": new_id, "name": f"Cue List {n}", "cues": []})
                show["active_list_id"] = new_id
                SNAPSHOT["active_list_id"] = new_id
                SNAPSHOT["playheads"][new_id] = ""
                GENERATION += 1
            elif cmd.get("cmd") == "rename_list":
                for l in SNAPSHOT["show"]["lists"]:
                    if l["id"] == cmd.get("list_id"):
                        l["name"] = cmd.get("name", l["name"])
                GENERATION += 1
            elif cmd.get("cmd") == "reorder_list":
                lists = SNAPSHOT["show"]["lists"]
                src = next((l for l in lists if l["id"] == cmd.get("list_id")), None)
                if src:
                    lists.remove(src)
                    lists.insert(min(cmd.get("index", 0), len(lists)), src)
                GENERATION += 1
            elif cmd.get("cmd") == "remove_list":
                lists = SNAPSHOT["show"]["lists"]
                if len(lists) > 1:
                    idx = next((i for i, l in enumerate(lists) if l["id"] == cmd.get("list_id")), None)
                    if idx is not None:
                        was_active = SNAPSHOT["active_list_id"] == cmd.get("list_id")
                        del lists[idx]
                        if was_active:
                            nb = lists[idx - 1] if idx > 0 else lists[0]
                            SNAPSHOT["active_list_id"] = nb["id"]
                            SNAPSHOT["show"]["active_list_id"] = nb["id"]
                    GENERATION += 1
            elif cmd.get("cmd") == "set_active_list":
                SNAPSHOT["active_list_id"] = cmd.get("list_id", "")
                SNAPSHOT["show"]["active_list_id"] = cmd.get("list_id", "")
                GENERATION += 1
```

Also add, in `do_POST` after the `add_cue` response branch (line ~336), so the UI receives the new id:

```python
        elif cmd.get("cmd") == "add_list":
            # Mirror the created id back (the UI reads r.data if it needs it).
            show = SNAPSHOT["show"]
            resp["data"] = {"list_id": show["active_list_id"], "name": next(
                (l["name"] for l in show["lists"] if l["id"] == show["active_list_id"]), "")}
```

- [ ] **Step 2: Verify the server starts and responds**

Run (from repo root): `python host/tools/dev_server.py &` then `curl -s -X POST -d '{"cmd":"add_list"}' http://127.0.0.1:8765/api/x` — expect JSON `{"ok": true, "data": {...}}`; then `curl -s http://127.0.0.1:8765/api/snapshot` shows two lists. Stop the server.
Expected: two lists in the snapshot, the second active.

- [ ] **Step 3: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(ui): dev_server reflects list commands"
```

---

### Task 11: CDP probe — sidebar list management offline

**Files:**
- Create: `tools/debug/probe_sidebar_lists.py`

**Interfaces:**
- Consumes: the full UI (Tasks 8-9) + `dev_server` (Task 10). Model this probe on the existing `tools/debug/probe_inspector_bottom.py` (same CDP setup, `--window-size 1400,1400`, `Page.reload{ignoreCache:true}`, the `msg.result.result.value` double-nesting, and a fresh `Page.navigate` before drag gestures).

- [ ] **Step 1: Write the probe**

Create `tools/debug/probe_sidebar_lists.py` following the structure of `probe_inspector_bottom.py`. It must launch headless Chrome against a freshly started `dev_server`, then assert (reading results via `Runtime.evaluate` with `awaitPromise:true, returnByValue:true`):

1. `.sidebar` exists inside `.main-row` (not elsewhere), with tabs "Lists & Carts" and "Active Cues".
2. The Lists tab shows a "Cue Lists" section with one row ("Main") marked active, a "+ New List" button, and a stubbed "Carts" section with a disabled "+ New Cart".
3. Click "+ New List" → a second row appears named "Cue List 1" (dev_server names from 1) and becomes the active row (`.list-row.active`).
4. Click the first list row → the left `.cuelist` renders the first list's cues again (assert a known cue name from the fixture, e.g. "Intro music", is present), and the active row moves.
5. The delete (`✕`) button is enabled when >1 list and clicking it on the second list removes it and reactivates a neighbour.
6. Toggling the Sidebar view-toggle hides `.sidebar-col`; toggling again restores it.
7. No page errors (`Runtime.exceptionThrown` listener stays empty), per the `obs_listen`/protocol pattern.

Restart `dev_server` before running (the SNAPSHOT mutates across probes). Print `PASS`/`FAIL` per assertion and a final summary line.

- [ ] **Step 2: Run the probe**

Run: `python tools/debug/probe_sidebar_lists.py`
Expected: all assertions PASS.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_sidebar_lists.py
git commit -m "test(ui): CDP probe for sidebar list management"
```

---

### Task 12: Deploy to OBS + user smoke

**Files:** none (build + copy only)

- [ ] **Step 1: Build the plugin (RelWithDebInfo)**

Run the plugin configure+build from `state.md` → "Plugin OBS":

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

(If `host/build-plugin` is not configured, run the configure command from `state.md` first.)
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` produced.

- [ ] **Step 2: Deploy (Claude closes/relaunches OBS)**

- Close OBS (the dll is locked while OBS runs).
- Back up the installed dll: copy `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\spectra-obs.dll` to `spectra-obs.dll.<timestamp>.bak`.
- Copy the new dll over it.
- Copy the five changed UI files to the installed `data\ui\`: `sidebar.js`, `app.js`, `store.js`, `strings.json`, `styles.css` (plus `layout.mjs` from Task 8).
- Relaunch OBS (Steam).

- [ ] **Step 3: User smoke**

Ask the user to verify in OBS: the sidebar shows on the right with the active list; create a new list; rename it (double-click); switch active list (left cuelist follows); reorder by drag; remove a list (last-list delete disabled); toggle and resize the sidebar. Confirm no visual breakage of cuelist + Action Buttons side by side.

- [ ] **Step 4: On smoke pass — update state.md**

Add a History entry for the session, tick the slice-2 TODO, and note slice 2b (multi carts) as next. Commit `docs: record slice 2 execution`.

---

## Self-Review

**Spec coverage:**
- Layout three columns + resizable/hideable sidebar → Tasks 8, 9. ✓
- Tab bar Lists & Carts | Active Cues, Carts + Active stubbed → Task 9 (`Sidebar` renders both tabs, Carts section + New Cart disabled, Active Cues placeholder). ✓
- Core Add/Rename/Reorder/Remove commands with undo → Tasks 2-5. ✓
- `set_active_list` non-undoable + `active_list_changed` event, not dirty → Task 1 (emit only, no `execute_command`, no dirty). ✓
- Auto-name unique → Task 6 (`unique_list_name`). ✓
- Remove: delete cues (engine stops via `cues_removed_on_apply`), last-list guard, neighbour reactivation → Tasks 5, 7. ✓
- Bridge five commands → Tasks 6-7. ✓
- Snapshot unchanged; event through generic `list_id` SSE field → confirmed in spec, no task needed (bridge_events already serializes `list_id`). ✓
- Store `active_list_changed` handler → Task 9 Step 1. ✓
- Empty list name fallback → Task 9 (`listName`). ✓
- dev_server extension required → Task 10. ✓
- CDP probe → Task 11. ✓
- Out of scope (carts model, Active Cues content, cross-list target UI, global transport in sidebar) → not implemented; Carts/Active stubbed only. ✓

**Placeholder scan:** No "TBD"/"handle edge cases"; every code step shows code. Task 11 describes probe assertions in prose because it mirrors an existing probe file rather than inventing a new harness — the assertions are enumerated concretely.

**Type consistency:** `AddListCommand(id, name)`, `RenameListCommand(id, before, after)`, `ReorderListCommand(id, to_index)`, `RemoveListCommand(list_id, removed_cue_ids)` used identically in commands.h and bridge tasks. `clampSidebarWidth`, `sidebarWidth`, `sidebarHidden` consistent across layout.mjs, its test, and app.js. `active_list_changed` string consistent across events.h, store.js, dev_server. `Sidebar` props (`tab`, `setTab`, `editingListId`, `setEditingListId`) consistent between `sidebar.js` and `app.js`.
