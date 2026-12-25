# Action Buttons Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Show-wide surface of trigger buttons (Action Buttons); each button fires a cue via `play_cue`, referencing a list cue or owning its own detached cue.

**Architecture:** The engine already runs any cue via its cue-type; a button is always a cue fired with `trigger(id, direct)`. The cue lives either in a list (`cue_ref`) or embedded in the button (`ButtonSlot::cue`). Owned cues are reachable through a unified `Show::for_each_cue` traversal so they get number-uniqueness, broken status, durations and bus reassignment. Layout persists in the show file at show level and is served to the UI through the existing snapshot (`show_to_json`).

**Tech Stack:** C++17 core (nlohmann::json, Catch2), C++ host bridge, Preact+htm UI (ES modules, node --test for pure modules, CDP probes for DOM).

## Global Constraints

- User-facing name: **"Action Buttons"** panel, each element a **"button"**. Internal model: `ButtonSlot` / `Show::button_layout`.
- No product names (QLab, etc.) in code or code comments; docs may use them.
- UI strings live in `host/data/ui/strings.json` (English base), never hardcoded in components.
- One commit per task. TDD: failing test first.
- Build/test commands (CMake is not on PATH; prefix it):
  - Core: `"C:\Program Files\CMake\bin\cmake" -S core -B core/build` then `... --build core/build --config Debug`; run `core\build\Debug\spectra-core-tests.exe "[action-buttons]"`.
  - Host: `"C:\Program Files\CMake\bin\cmake" -S host -B host/build` then `... --build host/build --config Debug`; run `host\build\Debug\spectra-host-tests.exe "[action-buttons]"`.
  - UI pure modules: `node --test host/data/ui/action_buttons.test.mjs`.
  - UI DOM: CDP probe against `host/tools/dev_server.py` (see slice-ergonomics pattern; headless traps in `state.md` → Build → "Sondas CDP").
- Owned button cues are **leaf cues** in v1 (not groups).

---

## File Structure

Core (C++):
- `core/include/spectra/show.h` — `ButtonSlot`, `Show::button_layout` + dims, `Show::for_each_cue`.
- `core/src/show.cpp` — `for_each_cue`, `find_cue` (owned), `duplicate_numbers`.
- `core/src/show_io.cpp` — show-level serialization of `button_layout` + dims.
- `core/include/spectra/commands.h` — `SetButtonGridCommand`, `SetButtonCommand`.
- `core/src/commands.cpp` — `RemoveBusCommand::apply` via `for_each_cue`.
- `core/src/engine.cpp` — `validate_all` via `for_each_cue`.
- `core/tests/test_action_buttons.cpp` — new test file (register in `core/CMakeLists.txt`).

Host (C++):
- `host/src/bridge_commands.cpp` — `set_button`, `set_button_grid`; `next_auto_number` + edit dup-check via `for_each_cue`.
- `host/src/bridge_snapshot.cpp` — durations/naturals include owned cues.
- `host/data/test-show.spectra` — fixture to new shape.
- `host/tests/test_bridge_commands.cpp`, `host/tests/test_bridge_snapshot.cpp` — new cases.

UI:
- `host/data/ui/action_buttons.mjs` — pure logic (slot lookup, place/move/swap, key conflict).
- `host/data/ui/action_buttons.test.mjs` — node tests.
- `host/data/ui/action_buttons.js` — panel component.
- `host/data/ui/app.js`, `layout.mjs`, `inspector.js`, `styles.css`, `strings.json` — wiring.
- `host/tools/dev_server.py` — fixture with buttons.
- `docs/archive/smoke-test-action-buttons.md` — smoke checklist.

---

## Task 1: Model + serialization

**Files:**
- Modify: `core/include/spectra/show.h` (`CartSlot`→`ButtonSlot`, move layout to `Show`)
- Modify: `core/src/show_io.cpp:224-227,248-250` (serialization) and `core/include/spectra/show_io.h:11` (format version)
- Modify: `host/data/test-show.spectra` (fixture shape)
- Test: `core/tests/test_show_json.cpp` (round-trip)
- Also update existing refs: `core/tests/test_show_v2.cpp` (uses `cart_layout`)

**Interfaces:**
- Produces: `struct ButtonSlot { int page,row,col; std::string key; std::string cue_ref; std::optional<Cue> cue; };`
- Produces: `Show::button_layout` (`std::vector<ButtonSlot>`), `Show::button_rows{4}`, `button_cols{6}`, `button_pages{1}`.
- Produces: show JSON keys `button_layout`, `button_rows`, `button_cols`, `button_pages`. Slot JSON `{page,row,col,key, (cue_ref | cue)}`.

- [ ] **Step 1: Write the failing test** in `core/tests/test_show_json.cpp` (append):

```cpp
TEST_CASE("button_layout round-trips at show level", "[action-buttons]") {
    Show s;
    CueList l; l.id = "L"; l.name = "Main";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    s.button_rows = 5; s.button_cols = 8; s.button_pages = 2;
    ButtonSlot ref; ref.page = 0; ref.row = 1; ref.col = 2; ref.key = "q"; ref.cue_ref = "c1";
    ButtonSlot own; own.page = 1; own.row = 0; own.col = 0;
    own.cue = Cue::make("9", "audio"); own.cue->id = "own1";
    s.button_layout = {ref, own};

    ShowParseResult r = show_from_json(show_to_json(s));
    REQUIRE(r.ok);
    REQUIRE(r.show.button_rows == 5);
    REQUIRE(r.show.button_cols == 8);
    REQUIRE(r.show.button_pages == 2);
    REQUIRE(r.show.button_layout.size() == 2);
    REQUIRE(r.show.button_layout[0].cue_ref == "c1");
    REQUIRE(r.show.button_layout[0].key == "q");
    REQUIRE(r.show.button_layout[0].row == 1);
    REQUIRE(r.show.button_layout[1].cue.has_value());
    REQUIRE(r.show.button_layout[1].cue->id == "own1");
    REQUIRE(r.show.button_layout[1].cue_ref.empty());
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug`
Expected: compile error (`ButtonSlot` undefined, `Show::button_layout` missing).

- [ ] **Step 3: Update the model** in `core/include/spectra/show.h`. Replace the `CartSlot` struct and the `CueList::cart_layout` member:

```cpp
// Action Buttons: where each button sits in the grid and what it fires (spec).
// A button references a list cue (cue_ref) or owns its own detached cue (cue).
struct ButtonSlot {
    int page{0};
    int row{0};
    int col{0};
    std::string key;         // local panel key binding; empty = unbound
    std::string cue_ref;     // non-empty => references a list cue by id
    std::optional<Cue> cue;  // engaged => owns a detached cue
};
```

Remove `std::vector<CartSlot> cart_layout;` from `CueList`. Add to `struct Show` (after `buses`):

```cpp
    std::vector<ButtonSlot> button_layout;
    int button_rows{4};
    int button_cols{6};
    int button_pages{1};
```

- [ ] **Step 4: Update serialization** in `core/src/show_io.cpp`. In `show_to_json`, delete the per-list `cart_layout` block (`:224-227`). After the lists loop, before returning, add show-level output:

```cpp
    j["button_rows"] = show.button_rows;
    j["button_cols"] = show.button_cols;
    j["button_pages"] = show.button_pages;
    j["button_layout"] = nlohmann::json::array();
    for (const ButtonSlot& s : show.button_layout) {
        nlohmann::json js = {{"page", s.page}, {"row", s.row},
                             {"col", s.col}, {"key", s.key}};
        if (!s.cue_ref.empty()) js["cue_ref"] = s.cue_ref;
        else if (s.cue) js["cue"] = cue_to_json(*s.cue);
        j["button_layout"].push_back(std::move(js));
    }
```

In `show_from_json`, delete the per-list `cart_layout` read (`:248-250`) and after the lists are parsed add:

```cpp
    s.button_rows = j.value("button_rows", 4);
    s.button_cols = j.value("button_cols", 6);
    s.button_pages = j.value("button_pages", 1);
    for (const auto& js : j.value("button_layout", nlohmann::json::array())) {
        ButtonSlot slot;
        slot.page = js.value("page", 0);
        slot.row = js.value("row", 0);
        slot.col = js.value("col", 0);
        slot.key = js.value("key", "");
        slot.cue_ref = js.value("cue_ref", "");
        if (js.contains("cue")) slot.cue = cue_from_json(js["cue"]);
        s.button_layout.push_back(std::move(slot));
    }
```

Bump `core/include/spectra/show_io.h`: `constexpr int kShowFormatVersion = 3;`. Old v2 per-list `cart_layout` (always empty) is simply not read — forward-migrates by omission.

- [ ] **Step 5: Fix existing references.** In `core/tests/test_show_v2.cpp`, replace any `cart_layout` usage with the new show-level `button_layout` (or drop the assertion if it only checked the empty per-list array). In `host/data/test-show.spectra`, remove `"cart_layout": []` from the list object and add at show level: `"button_rows": 4, "button_cols": 6, "button_pages": 1, "button_layout": []`, and set `"format_version": 3`.

- [ ] **Step 6: Run to verify pass**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe "[action-buttons]"`
Expected: PASS. Also run the full suite `core\build\Debug\spectra-core-tests.exe` — no regressions.

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/show.h core/src/show_io.cpp core/include/spectra/show_io.h core/tests/test_show_json.cpp core/tests/test_show_v2.cpp host/data/test-show.spectra
git commit -m "feat(core): relocate cart layout to show-level button_layout (ButtonSlot)"
```

---

## Task 2: Unified traversal — for_each_cue, find_cue, duplicate_numbers

**Files:**
- Modify: `core/include/spectra/show.h` (declare `for_each_cue`)
- Modify: `core/src/show.cpp:45-49,116-130` (`find_cue`, `duplicate_numbers`, add `for_each_cue`)
- Test: `core/tests/test_action_buttons.cpp` (new) + register in `core/CMakeLists.txt`

**Interfaces:**
- Produces: `void Show::for_each_cue(const std::function<void(Cue&)>& fn);` and const overload `void Show::for_each_cue(const std::function<void(const Cue&)>& fn) const;` — visits every list cue (recursive) then every owned button cue.
- Produces: `Show::find_cue` also resolves owned button cues.

- [ ] **Step 1: Create the test file** `core/tests/test_action_buttons.cpp` and add `tests/test_action_buttons.cpp` to the `spectra-core-tests` source list in `core/CMakeLists.txt`.

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/show.h>

using namespace spectra;

namespace {
Show show_with_owned() {
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a}; s.lists = {l}; s.active_list_id = "L";
    ButtonSlot own; own.page = 0; own.row = 0; own.col = 0;
    own.cue = Cue::make("2", "audio"); own.cue->id = "own1";
    s.button_layout = {own};
    return s;
}
}  // namespace

TEST_CASE("for_each_cue visits list and owned cues", "[action-buttons]") {
    Show s = show_with_owned();
    std::vector<std::string> ids;
    s.for_each_cue([&](const Cue& c) { ids.push_back(c.id); });
    REQUIRE(std::find(ids.begin(), ids.end(), "c1") != ids.end());
    REQUIRE(std::find(ids.begin(), ids.end(), "own1") != ids.end());
}

TEST_CASE("find_cue resolves an owned button cue", "[action-buttons]") {
    Show s = show_with_owned();
    REQUIRE(s.find_cue("own1") != nullptr);
    REQUIRE(s.find_cue("own1")->number.str() == "2");
}

TEST_CASE("duplicate_numbers spans owned button cues", "[action-buttons]") {
    Show s = show_with_owned();
    s.button_layout[0].cue->number = *CueNumber::parse("1");  // collide with c1
    auto dups = s.duplicate_numbers();
    REQUIRE(std::find(dups.begin(), dups.end(), "c1") != dups.end());
    REQUIRE(std::find(dups.begin(), dups.end(), "own1") != dups.end());
}
```

(Add `#include <algorithm>` and `#include <spectra/cue_number.h>` at the top.)

- [ ] **Step 2: Run to verify fail**

Run: `"C:\Program Files\CMake\bin\cmake" -S core -B core/build` then `... --build core/build --config Debug`
Expected: compile error (`for_each_cue` not a member) or link error.

- [ ] **Step 3: Implement** in `core/include/spectra/show.h` (declarations, inside `struct Show`):

```cpp
    void for_each_cue(const std::function<void(Cue&)>& fn);
    void for_each_cue(const std::function<void(const Cue&)>& fn) const;
```

Add `#include <functional>` to `show.h`. In `core/src/show.cpp`, add the definitions and extend `find_cue`/`duplicate_numbers`:

```cpp
void Show::for_each_cue(const std::function<void(Cue&)>& fn) {
    std::function<void(std::vector<Cue>&)> walk = [&](std::vector<Cue>& cues) {
        for (Cue& c : cues) { fn(c); walk(c.children); }
    };
    for (auto& l : lists) walk(l.cues);
    for (auto& s : button_layout) if (s.cue) fn(*s.cue);
}

void Show::for_each_cue(const std::function<void(const Cue&)>& fn) const {
    const_cast<Show*>(this)->for_each_cue(
        [&](Cue& c) { fn(c); });
}
```

Extend `Show::find_cue` (non-const) — after the lists loop, before `return nullptr;`:

```cpp
    for (auto& s : button_layout)
        if (s.cue && s.cue->id == id) return &*s.cue;
```

Rewrite `Show::duplicate_numbers` body to use `for_each_cue`:

```cpp
std::vector<std::string> Show::duplicate_numbers() const {
    std::map<std::string, std::vector<std::string>> by_number;
    for_each_cue([&](const Cue& c) { by_number[c.number.str()].push_back(c.id); });
    std::vector<std::string> out;
    for (const auto& [number, ids] : by_number)
        if (ids.size() > 1) out.insert(out.end(), ids.begin(), ids.end());
    return out;
}
```

- [ ] **Step 4: Run to verify pass**

Run: `... --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe "[action-buttons]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/CMakeLists.txt core/tests/test_action_buttons.cpp
git commit -m "feat(core): Show::for_each_cue; find_cue and duplicate_numbers span owned cues"
```

---

## Task 3: SetButtonGridCommand

**Files:**
- Modify: `core/include/spectra/commands.h` (new command)
- Test: `core/tests/test_action_buttons.cpp`

**Interfaces:**
- Produces: `SetButtonGridCommand(int rows, int cols, int pages)` — undoable set of `Show::button_rows/cols/pages`.

- [ ] **Step 1: Write the failing test** (append to `core/tests/test_action_buttons.cpp`):

```cpp
TEST_CASE("SetButtonGridCommand sets and reverts grid dims", "[action-buttons]") {
    Show s; s.button_rows = 4; s.button_cols = 6; s.button_pages = 1;
    UndoStack st;
    st.execute(std::make_unique<SetButtonGridCommand>(3, 10, 4), s);
    REQUIRE(s.button_rows == 3);
    REQUIRE(s.button_cols == 10);
    REQUIRE(s.button_pages == 4);
    st.undo(s);
    REQUIRE(s.button_rows == 4);
    REQUIRE(s.button_cols == 6);
    REQUIRE(s.button_pages == 1);
}
```

- [ ] **Step 2: Run to verify fail** — `... --build core/build --config Debug`; expected compile error (`SetButtonGridCommand` undefined).

- [ ] **Step 3: Implement** in `core/include/spectra/commands.h` (after `RenumberCommand`):

```cpp
class SetButtonGridCommand : public Command {
public:
    SetButtonGridCommand(int rows, int cols, int pages)
        : rows_(rows), cols_(cols), pages_(pages) {}
    void apply(Show& show) override {
        br_ = show.button_rows; bc_ = show.button_cols; bp_ = show.button_pages;
        show.button_rows = rows_; show.button_cols = cols_; show.button_pages = pages_;
    }
    void revert(Show& show) override {
        show.button_rows = br_; show.button_cols = bc_; show.button_pages = bp_;
    }
    std::string label() const override { return "Set button grid"; }

private:
    int rows_, cols_, pages_;
    int br_{0}, bc_{0}, bp_{0};
};
```

- [ ] **Step 4: Run to verify pass** — run `core\build\Debug\spectra-core-tests.exe "[action-buttons]"`; expected PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_action_buttons.cpp
git commit -m "feat(core): SetButtonGridCommand"
```

---

## Task 4: SetButtonCommand (full-replace with owned-cue diff) + instance stop

**Files:**
- Modify: `core/include/spectra/commands.h` (new command)
- Test: `core/tests/test_action_buttons.cpp` (undo) + engine-level instance stop

**Interfaces:**
- Produces: `SetButtonCommand(std::string label, std::vector<ButtonSlot> after)` — replaces `Show::button_layout`; `cues_removed_on_apply/revert` return owned-cue ids that disappear, so the engine stops their instances.

- [ ] **Step 1: Write the failing tests** (append to `core/tests/test_action_buttons.cpp`). The first is model-level; the second needs the engine harness, so also add these includes at the top of the file: `#include <spectra/engine.h>`, `#include "fake_cue_type.h"`, `#include "simulated_clock.h"`.

```cpp
TEST_CASE("SetButtonCommand replaces layout and undoes", "[action-buttons]") {
    Show s;
    UndoStack st;
    std::vector<ButtonSlot> after(1);
    after[0].page = 0; after[0].row = 0; after[0].col = 0; after[0].cue_ref = "c1";
    st.execute(std::make_unique<SetButtonCommand>("Assign button", after), s);
    REQUIRE(s.button_layout.size() == 1);
    REQUIRE(s.button_layout[0].cue_ref == "c1");
    st.undo(s);
    REQUIRE(s.button_layout.empty());
}

TEST_CASE("SetButtonCommand reports owned cues removed on apply", "[action-buttons]") {
    ButtonSlot own; own.cue = Cue::make("9", "audio"); own.cue->id = "own1";
    Show s; s.button_layout = {own};
    std::vector<ButtonSlot> empty;
    SetButtonCommand cmd("Remove button", empty);
    // before is captured on apply; drive it through a stack to populate before_.
    UndoStack st;
    st.execute(std::make_unique<SetButtonCommand>("Remove button", empty), s);
    // the executed command is owned by the stack; assert via a fresh command instead:
    SetButtonCommand probe("Remove button", empty);
    Show s2; s2.button_layout = {own};
    probe.apply(s2);
    REQUIRE(probe.cues_removed_on_apply() == std::vector<std::string>{"own1"});
}

TEST_CASE("removing an owned button stops its live instance", "[action-buttons]") {
    SimulatedClock clock; CueTypeRegistry registry; EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    fake->instance_duration = Ms{100000};
    Engine engine{clock, registry, bus};
    ButtonSlot own; own.cue = Cue::make("9", "fake"); own.cue->id = "own1";
    engine.show().button_layout.push_back(own);
    engine.trigger("own1", TriggerMode::direct);
    REQUIRE(engine.live_count("own1") == 1);
    std::vector<ButtonSlot> empty;
    engine.execute_command(std::make_unique<SetButtonCommand>("Remove button", empty));
    REQUIRE(engine.live_count("own1") == 0);
}
```

- [ ] **Step 2: Run to verify fail** — `... --build core/build --config Debug`; expected compile error (`SetButtonCommand` undefined).

- [ ] **Step 3: Implement** in `core/include/spectra/commands.h` (needs `#include <set>`):

```cpp
class SetButtonCommand : public Command {
public:
    SetButtonCommand(std::string label, std::vector<ButtonSlot> after)
        : label_(std::move(label)), after_(std::move(after)) {}
    void apply(Show& show) override {
        before_ = show.button_layout;
        show.button_layout = after_;
    }
    void revert(Show& show) override { show.button_layout = before_; }
    std::string label() const override { return label_; }
    std::vector<std::string> cues_removed_on_apply() const override {
        return owned_lost(before_, after_);
    }
    std::vector<std::string> cues_removed_on_revert() const override {
        return owned_lost(after_, before_);
    }

private:
    static std::vector<std::string> owned_lost(const std::vector<ButtonSlot>& from,
                                               const std::vector<ButtonSlot>& to) {
        std::set<std::string> kept;
        for (const auto& s : to) if (s.cue) kept.insert(s.cue->id);
        std::vector<std::string> lost;
        for (const auto& s : from)
            if (s.cue && kept.find(s.cue->id) == kept.end()) lost.push_back(s.cue->id);
        return lost;
    }
    std::string label_;
    std::vector<ButtonSlot> after_;
    std::vector<ButtonSlot> before_;
};
```

- [ ] **Step 4: Run to verify pass** — `core\build\Debug\spectra-core-tests.exe "[action-buttons]"`; expected PASS. Run full core suite; no regressions.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/tests/test_action_buttons.cpp
git commit -m "feat(core): SetButtonCommand with owned-cue removal diff"
```

---

## Task 5: validate_all covers owned cues

**Files:**
- Modify: `core/src/engine.cpp:700-729` (`validate_all`)
- Test: `core/tests/test_action_buttons.cpp` (engine-level)

**Interfaces:**
- Consumes: `Show::for_each_cue` (Task 2).

- [ ] **Step 1: Write the failing test** (append). Define a path-validated cue-type locally:

```cpp
namespace {
class PathValType : public CueType {
public:
    std::string id() const override { return "pathval"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue& c) const override { return !c.target.empty(); }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
}  // namespace

TEST_CASE("validate_all marks a broken owned button cue", "[action-buttons]") {
    SimulatedClock clock; CueTypeRegistry registry; EventBus bus;
    registry.register_type(std::make_shared<PathValType>());
    Engine engine{clock, registry, bus};
    ButtonSlot own; own.cue = Cue::make("9", "pathval"); own.cue->id = "own1";
    own.cue->target = "";  // invalid
    engine.show().button_layout.push_back(own);
    engine.validate_all();
    REQUIRE(engine.is_broken("own1"));
}
```

(Add `#include <spectra/cue_type.h>` if not already pulled in via engine.h.)

- [ ] **Step 2: Run to verify fail** — build then run `... "[action-buttons]"`; expected FAIL (owned cue not visited → not broken).

- [ ] **Step 3: Implement** — replace the body of `Engine::validate_all` (`engine.cpp:700-729`) with:

```cpp
void Engine::validate_all() {
    broken_.clear();
    show_.for_each_cue([&](Cue& c) {
        if (c.group_mode != GroupMode::none) return;  // groups carry no target
        if (c.type == "fade") {
            if (!show_.find_cue(c.target)) mark_broken(c.id, "fade target not found");
            return;
        }
        CueType* type = registry_.find(c.type);
        if (!type) {
            mark_broken(c.id, "unknown cue-type: " + c.type);
        } else {
            bool ok = false;
            try { ok = type->validate(c); } catch (...) {}
            if (!ok) mark_broken(c.id, "validation failed");
        }
    });
}
```

- [ ] **Step 4: Run to verify pass** — run `... "[action-buttons]"` and the full core suite; expected PASS, no regressions.

- [ ] **Step 5: Commit**

```bash
git add core/src/engine.cpp core/tests/test_action_buttons.cpp
git commit -m "feat(core): validate_all covers owned button cues"
```

---

## Task 6: RemoveBusCommand reassigns owned cues

**Files:**
- Modify: `core/src/commands.cpp:19-36` (`RemoveBusCommand::apply`)
- Test: `core/tests/test_action_buttons.cpp`

**Interfaces:**
- Consumes: `Show::for_each_cue` (Task 2).

- [ ] **Step 1: Write the failing test** (append):

```cpp
TEST_CASE("RemoveBusCommand reassigns an owned audio button cue", "[action-buttons]") {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    ButtonSlot own; own.cue = Cue::make("9", "audio"); own.cue->id = "own1";
    own.cue->params["bus"] = "bus-fx";
    s.button_layout = {own};
    UndoStack st;
    st.execute(std::make_unique<RemoveBusCommand>("bus-fx", std::vector<std::string>{}), s);
    REQUIRE(s.find_cue("own1")->params["bus"] == std::string(kMainBusId));
    st.undo(s);
    REQUIRE(s.find_cue("own1")->params["bus"] == "bus-fx");
}
```

- [ ] **Step 2: Run to verify fail** — build then run `... "[action-buttons]"`; expected FAIL (owned cue not reassigned).

- [ ] **Step 3: Implement** — in `core/src/commands.cpp`, replace the reassign loop in `RemoveBusCommand::apply` (`:21-27`) with a `for_each_cue` walk. The file-local `for_each_cue(std::vector<Cue>&, fn)` helper (`:11-16`) stays for other uses; here use the `Show` member:

```cpp
void RemoveBusCommand::apply(Show& show) {
    reassigned_.clear();
    show.for_each_cue([this](Cue& c) {
        if (c.params.contains("bus") && c.params["bus"] == bus_id_) {
            c.params["bus"] = kMainBusId;
            reassigned_.push_back(c.id);
        }
    });
    for (std::size_t i = 0; i < show.buses.size(); ++i) {
        if (show.buses[i].id == bus_id_) {
            index_ = i;
            removed_ = show.buses[i];
            show.buses.erase(show.buses.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}
```

(`revert` already uses `show.find_cue`, which now resolves owned cues — no change.)

- [ ] **Step 4: Run to verify pass** — run `... "[action-buttons]"` and full core suite; expected PASS.

- [ ] **Step 5: Commit**

```bash
git add core/src/commands.cpp core/tests/test_action_buttons.cpp
git commit -m "feat(core): RemoveBusCommand reassigns owned button cues"
```

---

## Task 7: Bridge command set_button_grid

**Files:**
- Modify: `host/src/bridge_commands.cpp` (new command branch)
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Produces: bridge command `{cmd:"set_button_grid", rows, cols, pages}` → `SetButtonGridCommand`.

- [ ] **Step 1: Write the failing test** — append to `host/tests/test_bridge_commands.cpp`, matching that file's existing harness for building a `BridgeContext`/`Engine` and calling `apply_command` (reuse the helper the file already uses to make an engine with a loaded show):

```cpp
TEST_CASE("set_button_grid updates show dims", "[action-buttons]") {
    auto ctx = make_test_context();  // existing helper in this test file
    auto r = apply_command(ctx, {{"cmd", "set_button_grid"}, {"rows", 3}, {"cols", 9}, {"pages", 2}});
    REQUIRE(r.ok);
    REQUIRE(ctx.engine.show().button_rows == 3);
    REQUIRE(ctx.engine.show().button_cols == 9);
    REQUIRE(ctx.engine.show().button_pages == 2);
}
```

**Harness (verified):** this file has **no `make_test_context`** — the pseudo-code above is illustrative. The real helper is `struct EngineFixture` (fields `engine`, `registry`, `session`, `ctx`; its constructor already registers `StubType("audio")`), plus the free function `two_cue_show()`. Write the case as:

```cpp
TEST_CASE("set_button_grid updates show dims", "[action-buttons]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "set_button_grid"}, {"rows", 3}, {"cols", 9}, {"pages", 2}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().button_rows == 3);
    REQUIRE(f.engine.show().button_cols == 9);
    REQUIRE(f.engine.show().button_pages == 2);
}
```

Every `ctx`/`make_test_context()` reference in Tasks 7–8 maps to `f.ctx` after `EngineFixture f; f.engine.load_show(two_cue_show());`. `"audio"` resolves (StubType), and `two_cue_show()` gives the active list its `c1`/`c2` cues for `assign_ref`.

- [ ] **Step 2: Run to verify fail** — `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[action-buttons]"`; expected the command returns `{ok:false,"unknown command"}` so the REQUIRE fails.

- [ ] **Step 3: Implement** — in `host/src/bridge_commands.cpp`, add before `return {false, "unknown command"};`:

```cpp
        if (cmd == "set_button_grid") {
            int rows = body.value("rows", engine.show().button_rows);
            int cols = body.value("cols", engine.show().button_cols);
            int pages = body.value("pages", engine.show().button_pages);
            engine.execute_command(
                std::make_unique<spectra::SetButtonGridCommand>(rows, cols, pages));
            return {true, {}};
        }
```

- [ ] **Step 4: Run to verify pass** — run `... "[action-buttons]"`; expected PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): set_button_grid bridge command"
```

---

## Task 8: Bridge command set_button (all actions)

**Files:**
- Modify: `host/src/bridge_commands.cpp` (new command branch; `next_auto_number`, edit dup-check and `remove_bus` affected-cue walk via `for_each_cue`)
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Produces: bridge command `{cmd:"set_button", action, page,row,col, ...}` with actions `assign_ref` (`cue_id`), `create` (`type`), `move` (`to_page,to_row,to_col`), `remove`, `set_key` (`key`). Each emits one `SetButtonCommand`.

- [ ] **Step 1: Write the failing tests** — append to `host/tests/test_bridge_commands.cpp`:

```cpp
TEST_CASE("set_button assign_ref places a reference button", "[action-buttons]") {
    auto ctx = make_test_context();
    std::string cue_id = ctx.engine.show().active_list()->cues.front().id;
    auto r = apply_command(ctx, {{"cmd", "set_button"}, {"action", "assign_ref"},
                                 {"page", 0}, {"row", 1}, {"col", 2}, {"cue_id", cue_id}});
    REQUIRE(r.ok);
    REQUIRE(ctx.engine.show().button_layout.size() == 1);
    REQUIRE(ctx.engine.show().button_layout[0].cue_ref == cue_id);
    REQUIRE(ctx.engine.show().button_layout[0].col == 2);
}

TEST_CASE("set_button create owns a detached cue findable by id", "[action-buttons]") {
    auto ctx = make_test_context();
    auto r = apply_command(ctx, {{"cmd", "set_button"}, {"action", "create"},
                                 {"page", 0}, {"row", 0}, {"col", 0}, {"type", "audio"}});
    REQUIRE(r.ok);
    REQUIRE(ctx.engine.show().button_layout.size() == 1);
    auto& slot = ctx.engine.show().button_layout[0];
    REQUIRE(slot.cue.has_value());
    REQUIRE(ctx.engine.show().find_cue(slot.cue->id) != nullptr);
}

TEST_CASE("set_button set_key clears a conflicting key elsewhere", "[action-buttons]") {
    auto ctx = make_test_context();
    apply_command(ctx, {{"cmd", "set_button"}, {"action", "create"}, {"page",0},{"row",0},{"col",0},{"type","audio"}});
    apply_command(ctx, {{"cmd", "set_button"}, {"action", "create"}, {"page",0},{"row",0},{"col",1},{"type","audio"}});
    apply_command(ctx, {{"cmd","set_button"},{"action","set_key"},{"page",0},{"row",0},{"col",0},{"key","q"}});
    apply_command(ctx, {{"cmd","set_button"},{"action","set_key"},{"page",0},{"row",0},{"col",1},{"key","q"}});
    auto& L = ctx.engine.show().button_layout;
    auto keyAt = [&](int r,int c){ for (auto& s:L) if (s.row==r&&s.col==c) return s.key; return std::string(); };
    REQUIRE(keyAt(0,1) == "q");
    REQUIRE(keyAt(0,0).empty());   // first assignment was released
}

TEST_CASE("set_button move swaps into an occupied cell", "[action-buttons]") {
    auto ctx = make_test_context();
    apply_command(ctx, {{"cmd","set_button"},{"action","create"},{"page",0},{"row",0},{"col",0},{"type","audio"}});
    apply_command(ctx, {{"cmd","set_button"},{"action","create"},{"page",0},{"row",0},{"col",1},{"type","audio"}});
    std::string idA, idB;
    for (auto& s : ctx.engine.show().button_layout) { if (s.col==0) idA=s.cue->id; else idB=s.cue->id; }
    apply_command(ctx, {{"cmd","set_button"},{"action","move"},{"page",0},{"row",0},{"col",0},
                        {"to_page",0},{"to_row",0},{"to_col",1}});
    auto& L = ctx.engine.show().button_layout;
    auto idAt = [&](int c){ for (auto& s:L) if (s.col==c) return s.cue->id; return std::string(); };
    REQUIRE(idAt(1) == idA);
    REQUIRE(idAt(0) == idB);
}

// Guards H1: remove_bus must stop a live owned button cue on the removed bus.
// HoldType and two_cue_show already exist in this file.
TEST_CASE("remove_bus stops a live owned button cue on the removed bus", "[action-buttons]") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    Show s = two_cue_show();
    Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    ButtonSlot own; own.cue = Cue::make("9", "hold"); own.cue->id = "own1";
    own.cue->params["bus"] = "bus-fx";
    s.button_layout = {own};
    f.engine.load_show(std::move(s));
    f.engine.trigger("own1", TriggerMode::direct);
    REQUIRE(f.engine.live_count("own1") == 1);
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", "bus-fx"}}).ok);
    REQUIRE(f.engine.live_count("own1") == 0);   // fails until the walk covers owned cues
}
```

- [ ] **Step 2: Run to verify fail** — build host; run `... "[action-buttons]"`; expected fail (`unknown command`, and the remove_bus case leaves the instance live).

- [ ] **Step 3: Implement** — in `host/src/bridge_commands.cpp`, add before `return {false, "unknown command"};`:

```cpp
        if (cmd == "set_button") {
            const std::string action = body.value("action", std::string());
            int page = body.value("page", 0), row = body.value("row", 0), col = body.value("col", 0);
            std::vector<spectra::ButtonSlot> layout = engine.show().button_layout;  // copy
            auto at = [&](int p, int r, int c) -> spectra::ButtonSlot* {
                for (auto& s : layout)
                    if (s.page == p && s.row == r && s.col == c) return &s;
                return nullptr;
            };
            auto erase_at = [&](int p, int r, int c) {
                layout.erase(std::remove_if(layout.begin(), layout.end(),
                    [&](const spectra::ButtonSlot& s) {
                        return s.page == p && s.row == r && s.col == c; }),
                    layout.end());
            };
            std::string label = "Edit buttons";
            if (action == "assign_ref") {
                std::string cue_id = body.value("cue_id", std::string());
                if (cue_id.empty() || !engine.show().find_cue(cue_id))
                    return {false, "no such cue"};
                erase_at(page, row, col);
                spectra::ButtonSlot s; s.page = page; s.row = row; s.col = col; s.cue_ref = cue_id;
                layout.push_back(std::move(s)); label = "Assign button";
            } else if (action == "create") {
                std::string type = body.value("type", std::string());
                spectra::CueType* t = engine.registry().find(type);
                if (!t) return {false, "unknown cue-type: " + type};
                spectra::Cue c = spectra::Cue::make(next_auto_number(engine.show()).str(), type);
                c.params = t->default_params();
                erase_at(page, row, col);
                spectra::ButtonSlot s; s.page = page; s.row = row; s.col = col; s.cue = std::move(c);
                layout.push_back(std::move(s)); label = "Create button";
            } else if (action == "remove") {
                erase_at(page, row, col); label = "Remove button";
            } else if (action == "set_key") {
                spectra::ButtonSlot* s = at(page, row, col);
                if (!s) return {false, "no button at cell"};
                std::string key = body.value("key", std::string());
                if (!key.empty())
                    for (auto& other : layout)
                        if (&other != s && other.key == key) other.key.clear();
                s->key = key; label = "Set button key";
            } else if (action == "move") {
                int tp = body.value("to_page", 0), tr = body.value("to_row", 0), tc = body.value("to_col", 0);
                spectra::ButtonSlot* src = at(page, row, col);
                if (!src) return {false, "no button at cell"};
                spectra::ButtonSlot moved = *src;
                spectra::ButtonSlot* dst = at(tp, tr, tc);
                std::optional<spectra::ButtonSlot> swapped;
                if (dst) { swapped = *dst; swapped->page = page; swapped->row = row; swapped->col = col; }
                moved.page = tp; moved.row = tr; moved.col = tc;
                erase_at(page, row, col); erase_at(tp, tr, tc);
                layout.push_back(std::move(moved));
                if (swapped) layout.push_back(std::move(*swapped));
                label = "Move button";
            } else {
                return {false, "unknown action"};
            }
            engine.execute_command(
                std::make_unique<spectra::SetButtonCommand>(label, std::move(layout)));
            return {true, {}};
        }
```

Then route the three list-only walks through `for_each_cue`:
- `next_auto_number` (`:29-44`): replace `for (const auto& l : show.lists) walk(l.cues);` and its `walk` lambda with `show.for_each_cue([&](const spectra::Cue& c){ ... same stoll body ... });`.
- `edit_cue` duplicate-number check (`:154-165`): replace the `walk` over `engine.show().lists` with `engine.show().for_each_cue([&](const spectra::Cue& c){ if (c.id != after.id && c.number == after.number) taken = true; });`.
- `remove_bus` affected-cue collection (`:250-258`): replace the `walk` over `engine.show().lists` with `engine.show().for_each_cue([&](const spectra::Cue& c){ if (c.params.contains("bus") && c.params["bus"] == id) affected.push_back(c.id); });`. Without this, an owned button cue **playing** on the removed bus is not in `affected`, so the engine never stops its instance (`SetButtonCommand`/`RemoveBusCommand::cues_removed_on_apply` return exactly this list) — it is left orphaned on the destroyed bus even though its `params["bus"]` is reassigned to main by the core (Task 6). The spec's show-wide traversal requirement (session-29 gap-check) lists `remove_bus`.

- [ ] **Step 4: Run to verify pass** — run `... "[action-buttons]"` and the full host suite; expected PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): set_button bridge command (assign/create/move/remove/key)"
```

---

## Task 9: Snapshot durations/naturals for owned cues

**Files:**
- Modify: `host/src/bridge_snapshot.cpp:23-37,74-76`
- Test: `host/tests/test_bridge_snapshot.cpp`

**Interfaces:**
- Consumes: `Show::for_each_cue`, `Engine::cue_duration`.

- [ ] **Step 1: Write the failing test** — append to `host/tests/test_bridge_snapshot.cpp` (follow its existing engine/backend construction; the key assertion):

**Harness (verified):** this file uses `struct Fixture` and calls `snapshot_json(f.engine)` (session/buses default to `nullptr`); there is **no `make_snapshot_context` and no `BridgeContext`** here, so the owned cue is injected straight into `button_layout` (not via `set_button`). The registered `AudioCueType` will not report a duration without a probeable file, so register a tiny local fake whose `duration_of` is finite and give the owned cue that type:

```cpp
namespace {
class DurType : public spectra::CueType {
public:
    std::string id() const override { return "durtype"; }
    spectra::PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const spectra::Cue&) const override { return true; }
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override { return spectra::Ms{4000}; }
    std::unique_ptr<spectra::CueInstance> create_instance(const spectra::Cue&, spectra::CueTypeCallbacks) override { return nullptr; }
};
}  // namespace

TEST_CASE("snapshot reports duration for an owned button cue", "[action-buttons]") {
    Fixture f;
    f.registry.register_type(std::make_shared<DurType>());
    spectra::ButtonSlot own; own.cue = spectra::Cue::make("9", "durtype"); own.cue->id = "own1";
    f.engine.show().button_layout.push_back(own);
    auto j = snapshot_json(f.engine);
    REQUIRE(j["durations"].contains("own1"));
}
```

Match the exact `Fixture` field names (`engine`, `registry`) the neighbouring cases use; if `duration_of` alone does not surface through `cue_duration` for a leaf cue, mirror however the file's existing duration-bearing case is built.

- [ ] **Step 2: Run to verify fail** — build host; run `... "[action-buttons]"`; expected FAIL (owned cue absent from `durations`).

- [ ] **Step 3: Implement** — in `host/src/bridge_snapshot.cpp`, replace the two list-only loops (`:74`, `:76`) with `for_each_cue`, and delete the now-unused `collect_durations`/`collect_naturals` helpers (`:23-37`):

```cpp
    j["durations"] = nlohmann::json::object();
    engine.show().for_each_cue([&](const spectra::Cue& c) {
        if (auto d = engine.cue_duration(c.id)) j["durations"][c.id] = d->count();
    });
    j["natural_durations"] = nlohmann::json::object();
    engine.show().for_each_cue([&](const spectra::Cue& c) {
        if (auto d = engine.cue_natural_duration(c.id)) j["natural_durations"][c.id] = d->count();
    });
```

- [ ] **Step 4: Run to verify pass** — run `... "[action-buttons]"` and the full host suite; expected PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_snapshot.cpp host/tests/test_bridge_snapshot.cpp
git commit -m "feat(host): snapshot durations cover owned button cues"
```

---

## Task 10: Pure UI module action_buttons.mjs

**Files:**
- Create: `host/data/ui/action_buttons.mjs`
- Test: `host/data/ui/action_buttons.test.mjs`

**Interfaces:**
- Produces:
  - `slotAt(layout, page, row, col)` → slot object or `null`.
  - `buttonsOnPage(layout, page)` → slots with `page === page`.
  - `computeAssign(layout, page, row, col, cueRef)` → new layout (reference button; replaces occupant).
  - `computeMove(layout, from, to)` → new layout (swap if `to` occupied). `from`/`to` are `{page,row,col}`.
  - `computeSetKey(layout, page, row, col, key)` → new layout (releases the key elsewhere).
  - `resolveButtonCue(show, slot)` → the cue object for a slot (owned `slot.cue`, or `find` by `cue_ref` across `show.lists`), or `null` if dangling.

- [ ] **Step 1: Write the failing tests** in `host/data/ui/action_buttons.test.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { slotAt, buttonsOnPage, computeAssign, computeMove, computeSetKey, resolveButtonCue }
  from "./action_buttons.mjs";

test("slotAt finds by page/row/col", () => {
  const layout = [{ page: 0, row: 1, col: 2, cue_ref: "c1" }];
  assert.equal(slotAt(layout, 0, 1, 2).cue_ref, "c1");
  assert.equal(slotAt(layout, 0, 0, 0), null);
});

test("buttonsOnPage filters by page", () => {
  const layout = [{ page: 0, row: 0, col: 0 }, { page: 1, row: 0, col: 0 }];
  assert.equal(buttonsOnPage(layout, 1).length, 1);
  assert.equal(buttonsOnPage(layout, 1)[0].page, 1);
});

test("computeAssign replaces the occupant of a cell", () => {
  const layout = [{ page: 0, row: 0, col: 0, cue_ref: "old" }];
  const next = computeAssign(layout, 0, 0, 0, "new");
  assert.equal(next.length, 1);
  assert.equal(slotAt(next, 0, 0, 0).cue_ref, "new");
});

test("computeMove swaps two occupied cells", () => {
  const layout = [{ page: 0, row: 0, col: 0, cue_ref: "a" },
                  { page: 0, row: 0, col: 1, cue_ref: "b" }];
  const next = computeMove(layout, { page: 0, row: 0, col: 0 }, { page: 0, row: 0, col: 1 });
  assert.equal(slotAt(next, 0, 0, 1).cue_ref, "a");
  assert.equal(slotAt(next, 0, 0, 0).cue_ref, "b");
});

test("computeMove into an empty cell just relocates", () => {
  const layout = [{ page: 0, row: 0, col: 0, cue_ref: "a" }];
  const next = computeMove(layout, { page: 0, row: 0, col: 0 }, { page: 0, row: 1, col: 0 });
  assert.equal(slotAt(next, 0, 1, 0).cue_ref, "a");
  assert.equal(slotAt(next, 0, 0, 0), null);
});

test("computeSetKey releases the key from any other slot", () => {
  const layout = [{ page: 0, row: 0, col: 0, key: "q", cue_ref: "a" },
                  { page: 0, row: 0, col: 1, key: "", cue_ref: "b" }];
  const next = computeSetKey(layout, 0, 0, 1, "q");
  assert.equal(slotAt(next, 0, 0, 1).key, "q");
  assert.equal(slotAt(next, 0, 0, 0).key, "");
});

test("resolveButtonCue returns owned cue or resolves a reference", () => {
  const show = { lists: [{ cues: [{ id: "c1", name: "Ref" }] }] };
  assert.equal(resolveButtonCue(show, { cue_ref: "c1" }).name, "Ref");
  assert.equal(resolveButtonCue(show, { cue: { id: "own", name: "Own" } }).name, "Own");
  assert.equal(resolveButtonCue(show, { cue_ref: "missing" }), null);
});
```

- [ ] **Step 2: Run to verify fail**

Run: `node --test host/data/ui/action_buttons.test.mjs`
Expected: cannot find module `./action_buttons.mjs`.

- [ ] **Step 3: Implement** `host/data/ui/action_buttons.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
// Pure layout logic for the Action Buttons panel. No DOM, no network.

const sameCell = (s, p, r, c) => s.page === p && s.row === r && s.col === c;

export function slotAt(layout, page, row, col) {
  return layout.find((s) => sameCell(s, page, row, col)) || null;
}

export function buttonsOnPage(layout, page) {
  return layout.filter((s) => s.page === page);
}

function without(layout, p, r, c) {
  return layout.filter((s) => !sameCell(s, p, r, c));
}

export function computeAssign(layout, page, row, col, cueRef) {
  return [...without(layout, page, row, col), { page, row, col, key: "", cue_ref: cueRef }];
}

export function computeMove(layout, from, to) {
  const src = slotAt(layout, from.page, from.row, from.col);
  if (!src) return layout;
  const dst = slotAt(layout, to.page, to.row, to.col);
  let next = without(without(layout, from.page, from.row, from.col), to.page, to.row, to.col);
  next = [...next, { ...src, page: to.page, row: to.row, col: to.col }];
  if (dst) next = [...next, { ...dst, page: from.page, row: from.row, col: from.col }];
  return next;
}

export function computeSetKey(layout, page, row, col, key) {
  return layout.map((s) => {
    if (sameCell(s, page, row, col)) return { ...s, key };
    if (key && s.key === key) return { ...s, key: "" };
    return s;
  });
}

export function resolveButtonCue(show, slot) {
  if (!slot) return null;
  if (slot.cue) return slot.cue;
  if (slot.cue_ref) {
    for (const l of show.lists || []) {
      const hit = findInTree(l.cues || [], slot.cue_ref);
      if (hit) return hit;
    }
  }
  return null;
}

function findInTree(cues, id) {
  for (const c of cues) {
    if (c.id === id) return c;
    const hit = findInTree(c.children || [], id);
    if (hit) return hit;
  }
  return null;
}
```

- [ ] **Step 4: Run to verify pass**

Run: `node --test host/data/ui/action_buttons.test.mjs`
Expected: all tests pass.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/action_buttons.mjs host/data/ui/action_buttons.test.mjs
git commit -m "feat(ui): action_buttons.mjs pure layout logic with node tests"
```

---

## Task 11: Panel render + third column + dev_server fixture

**Files:**
- Create: `host/data/ui/action_buttons.js`
- Modify: `host/data/ui/app.js` (third column, toggle, divider), `host/data/ui/layout.mjs` (new width/hidden), `host/data/ui/styles.css`, `host/data/ui/strings.json`, `host/tools/dev_server.py` (fixture)

**Interfaces:**
- Consumes: `slotAt`, `buttonsOnPage`, `resolveButtonCue` (Task 10); store `st.show.button_layout`, `st.show.button_rows/cols/pages`.
- Produces: `ActionButtonsPanel({ st, store, layout, setLayout, ... })` exported from `action_buttons.js`; `setStrings`.
- Produces: `layout.mjs` keys `buttonsWidth` (default 360), `buttonsHidden` (default false) with clamp `clampButtonsWidth`.

- [ ] **Step 1: Extend layout.mjs and its tests.** In `host/data/ui/layout.test.mjs`, add:

```javascript
test("layout carries Action Buttons width and hidden with defaults", () => {
  const d = parseLayout(null);
  assert.equal(d.buttonsWidth, 360);
  assert.equal(d.buttonsHidden, false);
  assert.equal(clampButtonsWidth(50), 240);   // min clamp
  assert.equal(clampButtonsWidth(2000), 900); // max clamp
});
```

Run `node --test host/data/ui/layout.test.mjs` → FAIL. Then in `host/data/ui/layout.mjs` add `buttonsWidth: 360`, `buttonsHidden: false` to `LAYOUT_DEFAULTS`, include them in `parseLayout`/`serializeLayout`, and export `export const clampButtonsWidth = (w) => Math.max(240, Math.min(900, w|0));`. Run the test → PASS.

> v1 note (M1): unlike `clampInspectorWidth(w, windowWidth)`, `clampButtonsWidth` is an absolute min/max only — it does not reserve `CUELIST_MIN` against the window. With two resizable columns flanking the list, the cue list can be squeezed at extreme widths. Accepted for v1; the smoke test exercises real resizing. Tighten later if it bites.

- [ ] **Step 2: Add strings** to `host/data/ui/strings.json`:

```json
  "panel_buttons": "Action Buttons",
  "toggle_buttons": "Buttons",
  "btn_edit": "Edit",
  "btn_play": "Play",
  "btn_add_page": "+",
  "btn_create_action": "Create action",
  "btn_remove": "Remove",
  "btn_key": "Key",
  "btn_grid_rows": "Rows",
  "btn_grid_cols": "Cols",
  "btn_empty": ""
```

- [ ] **Step 3: Create `action_buttons.js`** — render-only for this task (grid, pages, Edit/Play header; no interactions yet):

```javascript
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { slotAt, buttonsOnPage, resolveButtonCue } from "/action_buttons.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

export function ActionButtonsPanel({ st, ui, setUi }) {
  const show = st.show;
  if (!show) return html`<div class="ab-panel empty">${S.no_show || ""}</div>`;
  const page = Math.min(ui.abPage || 0, (show.button_pages || 1) - 1);
  const rows = show.button_rows || 4, cols = show.button_cols || 6;
  const layout = show.button_layout || [];
  const editing = !!ui.abEdit;
  const cells = [];
  for (let r = 0; r < rows; r++)
    for (let c = 0; c < cols; c++) {
      const slot = slotAt(layout, page, r, c);
      const cue = slot ? resolveButtonCue(show, slot) : null;
      cells.push(cell(st, r, c, slot, cue, editing));
    }
  return html`<div class=${"ab-panel" + (editing ? " editing" : "")}>
    <div class="ab-header">
      <span class="ab-title">${S.panel_buttons}</span>
      <button class=${editing ? "" : "active"} onClick=${() => setUi({ abEdit: false })}>${S.btn_play}</button>
      <button class=${editing ? "active" : ""} onClick=${() => setUi({ abEdit: true })}>${S.btn_edit}</button>
      <span class="ab-pages">
        ${Array.from({ length: show.button_pages || 1 }, (_, i) => html`
          <button class=${i === page ? "active" : ""} onClick=${() => setUi({ abPage: i })}>${i + 1}</button>`)}
      </span>
    </div>
    <div class="ab-grid" style=${`grid-template-columns:repeat(${cols},1fr);grid-template-rows:repeat(${rows},1fr)`}>
      ${cells}
    </div>
  </div>`;
}

function cell(st, r, c, slot, cue, editing) {
  const live = cue && st.live[cue.id];
  const color = cue && cue.color ? "#" + cue.color.toString(16).padStart(6, "0") : null;
  const cls = ["ab-cell", slot ? "filled" : "empty", live ? "running" : "",
               cue && st.broken.has(cue.id) ? "broken" : (slot && !cue ? "dangling" : "")].join(" ");
  return html`<div class=${cls} data-r=${r} data-c=${c}
      style=${color ? `--ab-tint:${color}` : ""}>
    ${cue ? html`<span class="ab-num">${cue.number || ""}</span>
                 <span class="ab-name">${cue.name || cue.type}</span>` : null}
    ${slot && slot.key ? html`<span class="ab-key">${slot.key}</span>` : null}
    ${live && live.progress > 0 ? html`<div class="ab-prog" style=${`width:${(live.progress*100).toFixed(1)}%`}></div>` : null}
  </div>`;
}
```

- [ ] **Step 4: Wire the third column in `app.js`.** Import `{ ActionButtonsPanel, setStrings as setABStrings }`; call `setABStrings(S)` in `boot()`. Add `abEdit:false, abPage:0` to `uiState`, a `setUi(patch)` that assigns and redraws. Add `clampButtonsWidth` to the `layout.mjs` import. In `App`, add the column between CueList and Inspector inside `.main-row`, gated by `!L.buttonsHidden`, with a divider and the panel; set `--buttons-w` CSS var on `.app`. Add a Transport toggle (in the `view-group`) mirroring the inspector toggle, using `S.toggle_buttons` and `L.buttonsHidden`. Add an `onButtonsResizeDown` handler cloning `onInspectorResizeDown` but writing `buttonsWidth`/`clampButtonsWidth`.

- [ ] **Step 5: Styles** — add to `host/data/ui/styles.css`: `.app` gets `--buttons-w:360px` default; the buttons column uses `width:var(--buttons-w);flex:none`; `.ab-grid{display:grid;gap:6px}`; `.ab-cell{border:1px solid …;border-radius:6px;position:relative;background:var(--ab-tint,transparent)}`; `.ab-cell.empty` faint; `.ab-cell.running` highlight; `.ab-cell.broken/.dangling` red edge; `.ab-key` corner badge; `.ab-prog` bottom bar; `.ab-panel.editing .ab-cell.empty` shows a dashed drop outline. Match existing color tokens in the file.

- [ ] **Step 6: dev_server fixture** — in `host/tools/dev_server.py`, add to the show at show level: `"button_rows":4,"button_cols":6,"button_pages":2`, and `"button_layout":[ {"page":0,"row":0,"col":0,"cue_ref":"c1"}, {"page":0,"row":1,"col":2,"key":"q","cue":{"id":"own1","number":"9","name":"Blip","type":"audio","params":{"file":"beep.wav","bus":"main"}}} ]`. Remove any per-list `cart_layout`.

- [ ] **Step 7: CDP verification** — launch `dev_server.py` (kill stale :8765 by CommandLine first) and probe with `--window-size 1400,1400`:
  - The panel renders a 4×6 grid; cell (0,0) shows number `1`, cell (0,2) shows name `Blip` with key badge `q`.
  - Page bar shows 2 pages; clicking page 2 clears the buttons (none on page 1).
  - Transport "Buttons" toggle hides/shows the column; localStorage `spectra.layout` carries `buttonsHidden`.

- [ ] **Step 8: Commit**

```bash
git add host/data/ui/action_buttons.js host/data/ui/app.js host/data/ui/layout.mjs host/data/ui/layout.test.mjs host/data/ui/styles.css host/data/ui/strings.json host/tools/dev_server.py
git commit -m "feat(ui): Action Buttons panel render + resizable third column"
```

---

## Task 12: Edit interactions (assign, create, move/swap, remove)

**Files:**
- Modify: `host/data/ui/action_buttons.js`, `host/data/ui/app.js` (drag source on cue rows), `host/data/ui/styles.css`

**Interfaces:**
- Consumes: `postCmd` for `set_button`; `computeMove` client-side is only for optimistic checks — the authoritative mutation is server-side via `set_button`.

- [ ] **Step 1: Drag from cue list.** In `app.js`, extend `onRowPointerDown` (or add a parallel path) so that when a drag ends over an Action Buttons cell (`document.elementFromPoint(...).closest(".ab-cell")` in Edit mode), it posts `set_button` `assign_ref` with the target cell's `data-r`/`data-c`, the current `abPage`, and `cue_id = cue.id`, instead of `move_cue`. Guard: only when `uiState.abEdit` and not `buttonsHidden`.

- [ ] **Step 2: Create action.** In `action_buttons.js`, an empty cell in Edit shows a small `＋` control; clicking opens a type picker (a `<select>` of `Object.keys(st.descriptors)`). Choosing a type posts `set_button` `create` with `{page,row,col,type}`.

- [ ] **Step 3: Move/swap within grid.** Filled cell in Edit is a pointer-drag source (threshold 4px, reuse the `dragging` + `body.dragging` suppression pattern from `app.js`). On drop over another cell, post `set_button` `move` with `from` = source cell, `to` = target cell. On drop outside the grid, no-op.

- [ ] **Step 4: Remove.** Filled cell in Edit shows an `×` button; click posts `set_button` `remove` with the cell coords. `e.stopPropagation()` so it does not start a drag.

- [ ] **Step 5: CDP verification** against `dev_server.py` (note: `dev_server` only records `LAST_POST` at `/api/lastpost`, it does not re-apply; assert the emitted command, per the ergonomics-slice pattern):
  - Enter Edit. Drag cue-list row `c2` onto empty cell (0,3) → `/api/lastpost` = `set_button` `assign_ref` `{page:0,row:0,col:3,cue_id:"c2"}`.
  - Create action on empty cell (1,0), pick `audio` → `set_button` `create` `{page:0,row:1,col:0,type:"audio"}`.
  - Drag filled (0,0) onto (0,2) → `set_button` `move` `{page:0,row:0,col:0,to_page:0,to_row:0,to_col:2}`.
  - Click × on (0,2) → `set_button` `remove` `{page:0,row:0,col:2}`.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/action_buttons.js host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): Action Buttons edit mode — assign, create, move/swap, remove"
```

---

## Task 13: Play mode — fire, stop, live state, keys

**Files:**
- Modify: `host/data/ui/action_buttons.js`, `host/data/ui/app.js` (key scoping)

**Interfaces:**
- Consumes: `postCmd("play_cue"|"stop_cue", {cue_id})`; `st.live`, `st.durations` for progress.

- [ ] **Step 1: Fire on click.** In Play mode, left-click on a filled cell whose cue resolves posts `play_cue` `{cue_id}`. Dangling (`slot && !cue`) cells are inert. `e.preventDefault()` on the cell's `contextmenu` so right-click does not open the browser menu.

- [ ] **Step 2: Stop on right-click.** In Play mode, `onContextMenu` on a filled cell posts `stop_cue` `{cue_id}`.

- [ ] **Step 3: Local keys with focus scope.** The `.ab-panel` gets `tabindex="0"`. Add a keydown listener that fires only when `document.activeElement` is within the panel and `!abEdit`: look up the slot on the active page whose `key` matches `e.key`; if found and it resolves, `e.preventDefault()` and post `play_cue`. Never handle `" "` (Space) or `"Escape"` here — they stay global GO/Panic (`app.js:507-508`). On a handled key also call `e.stopPropagation()` (M2): the global window listener keys on `e.code` (Space/Escape/Arrows/Delete), so a plain letter binding does not collide today, but stopping propagation keeps a future arrow/Delete binding from also driving the playhead.

- [ ] **Step 4: Key capture happens in the inspector** (Task 14) — here only consume `slot.key`.

- [ ] **Step 5: CDP verification** against `dev_server.py`:
  - Play mode. Click cell (0,0) → `/api/lastpost` = `play_cue` `{cue_id:"c1"}`.
  - Right-click cell (0,0) → `stop_cue` `{cue_id:"c1"}`.
  - Focus the panel, press `q` → `play_cue` for the `own1` cue (its key is `q`).
  - A live cue (drive via a fabricated `live` in the fixture, as the timeline slice did) shows the `.ab-cell.running` class and a progress bar.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/action_buttons.js host/data/ui/app.js
git commit -m "feat(ui): Action Buttons play mode — click fire, right-click stop, local keys"
```

---

## Task 14: Inspector "Action Button" section + UI-local selection

**Files:**
- Modify: `host/data/ui/inspector.js:194-206`, `host/data/ui/action_buttons.js` (select on cell click in Edit), `host/data/ui/app.js` (pass selection), `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `resolveButtonCue` (Task 10); `postCmd("set_button", {action:"set_key"|"remove", ...})`.
- Produces: UI state `uiState.abSelected = {page,row,col} | null`; `Inspector` renders the selected button's cue independent of the playhead.

- [ ] **Step 1: Select a button in Edit.** In `action_buttons.js`, a single click on a filled cell **in Edit mode** calls `setUi({ abSelected: {page,row,col} })` (does not fire). Selecting is cleared when leaving Edit.

- [ ] **Step 2: Generalize inspector cue resolution.** In `inspector.js`, change `Inspector({ st, store })` to accept an optional selected button. Replace the cue pick at lines **194-197** (the signature + `list`/`cue`/`if (!cue) return` guard; the `desc`/`isGroup`/render body at 198-213 stays):

```javascript
export function Inspector({ st, store, abSelected }) {
  let cue = null, slot = null;
  if (abSelected && st.show) {
    slot = (st.show.button_layout || []).find(
      (s) => s.page === abSelected.page && s.row === abSelected.row && s.col === abSelected.col);
    cue = slot ? resolveButtonCue(st.show, slot) : null;
  }
  if (!cue) {
    const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
    cue = list && findCue(list.cues, st.playheads[st.activeListId]);
  }
  if (!cue) return html`<div class="inspector empty">${S.no_selection}</div>`;
  // ... existing header + tabs ...
```

Import `resolveButtonCue` from `/action_buttons.mjs` at the top of `inspector.js`.

- [ ] **Step 3: Action Button section.** When `slot` is set, render above the basics:

```javascript
  const abSection = slot ? html`<details open class="insp-ab"><summary>${S.panel_buttons}</summary>
    <div class="insp-fields">
      <div>${slot.cue_ref ? (S.btn_ref || "Reference") : (S.btn_owned || "Owned")}</div>
      <label>${S.btn_key}<input class="ab-key-capture" value=${slot.key || ""} readonly
        onKeyDown=${(e) => {
          if (e.key === " " || e.key === "Escape") return;   // reserved / cancel
          e.preventDefault();
          postCmd("set_button", { action: "set_key", page: slot.page, row: slot.row, col: slot.col, key: e.key });
        }} /></label>
      <button onClick=${() => postCmd("set_button", { action: "remove", page: slot.page, row: slot.row, col: slot.col })}>${S.btn_remove}</button>
    </div></details>` : null;
```

Insert `${abSection}` right after the `insp-header` div. Add `postCmd` import if missing (it is already imported). Add `"btn_ref": "Reference"`, `"btn_owned": "Owned"` to `strings.json`.

- [ ] **Step 4: Pass selection through app.js.** In `App`, pass `abSelected=${uiState.abSelected}` to `<${Inspector} .../>`. When the panel is hidden or not in Edit, `abSelected` stays null.

- [ ] **Step 5: CDP verification** against `dev_server.py`:
  - Edit mode. Click filled cell (0,2) (`Blip`, owned) → inspector header shows `9 · Blip`; an "Action Button" section shows the key field (`q`) and Remove.
  - Focus the key field, press `w` → `/api/lastpost` = `set_button` `set_key` `{page:0,row:1,col:2,key:"w"}`.
  - Click Remove → `set_button` `remove` `{page:0,row:1,col:2}`.
  - Owned cell also renders the normal audio inspector fields below (editing posts `edit_cue`).

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/action_buttons.js host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(ui): inspector Action Button section + UI-local button selection"
```

---

## Task 15: Smoke checklist + build the plugin

**Files:**
- Create: `docs/archive/smoke-test-action-buttons.md`

- [ ] **Step 1: Write the checklist** covering what offline CDP cannot: real audio/video fire, owned-action create+fire, local keys with panel focus, show-file persistence of `button_layout` across save/open, layout column persistence across OBS restarts.

```markdown
# Smoke test — Action Buttons

## Setup
- Build the plugin (state.md → Build → Plugin OBS), install to %ProgramData%, relaunch OBS.

## Reference buttons
- [ ] Edit mode: drag an audio cue from the list onto a cell → button appears with number+name.
- [ ] Play mode: click the button → audio plays (to ear); cell shows running + progress.
- [ ] Right-click the button → audio stops.

## Owned actions
- [ ] Edit: create an audio action on an empty cell, set its file in the inspector.
- [ ] The owned action does NOT appear in the cue list.
- [ ] Play: fire it → audio plays. Right-click → stops.
- [ ] Video owned action fires to screen.

## Keys
- [ ] Assign a key to a button in the inspector; focus the panel; press the key → fires.
- [ ] Space/Escape still GO/Panic even with the panel focused.
- [ ] Assigning a key already used elsewhere releases the old binding.

## Grid & pages
- [ ] Change rows/cols; add a page; move buttons across pages.

## Persistence
- [ ] Save show, reopen → all buttons, keys, grid dims, pages restored.
- [ ] Resize/hide the Action Buttons column; restart OBS → column state restored.
```

- [ ] **Step 2: Commit the checklist**

```bash
git add docs/archive/smoke-test-action-buttons.md
git commit -m "docs: smoke checklist for Action Buttons"
```

- [ ] **Step 3: Build + install the plugin** (state.md → Build → Plugin OBS): configure `host/build-plugin`, build `spectra-obs` (RelWithDebInfo), archive the old dll, copy dll + `host/data/ui/*` + updated `test-show.spectra` to `%ProgramData%\obs-studio\plugins\spectra-obs\`, relaunch OBS.

- [ ] **Step 4: User smoke** — walk the checklist with the user in OBS; fix any misses as follow-up commits.

---

## Self-Review

**Spec coverage:** naturaleza/reuse (T2, T4-T6, T8), superficie de show (T1), rejilla+páginas (T1,T11), Edit/Play (T11-T13), colocación/creación (T12), disparo/stop/vivo (T13), teclas locales (T13,T14), tercera columna (T11), inspector section (T14), travesía unificada (T2,T5,T6,T8,T9), serialización=snapshot (T1,T9), referencia colgante (T11 dangling class, T13 inert), deviación diseno.md (close-out, not a task — noted for session-close). Numbering (T8 create via next_auto_number). All covered.

**Placeholder scan:** no TBD/TODO. Host test helpers (`make_test_context`, `make_snapshot_context`) reference the existing per-file harnesses — the executor mirrors the neighbouring cases if the exact names differ. The UI DOM-wiring tasks (T11-T14) describe steps in prose with the component code and CDP expectations given, following this repo's established UI-verification pattern (CDP, not unit tests).

**Gap-check fold (session 30, verified against code):** H1 [MEDIA] — `remove_bus` bridge walk (`bridge_commands.cpp:250-258`) collected `affected` from `show.lists` only, leaving a live owned button cue on a removed bus un-stopped; folded into T8 (third `for_each_cue` conversion + guarding test). N2 [BAJA] — host test harness fixed to the real `EngineFixture`/`two_cue_show` (T7-8) and `struct Fixture`/`snapshot_json(f.engine)` with a local `DurType` (T9); `make_test_context`/`make_snapshot_context` do not exist. N3 [BAJA] — inspector anchor corrected to 194-197 (T14). M1 (absolute `clampButtonsWidth`) and M2 (local key `stopPropagation`) noted as v1-accepted in T11/T13.

**Type consistency:** `ButtonSlot{page,row,col,key,cue_ref,cue}`, `Show::button_layout/button_rows/button_cols/button_pages`, `for_each_cue`, `SetButtonCommand(label, after)`, `SetButtonGridCommand(rows,cols,pages)`, bridge `set_button`/`set_button_grid`, mjs `slotAt/buttonsOnPage/computeAssign/computeMove/computeSetKey/resolveButtonCue`, layout `buttonsWidth/buttonsHidden/clampButtonsWidth`, ui state `abEdit/abPage/abSelected` — consistent across tasks.
