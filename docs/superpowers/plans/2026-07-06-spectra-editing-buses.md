# Plan 3b — Edición + buses de audio: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Persistent audio buses (one mixer entry per bus, per-cue volumes inside the mix),
full show editing (inspector, add/remove/move, undo/redo in the UI), open/save/new with a
modified flag, autosave + recovery, and AppSettings loaded from the OBS config dir.

**Architecture:** Per the spec (`docs/superpowers/specs/2026-07-06-spectra-editing-buses-design.md`):
buses live in the core `Show` with opaque `routing` JSON; the OBS mechanism is a custom
audio source (`spectra_bus`, validated in the PoC `/busx`) that mixes private member
sources via audio-capture callbacks + `obs_source_output_audio`. A host-side `BusManager`
reconciles show ↔ OBS on `show_loaded`/`show_edited` (commands only see `Show&`). The
protocol grows editing commands over the same `/api/cmd` envelope; the UI grows an
inspector driven by cue-type descriptors, a cue-list toolbar, a bus panel and the file
cycle. Audio cues stop consuming pool channels (they become private bus members).

**Tech Stack:** C++17, CMake >=3.28, Catch2 v3 + nlohmann/json (vendored in core),
Qt6 Network/Widgets (prebuilt obs-deps), Preact 10 + htm 3 (vendored), libobs 31.

## Global Constraints

- Every new file starts with `// SPDX-License-Identifier: GPL-3.0` (or `<!-- -->` / `#`
  for HTML/py/json-less files). Project license GPL-3.0.
- No product names (QLab etc.) in code comments; docs may reference them.
- UI strings in English, all through `strings.json`. Native dialog titles/filters live on
  the C++ side (OS dialogs, not part of the web UI — same 3a exception).
- Host tests never touch Qt, OBS, or CEF. Protocol-layer sources go in BOTH source lists
  of `host/CMakeLists.txt` (tests + plugin); transport sources only in the plugin target.
- CMake is not on PATH: prepend `C:\Program Files\CMake\bin`. From repo root:
  - Core: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
  - Host: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
  - If a build dir is not configured: `cmake -S core -B core/build` / `cmake -S host -B host/build` first.
- Commit after every task. Messages in English, conventional prefixes.
- The engine thread owns all Engine calls. `EventBus` listeners run on the engine thread.
  The transport marshals exactly as in 3a (post → QMetaObject::invokeMethod back).
- Show file format bumps to **version 2** in this plan. `test-show.spectra` deliberately
  stays version 1 (it is the live migration fixture for the smoke test).
- `plugin_main.cpp`, `bridge_server.*` and `real_obs_backend.*` compile only under
  `BUILD_SPECTRA_PLUGIN=ON`. Tasks 5–12 may leave them temporarily out of sync; Tasks
  13–14 bring the plugin target back to green before the smoke test. The test suites
  must be green after every task.

---

### Task 1: Dirty tracking in `UndoStack` (core)

**Files:**
- Modify: `core/include/spectra/commands.h` (UndoStack, lines 111-124)
- Modify: `core/src/commands.cpp` (execute/undo/redo)
- Create: `core/tests/test_dirty.cpp`
- Modify: `core/CMakeLists.txt` (add `tests/test_dirty.cpp`)

**Interfaces:**
- Consumes: existing `UndoStack`, `AddCueCommand`, `Show`.
- Produces: `void UndoStack::mark_saved()`, `void UndoStack::set_external_dirty()`,
  `bool UndoStack::is_dirty() const`. Task 4 wraps these in the Engine; Task 9's save
  handlers call them through the Engine.

- [ ] **Step 1: Write the failing tests**

`core/tests/test_dirty.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/show.h>

using namespace spectra;

namespace {
Show one_list_show() {
    Show s;
    CueList l;
    l.id = "L";
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}
std::unique_ptr<Command> add_cmd(const std::string& id, const std::string& num) {
    Cue c = Cue::make(num, "audio");
    c.id = id;
    return std::make_unique<AddCueCommand>(CueLocation{"L", "", 0}, c);
}
}  // namespace

TEST_CASE("a fresh stack is clean") {
    UndoStack st;
    REQUIRE_FALSE(st.is_dirty());
}

TEST_CASE("execute dirties, undo back to the start cleans, redo dirties again") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    REQUIRE(st.is_dirty());
    st.undo(s);
    REQUIRE_FALSE(st.is_dirty());
    st.redo(s);
    REQUIRE(st.is_dirty());
}

TEST_CASE("mark_saved moves the clean point; undo/redo cross it") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    st.execute(add_cmd("c2", "2"), s);
    st.mark_saved();
    REQUIRE_FALSE(st.is_dirty());
    st.undo(s);
    REQUIRE(st.is_dirty());
    st.redo(s);
    REQUIRE_FALSE(st.is_dirty());
}

TEST_CASE("a new edit below the saved point makes it unreachable") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    st.execute(add_cmd("c2", "2"), s);
    st.mark_saved();
    st.undo(s);
    st.execute(add_cmd("c3", "3"), s);   // kills the redo branch holding the saved state
    REQUIRE(st.is_dirty());
    st.undo(s);
    REQUIRE(st.is_dirty());              // depth matches the old save, content does not
}

TEST_CASE("external dirty is sticky until mark_saved") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    st.mark_saved();
    st.set_external_dirty();
    REQUIRE(st.is_dirty());
    st.undo(s);
    st.redo(s);
    REQUIRE(st.is_dirty());              // history position cannot clear the flag
    st.mark_saved();
    REQUIRE_FALSE(st.is_dirty());
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL — `mark_saved`/`is_dirty` not members of `UndoStack`. (Add the test file
to `core/CMakeLists.txt` first.)

- [ ] **Step 3: Implement**

In `core/include/spectra/commands.h`, replace the `UndoStack` class with:

```cpp
class UndoStack {
public:
    void execute(std::unique_ptr<Command> cmd, Show& show);
    bool can_undo() const { return !done_.empty(); }
    bool can_redo() const { return !undone_.empty(); }
    bool undo(Show& show);
    bool redo(Show& show);
    Command* next_undo() const { return done_.empty() ? nullptr : done_.back().get(); }
    Command* next_redo() const { return undone_.empty() ? nullptr : undone_.back().get(); }

    // Modified flag (spec 3b §B): positional marker against the history plus a
    // sticky flag for mutations outside it (bus faders). Asymmetry is by design:
    // after an external mutation, undoing back to the saved point stays dirty.
    void mark_saved() { saved_depth_ = done_.size(); external_dirty_ = false; }
    void set_external_dirty() { external_dirty_ = true; }
    bool is_dirty() const { return external_dirty_ || done_.size() != saved_depth_; }

private:
    static constexpr std::size_t kUnreachable = static_cast<std::size_t>(-1);
    std::vector<std::unique_ptr<Command>> done_;
    std::vector<std::unique_ptr<Command>> undone_;
    std::size_t saved_depth_{0};
    bool external_dirty_{false};
};
```

In `core/src/commands.cpp`, `UndoStack::execute` becomes:

```cpp
void UndoStack::execute(std::unique_ptr<Command> cmd, Show& show) {
    cmd->apply(show);
    // Executing after undoing past the saved point kills the redo branch that
    // held the saved state: that depth can never be reached again.
    if (saved_depth_ != kUnreachable && saved_depth_ > done_.size())
        saved_depth_ = kUnreachable;
    done_.push_back(std::move(cmd));
    undone_.clear();
}
```

`undo`/`redo` need no changes.

- [ ] **Step 4: Run tests**

Run: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
Expected: PASS, all assertions (previous count 408 plus the new ones).

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_dirty.cpp core/CMakeLists.txt
git commit -m "feat(core): saved-point and external dirty tracking in UndoStack"
```

---

### Task 2: Bus model in `Show` + bus commands (core)

**Files:**
- Modify: `core/include/spectra/show.h`
- Modify: `core/src/show.cpp`
- Modify: `core/include/spectra/commands.h`
- Modify: `core/src/commands.cpp`
- Create: `core/tests/test_bus_commands.cpp`
- Modify: `core/CMakeLists.txt` (add the test file)

**Interfaces:**
- Consumes: `Show`, `Command`, `UndoStack` (Task 1).
- Produces:
  - `inline constexpr const char* kMainBusId = "main";`
  - `struct Bus { std::string id; std::string name; double volume{1.0}; bool mute{false}; nlohmann::json routing; static Bus main(); }`
  - `Show::buses` (`std::vector<Bus>`), `Bus* Show::find_bus(const std::string& id)`
  - `AddBusCommand(Bus)`, `EditBusCommand(Bus before, Bus after)`,
    `RemoveBusCommand(std::string bus_id, std::vector<std::string> affected_cue_ids)`
  - Convention the core enforces without interpreting: a cue routed through a bus stores
    the bus id under `params["bus"]` (a plain string). `RemoveBusCommand` rewrites that
    key to `kMainBusId` on apply and restores it on revert. Everything else in `params`
    stays opaque (spec: el core sigue sin saber qué es OBS).

- [ ] **Step 1: Write the failing tests**

`core/tests/test_bus_commands.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/show.h>

using namespace spectra;

namespace {
Show show_with_bus_cues() {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx;
    fx.id = "bus-fx";
    fx.name = "FX";
    fx.volume = 0.5;
    fx.routing = {{"tracks", 3}};
    s.buses.push_back(fx);
    CueList l;
    l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.params["bus"] = "bus-fx";
    Cue g = Cue::make("2", "group"); g.id = "g1"; g.group_mode = GroupMode::timeline;
    Cue b = Cue::make("2.1", "audio"); b.id = "c2"; b.params["bus"] = "bus-fx";
    Cue c = Cue::make("3", "audio"); c.id = "c3"; c.params["bus"] = "main";
    g.children = {b};
    l.cues = {a, g, c};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}
}  // namespace

TEST_CASE("Bus::main is the fixed default bus") {
    Bus m = Bus::main();
    REQUIRE(m.id == std::string(kMainBusId));
    REQUIRE(m.name == "Main");
    REQUIRE(m.volume == 1.0);
    REQUIRE_FALSE(m.mute);
    REQUIRE(m.routing.is_object());
}

TEST_CASE("find_bus locates by id") {
    Show s = show_with_bus_cues();
    REQUIRE(s.find_bus("bus-fx") != nullptr);
    REQUIRE(s.find_bus("bus-fx")->name == "FX");
    REQUIRE(s.find_bus("nope") == nullptr);
}

TEST_CASE("AddBusCommand is undoable") {
    Show s = show_with_bus_cues();
    UndoStack st;
    Bus nb; nb.id = "bus-new"; nb.name = "New";
    st.execute(std::make_unique<AddBusCommand>(nb), s);
    REQUIRE(s.find_bus("bus-new") != nullptr);
    st.undo(s);
    REQUIRE(s.find_bus("bus-new") == nullptr);
    st.redo(s);
    REQUIRE(s.find_bus("bus-new") != nullptr);
}

TEST_CASE("EditBusCommand swaps full bus state") {
    Show s = show_with_bus_cues();
    UndoStack st;
    Bus before = *s.find_bus("bus-fx");
    Bus after = before;
    after.name = "FX 2";
    after.routing = {{"tracks", 63}};
    st.execute(std::make_unique<EditBusCommand>(before, after), s);
    REQUIRE(s.find_bus("bus-fx")->name == "FX 2");
    st.undo(s);
    REQUIRE(s.find_bus("bus-fx")->name == "FX");
    REQUIRE(s.find_bus("bus-fx")->routing["tracks"] == 3);
}

TEST_CASE("RemoveBusCommand reassigns routed cues to main and restores on undo") {
    Show s = show_with_bus_cues();
    UndoStack st;
    st.execute(std::make_unique<RemoveBusCommand>("bus-fx",
                                                  std::vector<std::string>{"c1", "c2"}),
               s);
    REQUIRE(s.find_bus("bus-fx") == nullptr);
    REQUIRE(s.find_cue("c1")->params["bus"] == std::string(kMainBusId));
    REQUIRE(s.find_cue("c2")->params["bus"] == std::string(kMainBusId));  // nested in group
    REQUIRE(s.find_cue("c3")->params["bus"] == "main");                    // untouched
    st.undo(s);
    REQUIRE(s.find_bus("bus-fx") != nullptr);
    REQUIRE(s.find_bus("bus-fx")->volume == 0.5);   // full bus state restored
    REQUIRE(s.find_cue("c1")->params["bus"] == "bus-fx");
    REQUIRE(s.find_cue("c2")->params["bus"] == "bus-fx");
}

TEST_CASE("RemoveBusCommand restores the bus at its original index") {
    Show s = show_with_bus_cues();
    UndoStack st;
    Bus third; third.id = "bus-3"; third.name = "Third";
    s.buses.push_back(third);
    st.execute(std::make_unique<RemoveBusCommand>("bus-fx", std::vector<std::string>{}), s);
    st.undo(s);
    REQUIRE(s.buses[1].id == "bus-fx");
}

TEST_CASE("RemoveBusCommand reports the affected cues for the engine to stop") {
    RemoveBusCommand cmd("bus-fx", {"c1", "c2"});
    REQUIRE(cmd.cues_removed_on_apply() == std::vector<std::string>{"c1", "c2"});
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL — `Bus` unknown, `find_bus` missing.

- [ ] **Step 3: Implement**

`core/include/spectra/show.h` — add after the includes (needs
`#include <nlohmann/json.hpp>`, already transitively available via `cue.h`, include it
explicitly anyway):

```cpp
// The default bus every show carries. It cannot be removed (the protocol
// rejects remove_bus on it): it is the reassignment and fallback target.
inline constexpr const char* kMainBusId = "main";

// Persistent audio bus (spec 3b §A). The core knows id, name, volume and
// mute; `routing` is an opaque JSON blob the host interprets (same contract
// as Cue::params — the core never learns what OBS is).
struct Bus {
    std::string id;
    std::string name;
    double volume{1.0};
    bool mute{false};
    nlohmann::json routing = nlohmann::json::object();

    static Bus main() {
        Bus b;
        b.id = kMainBusId;
        b.name = "Main";
        return b;
    }
};
```

In `struct Show`, add the member and the finder:

```cpp
    std::vector<Bus> buses;
    ...
    Bus* find_bus(const std::string& id);
```

`core/src/show.cpp` — add:

```cpp
Bus* Show::find_bus(const std::string& id) {
    for (Bus& b : buses)
        if (b.id == id) return &b;
    return nullptr;
}
```

`core/include/spectra/commands.h` — add after `RenumberCommand`:

```cpp
class AddBusCommand : public Command {
public:
    explicit AddBusCommand(Bus bus) : bus_(std::move(bus)) {}
    void apply(Show& show) override { show.buses.push_back(bus_); }
    void revert(Show& show) override {
        show.buses.erase(std::remove_if(show.buses.begin(), show.buses.end(),
                                        [this](const Bus& b) { return b.id == bus_.id; }),
                         show.buses.end());
    }
    std::string label() const override { return "Add bus " + bus_.name; }

private:
    Bus bus_;
};

class EditBusCommand : public Command {
public:
    EditBusCommand(Bus before, Bus after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (Bus* b = show.find_bus(after_.id)) *b = after_;
    }
    void revert(Show& show) override {
        if (Bus* b = show.find_bus(before_.id)) *b = before_;
    }
    std::string label() const override { return "Edit bus " + after_.name; }

private:
    Bus before_, after_;
};

// Removing a bus reassigns its cues to the default bus. The affected cue ids
// are captured by the caller (who sees the Show) so the Engine can stop their
// instances first, and apply() records the reassignments for revert().
class RemoveBusCommand : public Command {
public:
    RemoveBusCommand(std::string bus_id, std::vector<std::string> affected_cue_ids)
        : bus_id_(std::move(bus_id)), affected_(std::move(affected_cue_ids)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove bus"; }
    std::vector<std::string> cues_removed_on_apply() const override { return affected_; }

private:
    std::string bus_id_;
    std::vector<std::string> affected_;
    std::optional<Bus> removed_;
    std::size_t index_{0};
    std::vector<std::string> reassigned_;  // cue ids whose params.bus was rewritten
};
```

`commands.h` needs `#include <algorithm>` for `std::remove_if`.

`core/src/commands.cpp` — add:

```cpp
namespace {
void for_each_cue(std::vector<Cue>& cues, const std::function<void(Cue&)>& fn) {
    for (Cue& c : cues) {
        fn(c);
        for_each_cue(c.children, fn);
    }
}
}  // namespace

void RemoveBusCommand::apply(Show& show) {
    reassigned_.clear();
    for (auto& list : show.lists)
        for_each_cue(list.cues, [this](Cue& c) {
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

void RemoveBusCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.buses.size());
        show.buses.insert(show.buses.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
    for (const std::string& id : reassigned_)
        if (Cue* c = show.find_cue(id)) c->params["bus"] = bus_id_;
}
```

`commands.cpp` needs `#include <functional>`.

- [ ] **Step 4: Run tests**

Run: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/include/spectra/commands.h core/src/commands.cpp core/tests/test_bus_commands.cpp core/CMakeLists.txt
git commit -m "feat(core): Bus model in Show and undoable bus commands"
```

---

### Task 3: Show file format v2 — buses + migration (core)

**Files:**
- Modify: `core/include/spectra/show_io.h` (`kShowFormatVersion`, expose cue converters)
- Modify: `core/src/show_io.cpp` (bus (de)serialization, migration, move cue converters out of the anonymous namespace)
- Create: `core/tests/test_show_v2.cpp`
- Modify: `core/CMakeLists.txt` (add the test file)

**Interfaces:**
- Consumes: `Bus`, `Show::buses` (Task 2).
- Produces:
  - `constexpr int kShowFormatVersion = 2;`
  - Public in `show_io.h`: `nlohmann::json cue_to_json(const Cue&);` and
    `Cue cue_from_json(const nlohmann::json&);` (Task 8's `edit_cue` parses cue JSON
    with the exact show-file schema).
  - Show JSON gains a top-level `"buses"` array:
    `{"id","name","volume","mute","routing"}` per bus.
  - Migration v1→v2: bump version and add `buses:[main]` if missing. Cue `params` are
    NOT touched (legacy `levels`/`monitoring` migrate lazily in the cue-type parsers,
    spec §A). A parsed show never has zero buses.

- [ ] **Step 1: Write the failing tests**

`core/tests/test_show_v2.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

using namespace spectra;

TEST_CASE("format version is 2") {
    REQUIRE(kShowFormatVersion == 2);
}

TEST_CASE("buses round-trip through show json") {
    Show s;
    s.name = "B";
    s.buses.push_back(Bus::main());
    Bus fx;
    fx.id = "bus-fx"; fx.name = "FX"; fx.volume = 0.25; fx.mute = true;
    fx.routing = {{"tracks", 5}, {"monitoring", "monitor_only"}};
    s.buses.push_back(fx);
    CueList l; l.id = "L"; s.lists = {l}; s.active_list_id = "L";

    auto j = show_to_json(s);
    REQUIRE(j["format_version"] == 2);
    REQUIRE(j["buses"].size() == 2);

    auto parsed = show_from_json(j);
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.buses.size() == 2);
    REQUIRE(parsed.show.buses[1].id == "bus-fx");
    REQUIRE(parsed.show.buses[1].volume == 0.25);
    REQUIRE(parsed.show.buses[1].mute);
    REQUIRE(parsed.show.buses[1].routing["tracks"] == 5);
}

TEST_CASE("a v1 show migrates: version bumped, main bus added, params untouched") {
    nlohmann::json v1 = {
        {"format_version", 1},
        {"name", "Old"},
        {"active_list_id", "L"},
        {"lists", {{
            {"id", "L"}, {"name", "Main"}, {"cart_layout", nlohmann::json::array()},
            {"cues", {{
                {"id", "c1"}, {"number", "1"}, {"type", "audio"},
                {"target", "audio/loop.wav"},
                {"params", {{"levels", {{0.0, 0.0}}}, {"monitoring", "monitor_and_output"}}}
            }}}
        }}}
    };
    auto parsed = show_from_json(v1);
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.format_version == 2);
    REQUIRE(parsed.show.buses.size() == 1);
    REQUIRE(parsed.show.buses[0].id == std::string(kMainBusId));
    // Legacy params flow through verbatim; the cue-type parser migrates them lazily.
    REQUIRE(parsed.show.lists[0].cues[0].params.contains("levels"));
    REQUIRE(parsed.show.lists[0].cues[0].params.contains("monitoring"));
}

TEST_CASE("a parsed show never has zero buses") {
    nlohmann::json j = {{"format_version", 2}, {"name", "X"},
                        {"buses", nlohmann::json::array()},
                        {"lists", nlohmann::json::array()}};
    auto parsed = show_from_json(j);
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.buses.size() == 1);
    REQUIRE(parsed.show.buses[0].id == std::string(kMainBusId));
}

TEST_CASE("a newer version is still rejected") {
    nlohmann::json j = {{"format_version", 99}};
    auto parsed = show_from_json(j);
    REQUIRE_FALSE(parsed.ok);
}

TEST_CASE("cue converters are public and round-trip") {
    Cue c = Cue::make("7", "audio");
    c.params = {{"bus", "main"}, {"volume", 0.8}};
    Cue back = cue_from_json(cue_to_json(c));
    REQUIRE(back.id == c.id);
    REQUIRE(back.params["volume"] == 0.8);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL — `kShowFormatVersion == 2` assertion and missing public converters.

- [ ] **Step 3: Implement**

`core/include/spectra/show_io.h`:

```cpp
constexpr int kShowFormatVersion = 2;
...
// Cue converters use the show-file schema; the bridge's edit_cue reuses them.
nlohmann::json cue_to_json(const Cue& c);
Cue cue_from_json(const nlohmann::json& j);
```

`core/src/show_io.cpp`:

1. Move `cue_to_json` / `cue_from_json` out of the anonymous namespace (they keep their
   bodies; they now sit in namespace `spectra` after the anonymous block; the anonymous
   helpers they use stay where they are — so place the two functions right after the
   anonymous namespace closes, before `show_to_json`).

2. Add bus converters inside the anonymous namespace, ABOVE `migrate()` (which uses
   them):

```cpp
nlohmann::json bus_to_json(const Bus& b) {
    return {{"id", b.id}, {"name", b.name}, {"volume", b.volume},
            {"mute", b.mute}, {"routing", b.routing}};
}

Bus bus_from_json(const nlohmann::json& j) {
    Bus b;
    b.id = j.value("id", new_id());
    b.name = j.value("name", "");
    b.volume = j.value("volume", 1.0);
    b.mute = j.value("mute", false);
    b.routing = j.value("routing", nlohmann::json::object());
    return b;
}
```

3. `migrate()` becomes:

```cpp
nlohmann::json migrate(nlohmann::json j) {
    int v = j.value("format_version", 1);
    if (v > kShowFormatVersion)
        throw std::runtime_error("show file format_version " + std::to_string(v) +
                                 " is newer than this build supports (" +
                                 std::to_string(kShowFormatVersion) + ")");
    if (v < 2) {
        // v1 -> v2: buses arrive. Structural only: cue params migrate lazily
        // in each cue-type's parser (the core never interprets params).
        if (!j.contains("buses")) j["buses"] = nlohmann::json::array({bus_to_json(Bus::main())});
        v = 2;
    }
    j["format_version"] = kShowFormatVersion;
    return j;
}
```

4. `show_to_json`: after `j["active_list_id"] = ...` add:

```cpp
    j["buses"] = nlohmann::json::array();
    for (const Bus& b : show.buses) j["buses"].push_back(bus_to_json(b));
```

5. `show_from_json`: after parsing lists add:

```cpp
        for (const auto& jb : j.value("buses", nlohmann::json::array()))
            s.buses.push_back(bus_from_json(jb));
        if (s.buses.empty()) s.buses.push_back(Bus::main());  // every show has a default bus
```

- [ ] **Step 4: Run tests**

Run: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
Expected: PASS (existing show-file tests keep passing: v1 fixtures migrate silently).

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/show_io.h core/src/show_io.cpp core/tests/test_show_v2.cpp core/CMakeLists.txt
git commit -m "feat(core): show file v2 with buses and v1 migration"
```

---

### Task 4: Engine modified-flag + bus/modified events + cue-type defaults (core)

**Files:**
- Modify: `core/include/spectra/events.h` (2 event types, 4 Event fields)
- Modify: `core/include/spectra/engine.h`
- Modify: `core/src/engine.cpp`
- Modify: `core/include/spectra/cue_type.h` (`default_params`, registry iteration, kind comment)
- Create: `core/tests/test_modified.cpp`
- Modify: `core/CMakeLists.txt` (add the test file)

**Interfaces:**
- Consumes: Task 1 (`UndoStack` dirty), Task 2 (`Bus`).
- Produces:
  - `EventType::show_modified_changed`, `EventType::bus_level` (+ names in
    `event_type_name`).
  - `Event` gains: `std::string bus_id; double volume{1.0}; bool mute{false}; bool modified{false};`
  - Engine: `bool show_modified() const`, `void mark_show_saved()`,
    `void mark_external_dirty()`, `CueTypeRegistry& registry()`.
  - `EngineSnapshot::modified` (bool).
  - `CueType::default_params()` (virtual, default `{}`), `CueTypeRegistry::all()`
    (`std::vector<CueType*>`).
  - Engine default show and every loaded show contain at least the main bus.
  - Transitions: `execute_command`, `undo`, `redo`, `update_cue`, `remove_cue`,
    `load_show`, `mark_show_saved`, `mark_external_dirty` emit
    `show_modified_changed` (with `Event::modified`) whenever `is_dirty()` flips.
    `update_cue`/`remove_cue` are non-command mutations → they set the sticky flag.

- [ ] **Step 1: Write the failing tests**

`core/tests/test_modified.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>

#include "simulated_clock.h"

using namespace spectra;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
    std::vector<Event> modified_events;
    Fixture() {
        bus.subscribe([this](const Event& e) {
            if (e.type == EventType::show_modified_changed) modified_events.push_back(e);
        });
    }
};

Show one_cue_show() {
    Show s;
    s.buses.push_back(Bus::main());
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}
}  // namespace

TEST_CASE("the engine's default show carries the main bus") {
    Fixture f;
    REQUIRE(f.engine.show().find_bus(kMainBusId) != nullptr);
}

TEST_CASE("load_show guarantees a default bus even for programmatic shows") {
    Fixture f;
    Show s = one_cue_show();
    s.buses.clear();
    f.engine.load_show(std::move(s));
    REQUIRE(f.engine.show().find_bus(kMainBusId) != nullptr);
}

TEST_CASE("commands flip modified and emit transitions") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    REQUIRE_FALSE(f.engine.show_modified());

    Cue c = Cue::make("2", "audio");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{"L", "", 1}, c));
    REQUIRE(f.engine.show_modified());
    REQUIRE(f.modified_events.size() == 1);
    REQUIRE(f.modified_events.back().modified);

    f.engine.undo();
    REQUIRE_FALSE(f.engine.show_modified());
    REQUIRE(f.modified_events.size() == 2);
    REQUIRE_FALSE(f.modified_events.back().modified);

    f.engine.redo();
    REQUIRE(f.engine.show_modified());
}

TEST_CASE("mark_show_saved cleans; mark_external_dirty is sticky") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    Cue c = Cue::make("2", "audio");
    f.engine.execute_command(std::make_unique<AddCueCommand>(CueLocation{"L", "", 1}, c));
    f.engine.mark_show_saved();
    REQUIRE_FALSE(f.engine.show_modified());
    f.engine.mark_external_dirty();
    REQUIRE(f.engine.show_modified());
    f.engine.undo();
    REQUIRE(f.engine.show_modified());   // sticky across history moves
}

TEST_CASE("load_show resets modified and emits the transition") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    f.engine.mark_external_dirty();
    f.modified_events.clear();
    f.engine.load_show(one_cue_show());
    REQUIRE_FALSE(f.engine.show_modified());
    REQUIRE(f.modified_events.size() == 1);
    REQUIRE_FALSE(f.modified_events.back().modified);
}

TEST_CASE("update_cue and remove_cue mark external dirty") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    Cue edited = *f.engine.show().find_cue("c1");
    edited.name = "renamed";
    f.engine.update_cue(edited);
    REQUIRE(f.engine.show_modified());
}

TEST_CASE("snapshot carries modified") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    REQUIRE_FALSE(f.engine.snapshot().modified);
    f.engine.mark_external_dirty();
    REQUIRE(f.engine.snapshot().modified);
}

namespace {
class TypeWithDefaults : public CueType {
public:
    std::string id() const override { return "with_defaults"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    nlohmann::json default_params() const override { return {{"volume", 1.0}}; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
}  // namespace

TEST_CASE("default_params has an empty default and registry iterates") {
    CueTypeRegistry reg;
    reg.register_type(std::make_shared<TypeWithDefaults>());
    REQUIRE(reg.all().size() == 1);
    REQUIRE(reg.all()[0]->default_params()["volume"] == 1.0);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL — `show_modified` etc. missing.

- [ ] **Step 3: Implement**

`core/include/spectra/events.h` — add to the enum (before `show_edited` order does not
matter; append at the end):

```cpp
    show_modified_changed,
    bus_level,
```

and the names in `event_type_name`:

```cpp
    case EventType::show_modified_changed: return "show_modified_changed";
    case EventType::bus_level: return "bus_level";
```

`Event` gains:

```cpp
    std::string bus_id;      // bus_level
    double volume{1.0};      // bus_level
    bool mute{false};        // bus_level
    bool modified{false};    // show_modified_changed
```

`core/include/spectra/cue_type.h`:
- In the `PropertySpec::kind` comment replace `"matrix"` with `"bus"`:
  `// "number" | "bool" | "string" | "enum" | "file" | "bus"`.
- Add to `CueType`:

```cpp
    // Params a freshly added cue starts with (spec 3b: add_cue defaults).
    virtual nlohmann::json default_params() const { return nlohmann::json::object(); }
```

- Add to `CueTypeRegistry`:

```cpp
    std::vector<CueType*> all() const {
        std::vector<CueType*> out;
        out.reserve(types_.size());
        for (auto& [id, t] : types_) out.push_back(t.get());
        return out;
    }
```

(`cue_type.h` already includes `<vector>`.)

`core/include/spectra/engine.h`:
- `EngineSnapshot` gains `bool modified{false};`
- `Engine` public additions:

```cpp
    // Modified flag (spec 3b §B): history position + sticky external flag.
    bool show_modified() const { return undo_stack_.is_dirty(); }
    void mark_show_saved();       // after a successful save
    void mark_external_dirty();   // mutations outside the history (bus fader)

    CueTypeRegistry& registry() { return registry_; }
```

- `Engine` private addition: `void emit_modified_if_changed(bool was_dirty);`

`core/src/engine.cpp`:

```cpp
void Engine::emit_modified_if_changed(bool was_dirty) {
    bool now = undo_stack_.is_dirty();
    if (now == was_dirty) return;
    Event e;
    e.type = EventType::show_modified_changed;
    e.modified = now;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::mark_show_saved() {
    bool before = undo_stack_.is_dirty();
    undo_stack_.mark_saved();
    emit_modified_if_changed(before);
}

void Engine::mark_external_dirty() {
    bool before = undo_stack_.is_dirty();
    undo_stack_.set_external_dirty();
    emit_modified_if_changed(before);
}
```

- Constructor: after pushing the main list, add `show_.buses.push_back(Bus::main());`
- `load_show`: capture `bool before = undo_stack_.is_dirty();` at the top; after
  `undo_stack_ = UndoStack{};` add
  `if (show_.buses.empty()) show_.buses.push_back(Bus::main());` and, before the final
  `emit(EventType::show_loaded, "")`, call `emit_modified_if_changed(before);`
- `execute_command`, `undo`, `redo`: capture `bool before = undo_stack_.is_dirty();`
  first, call `emit_modified_if_changed(before);` right after the stack operation
  (before or after the `show_edited` emit — pick after, so the UI resyncs first).
- `update_cue` and `remove_cue`: after the existing `emit(EventType::show_edited, ...)`
  add:

```cpp
    bool before = undo_stack_.is_dirty();
    undo_stack_.set_external_dirty();
    emit_modified_if_changed(before);
```

- `snapshot()`: add `snap.modified = undo_stack_.is_dirty();`

- [ ] **Step 4: Run tests**

Run: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe`
Expected: PASS, full core suite.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/events.h core/include/spectra/engine.h core/src/engine.cpp core/include/spectra/cue_type.h core/tests/test_modified.cpp core/CMakeLists.txt
git commit -m "feat(core): modified-flag transitions, bus_level event, cue-type defaults"
```

---

### Task 5: Bus seam in `ObsBackend` + `FakeObsBackend` + `MediaPlayback` bus mode (host)

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h`
- Modify: `host/tests/fake_obs_backend.h`
- Modify: `host/include/spectra_host/media_playback.h`
- Modify: `host/src/media_playback.cpp`
- Test: `host/tests/test_media_playback.cpp` (append cases)

**Interfaces:**
- Consumes: existing seam + `MediaPlayback`.
- Produces (new pure virtuals on `ObsBackend`; Task 6 drives them from `BusManager`,
  Task 7 from cue instances, Task 13 implements them in libobs):

```cpp
// Bus seam (spec 3b §A, PoC-validated): a bus is a public audio source in a
// pool channel; members are private sources whose audio reaches the bus via
// capture callbacks. on_level fires when the bus's native volume or mute
// changes (any thread; also fires synchronously for programmatic changes).
virtual SourceHandle create_bus(const std::string& name,
                                std::function<void(float volume, bool mute)> on_level) = 0;
virtual void destroy_bus(SourceHandle) = 0;
// Attach: active child + audio capture + silence the direct path
// (audio_mixers 0, monitoring none). Detach reverses it.
virtual void attach_to_bus(SourceHandle bus, SourceHandle member) = 0;
virtual void detach_from_bus(SourceHandle bus, SourceHandle member) = 0;
// Per-cue volume inside the mix (the member source's own volume, read by the
// capture callback). Fades ramp this, never the bus fader.
virtual void set_member_gain(SourceHandle member, float gain) = 0;
// Native bus state, for the mirror and for save/restore.
virtual float bus_volume(SourceHandle) = 0;
virtual void set_bus_volume(SourceHandle, float linear) = 0;
virtual bool bus_mute(SourceHandle) = 0;
virtual void set_bus_mute(SourceHandle, bool) = 0;
virtual std::uint32_t audio_mixers(SourceHandle) = 0;    // read-back at save
virtual MonitoringType monitoring(SourceHandle) = 0;     // read-back at save
// Renaming a bus must rename its mixer entry (the source name is set at creation).
virtual void set_source_name(SourceHandle, const std::string& name) = 0;
```

- `MediaPlayback` gains:
  - `bool create_for_bus(const std::string& name, const MediaSettings&, std::function<void()> on_ended);`
    — creates the source WITHOUT acquiring a channel.
  - `void attach_to_bus(SourceHandle bus, float gain);` — member attach + initial gain;
    from then on `set_volume`/`update()` route to `set_member_gain` instead of
    `set_volume`. Works on top of channel mode too (video: visual on channel, audio on
    bus).
  - `stop()` detaches from the bus (if attached) before releasing the source.
  - The existing `create(...)` keeps its current signature in this task (Task 7 slims it).

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_media_playback.cpp`:

```cpp
TEST_CASE("create_for_bus acquires no channel") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    REQUIRE(pool.acquire().has_value());   // both channels still free
    REQUIRE(pool.acquire().has_value());
}

TEST_CASE("attach_to_bus records membership, silences the direct path and sets gain") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    mp.attach_to_bus(bus, 0.5f);
    auto* rec = obs.rec(mp.handle());
    REQUIRE(rec->bus == bus);
    REQUIRE(rec->track_mask == 0);
    REQUIRE(rec->monitoring == MonitoringType::none);
    REQUIRE(rec->member_gain == Catch::Approx(0.5f));
}

TEST_CASE("volume ops after attach ramp the member gain, not the source volume") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create_for_bus("m", s, {}));
    mp.attach_to_bus(bus, 1.0f);
    auto* rec = obs.rec(mp.handle());
    float before = rec->volume;
    mp.arm_volume_fade(1.0f, 0.0f, spectra::Curve{}, spectra::Ms{100});
    mp.update(spectra::Ms{0});
    mp.update(spectra::Ms{100});
    REQUIRE(rec->member_gain == Catch::Approx(0.0f));
    REQUIRE(rec->volume == before);   // untouched: the mix owns the cue volume
}

TEST_CASE("stop detaches the member and releases the source") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    {
        MediaPlayback mp(obs, pool);
        MediaSettings s; s.file = "a.wav";
        REQUIRE(mp.create_for_bus("m", s, {}));
        mp.attach_to_bus(bus, 1.0f);
    }   // destructor stops
    REQUIRE(obs.sources.back()->released);
    REQUIRE_FALSE(obs.sources.back()->bus);   // detached before release
}

TEST_CASE("channel mode and bus attach coexist (video pattern)") {
    FakeObsBackend obs;
    ChannelPool pool(10, 11);
    SourceHandle bus = obs.create_bus("Bus", {});
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "v.mp4";
    REQUIRE(mp.create("v", s, 1.0f, 0x3F, MonitoringType::none, {}));
    mp.attach_to_channel();
    mp.attach_to_bus(bus, 1.0f);
    auto* rec = obs.rec(mp.handle());
    REQUIRE(rec->channel_assigned);
    REQUIRE(rec->bus == bus);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `create_bus` not a member of `FakeObsBackend`.

- [ ] **Step 3: Implement**

`host/include/spectra_host/obs_backend.h` — append the virtuals from the Interfaces
block above at the end of `ObsBackend` (after `set_opacity`).

`host/tests/fake_obs_backend.h` — extend `SourceRec`:

```cpp
        bool is_bus{false};
        std::function<void(float, bool)> on_level;
        bool muted{false};
        SourceHandle bus{};          // member: the bus it is attached to
        float member_gain{1.0f};
        bool destroyed{false};       // bus: destroy_bus called
```

and implement (inside the class, after `set_opacity`):

```cpp
    SourceHandle create_bus(const std::string& name,
                            std::function<void(float, bool)> on_level) override {
        auto r = std::make_unique<SourceRec>();
        r->name = name; r->is_bus = true; r->on_level = std::move(on_level);
        r->track_mask = 0x3F;   // native default: all tracks on
        SourceHandle h{r.get()};
        sources.push_back(std::move(r));
        return h;
    }
    void destroy_bus(SourceHandle h) override { if (h) { rec(h)->destroyed = true; rec(h)->released = true; } }
    void attach_to_bus(SourceHandle bus, SourceHandle member) override {
        if (!member) return;
        rec(member)->bus = bus;
        rec(member)->track_mask = 0;
        rec(member)->monitoring = MonitoringType::none;
    }
    void detach_from_bus(SourceHandle, SourceHandle member) override {
        if (member) rec(member)->bus = SourceHandle{};
    }
    void set_member_gain(SourceHandle member, float g) override {
        if (member) rec(member)->member_gain = g;
    }
    float bus_volume(SourceHandle h) override { return h ? rec(h)->volume : 0.f; }
    void set_bus_volume(SourceHandle h, float v) override {
        if (!h) return;
        rec(h)->volume = v;
        if (rec(h)->on_level) rec(h)->on_level(v, rec(h)->muted);  // native signal fires inline
    }
    bool bus_mute(SourceHandle h) override { return h && rec(h)->muted; }
    void set_bus_mute(SourceHandle h, bool m) override {
        if (!h) return;
        rec(h)->muted = m;
        if (rec(h)->on_level) rec(h)->on_level(rec(h)->volume, m);
    }
    std::uint32_t audio_mixers(SourceHandle h) override { return h ? rec(h)->track_mask : 0; }
    MonitoringType monitoring(SourceHandle h) override {
        return h ? rec(h)->monitoring : MonitoringType::none;
    }
    void set_source_name(SourceHandle h, const std::string& n) override {
        if (h) rec(h)->name = n;
    }
```

`host/include/spectra_host/media_playback.h`:

```cpp
    // Bus mode (spec 3b §A): the source is a private bus member, no channel.
    bool create_for_bus(const std::string& name, const MediaSettings& settings,
                        std::function<void()> on_ended);
    void attach_to_bus(SourceHandle bus, float gain);
```

Add member `SourceHandle bus_{};` and change `set_volume` and `update` to route:

```cpp
    void set_volume(float v) {
        if (!handle_) return;
        if (bus_) obs_.set_member_gain(handle_, v); else obs_.set_volume(handle_, v);
        last_volume_ = v;
    }
    ...
    void update(spectra::Ms engine_now) {
        if (paused_ || !handle_ || !vol_.active()) return;
        double v = vol_.advance(engine_now);
        if (bus_) obs_.set_member_gain(handle_, static_cast<float>(v));
        else obs_.set_volume(handle_, static_cast<float>(v));
        last_volume_ = v;
    }
```

`host/src/media_playback.cpp`:

```cpp
bool MediaPlayback::create_for_bus(const std::string& name, const MediaSettings& s,
                                   std::function<void()> on_ended) {
    handle_ = obs_.create_media_source(name, s, std::move(on_ended));
    return static_cast<bool>(handle_);
}

void MediaPlayback::attach_to_bus(SourceHandle bus, float gain) {
    if (!handle_ || !bus) return;
    bus_ = bus;
    obs_.attach_to_bus(bus, handle_);
    obs_.set_member_gain(handle_, gain);
    last_volume_ = gain;
}
```

and `stop()` detaches first:

```cpp
void MediaPlayback::stop() {
    if (channel_ >= 0) {
        obs_.set_output_channel(channel_, SourceHandle{});
        pool_.release(channel_);
        channel_ = -1;
    }
    if (handle_ && bus_) { obs_.detach_from_bus(bus_, handle_); bus_ = SourceHandle{}; }
    if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
}
```

- [ ] **Step 4: Run tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS (existing 228 assertions + new).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): bus seam in ObsBackend and bus mode in MediaPlayback"
```

---

### Task 6: `BusManager` — show ↔ OBS reconciliation (host)

**Files:**
- Create: `host/include/spectra_host/bus_manager.h`
- Create: `host/src/bus_manager.cpp`
- Create: `host/tests/test_bus_manager.cpp`
- Modify: `host/CMakeLists.txt` (add `src/bus_manager.cpp` to BOTH lists,
  `tests/test_bus_manager.cpp` to the test list)

**Interfaces:**
- Consumes: bus seam (Task 5), `ChannelPool`, `EventBus`, `Engine`
  (`mark_external_dirty` from Task 4), `Show::buses`/`kMainBusId` (Task 2).
- Produces:

```cpp
class BusManager {
public:
    using Poster = std::function<void(std::function<void(spectra::Engine&)>)>;
    BusManager(ObsBackend& obs, ChannelPool& pool, spectra::EventBus& bus,
               MonitoringType default_monitoring);
    ~BusManager();                       // unsubscribe + tear down live buses
    void set_poster(Poster p);           // EngineThread::post in prod, inline in tests
    void reconcile(const spectra::Show& show);            // engine thread
    SourceHandle resolve(const std::string& bus_id);      // fallback: main (+warning)
    bool set_level(const std::string& bus_id, std::optional<double> volume,
                   std::optional<bool> mute);              // native write, mirror does the rest
    void sync_native_to_show(spectra::Show& show);         // before save/autosave
    nlohmann::json live_levels();   // {bus_id: {volume, mute}} read from the backend
    void set_warn(std::function<void(const std::string&)> w);
};
```

  Task 7's cue instances call `resolve`; Task 9's handlers call `set_level`,
  `sync_native_to_show` and `live_levels` (snapshot: current native levels — the
  persisted `show.buses` values go stale once a fader moves); Task 14 wires
  poster/warn. Reconcile also re-applies the bus NAME when it changes (rename must
  rename the mixer entry via `set_source_name`).
- Routing JSON contract (host-side, opaque to the core):
  `{"tracks": <bitmask 1-6, default 0x3F>, "monitoring": "none|monitor_only|monitor_and_output" (default = AppSettings default_monitoring)}`.
- Threading: the constructor subscribes to the `EventBus`; on
  `show_loaded`/`show_edited` it posts `reconcile(e.show())` through the poster (in the
  plugin that lands on the engine thread's queue; posting from within the engine thread
  is safe — `EngineThread::run` holds no lock while executing commands,
  `engine_thread.cpp:35-54`). The native level callback marks dirty and emits
  `bus_level` through the poster too; while `reconcile` applies persisted state it sets
  a suppression flag so load-time writes do not dirty the show (the callback fires
  synchronously on the calling thread for programmatic changes — both in the fake and
  in libobs signals). A fader moved in the OBS UI at the exact instant of a reconcile
  could lose its dirty mark; benign and documented.

- [ ] **Step 1: Write the failing tests**

`host/tests/test_bus_manager.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra_host/bus_manager.h>

#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

namespace {
struct Fixture {
    class Clk : public Clock {
    public:
        Ms now() const override { return t; }
        Ms t{0};
    } clock;
    CueTypeRegistry registry;
    EventBus events;
    Engine engine{clock, registry, events};
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    BusManager buses{obs, pool, events, MonitoringType::monitor_and_output};
    std::vector<Event> bus_events;
    std::vector<std::string> warnings;

    Fixture() {
        buses.set_poster([this](std::function<void(Engine&)> fn) { fn(engine); });
        buses.set_warn([this](const std::string& w) { warnings.push_back(w); });
        events.subscribe([this](const Event& e) {
            if (e.type == EventType::bus_level) bus_events.push_back(e);
        });
    }

    FakeObsBackend::SourceRec* bus_rec(const std::string& id) {
        return obs.rec(buses.resolve(id));
    }
};

Show show_with_fx_bus() {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx;
    fx.id = "bus-fx"; fx.name = "FX"; fx.volume = 0.5; fx.mute = true;
    fx.routing = {{"tracks", 3}, {"monitoring", "monitor_only"}};
    s.buses.push_back(fx);
    CueList l; l.id = "L"; s.lists = {l}; s.active_list_id = "L";
    return s;
}
}  // namespace

TEST_CASE("show_loaded creates one source-bus per show bus with persisted state") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    auto* main_rec = f.bus_rec("main");
    auto* fx_rec = f.bus_rec("bus-fx");
    REQUIRE(main_rec != nullptr);
    REQUIRE(fx_rec != nullptr);
    REQUIRE(main_rec->is_bus);
    REQUIRE(main_rec->channel_assigned);
    // Main gets the routing defaults: tracks 1-6 + app default monitoring.
    REQUIRE(main_rec->track_mask == 0x3F);
    REQUIRE(main_rec->monitoring == MonitoringType::monitor_and_output);
    // FX gets its persisted state.
    REQUIRE(fx_rec->volume == Catch::Approx(0.5f));
    REQUIRE(fx_rec->muted);
    REQUIRE(fx_rec->track_mask == 3);
    REQUIRE(fx_rec->monitoring == MonitoringType::monitor_only);
}

TEST_CASE("applying persisted state at load does not dirty the show") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    REQUIRE_FALSE(f.engine.show_modified());
    REQUIRE(f.bus_events.empty());
}

TEST_CASE("bus commands create and destroy source-buses through reconcile") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    Bus nb; nb.id = "bus-n"; nb.name = "N";
    f.engine.execute_command(std::make_unique<AddBusCommand>(nb));
    REQUIRE(f.buses.resolve("bus-n"));
    SourceHandle h = f.buses.resolve("bus-n");
    f.engine.undo();
    REQUIRE(f.obs.rec(h)->destroyed);
    REQUIRE(f.buses.resolve("bus-n") == f.buses.resolve("main"));  // fallback now
}

TEST_CASE("pool exhaustion leaves the bus without source and warns") {
    Fixture f;
    ChannelPool tiny(60, 60);   // one channel
    BusManager bm(f.obs, tiny, f.events, MonitoringType::none);
    std::vector<std::string> warns;
    bm.set_warn([&](const std::string& w) { warns.push_back(w); });
    bm.set_poster([&f](std::function<void(Engine&)> fn) { fn(f.engine); });
    Show s = show_with_fx_bus();
    bm.reconcile(s);
    REQUIRE_FALSE(warns.empty());
    // main got the only channel; fx has no source -> resolve falls back to main
    REQUIRE(bm.resolve("bus-fx") == bm.resolve("main"));
}

TEST_CASE("resolve falls back to main with a warning") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.warnings.clear();
    REQUIRE(f.buses.resolve("bus-ghost") == f.buses.resolve("main"));
    REQUIRE_FALSE(f.warnings.empty());
}

TEST_CASE("set_level writes native state; the mirror emits bus_level and dirties") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    REQUIRE(f.buses.set_level("bus-fx", 0.8, false));
    REQUIRE(f.bus_rec("bus-fx")->volume == Catch::Approx(0.8f));
    REQUIRE_FALSE(f.bus_rec("bus-fx")->muted);
    REQUIRE_FALSE(f.bus_events.empty());
    REQUIRE(f.bus_events.back().bus_id == "bus-fx");
    REQUIRE(f.bus_events.back().volume == Catch::Approx(0.8));
    REQUIRE(f.engine.show_modified());   // external dirty via the mirror
    REQUIRE_FALSE(f.buses.set_level("bus-ghost", 1.0, std::nullopt));
}

TEST_CASE("sync_native_to_show reads back the native state") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.buses.set_level("bus-fx", 0.9, false);
    Show& s = f.engine.show();
    f.buses.sync_native_to_show(s);
    REQUIRE(s.find_bus("bus-fx")->volume == Catch::Approx(0.9));
    REQUIRE_FALSE(s.find_bus("bus-fx")->mute);
    REQUIRE(s.find_bus("bus-fx")->routing["tracks"] == 3);
    REQUIRE(s.find_bus("bus-fx")->routing["monitoring"] == "monitor_only");
}

TEST_CASE("editing a bus's routing re-applies it to the live source") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    Bus before = *f.engine.show().find_bus("bus-fx");
    Bus after = before;
    after.routing = {{"tracks", 63}, {"monitoring", "none"}};
    f.engine.execute_command(std::make_unique<EditBusCommand>(before, after));
    REQUIRE(f.bus_rec("bus-fx")->track_mask == 63);
    REQUIRE(f.bus_rec("bus-fx")->monitoring == MonitoringType::none);
}

TEST_CASE("renaming a bus renames its source (mixer entry)") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    Bus before = *f.engine.show().find_bus("bus-fx");
    Bus after = before;
    after.name = "FX 2";
    f.engine.execute_command(std::make_unique<EditBusCommand>(before, after));
    REQUIRE(f.bus_rec("bus-fx")->name == "Spectra Bus: FX 2");
}

TEST_CASE("live_levels reads current native volume and mute per bus") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.buses.set_level("bus-fx", 0.7, true);
    auto j = f.buses.live_levels();
    REQUIRE(j["bus-fx"]["volume"] == Catch::Approx(0.7));
    REQUIRE(j["bus-fx"]["mute"] == true);
    REQUIRE(j.contains("main"));
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `bus_manager.h` not found.

- [ ] **Step 3: Implement**

`host/include/spectra_host/bus_manager.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>
#include <spectra/events.h>
#include <spectra/show.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra { class Engine; }

namespace spectra::host {

// Reconciles the show's bus list against live source-buses (spec 3b §A).
// Commands only see Show&, so on show_loaded/show_edited this diffs and
// creates/destroys source-buses, acquires/releases their pool channels and
// applies persisted state. Runs on the engine thread (EventBus listeners fire
// there; the native level callback re-enters through the poster).
class BusManager {
public:
    using Poster = std::function<void(std::function<void(spectra::Engine&)>)>;

    BusManager(ObsBackend& obs, ChannelPool& pool, spectra::EventBus& bus,
               MonitoringType default_monitoring);
    ~BusManager();
    BusManager(const BusManager&) = delete;
    BusManager& operator=(const BusManager&) = delete;

    void set_poster(Poster p) { poster_ = std::move(p); }
    void set_warn(std::function<void(const std::string&)> w) { warn_ = std::move(w); }

    void reconcile(const spectra::Show& show);
    // Bus handle for a cue about to start. Unknown id falls back to the main
    // bus with a warning; never breaks a cue by itself (spec §5).
    SourceHandle resolve(const std::string& bus_id);
    bool set_level(const std::string& bus_id, std::optional<double> volume,
                   std::optional<bool> mute);
    // Read native volume/mute/tracks/monitoring back into the show (at save).
    void sync_native_to_show(spectra::Show& show);
    // Current native levels for the snapshot: {bus_id: {volume, mute}}.
    nlohmann::json live_levels();

private:
    struct LiveBus {
        SourceHandle handle{};
        int channel{-1};
        nlohmann::json applied_routing;
        std::string applied_name;
    };

    void on_native_level(const std::string& bus_id, float volume, bool mute);
    void apply_routing(SourceHandle h, const nlohmann::json& routing);
    void teardown(LiveBus& lb);

    ObsBackend& obs_;
    ChannelPool& pool_;
    spectra::EventBus& bus_;
    MonitoringType default_monitoring_;
    Poster poster_;
    std::function<void(const std::string&)> warn_ = [](const std::string&) {};
    std::map<std::string, LiveBus> live_;
    bool applying_{false};
    std::uint64_t subscription_{0};
};

}  // namespace spectra::host
```

`host/src/bus_manager.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bus_manager.h>

#include <spectra/engine.h>

namespace spectra::host {

namespace {
const char* mon_name(MonitoringType t) {
    switch (t) {
    case MonitoringType::monitor_only: return "monitor_only";
    case MonitoringType::monitor_and_output: return "monitor_and_output";
    case MonitoringType::none: default: return "none";
    }
}
MonitoringType mon_parse(const std::string& s, MonitoringType fallback) {
    if (s == "none") return MonitoringType::none;
    if (s == "monitor_only") return MonitoringType::monitor_only;
    if (s == "monitor_and_output") return MonitoringType::monitor_and_output;
    return fallback;
}
}  // namespace

BusManager::BusManager(ObsBackend& obs, ChannelPool& pool, spectra::EventBus& bus,
                       MonitoringType default_monitoring)
    : obs_(obs), pool_(pool), bus_(bus), default_monitoring_(default_monitoring) {
    subscription_ = bus_.subscribe([this](const spectra::Event& e) {
        if (e.type != spectra::EventType::show_loaded &&
            e.type != spectra::EventType::show_edited)
            return;
        if (!poster_) return;
        poster_([this](spectra::Engine& eng) { reconcile(eng.show()); });
    });
}

BusManager::~BusManager() {
    bus_.unsubscribe(subscription_);
    for (auto& [id, lb] : live_) teardown(lb);
    live_.clear();
}

void BusManager::teardown(LiveBus& lb) {
    if (lb.channel >= 0) {
        obs_.set_output_channel(lb.channel, SourceHandle{});
        pool_.release(lb.channel);
    }
    if (lb.handle) obs_.destroy_bus(lb.handle);
}

void BusManager::apply_routing(SourceHandle h, const nlohmann::json& routing) {
    std::uint32_t tracks = 0x3F;
    MonitoringType mon = default_monitoring_;
    if (routing.is_object()) {
        tracks = routing.value("tracks", tracks);
        mon = mon_parse(routing.value("monitoring", std::string()), mon);
    }
    obs_.set_audio_mixers(h, tracks);
    obs_.set_monitoring(h, mon);
}

void BusManager::reconcile(const spectra::Show& show) {
    // Destroy source-buses whose bus left the show (remove_bus, undo of add).
    for (auto it = live_.begin(); it != live_.end();) {
        bool present = false;
        for (const spectra::Bus& b : show.buses)
            if (b.id == it->first) { present = true; break; }
        if (present) { ++it; continue; }
        teardown(it->second);
        it = live_.erase(it);
    }
    // Create missing ones; refresh routing on the rest when it changed.
    for (const spectra::Bus& b : show.buses) {
        auto it = live_.find(b.id);
        if (it != live_.end()) {
            if (it->second.handle && it->second.applied_routing != b.routing) {
                applying_ = true;
                apply_routing(it->second.handle, b.routing);
                applying_ = false;
                it->second.applied_routing = b.routing;
            }
            if (it->second.handle && it->second.applied_name != b.name) {
                // Rename must reach the mixer entry (the source name is set at create).
                obs_.set_source_name(it->second.handle, "Spectra Bus: " + b.name);
                it->second.applied_name = b.name;
            }
            continue;
        }
        auto ch = pool_.acquire();
        if (!ch) {
            warn_("bus '" + b.name + "': channel pool exhausted, bus has no source");
            continue;
        }
        std::string bus_id = b.id;
        applying_ = true;
        SourceHandle h = obs_.create_bus(
            "Spectra Bus: " + b.name,
            [this, bus_id](float v, bool m) { on_native_level(bus_id, v, m); });
        if (!h) {
            applying_ = false;
            pool_.release(*ch);
            warn_("bus '" + b.name + "': source creation failed");
            continue;
        }
        obs_.set_bus_volume(h, static_cast<float>(b.volume));
        obs_.set_bus_mute(h, b.mute);
        apply_routing(h, b.routing);
        obs_.set_output_channel(*ch, h);
        applying_ = false;
        live_[b.id] = LiveBus{h, *ch, b.routing, b.name};
    }
}

nlohmann::json BusManager::live_levels() {
    nlohmann::json out = nlohmann::json::object();
    for (auto& [id, lb] : live_) {
        if (!lb.handle) continue;
        out[id] = {{"volume", obs_.bus_volume(lb.handle)},
                   {"mute", obs_.bus_mute(lb.handle)}};
    }
    return out;
}

void BusManager::on_native_level(const std::string& bus_id, float volume, bool mute) {
    if (applying_ || !poster_) return;   // load/restore writes are not user edits
    poster_([this, bus_id, volume, mute](spectra::Engine& eng) {
        spectra::Event e;
        e.type = spectra::EventType::bus_level;
        e.bus_id = bus_id;
        e.volume = volume;
        e.mute = mute;
        e.time = eng.timeline().now();
        bus_.emit(e);
        eng.mark_external_dirty();   // fader moves persist at save, not undo
    });
}

SourceHandle BusManager::resolve(const std::string& bus_id) {
    auto it = live_.find(bus_id);
    if (it != live_.end() && it->second.handle) return it->second.handle;
    if (bus_id != spectra::kMainBusId)
        warn_("bus '" + bus_id + "' not found, falling back to main");
    auto main = live_.find(spectra::kMainBusId);
    return main != live_.end() ? main->second.handle : SourceHandle{};
}

bool BusManager::set_level(const std::string& bus_id, std::optional<double> volume,
                           std::optional<bool> mute) {
    auto it = live_.find(bus_id);
    if (it == live_.end() || !it->second.handle) return false;
    if (volume) obs_.set_bus_volume(it->second.handle, static_cast<float>(*volume));
    if (mute) obs_.set_bus_mute(it->second.handle, *mute);
    return true;
}

void BusManager::sync_native_to_show(spectra::Show& show) {
    for (spectra::Bus& b : show.buses) {
        auto it = live_.find(b.id);
        if (it == live_.end() || !it->second.handle) continue;
        SourceHandle h = it->second.handle;
        b.volume = obs_.bus_volume(h);
        b.mute = obs_.bus_mute(h);
        b.routing["tracks"] = obs_.audio_mixers(h);
        b.routing["monitoring"] = mon_name(obs_.monitoring(h));
        it->second.applied_routing = b.routing;   // read-back is already applied
    }
}

}  // namespace spectra::host
```

Note for the test on undo-destroy: `resolve("bus-n") == resolve("main")` — after undo
the id is gone from `live_`, so resolve falls back.

- [ ] **Step 4: Run tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bus_manager.h host/src/bus_manager.cpp host/tests/test_bus_manager.cpp host/CMakeLists.txt
git commit -m "feat(host): BusManager reconciles show buses against OBS source-buses"
```

---

### Task 7: Audio/video cue-types on buses — params v2, descriptors, defaults (host)

**Files:**
- Modify: `host/include/spectra_host/audio_params.h`
- Modify: `host/src/audio_params.cpp`
- Modify: `host/include/spectra_host/audio_cue.h`
- Modify: `host/src/audio_cue.cpp`
- Modify: `host/include/spectra_host/video_cue.h`
- Modify: `host/src/video_cue.cpp`
- Modify: `host/include/spectra_host/image_cue.h` (only `default_params`)
- Modify: `host/src/image_cue.cpp` (only `default_params`)
- Modify: `host/include/spectra_host/media_playback.h` + `host/src/media_playback.cpp`
  (slim `create()`)
- Test: `host/tests/test_audio_params.cpp`, `host/tests/test_audio_cue.cpp`,
  `host/tests/test_video_cue.cpp`, `host/tests/test_media_playback.cpp` (update),
  `host/tests/test_bundled_show.cpp` (one assert),
  `host/tests/test_bridge_snapshot.cpp` (fixture: it constructs the OLD 3-arg
  `AudioCueType` — update it here or the suite stops compiling; see Step 1)

**Interfaces:**
- Consumes: `BusManager::resolve` (Task 6), `MediaPlayback` bus mode (Task 5),
  `CueType::default_params` (Task 4).
- Produces:
  - `AudioParams` becomes `{ std::string file; int play_count{1}; double rate{1.0}; bool preserve_pitch{true}; std::string bus{"main"}; float volume{1.0f}; std::optional<spectra::FadeSpec> fade_in; }`
    — `levels` and `monitoring` are GONE from the struct.
  - `AudioParams audio_params_from_cue(const spectra::Cue&)` (no monitoring arg).
    Legacy migration: params with `levels` and no `volume` derive
    `volume = master_volume_from_levels(levels)`; legacy `monitoring` is ignored;
    missing `bus` defaults to `kMainBusId`. (`track_mask_from_levels` /
    `master_volume_from_levels` stay exported for the legacy path and its tests.)
  - `AudioCueType(ObsBackend&, BusManager&)` — no pool: audio cues use no channel.
  - `VideoCueType(ObsBackend&, ChannelPool&, BusManager&)` — channel for the visual,
    bus for the audio.
  - `MediaPlayback::create` slims to
    `bool create(const std::string& name, const MediaSettings&, std::function<void()> on_ended);`
    (mixers/monitoring/volume were routing → now bus property).
  - Descriptors: `levels` (kind `matrix`) and `monitoring` disappear; new
    `{"bus", "Audio bus", "bus", {}}` and
    `{"volume", "Volume", "number", {{"min", 0.0}, {"max", 1.0}}}`.
  - `default_params()`: audio `{play_count:1, rate:1.0, preserve_pitch:true, bus:"main", volume:1.0}`;
    video = audio + `{x:0,y:0,scale:1.0,rotation:0,opacity:1.0,anchor:"center",fill:"fit"}`;
    image = geometry defaults only.
  - Convention (UI + protocol): the descriptor key `file` binds to `Cue::target`,
    not to `params["file"]` (that is where `audio_params_from_cue` reads it from).

- [ ] **Step 1: Update the failing tests**

`host/tests/test_audio_params.cpp` — replace the matrix/monitoring cases with:

```cpp
TEST_CASE("params default to main bus at full volume") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.bus == std::string(spectra::kMainBusId));
    REQUIRE(p.volume == Catch::Approx(1.0f));
    REQUIRE(p.file == "a.wav");
}

TEST_CASE("bus and volume parse from params") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"bus", "bus-fx"}, {"volume", 0.4}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.bus == "bus-fx");
    REQUIRE(p.volume == Catch::Approx(0.4f));
}

TEST_CASE("legacy levels derive the master volume; legacy monitoring is ignored") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"levels", {{-6.0, -12.0}}}, {"monitoring", "monitor_and_output"}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(std::pow(10.0, -6.0 / 20.0)).epsilon(0.001));
    REQUIRE(p.bus == std::string(spectra::kMainBusId));
}

TEST_CASE("an explicit volume wins over legacy levels") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"levels", {{-6.0}}}, {"volume", 0.9}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(0.9f));
}
```

Keep the existing `track_mask_from_levels` / `master_volume_from_levels` unit cases
(they cover the legacy helpers).

`host/tests/test_audio_cue.cpp` — the fixture changes: build a `BusManager` over the
fake backend and a `Show` with the main bus, and construct
`AudioCueType type{obs, buses}`. Representative new/updated cases:

```cpp
namespace {
struct BusFixture {
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    spectra::EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    BusFixture() {
        spectra::Show s;
        s.buses.push_back(spectra::Bus::main());
        spectra::Bus fx; fx.id = "bus-fx"; fx.name = "FX";
        s.buses.push_back(fx);
        buses.reconcile(s);
    }
};
}  // namespace

TEST_CASE("an audio cue starts as a private member of its bus, no channel") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "bus-fx"}, {"volume", 0.4}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.obs.sources.back().get();
    REQUIRE(member->bus == f.buses.resolve("bus-fx"));
    REQUIRE(member->member_gain == Catch::Approx(0.4f));
    REQUIRE_FALSE(member->channel_assigned);
    REQUIRE(f.pool.acquire().has_value());   // pool untouched by audio cues
}

TEST_CASE("an unknown bus falls back to main instead of breaking the cue") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "bus-ghost"}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    REQUIRE(f.obs.sources.back()->bus == f.buses.resolve("main"));
}

TEST_CASE("fade_in ramps the member gain from silence to the cue volume") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 0.8}};
    c.fade_in = spectra::FadeSpec{spectra::Ms{100}, {}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.obs.sources.back().get();
    REQUIRE(member->member_gain == Catch::Approx(0.0f));
    inst->update(spectra::Ms{0});
    inst->update(spectra::Ms{100});
    REQUIRE(member->member_gain == Catch::Approx(0.8f));
}

TEST_CASE("stop detaches the member from the bus") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    inst->stop();
    REQUIRE(f.obs.sources.back()->released);
    REQUIRE_FALSE(f.obs.sources.back()->bus);
}

TEST_CASE("the descriptor exposes bus and volume, not matrix or monitoring") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    bool has_bus = false, has_volume = false, has_matrix = false, has_mon = false;
    for (auto& p : d.properties) {
        if (p.key == "bus") { has_bus = true; REQUIRE(p.kind == "bus"); }
        if (p.key == "volume") has_volume = true;
        if (p.kind == "matrix") has_matrix = true;
        if (p.key == "monitoring") has_mon = true;
    }
    REQUIRE(has_bus); REQUIRE(has_volume);
    REQUIRE_FALSE(has_matrix); REQUIRE_FALSE(has_mon);
}

TEST_CASE("default_params carry bus and volume") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto j = type.default_params();
    REQUIRE(j["bus"] == std::string(spectra::kMainBusId));
    REQUIRE(j["volume"] == 1.0);
    REQUIRE(j["play_count"] == 1);
}
```

Keep (adapted to the fixture): loop suppression of `on_ended`, progress via
`media_time`, pause/resume, `duration_of` via `probe_table`, `validate` file checks.

`host/tests/test_video_cue.cpp` — adapt the fixture the same way
(`VideoCueType type{obs, pool, buses}`); the geometry/ordering cases stay; audio
assertions change from `track_mask`/`volume` to bus membership + `member_gain`:

```cpp
TEST_CASE("a video cue keeps its visual channel and sends audio to the bus") {
    BusFixture f;   // same fixture pattern as test_audio_cue.cpp
    VideoCueType type(f.obs, f.pool, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"bus", "bus-fx"}, {"volume", 0.5}, {"scale", 0.5}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.obs.sources.back().get();
    REQUIRE(member->channel_assigned);              // visual path unchanged
    REQUIRE(member->geometry_set);
    REQUIRE(member->bus == f.buses.resolve("bus-fx"));
    REQUIRE(member->member_gain == Catch::Approx(0.5f));
}

TEST_CASE("coupled opacity fade ramps opacity and member gain together") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"volume", 1.0}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    inst->fade_to("opacity", 0.0, spectra::Curve{}, spectra::Ms{100});
    inst->update(spectra::Ms{0});
    inst->update(spectra::Ms{100});
    auto* member = f.obs.sources.back().get();
    REQUIRE(member->opacity == Catch::Approx(0.0));
    REQUIRE(member->member_gain == Catch::Approx(0.0f));
}
```

`host/tests/test_media_playback.cpp` — update every `mp.create(...)` call to the new
3-argument signature and drop assertions about mixers/monitoring/volume at create time.

`host/tests/test_bundled_show.cpp` — add `#include <spectra_host/audio_params.h>` and,
after the existing asserts on the first cue (the file addresses it as `cues[0]`):

```cpp
    AudioParams p = audio_params_from_cue(cues[0]);
    REQUIRE(p.bus == std::string(spectra::kMainBusId));   // legacy params -> main bus
```

`host/tests/test_bridge_snapshot.cpp` — its fixture constructs
`std::make_shared<AudioCueType>(obs, pool, MonitoringType::none)` (old 3-arg ctor):
update it to the new shape, with a reconciled main bus so started cues actually run
(after this task `AudioCueInstance::start()` fails when `resolve()` yields a null
handle):

```cpp
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    // reconcile a Show with Bus::main() before registering/starting cues:
    //   Show bs; bs.buses.push_back(Bus::main()); buses.reconcile(bs);
    registry.register_type(std::make_shared<AudioCueType>(obs, buses));
```

(If the fixture's show helper already pushes `Bus::main()` — added in Task 9's
snapshot tests — reconcile against that instead.)

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `AudioParams` has no member `bus`; ctor signatures.

- [ ] **Step 3: Implement**

`host/include/spectra_host/audio_params.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <spectra/cue.h>
#include <spectra/show.h>   // kMainBusId
#include <spectra_host/obs_backend.h>

namespace spectra::host {

constexpr double kMinusInfDb = -96.0;

// Routing left the cue (spec 3b §A): monitoring and the level matrix are bus
// properties now. A cue carries its bus and its master volume inside the mix.
struct AudioParams {
    std::string file;
    int play_count{1};        // 0 = infinite loop; otherwise plays once
    double rate{1.0};
    bool preserve_pitch{true};
    std::string bus{spectra::kMainBusId};
    float volume{1.0f};
    std::optional<spectra::FadeSpec> fade_in;
};

AudioParams audio_params_from_cue(const spectra::Cue& cue);

// Legacy v1 helpers: params written before buses carried a level matrix.
// The parser derives the master volume from it; the mask helper stays for
// its tests only.
std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels);
float master_volume_from_levels(const std::vector<std::vector<double>>& levels);

}  // namespace spectra::host
```

`host/src/audio_params.cpp` — `audio_params_from_cue` becomes:

```cpp
AudioParams audio_params_from_cue(const spectra::Cue& cue) {
    AudioParams p;
    p.file = cue.target;
    const auto& j = cue.params;
    p.play_count = j.value("play_count", 1);
    p.rate = j.value("rate", 1.0);
    p.preserve_pitch = j.value("preserve_pitch", true);
    p.bus = j.value("bus", std::string(spectra::kMainBusId));
    if (j.contains("volume")) {
        p.volume = static_cast<float>(j["volume"].get<double>());
    } else if (j.contains("levels")) {
        // Legacy v1 matrix: derive the master volume; routing now lives in
        // the bus, so the mask is dropped and legacy monitoring is ignored.
        p.volume = master_volume_from_levels(
            j["levels"].get<std::vector<std::vector<double>>>());
    }
    p.fade_in = cue.fade_in;
    return p;
}
```

(delete `mon_parse` from this file; the monitoring field is gone).

`host/include/spectra_host/media_playback.h` / `.cpp` — `create` slims to:

```cpp
bool MediaPlayback::create(const std::string& name, const MediaSettings& s,
                           std::function<void()> on_ended) {
    auto ch = pool_.acquire();
    if (!ch) return false;
    channel_ = *ch;
    handle_ = obs_.create_media_source(name, s, std::move(on_ended));
    if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
    return true;
}
```

`host/include/spectra_host/audio_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue_type.h>
#include <spectra_host/audio_params.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

class AudioCueType : public spectra::CueType {
public:
    AudioCueType(ObsBackend& obs, BusManager& buses) : obs_(obs), buses_(buses) {}

    std::string id() const override { return "audio"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    ObsBackend& obs_;
    BusManager& buses_;
};

}  // namespace spectra::host
```

`MediaPlayback` gains a bus-only constructor (audio cues have no pool): change the
member to `ChannelPool* pool_{nullptr};` internally, keep the two-arg constructor
(`pool_(&pool)`), and add:

```cpp
    explicit MediaPlayback(ObsBackend& obs) : obs_(obs) {}   // bus mode only
```

`create()` starts with `if (!pool_) return false;` (channel mode requires a pool) and
uses `pool_->acquire()` / `pool_->release(...)`; `stop()` guards its release the same
way.

`host/src/audio_cue.cpp` — the instance takes `BusManager&` instead of `ChannelPool&`:

```cpp
class AudioCueInstance : public spectra::CueInstance {
public:
    AudioCueInstance(ObsBackend& obs, BusManager& buses, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb)
        : mp_(obs), buses_(buses), params_(std::move(params)), duration_(duration),
          cb_(std::move(cb)) {}
    ...
private:
    MediaPlayback mp_;
    BusManager& buses_;
    AudioParams params_;
    std::optional<Ms> duration_;
    spectra::CueTypeCallbacks cb_;
    bool paused_{false};
};
```

`start()` becomes:

```cpp
    bool start() override {
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        s.looping = params_.play_count == 0;
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        if (!mp_.create_for_bus("spectra_audio", s, std::move(on_ended)))
            return false;
        SourceHandle bus = buses_.resolve(params_.bus);
        if (!bus) return false;   // no main bus either -> start fails, cue broken
        bool fading = params_.fade_in && params_.fade_in->duration > Ms{0};
        mp_.attach_to_bus(bus, fading ? 0.0f : params_.volume);
        if (fading)
            mp_.arm_volume_fade(0.0f, params_.volume, params_.fade_in->curve,
                                params_.fade_in->duration);
        return true;
    }
```

`descriptor()`:

```cpp
spectra::PropertyDescriptor AudioCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "volume";
    d.properties = {
        {"file", "Audio file", "file", {{"filters", "*.wav *.mp3 *.flac *.ogg *.m4a"}}},
        {"bus", "Audio bus", "bus", {}},
        {"volume", "Volume", "number", {{"min", 0.0}, {"max", 1.0}}},
        {"play_count", "Play count", "number", {{"min", 0}}},
        {"rate", "Rate", "number", {{"min", 0.03}, {"max", 33.0}}},
        {"preserve_pitch", "Preserve pitch", "bool", {}},
    };
    return d;
}

nlohmann::json AudioCueType::default_params() const {
    return {{"play_count", 1}, {"rate", 1.0}, {"preserve_pitch", true},
            {"bus", spectra::kMainBusId}, {"volume", 1.0}};
}
```

`duration_of` / `create_instance` drop the monitoring argument
(`audio_params_from_cue(cue)`).

`host/include/spectra_host/video_cue.h` — ctor becomes
`VideoCueType(ObsBackend& obs, ChannelPool& pool, BusManager& buses)` (member
`BusManager& buses_;`). `host/src/video_cue.cpp` `start()`:

```cpp
    bool start() override {
        MediaSettings s;
        s.file = aparams_.file;
        s.play_count = aparams_.play_count;
        s.looping = aparams_.play_count == 0;
        s.rate = aparams_.rate;
        s.preserve_pitch = aparams_.preserve_pitch;
        auto cb = cb_;
        std::function<void()> on_ended =
            s.looping ? std::function<void()>{}
                      : std::function<void()>([cb] { if (cb.on_finished) cb.on_finished(); });
        master_ = aparams_.volume;
        if (!mp_.create("spectra_video", s, std::move(on_ended)))
            return false;
        // Geometry BEFORE the channel (ordering contract of the seam).
        obs_.set_geometry(mp_.handle(), geom_);
        obs_.set_opacity(mp_.handle(), geom_.opacity);
        last_opacity_ = geom_.opacity;
        mp_.attach_to_channel();
        // Audio through the bus: the direct path is silenced by the attach.
        SourceHandle bus = buses_.resolve(aparams_.bus);
        if (!bus) return false;
        bool fading = aparams_.fade_in && aparams_.fade_in->duration > Ms{0};
        mp_.attach_to_bus(bus, fading ? 0.0f : master_);
        if (fading) {
            obs_.set_opacity(mp_.handle(), 0.0);
            last_opacity_ = 0.0;
            mp_.arm_volume_fade(0.0f, master_, aparams_.fade_in->curve,
                                aparams_.fade_in->duration);
            opacity_fade_.arm(0.0, geom_.opacity, aparams_.fade_in->curve,
                              aparams_.fade_in->duration);
        }
        return true;
    }
```

The `fade_to` coupled branch keeps its body — `mp_.arm_volume_fade` now lands on the
member gain automatically. `VideoCueInstance`'s ctor takes `BusManager&` (passed down
from `create_instance`). Descriptor: replace the `levels` + `monitoring` entries with
the same `bus` + `volume` pair as audio (geometry entries unchanged);
`default_params()`:

```cpp
nlohmann::json VideoCueType::default_params() const {
    return {{"play_count", 1}, {"rate", 1.0}, {"preserve_pitch", true},
            {"bus", spectra::kMainBusId}, {"volume", 1.0},
            {"x", 0.0}, {"y", 0.0}, {"scale", 1.0}, {"rotation", 0.0},
            {"opacity", 1.0}, {"anchor", "center"}, {"fill", "fit"}};
}
```

`host/src/image_cue.cpp` — add:

```cpp
nlohmann::json ImageCueType::default_params() const {
    return {{"x", 0.0}, {"y", 0.0}, {"scale", 1.0}, {"rotation", 0.0},
            {"opacity", 1.0}, {"anchor", "center"}, {"fill", "fit"}};
}
```

(declare the override in `image_cue.h`).

- [ ] **Step 4: Run tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host host/src host/tests
git commit -m "feat(host): audio and video cues play through persistent buses"
```

---

### Task 8: Protocol — editing commands + `CommandResult.data` (host)

**Files:**
- Modify: `host/include/spectra_host/bridge_commands.h`
- Modify: `host/src/bridge_commands.cpp`
- Test: `host/tests/test_bridge_commands.cpp` (update signature use + new cases)

**Interfaces:**
- Consumes: core commands (Task 2), `cue_from_json` (Task 3),
  `Engine::registry()` + `default_params` (Task 4).
- Produces:

```cpp
struct SessionState {                      // owned by the engine thread (spec 3b §D)
    std::filesystem::path show_path;       // empty = never saved
};

struct CommandResult {
    bool ok{false};
    std::string error;
    nlohmann::json data;                   // optional payload, merged by result_json
};

struct BridgeContext {
    spectra::Engine& engine;
    BusManager* buses{nullptr};            // Task 9 commands need it; null in pure tests
    SessionState* session{nullptr};
};

CommandResult apply_command(BridgeContext& ctx, const nlohmann::json& body);
CommandResult open_show_on_engine(BridgeContext& ctx, const std::filesystem::path& path,
                                  bool force, bool from_autosave);   // body in Task 9
nlohmann::json result_json(const CommandResult& r);
```

  New commands this task: `add_cue`, `remove_cue`, `edit_cue`, `move_cue`, `renumber`,
  `undo`, `redo`. (`open_show_on_engine` keeps its Task-3a body behind the new
  signature; the guards land in Task 9 — declare the final signature NOW so it changes
  only once.)
- `result_json`: `{ok:true}` plus `"data"` when non-null; error form unchanged.
- Numbering: `add_cue` assigns max cue number of the WHOLE show (all lists, any nesting
  depth — numbers are unique per show, a per-list max could collide across lists),
  integer part + 1.
- `add_cue` with type `"fade"` fails naturally (no registered cue-type): fade-cue
  authoring is deferred to 3c (spec, Alcance).

- [ ] **Step 1: Write the failing tests**

In `host/tests/test_bridge_commands.cpp`, update the fixture and existing calls:

```cpp
// Fixture gains a registered stub type and a context.
namespace {
class StubType : public CueType {
public:
    explicit StubType(std::string id) : id_(std::move(id)) {}
    std::string id() const override { return id_; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    nlohmann::json default_params() const override {
        return {{"bus", "main"}, {"volume", 1.0}};
    }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
private:
    std::string id_;
};
}  // namespace

struct EngineFixture {
    ...                                    // clock/registry/bus/engine as today
    SessionState session;
    BridgeContext ctx{engine, nullptr, &session};
    EngineFixture() { registry.register_type(std::make_shared<StubType>("audio")); }
};
```

Every existing `apply_command(f.engine, ...)` becomes `apply_command(f.ctx, ...)`, and
the `open_show_on_engine` case passes `(f.ctx, path, /*force=*/false, /*from_autosave=*/false)`.

New cases:

```cpp
TEST_CASE("add_cue creates a cue with defaults, auto number and selection") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    REQUIRE(r.ok);
    std::string id = r.data["cue_id"];
    Cue* c = f.engine.show().find_cue(id);
    REQUIRE(c != nullptr);
    REQUIRE(c->number.str() == "3");                       // max("1","2") + 1
    REQUIRE(c->params["volume"] == 1.0);                   // cue-type defaults
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == id);
    REQUIRE(f.engine.show().active_list()->cues.size() == 3);
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(id) == nullptr);      // undoable
}

TEST_CASE("add_cue accepts an explicit location and a group with mode") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto g = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "group"},
                                   {"mode", "timeline"},
                                   {"location", {{"list_id", "L"}, {"index", 0}}}});
    REQUIRE(g.ok);
    Cue* gc = f.engine.show().find_cue(g.data["cue_id"]);
    REQUIRE(gc->group_mode == GroupMode::timeline);
    auto child = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"},
                                       {"location", {{"list_id", "L"},
                                                     {"parent_id", gc->id}, {"index", 0}}}});
    REQUIRE(child.ok);
    REQUIRE(f.engine.show().find_cue(gc->id)->children.size() == 1);
}

TEST_CASE("add_cue with an unknown type fails") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "nope"}}).ok);
}

TEST_CASE("remove_cue is undoable and clears the playhead off the removed cue") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.select("c1");
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_cue"}, {"cue_id", "c1"}}).ok);
    REQUIRE(f.engine.show().find_cue("c1") == nullptr);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == "c2");
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue("c1") != nullptr);
}

TEST_CASE("edit_cue applies a full cue, rejects duplicates and type changes") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json cue_json = cue_to_json(*f.engine.show().find_cue("c1"));
    cue_json["name"] = "renamed";
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", cue_json}}).ok);
    REQUIRE(f.engine.show().find_cue("c1")->name == "renamed");

    nlohmann::json dup = cue_to_json(*f.engine.show().find_cue("c1"));
    dup["number"] = "2";                                    // c2 already owns "2"
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", dup}}).ok);

    nlohmann::json retype = cue_to_json(*f.engine.show().find_cue("c1"));
    retype["type"] = "video";
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", retype}}).ok);

    nlohmann::json ghost = cue_to_json(*f.engine.show().find_cue("c1"));
    ghost["id"] = "cue-ghost";
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", ghost}}).ok);
}

TEST_CASE("move_cue reorders within the list") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "move_cue"}, {"cue_id", "c1"},
                                  {"location", {{"list_id", "L"}, {"index", 1}}}}).ok);
    REQUIRE(f.engine.show().active_list()->cues[1].id == "c1");
    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == "c1");
}

TEST_CASE("renumber uses the active list by default") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "renumber"}, {"start", 10}, {"step", 10}}).ok);
    REQUIRE(f.engine.show().active_list()->cues[0].number.str() == "10");
    REQUIRE(f.engine.show().active_list()->cues[1].number.str() == "20");
}

TEST_CASE("undo and redo answer the next labels") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    auto u = apply_command(f.ctx, {{"cmd", "undo"}});
    REQUIRE(u.ok);
    REQUIRE(u.data["redo_label"].get<std::string>().rfind("Add cue", 0) == 0);
    REQUIRE(u.data["undo_label"].is_null());
    auto r2 = apply_command(f.ctx, {{"cmd", "redo"}});
    REQUIRE(r2.ok);
    REQUIRE(r2.data["undo_label"].get<std::string>().rfind("Add cue", 0) == 0);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "redo"}}).ok);   // nothing to redo
}
```

(`two_cue_show()` must now include `s.buses.push_back(Bus::main());` — update the
helper.)

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `BridgeContext` unknown.

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_commands.h` — replace the whole content with the
Interfaces block above (plus the existing header boilerplate and the comment that
`open_show`/`pick_file` are transport-only for their dialog halves).
`bridge_commands.h` now needs `#include <optional>` and a forward decl of `BusManager`
(`namespace spectra::host { class BusManager; }`).

`host/src/bridge_commands.cpp` — new helpers (anonymous namespace):

```cpp
spectra::CueLocation location_from(const nlohmann::json& body, spectra::Engine& engine) {
    spectra::CueLocation loc;
    spectra::CueList* active = engine.show().active_list();
    loc.list_id = active ? active->id : "";
    loc.index = active ? active->cues.size() : 0;   // default: end of active list
    if (!body.contains("location") || !body["location"].is_object()) return loc;
    const auto& jl = body["location"];
    loc.list_id = jl.value("list_id", loc.list_id);
    loc.parent_id = jl.value("parent_id", std::string());
    loc.index = jl.value("index", loc.index);
    return loc;
}

spectra::CueNumber next_auto_number(const spectra::Show& show) {
    // Max number across the WHOLE show (unique per show), integer part + 1.
    std::int64_t max_int = 0;
    std::function<void(const std::vector<spectra::Cue>&)> walk =
        [&](const std::vector<spectra::Cue>& cues) {
            for (const auto& c : cues) {
                std::string s = c.number.str();
                try {
                    max_int = std::max(max_int, std::stoll(s.substr(0, s.find('.'))));
                } catch (...) {}
                walk(c.children);
            }
        };
    for (const auto& l : show.lists) walk(l.cues);
    return *spectra::CueNumber::parse(std::to_string(max_int + 1));
}

nlohmann::json undo_labels(spectra::Engine& e) {
    nlohmann::json j;
    j["undo_label"] = e.undo_stack().next_undo()
                          ? nlohmann::json(e.undo_stack().next_undo()->label())
                          : nlohmann::json(nullptr);
    j["redo_label"] = e.undo_stack().next_redo()
                          ? nlohmann::json(e.undo_stack().next_redo()->label())
                          : nlohmann::json(nullptr);
    return j;
}

spectra::GroupMode group_mode_from_arg(const std::string& s) {
    if (s == "playlist") return spectra::GroupMode::playlist;
    if (s == "start_first_enter") return spectra::GroupMode::start_first_enter;
    if (s == "start_first_exit") return spectra::GroupMode::start_first_exit;
    return spectra::GroupMode::timeline;
}
```

New branches in `apply_command` (which now takes `BridgeContext& ctx`; alias
`spectra::Engine& engine = ctx.engine;` at the top so existing branches stay verbatim):

```cpp
        if (cmd == "add_cue") {
            std::string type = body.value("type", std::string());
            if (type.empty()) return {false, "missing type"};
            spectra::CueLocation loc = location_from(body, engine);
            spectra::CueList* list = engine.show().find_list(loc.list_id);
            if (!list) return {false, "no such list"};
            spectra::Cue c = spectra::Cue::make(next_auto_number(engine.show()).str(), type);
            if (type == "group") {
                c.group_mode = group_mode_from_arg(body.value("mode", std::string()));
            } else {
                spectra::CueType* t = engine.registry().find(type);
                if (!t) return {false, "unknown cue-type: " + type};
                c.params = t->default_params();
            }
            std::string id = c.id;
            engine.execute_command(std::make_unique<spectra::AddCueCommand>(loc, std::move(c)));
            engine.select(id);   // a new cue is the natural next inspector target
            CommandResult r{true, {}};
            r.data = {{"cue_id", id}};
            return r;
        }
        if (cmd == "remove_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            if (!engine.show().find_cue(id)) return {false, "no such cue"};
            engine.execute_command(std::make_unique<spectra::RemoveCueCommand>(id));
            return {true, {}};
        }
        if (cmd == "edit_cue") {
            if (!body.contains("cue") || !body["cue"].is_object())
                return {false, "missing cue"};
            spectra::Cue after = spectra::cue_from_json(body["cue"]);
            spectra::Cue* current = engine.show().find_cue(after.id);
            if (!current) return {false, "no such cue"};
            if (current->type != after.type)
                return {false, "cue type is immutable"};   // delete + create instead
            if (after.number != current->number) {
                bool taken = false;
                std::function<void(const std::vector<spectra::Cue>&)> walk =
                    [&](const std::vector<spectra::Cue>& cues) {
                        for (const auto& c : cues) {
                            if (c.id != after.id && c.number == after.number) taken = true;
                            walk(c.children);
                        }
                    };
                for (const auto& l : engine.show().lists) walk(l.cues);
                if (taken) return {false, "duplicate cue number"};
            }
            engine.execute_command(
                std::make_unique<spectra::EditCueCommand>(*current, std::move(after)));
            return {true, {}};
        }
        if (cmd == "move_cue") {
            std::string id = need_cue();
            if (id.empty() || !engine.show().find_cue(id)) return {false, "no such cue"};
            if (!body.contains("location")) return {false, "missing location"};
            engine.execute_command(std::make_unique<spectra::MoveCueCommand>(
                id, location_from(body, engine)));
            return {true, {}};
        }
        if (cmd == "renumber") {
            spectra::CueList* list = engine.show().active_list();
            if (body.contains("list_id"))
                list = engine.show().find_list(body["list_id"].get<std::string>());
            if (!list) return {false, "no such list"};
            engine.execute_command(std::make_unique<spectra::RenumberCommand>(
                list->id, body.value("start", 1), body.value("step", 1)));
            return {true, {}};
        }
        if (cmd == "undo") {
            if (!engine.undo()) return {false, "nothing to undo"};
            CommandResult r{true, {}};
            r.data = undo_labels(engine);
            return r;
        }
        if (cmd == "redo") {
            if (!engine.redo()) return {false, "nothing to redo"};
            CommandResult r{true, {}};
            r.data = undo_labels(engine);
            return r;
        }
```

`result_json`:

```cpp
nlohmann::json result_json(const CommandResult& r) {
    if (!r.ok) return {{"ok", false}, {"error", r.error}};
    nlohmann::json j = {{"ok", true}};
    if (!r.data.is_null()) j["data"] = r.data;
    return j;
}
```

`open_show_on_engine` — adopt the final signature now, body still 3a's plus the
session write (guards arrive in Task 9):

```cpp
CommandResult open_show_on_engine(BridgeContext& ctx, const std::filesystem::path& path,
                                  bool force, bool from_autosave) {
    (void)force; (void)from_autosave;   // guards land with the file-cycle commands
    auto res = spectra::load_show(path);
    if (!res.ok) return {false, res.error.empty() ? "load failed" : res.error};
    ctx.engine.load_show(std::move(res.show));
    if (ctx.session) ctx.session->show_path = path;
    if (auto* list = ctx.engine.show().active_list())
        if (!list->cues.empty()) ctx.engine.select(list->cues.front().id);
    return {true, {}};
}
```

Includes to add in `bridge_commands.cpp`: `<spectra/commands.h>` (via engine.h already),
`<spectra_host/bus_manager.h>`, `<functional>`, `<algorithm>`.

- [ ] **Step 4: Run tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_commands.h host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): editing commands over the bridge with result payloads"
```

---

### Task 9: Protocol — file cycle, bus commands, descriptors, snapshot deltas (host)

**Files:**
- Modify: `host/src/bridge_commands.cpp` (+ declarations in `bridge_commands.h`)
- Modify: `host/include/spectra_host/bridge_routes.h` + `host/src/bridge_routes.cpp`
  (descriptors route)
- Modify: `host/include/spectra_host/bridge_snapshot.h` + `host/src/bridge_snapshot.cpp`
  (`modified`, undo labels, `descriptors_json`)
- Modify: `host/include/spectra_host/bridge_events.h` + `host/src/bridge_events.cpp`
  (bus fields in frames, throttle key per bus)
- Test: `host/tests/test_bridge_commands.cpp`, `host/tests/test_bridge_routes.cpp`,
  `host/tests/test_bridge_snapshot.cpp`, `host/tests/test_bridge_events.cpp`

**Interfaces:**
- Consumes: Tasks 3, 4, 6, 8.
- Produces:
  - New `apply_command` branches: `new_show`, `save_show`, `add_bus`, `edit_bus`,
    `remove_bus`, `set_bus_level`. `pick_file` stays transport-only (falls through to
    "unknown command" in the pure layer, like `open_show`).
  - `open_show_on_engine` gains its guards: dirty + `!force` →
    `{false, "unsaved_changes"}`; `from_autosave` loads `autosave_path(path)` and marks
    the engine externally dirty (recovered state differs from the saved file).
  - `CommandResult save_show_on_engine(BridgeContext&, std::optional<std::filesystem::path> path);`
    — path → arg, else session, else `{false, "need_path"}` (the transport reacts by
    opening Save As); syncs native bus state into the show before writing;
    on success updates the session and calls `Engine::mark_show_saved()`;
    `data = {"path": ...}`.
  - `void autosave_on_engine(BridgeContext&);` — modified + session path →
    `sync_native_to_show` + `autosave_show` (Task 14's QTimer posts this).
  - `nlohmann::json descriptors_json(const spectra::CueTypeRegistry&);` (in
    `bridge_snapshot.h`) — `{ "<type_id>": {schema_version, default_fade_param, properties:[{key,label,kind,extra}]} }`.
  - `Route::api_descriptors` for `GET /api/descriptors` (header token, like snapshot).
  - `snapshot_json` adds `modified` (bool), `undo_label` / `redo_label`
    (string or null), `show_path` (string, empty when never saved — the transport
    derives the displayed show name from it, spec §D) and `bus_levels` (current NATIVE
    volume/mute per bus from `BusManager::live_levels()` — the persisted values in
    `show.buses` go stale once a fader moves; a reconnecting UI must start from the
    real levels). `buses` ride inside `show` via `show_to_json` (Task 3). New
    signature:
    `nlohmann::json snapshot_json(spectra::Engine& engine, const SessionState* session = nullptr, BusManager* buses = nullptr);`
    (existing callers/tests keep compiling; null bus manager → empty `bus_levels`).
  - `sse_frame` adds `bus_id`, `volume`, `mute`, `modified`.
  - `ProgressThrottle` throttles `bus_level` per bus (100 ms), key-spaced apart from
    cue progress.
  - Engine-thread file IO: save/autosave write from the engine thread. Accepted and
    documented — autosave already does this by design; shows are small documents.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_bridge_commands.cpp` (needs `<spectra/show_io.h>` and a
scratch dir helper):

```cpp
namespace {
std::filesystem::path scratch_dir() {
    auto d = std::filesystem::temp_directory_path() / "spectra-3b-tests";
    std::filesystem::create_directories(d);
    return d;
}
}  // namespace

TEST_CASE("new_show guards unsaved changes and force overrides") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.session.show_path = "somewhere.spectra";
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});   // dirty now
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "new_show"}}).ok);
    auto r = apply_command(f.ctx, {{"cmd", "new_show"}, {"force", true}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().lists.size() == 1);
    REQUIRE(f.engine.show().lists[0].cues.empty());
    REQUIRE(f.engine.show().find_bus(kMainBusId) != nullptr);
    REQUIRE(f.session.show_path.empty());
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("save_show without any path answers need_path") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "save_show"}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "need_path");
}

TEST_CASE("save_show writes, records the session path and cleans modified") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    auto path = scratch_dir() / "saved.spectra";
    auto r = apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}});
    REQUIRE(r.ok);
    REQUIRE(std::filesystem::exists(path));
    REQUIRE(f.session.show_path == path);
    REQUIRE_FALSE(f.engine.show_modified());
    // Second save reuses the session path.
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}}).ok);
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("save_show persists native bus state through the BusManager") {
    EngineFixture f;
    FakeObsBackend obs;
    ChannelPool pool(50, 55);
    BusManager buses(obs, pool, f.bus, MonitoringType::none);
    buses.set_poster([&f](std::function<void(Engine&)> fn) { fn(f.engine); });
    f.ctx.buses = &buses;
    f.engine.load_show(two_cue_show());
    buses.set_level("main", 0.33, std::nullopt);
    auto path = scratch_dir() / "levels.spectra";
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);
    auto loaded = spectra::load_show(path);
    REQUIRE(loaded.ok);
    REQUIRE(loaded.show.find_bus("main")->volume == Catch::Approx(0.33));
}

TEST_CASE("open_show guards dirty and force overrides") {
    EngineFixture f;
    auto path = scratch_dir() / "reopen.spectra";
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});   // dirty
    auto blocked = open_show_on_engine(f.ctx, path, /*force=*/false, /*from_autosave=*/false);
    REQUIRE_FALSE(blocked.ok);
    REQUIRE(blocked.error == "unsaved_changes");
    REQUIRE(open_show_on_engine(f.ctx, path, true, false).ok);
    REQUIRE(f.session.show_path == path);
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("a show restored from autosave opens dirty") {
    EngineFixture f;
    auto path = scratch_dir() / "recover.spectra";
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    autosave_on_engine(f.ctx);                                    // writes .autosave
    REQUIRE(spectra::has_newer_autosave(path));
    auto r = open_show_on_engine(f.ctx, path, true, /*from_autosave=*/true);
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.size() == 3);    // recovered edit
    REQUIRE(f.engine.show_modified());                            // born dirty
    REQUIRE(f.session.show_path == path);
}

TEST_CASE("autosave_on_engine is a no-op when clean or pathless") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    autosave_on_engine(f.ctx);                       // clean: nothing to check, no crash
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    autosave_on_engine(f.ctx);                       // dirty but no path: no file
    REQUIRE(f.session.show_path.empty());
}

TEST_CASE("bus commands: add, edit, remove; main is protected") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_bus"}, {"name", "FX"}});
    REQUIRE(r.ok);
    std::string id = r.data["bus_id"];
    REQUIRE(f.engine.show().find_bus(id) != nullptr);

    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_bus"},
                                  {"bus", {{"id", id}, {"name", "FX 2"},
                                           {"routing", {{"tracks", 5}}}}}}).ok);
    REQUIRE(f.engine.show().find_bus(id)->name == "FX 2");
    REQUIRE(f.engine.show().find_bus(id)->routing["tracks"] == 5);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", "main"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", id}}).ok);
    REQUIRE(f.engine.show().find_bus(id) == nullptr);
    f.engine.undo();
    REQUIRE(f.engine.show().find_bus(id) != nullptr);
}

TEST_CASE("remove_bus reassigns routed cues and stops their instances") {
    EngineFixture f;
    Show s = two_cue_show();
    Bus fx; fx.id = "bus-fx"; fx.name = "FX";
    s.buses.push_back(fx);
    s.lists[0].cues[0].params["bus"] = "bus-fx";
    f.engine.load_show(std::move(s));
    f.engine.trigger("c1");                                   // playing through the bus
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", "bus-fx"}}).ok);
    REQUIRE(f.engine.live_count("c1") == 0);                  // stopped first
    REQUIRE(f.engine.show().find_cue("c1")->params["bus"] == std::string(kMainBusId));
}

TEST_CASE("set_bus_level goes through the BusManager and is not undoable") {
    EngineFixture f;
    FakeObsBackend obs;
    ChannelPool pool(50, 55);
    BusManager buses(obs, pool, f.bus, MonitoringType::none);
    buses.set_poster([&f](std::function<void(Engine&)> fn) { fn(f.engine); });
    f.ctx.buses = &buses;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "set_bus_level"}, {"bus_id", "main"},
                                  {"volume", 0.5}}).ok);
    REQUIRE(obs.rec(buses.resolve("main"))->volume == Catch::Approx(0.5f));
    REQUIRE_FALSE(f.engine.undo_stack().can_undo());          // live control, no history
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_bus_level"},
                                        {"bus_id", "ghost"}, {"volume", 1.0}}).ok);
}
```

Append to `host/tests/test_bridge_routes.cpp`:

```cpp
TEST_CASE("descriptors route requires the header token") {
    HttpRequest r;
    r.method = "GET";
    r.path = "/api/descriptors";
    r.headers["host"] = "127.0.0.1";
    REQUIRE(route_request(r, "T") == Route::forbidden);
    r.headers["x-spectra-token"] = "T";
    REQUIRE(route_request(r, "T") == Route::api_descriptors);
}
```

Append to `host/tests/test_bridge_snapshot.cpp` (its fixture gains
`s.buses.push_back(Bus::main());` in the show helper):

```cpp
TEST_CASE("snapshot carries modified, undo labels and buses") {
    // fixture as in the existing cases
    ...
    auto j = snapshot_json(engine);
    REQUIRE(j["modified"] == false);
    REQUIRE(j["undo_label"].is_null());
    REQUIRE(j["show"]["buses"].size() == 1);

    engine.execute_command(std::make_unique<AddCueCommand>(
        CueLocation{"L", "", 0}, Cue::make("9", "audio")));
    j = snapshot_json(engine);
    REQUIRE(j["modified"] == true);
    REQUIRE(j["undo_label"].get<std::string>().rfind("Add cue", 0) == 0);
    REQUIRE(j["redo_label"].is_null());
}

TEST_CASE("descriptors_json lists every registered type") {
    CueTypeRegistry reg;
    FakeObsBackend obs;
    ChannelPool pool(50, 55);
    EventBus events;
    BusManager buses(obs, pool, events, MonitoringType::none);
    reg.register_type(std::make_shared<AudioCueType>(obs, buses));
    auto j = descriptors_json(reg);
    REQUIRE(j.contains("audio"));
    REQUIRE(j["audio"]["schema_version"] == 1);
    REQUIRE(j["audio"]["default_fade_param"] == "volume");
    bool has_bus_kind = false;
    for (auto& p : j["audio"]["properties"])
        if (p["kind"] == "bus") has_bus_kind = true;
    REQUIRE(has_bus_kind);
}
```

Append to `host/tests/test_bridge_events.cpp`:

```cpp
TEST_CASE("bus_level frames carry bus fields") {
    Event e;
    e.type = EventType::bus_level;
    e.bus_id = "main";
    e.volume = 0.5;
    e.mute = true;
    e.time = Ms{7};
    auto frame = sse_frame(e, 3);
    REQUIRE(frame.find("\"type\":\"bus_level\"") != std::string::npos);
    REQUIRE(frame.find("\"bus_id\":\"main\"") != std::string::npos);
    REQUIRE(frame.find("\"mute\":true") != std::string::npos);
}

TEST_CASE("bus_level throttles per bus like cue progress") {
    ProgressThrottle t;
    Event e;
    e.type = EventType::bus_level;
    e.bus_id = "main";
    e.time = Ms{0};
    REQUIRE(t.allow(e));
    e.time = Ms{50};
    REQUIRE_FALSE(t.allow(e));
    e.bus_id = "other";               // different bus: own key
    REQUIRE(t.allow(e));
    e.bus_id = "main";
    e.time = Ms{150};
    REQUIRE(t.allow(e));
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `save_show_on_engine`, `descriptors_json`, `api_descriptors` missing.

- [ ] **Step 3: Implement**

`host/include/spectra_host/bridge_commands.h` — add:

```cpp
// Path resolution: explicit arg > session path > {false,"need_path"} (the
// transport opens Save As and re-posts). Writes from the engine thread —
// accepted: autosave already does, and shows are small documents.
CommandResult save_show_on_engine(BridgeContext& ctx,
                                  std::optional<std::filesystem::path> path);
// Timer tick body: autosave when modified and a session path exists.
void autosave_on_engine(BridgeContext& ctx);
```

`host/src/bridge_commands.cpp`:

```cpp
CommandResult save_show_on_engine(BridgeContext& ctx,
                                  std::optional<std::filesystem::path> path) {
    std::filesystem::path target;
    if (path && !path->empty()) target = *path;
    else if (ctx.session && !ctx.session->show_path.empty()) target = ctx.session->show_path;
    else return {false, "need_path"};
    // Bus faders live natively in OBS; the show learns them at save time (spec 3b §A).
    if (ctx.buses) ctx.buses->sync_native_to_show(ctx.engine.show());
    if (!spectra::save_show(ctx.engine.show(), target))
        return {false, "save failed: " + target.string()};
    if (ctx.session) ctx.session->show_path = target;
    ctx.engine.mark_show_saved();
    CommandResult r{true, {}};
    r.data = {{"path", target.string()}};
    return r;
}

void autosave_on_engine(BridgeContext& ctx) {
    if (!ctx.session || ctx.session->show_path.empty()) return;
    if (!ctx.engine.show_modified()) return;
    if (ctx.buses) ctx.buses->sync_native_to_show(ctx.engine.show());
    spectra::autosave_show(ctx.engine.show(), ctx.session->show_path);
}
```

`open_show_on_engine` gets its final body:

```cpp
CommandResult open_show_on_engine(BridgeContext& ctx, const std::filesystem::path& path,
                                  bool force, bool from_autosave) {
    if (ctx.engine.show_modified() && !force) return {false, "unsaved_changes"};
    auto res = spectra::load_show(from_autosave ? spectra::autosave_path(path) : path);
    if (!res.ok) return {false, res.error.empty() ? "load failed" : res.error};
    ctx.engine.load_show(std::move(res.show));
    if (ctx.session) ctx.session->show_path = path;   // the real path, not the autosave
    if (from_autosave) ctx.engine.mark_external_dirty();   // differs from the saved file
    if (auto* list = ctx.engine.show().active_list())
        if (!list->cues.empty()) ctx.engine.select(list->cues.front().id);
    return {true, {}};
}
```

New `apply_command` branches:

```cpp
        if (cmd == "new_show") {
            if (engine.show_modified() && !body.value("force", false))
                return {false, "unsaved_changes"};
            spectra::Show s;
            s.name = "Untitled";
            spectra::CueList l;
            l.id = spectra::new_id();
            l.name = "Main";
            s.lists.push_back(std::move(l));
            s.active_list_id = s.lists.front().id;
            s.buses.push_back(spectra::Bus::main());
            engine.load_show(std::move(s));
            if (ctx.session) ctx.session->show_path.clear();
            return {true, {}};
        }
        if (cmd == "save_show") {
            std::optional<std::filesystem::path> p;
            if (body.contains("path")) p = body["path"].get<std::string>();
            return save_show_on_engine(ctx, p);
        }
        if (cmd == "add_bus") {
            spectra::Bus b;
            b.id = spectra::new_id();
            b.name = body.value("name", std::string("Bus"));
            std::string id = b.id;
            engine.execute_command(std::make_unique<spectra::AddBusCommand>(std::move(b)));
            CommandResult r{true, {}};
            r.data = {{"bus_id", id}};
            return r;
        }
        if (cmd == "edit_bus") {
            if (!body.contains("bus") || !body["bus"].is_object())
                return {false, "missing bus"};
            const auto& jb = body["bus"];
            spectra::Bus* current = engine.show().find_bus(jb.value("id", std::string()));
            if (!current) return {false, "no such bus"};
            spectra::Bus after = *current;   // volume/mute stay native-owned while live
            after.name = jb.value("name", after.name);
            if (jb.contains("routing")) after.routing = jb["routing"];
            engine.execute_command(
                std::make_unique<spectra::EditBusCommand>(*current, std::move(after)));
            return {true, {}};
        }
        if (cmd == "remove_bus") {
            std::string id = body.value("bus_id", std::string());
            if (id.empty()) return {false, "missing bus_id"};
            if (id == spectra::kMainBusId) return {false, "the default bus cannot be removed"};
            if (!engine.show().find_bus(id)) return {false, "no such bus"};
            std::vector<std::string> affected;
            std::function<void(const std::vector<spectra::Cue>&)> walk =
                [&](const std::vector<spectra::Cue>& cues) {
                    for (const auto& c : cues) {
                        if (c.params.contains("bus") && c.params["bus"] == id)
                            affected.push_back(c.id);
                        walk(c.children);
                    }
                };
            for (const auto& l : engine.show().lists) walk(l.cues);
            engine.execute_command(
                std::make_unique<spectra::RemoveBusCommand>(id, std::move(affected)));
            return {true, {}};
        }
        if (cmd == "set_bus_level") {
            if (!ctx.buses) return {false, "no bus manager"};
            std::string id = body.value("bus_id", std::string());
            std::optional<double> vol;
            std::optional<bool> mute;
            if (body.contains("volume")) vol = body["volume"].get<double>();
            if (body.contains("mute")) mute = body["mute"].get<bool>();
            if (!ctx.buses->set_level(id, vol, mute)) return {false, "no such bus"};
            return {true, {}};
        }
```

`host/include/spectra_host/bridge_routes.h` — enum gains `api_descriptors`; comment
notes it uses the header token. `host/src/bridge_routes.cpp` — in `route_request`,
after the snapshot branch:

```cpp
    if (r.path == "/api/descriptors" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_descriptors : Route::forbidden;
```

`host/include/spectra_host/bridge_snapshot.h`:

```cpp
#include <spectra/cue_type.h>
...
// Descriptors of every registered cue-type (spec 3b §B). Fetched once per
// connection; not part of the snapshot. Registry is immutable after startup,
// so this may compose on any thread.
nlohmann::json descriptors_json(const spectra::CueTypeRegistry& registry);
```

`host/src/bridge_snapshot.cpp`:

```cpp
nlohmann::json descriptors_json(const spectra::CueTypeRegistry& registry) {
    nlohmann::json out = nlohmann::json::object();
    for (spectra::CueType* t : registry.all()) {
        auto d = t->descriptor();
        nlohmann::json jd;
        jd["schema_version"] = d.schema_version;
        jd["default_fade_param"] =
            d.default_fade_param ? nlohmann::json(*d.default_fade_param)
                                 : nlohmann::json(nullptr);
        jd["properties"] = nlohmann::json::array();
        for (const auto& p : d.properties)
            jd["properties"].push_back({{"key", p.key}, {"label", p.label},
                                        {"kind", p.kind}, {"extra", p.extra}});
        out[t->id()] = std::move(jd);
    }
    return out;
}
```

and in `snapshot_json` (signature now
`snapshot_json(spectra::Engine& engine, const SessionState* session, BusManager* buses)`
— include `bridge_commands.h` for `SessionState` and `bus_manager.h`), after
`transport_paused`:

```cpp
    j["modified"] = snap.modified;
    auto* u = engine.undo_stack().next_undo();
    auto* r = engine.undo_stack().next_redo();
    j["undo_label"] = u ? nlohmann::json(u->label()) : nlohmann::json(nullptr);
    j["redo_label"] = r ? nlohmann::json(r->label()) : nlohmann::json(nullptr);
    j["show_path"] = session ? session->show_path.string() : std::string();
    j["bus_levels"] = buses ? buses->live_levels() : nlohmann::json::object();
```

Add snapshot tests: `show_path` round-trips from a fixture session, and `bus_levels`
reflects a `set_level` made after load (fixture with FakeObsBackend + BusManager,
same pattern as the `descriptors_json` test). The transport route in
`bridge_server.cpp` passes `session_` and `buses_` — Task 14.

`host/src/bridge_events.cpp` — `sse_frame` gains the fields:

```cpp
        {"bus_id", e.bus_id},
        {"volume", e.volume},
        {"mute", e.mute},
        {"modified", e.modified},
```

`ProgressThrottle::allow` becomes:

```cpp
bool ProgressThrottle::allow(const spectra::Event& e) {
    std::string key;
    if (e.type == spectra::EventType::cue_progress) key = "c:" + e.cue_id;
    else if (e.type == spectra::EventType::bus_level) key = "b:" + e.bus_id;
    else return true;
    auto it = last_.find(key);
    if (it != last_.end() && e.time - it->second < spectra::Ms{100}) return false;
    last_[key] = e.time;
    return true;
}
```

(update the class comment in `bridge_events.h`: cue_progress AND bus_level, 100 ms per
key).

- [ ] **Step 4: Run tests**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host host/src host/tests
git commit -m "feat(host): file cycle, bus commands, descriptors endpoint, snapshot deltas"
```

---

### Task 10: UI — store/api extensions, file cycle in the transport bar (browser-validated)

**Files:**
- Modify: `host/data/ui/api.js`
- Modify: `host/data/ui/store.js`
- Modify: `host/data/ui/app.js`
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css` (modal + modified dot; follow existing class style)
- Modify: `host/tools/dev_server.py`

**Interfaces:**
- Consumes: protocol from Tasks 8–9 (`show_edited` → snapshot refetch,
  `show_modified_changed`, `bus_level`, `descriptors`, `save_show`/`new_show`/`open_show`
  semantics incl. `need_path` handled server-side).
- Produces (consumed by Tasks 11–12):
  - `api.js`: `getDescriptors()`.
  - Store state gains: `modified` (bool), `undoLabel`/`redoLabel` (string|null),
    `busLevels` (`{bus_id: {volume, mute}}`, live mirror over `show.buses`),
    `descriptors` (object, set once at boot), `confirm`
    (null | `{message, action, saveButton?}` where `action(force)` posts the guarded
    command and `saveButton: false` hides the save option) and
    `store.setDescriptors(d)`, `store.setConfirm(c)`.
  - `applyEvent` handles `bus_level` and `show_modified_changed`;
    `show_edited` stays app-level (triggers `resync()`).
  - Transport bar: New / Open / Save / Save As buttons, a `●` modified dot next to the
    show name, confirm modal (Save and continue / Discard / Cancel) for New/Open when
    `modified`.

- [ ] **Step 1: Extend the dev server** (so the UI can be exercised without OBS)

In `host/tools/dev_server.py`:
- `SNAPSHOT` gains: `"modified": True`, `"undo_label": "Add cue 3"`,
  `"redo_label": None`, `"show_path": "C:/shows/demo.spectra"`,
  `"bus_levels": {"main": {"volume": 1.0, "mute": False}, "bus-fx": {"volume": 0.3, "mute": False}}`
  (deliberately different from the persisted FX volume, to exercise the native-wins
  rule), and inside `"show"`:
  `"buses": [{"id": "main", "name": "Main", "volume": 1.0, "mute": False, "routing": {"tracks": 63, "monitoring": "none"}}, {"id": "bus-fx", "name": "FX", "volume": 0.5, "mute": False, "routing": {"tracks": 3, "monitoring": "none"}}]`,
  and cue params get `{"bus": "main", "volume": 1.0}`.
- `do_GET` serves `/api/descriptors` with a canned dict copying the real audio/video/image
  descriptors from Task 7 (key/label/kind/extra, schema_version 1, default_fade_param).
- `do_POST` answers per command:

```python
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        cmd = json.loads(self.rfile.read(n).decode() or "{}")
        print("cmd:", cmd)
        resp = {"ok": True}
        if cmd.get("cmd") == "undo":
            resp["data"] = {"undo_label": None, "redo_label": "Add cue 3"}
        elif cmd.get("cmd") == "redo":
            resp["data"] = {"undo_label": "Add cue 3", "redo_label": None}
        elif cmd.get("cmd") == "pick_file":
            resp["data"] = {"path": "C:/media/example.wav"}
        elif cmd.get("cmd") == "add_cue":
            resp["data"] = {"cue_id": "c1"}
        body = json.dumps(resp).encode()
        ...  # headers + write as today
```

- [ ] **Step 2: Implement api.js + store.js**

`api.js` — add:

```js
export async function getDescriptors() {
  const res = await fetch("/api/descriptors", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("descriptors " + res.status);
  return res.json();
}
```

`store.js` — initial state gains:

```js
    modified: false,
    showPath: "",             // session path; transport derives the show name from it
    undoLabel: null,
    redoLabel: null,
    busLevels: {},            // bus_id -> { volume, mute } (live mirror)
    descriptors: {},          // type_id -> descriptor (fetched once at boot)
    confirm: null,            // { message, canSave, action } for guarded commands
```

new methods:

```js
    setDescriptors(d) { state = { ...state, descriptors: d }; notify(); },
    setConfirm(c) { state = { ...state, confirm: c }; notify(); },
```

`applySnapshot` adds:

```js
        modified: snap.modified,
        showPath: snap.show_path || "",
        undoLabel: snap.undo_label,
        redoLabel: snap.redo_label,
        busLevels: snap.bus_levels || {},   // current NATIVE levels (persisted ones go stale)
```

`applyEvent` new cases (before `default`):

```js
        case "show_modified_changed":
          state = { ...state, modified: ev.modified }; notify(); return;
        case "bus_level": {
          const busLevels = { ...state.busLevels,
                              [ev.bus_id]: { volume: ev.volume, mute: ev.mute } };
          state = { ...state, busLevels }; notify(); return;
        }
```

and the `default` comment updates (`show_edited` handled by the app via resync).

- [ ] **Step 3: Transport bar + confirm modal in app.js**

`app.js` — `onEvent` adds the resync trigger:

```js
function onEvent(ev) {
  if (ev.type === "show_loaded" || ev.type === "show_edited") { resync(); return; }
  if (pendingEvents) { pendingEvents.push(ev); return; }
  store.applyEvent(ev);
}
```

`boot()` fetches descriptors after strings:

```js
  try { store.setDescriptors(await getDescriptors()); } catch (e) { console.error(e); }
```

Show name derives from the session path when there is one (spec §D); the store keeps
`showPath` from the snapshot (`applySnapshot` adds `showPath: snap.show_path`):

```js
function showDisplayName(st) {
  if (st.showPath) {
    const base = st.showPath.split(/[\\/]/).pop();
    return base.replace(/\.spectra$/, "");
  }
  return st.show ? st.show.name : S.no_show;
}
```

Guarded-command helper + modal:

```js
// New/Open must not silently drop unsaved changes: confirm, optionally saving
// first. The engine re-guards server-side (force flag), the modal is UX only.
function guarded(message, run) {
  if (!store.getState().modified) { run(false); return; }
  store.setConfirm({ message, action: run });
}

function ConfirmModal({ st }) {
  if (!st.confirm) return null;
  const { message, action, saveButton } = st.confirm;   // saveButton: false hides Save
  const close = () => store.setConfirm(null);
  return html`<div class="modal-backdrop">
    <div class="modal">
      <p>${message}</p>
      <div class="modal-buttons">
        ${saveButton !== false ? html`<button onClick=${async () => {
          const r = await postCmd("save_show");
          if (r.ok) { close(); action(false); }
        }}>${S.save_and_continue}</button>` : null}
        <button onClick=${() => { close(); action(true); }}>${S.discard}</button>
        <button onClick=${close}>${S.cancel}</button>
      </div>
    </div>
  </div>`;
}
```

(Task 12's delete confirmation reuses this modal with `saveButton: false`, so its
Discard button doubles as the affirmative action.)

`Transport` replaces its Open button with the file group:

```js
function Transport({ st }) {
  const paused = st.transportPaused;
  return html`<div class="transport">
    <button class="go" onClick=${() => postCmd("go")}>${S.go}</button>
    <button class="panic" onClick=${() => postCmd("panic")}>${S.panic}</button>
    <button class=${paused ? "paused-on" : ""}
      onClick=${() => postCmd(paused ? "resume" : "pause")}>
      ${paused ? S.resume : S.pause}</button>
    <span class="file-group">
      <button onClick=${() => guarded(S.confirm_new, (force) => postCmd("new_show", force ? { force: true } : {}))}>${S.new_show}</button>
      <button onClick=${() => guarded(S.confirm_open, (force) => postCmd("open_show", force ? { force: true } : {}))}>${S.open_show}</button>
      <button onClick=${() => postCmd("save_show")}>${S.save_show}</button>
      <button onClick=${() => postCmd("save_show", { save_as: true })}>${S.save_as}</button>
    </span>
    <span class="show-name">${showDisplayName(st)}
      ${st.modified ? html`<span class="modified-dot" title=${S.unsaved}>●</span>` : null}
    </span>
    ${st.connected ? null : html`<span class="conn">${S.reconnecting}</span>`}
  </div>`;
}
```

`App` renders the modal last:

```js
function App({ st }) {
  return html`<div class="app">
    <${Transport} st=${st} />
    <${CueList} st=${st} />
    <${ConfirmModal} st=${st} />
  </div>`;
}
```

`strings.json` — add:

```json
  "new_show": "New",
  "save_show": "Save",
  "save_as": "Save As",
  "unsaved": "Unsaved changes",
  "save_and_continue": "Save and continue",
  "discard": "Discard",
  "cancel": "Cancel",
  "confirm_new": "The show has unsaved changes. Start a new show?",
  "confirm_open": "The show has unsaved changes. Open another show?"
```

`styles.css` — add `.modal-backdrop` (fixed, full-screen, rgba backdrop, centered flex),
`.modal` (panel, padding, background matching the existing dark palette),
`.modal-buttons` (row, gap), `.modified-dot` (accent color, margin-left), `.file-group`
(margin-left auto optional — keep consistent with current transport layout).

- [ ] **Step 4: Validate in the browser**

Run: `python host/tools/dev_server.py` and open `http://127.0.0.1:8765/` in Chrome.
Check: modified dot visible (snapshot says modified), New/Open pop the confirm modal
(canned snapshot is dirty), Save posts `save_show`, console shows the posted commands.
For a headless check reuse the 3a approach: copy `dev_server.py` to the scratchpad,
cap the SSE loop to ~3 events so `--dump-dom` terminates, and run
`chrome --headless --dump-dom http://127.0.0.1:8765/` asserting the transport buttons
render.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui host/tools/dev_server.py
git commit -m "feat(ui): file cycle, modified indicator and store support for editing"
```

---

### Task 11: UI — inspector driven by descriptors

**Files:**
- Create: `host/data/ui/inspector.js`
- Modify: `host/data/ui/app.js` (render the inspector next to the cue list)
- Modify: `host/data/ui/strings.json`, `host/data/ui/styles.css`

**Interfaces:**
- Consumes: `st.descriptors` (Task 10), `edit_cue` / `pick_file` (Tasks 8–9, 14),
  playhead selection (`select` command, 3a).
- Produces: `Inspector({ st })` Preact component. Conventions:
  - The inspected cue is the active list's playhead cue (selection == playhead, 3a).
  - Commit per field on change/blur: build the FULL cue JSON from the store plus the
    one field patch, post `edit_cue`. The UI repaints when `show_edited` → resync
    returns, never optimistically.
  - Descriptor key `file` binds to `cue.target`; every other key binds to
    `cue.params[key]`.
  - Widgets by kind: `number`, `bool`, `string`, `enum`, `file` (path + Browse via
    `pick_file`), `bus` (select over `show.buses`). Unknown kind → read-only JSON
    (`<pre>`); the inspector never breaks on third-party types.
  - Inputs are uncontrolled (`defaultValue`) and keyed by `cue.id + key + storeValue`
    so typing survives progress repaints but external changes (undo) remount.

- [ ] **Step 1: Implement inspector.js**

```js
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

function findCue(cues, id) {
  for (const c of cues) {
    if (c.id === id) return c;
    const hit = findCue(c.children || [], id);
    if (hit) return hit;
  }
  return null;
}

function commit(cue, patch) {
  postCmd("edit_cue", { cue: { ...cue, ...patch } });
}
function commitParam(cue, key, value) {
  commit(cue, { params: { ...cue.params, [key]: value } });
}

// Uncontrolled input that survives repaints while typing but remounts when
// the store value changes underneath (undo, external edit).
function Field({ id, value, onCommit, type = "text", extra = {} }) {
  return html`<input key=${id + ":" + String(value)} type=${type}
    defaultValue=${value == null ? "" : value}
    min=${extra.min} max=${extra.max} step="any"
    onBlur=${(e) => onCommit(e.target.value)}
    onKeyDown=${(e) => { if (e.key === "Enter") e.target.blur(); }} />`;
}

function num(v, fallback) {
  const n = parseFloat(v);
  return Number.isFinite(n) ? n : fallback;
}

function BasicsTab({ cue }) {
  return html`<div class="insp-fields">
    <label>${S.f_number}<${Field} id=${cue.id + ":number"} value=${cue.number}
      onCommit=${(v) => commit(cue, { number: v })} /></label>
    <label>${S.f_name}<${Field} id=${cue.id + ":name"} value=${cue.name}
      onCommit=${(v) => commit(cue, { name: v })} /></label>
    <label>${S.f_notes}<${Field} id=${cue.id + ":notes"} value=${cue.notes}
      onCommit=${(v) => commit(cue, { notes: v })} /></label>
    <label>${S.f_color}<input type="color" key=${cue.id + ":color:" + cue.color}
      value=${"#" + (cue.color || 0).toString(16).padStart(6, "0")}
      onChange=${(e) => commit(cue, { color: parseInt(e.target.value.slice(1), 16) })} /></label>
    <label>${S.f_prewait}<${Field} id=${cue.id + ":pre"} type="number"
      value=${cue.pre_wait_ms} onCommit=${(v) => commit(cue, { pre_wait_ms: num(v, 0) })} /></label>
    <label>${S.f_duration}<${Field} id=${cue.id + ":dur"} type="number"
      value=${cue.duration_ms}
      onCommit=${(v) => {
        const patch = { ...cue };
        const n = parseFloat(v);
        if (Number.isFinite(n)) patch.duration_ms = n; else delete patch.duration_ms;
        postCmd("edit_cue", { cue: patch });
      }} /></label>
    <label>${S.f_postwait}<${Field} id=${cue.id + ":post"} type="number"
      value=${cue.post_wait_ms} onCommit=${(v) => commit(cue, { post_wait_ms: num(v, 0) })} /></label>
    <label>${S.f_next}<select value=${cue.next_action}
      onChange=${(e) => commit(cue, { next_action: e.target.value })}>
      ${["do_nothing", "trigger_after_postwait", "trigger_after_end",
         "select_after_postwait", "select_after_end"].map((v) =>
        html`<option value=${v}>${v.replaceAll("_", " ")}</option>`)}
    </select></label>
    <label>${S.f_retrigger}<select value=${cue.retrigger}
      onChange=${(e) => commit(cue, { retrigger: e.target.value })}>
      ${["restart", "new_instance", "ignore"].map((v) => html`<option value=${v}>${v}</option>`)}
    </select></label>
    <label>${S.f_armed}<input type="checkbox" checked=${cue.armed !== false}
      onChange=${(e) => commit(cue, { armed: e.target.checked })} /></label>
    ${cue.group_mode && cue.group_mode !== "none" ? html`<label>${S.f_group_mode}
      <select value=${cue.group_mode}
        onChange=${(e) => commit(cue, { group_mode: e.target.value })}>
        ${["timeline", "start_first_enter", "start_first_exit", "playlist"].map((v) =>
          html`<option value=${v}>${v.replaceAll("_", " ")}</option>`)}
      </select></label>` : null}
  </div>`;
}

function TypeField({ cue, prop, buses }) {
  const isTarget = prop.key === "file";           // convention: file -> cue.target
  const value = isTarget ? cue.target : (cue.params || {})[prop.key];
  const set = (v) => isTarget ? commit(cue, { target: v }) : commitParam(cue, prop.key, v);
  switch (prop.kind) {
    case "number":
      return html`<label>${prop.label}<${Field} id=${cue.id + ":" + prop.key} type="number"
        value=${value} extra=${prop.extra} onCommit=${(v) => set(num(v, value))} /></label>`;
    case "bool":
      return html`<label>${prop.label}<input type="checkbox" checked=${!!value}
        onChange=${(e) => set(e.target.checked)} /></label>`;
    case "string":
      return html`<label>${prop.label}<${Field} id=${cue.id + ":" + prop.key}
        value=${value} onCommit=${set} /></label>`;
    case "enum":
      return html`<label>${prop.label}<select value=${value || ""}
        onChange=${(e) => set(e.target.value)}>
        ${(prop.extra.values || []).map((v) => html`<option value=${v}>${v}</option>`)}
      </select></label>`;
    case "file":
      return html`<label>${prop.label}
        <span class="file-field">
          <${Field} id=${cue.id + ":" + prop.key} value=${value} onCommit=${set} />
          <button onClick=${async () => {
            const r = await postCmd("pick_file", { filters: prop.extra.filters || "" });
            if (r.ok && r.data && r.data.path) set(r.data.path);
          }}>${S.browse}</button>
        </span></label>`;
    case "bus":
      return html`<label>${prop.label}<select value=${value || "main"}
        onChange=${(e) => set(e.target.value)}>
        ${buses.map((b) => html`<option value=${b.id}>${b.name}</option>`)}
      </select></label>`;
    default:
      // Unknown kind (third-party cue-type): show, never break (spec 3b §C).
      return html`<label>${prop.label}<pre class="ro-json">${JSON.stringify(value, null, 1)}</pre></label>`;
  }
}

export function Inspector({ st }) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  const cue = list && findCue(list.cues, st.playheads[st.activeListId]);
  if (!cue) return html`<div class="inspector empty">${S.no_selection}</div>`;
  const desc = st.descriptors[cue.type];
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  return html`<div class="inspector">
    <div class="insp-header">${cue.number} · ${cue.name || cue.type}</div>
    <details open><summary>${S.tab_basics}</summary>
      <${BasicsTab} cue=${cue} /></details>
    ${!isGroup && desc ? html`<details open><summary>${cue.type}</summary>
      <div class="insp-fields">
        ${desc.properties.map((p) =>
          html`<${TypeField} cue=${cue} prop=${p} buses=${st.show.buses || []} />`)}
      </div></details>` : null}
  </div>`;
}
```

- [ ] **Step 2: Wire into app.js**

```js
import { Inspector, setStrings as setInspectorStrings } from "/inspector.js";
```

In `boot()` after `S = await loadStrings();` add `setInspectorStrings(S);`.
`App` becomes a two-column layout:

```js
function App({ st }) {
  return html`<div class="app">
    <${Transport} st=${st} />
    <div class="main-row">
      <${CueList} st=${st} />
      <${Inspector} st=${st} />
    </div>
    <${ConfirmModal} st=${st} />
  </div>`;
}
```

`strings.json` adds: `"tab_basics": "Cue"`, `"no_selection": "No cue selected"`,
`"browse": "Browse…"`, `"f_number": "Number"`, `"f_name": "Name"`, `"f_notes": "Notes"`,
`"f_color": "Color"`, `"f_prewait": "Pre-wait (ms)"`, `"f_duration": "Duration (ms)"`,
`"f_postwait": "Post-wait (ms)"`, `"f_next": "Next action"`,
`"f_retrigger": "Retrigger"`, `"f_armed": "Armed"`, `"f_group_mode": "Group mode"`.

Fade cues (type `"fade"`) have no registered descriptor: they render basics only
(their type params stay untouched); authoring fades from the UI is 3c (spec, Alcance).

`styles.css` adds: `.main-row` (flex row; cue list grows, inspector fixed ~320px,
own scroll), `.inspector`, `.insp-fields label` (grid/flex two columns), `.file-field`
(row), `.ro-json` (monospace, muted).

- [ ] **Step 3: Validate in the browser**

`python host/tools/dev_server.py` → select the audio cue (row click posts `select`; in
dev the snapshot pins the playhead to `c1`, enough to render). Check: basics populated,
audio tab shows file/bus/volume/play_count/rate/preserve_pitch, bus select lists
Main + FX, Browse posts `pick_file` and fills the canned path, edits post `edit_cue`
with the full cue JSON (see server console).

- [ ] **Step 4: Commit**

```bash
git add host/data/ui
git commit -m "feat(ui): descriptor-driven inspector with per-field commit"
```

---

### Task 12: UI — cue-list toolbar, undo/redo, bus panel

**Files:**
- Modify: `host/data/ui/app.js`
- Create: `host/data/ui/buses.js`
- Modify: `host/data/ui/strings.json`, `host/data/ui/styles.css`

**Interfaces:**
- Consumes: Tasks 8–10 commands (`add_cue`, `remove_cue`, `move_cue`, `renumber`,
  `undo`, `redo`, `add_bus`, `edit_bus`, `remove_bus`, `set_bus_level`),
  `st.busLevels`, `st.undoLabel`/`st.redoLabel`, `st.descriptors`.
- Produces: toolbar above the cue list; keyboard shortcuts; `BusPanel({ st })`.

- [ ] **Step 1: Location helpers + toolbar in app.js**

Helpers (top-level in `app.js`):

```js
// Locate a cue in the show tree: returns { listId, parentId, index, siblings }.
function locate(show, id) {
  for (const l of show.lists) {
    const walk = (cues, parentId) => {
      for (let i = 0; i < cues.length; i++) {
        if (cues[i].id === id) return { listId: l.id, parentId, index: i, siblings: cues };
        const hit = walk(cues[i].children || [], cues[i].id);
        if (hit) return hit;
      }
      return null;
    };
    const hit = walk(l.cues, "");
    if (hit) return hit;
  }
  return null;
}

function moveTo(id, listId, parentId, index) {
  postCmd("move_cue", { cue_id: id, location: { list_id: listId, parent_id: parentId, index } });
}

// Shared by the toolbar button and the Delete key: a playing cue asks first.
function deleteCue(st, id) {
  if (st.live[id]) {
    store.setConfirm({ message: S.confirm_delete_playing, saveButton: false,
                       action: () => postCmd("remove_cue", { cue_id: id }) });
  } else {
    postCmd("remove_cue", { cue_id: id });
  }
}
```

Toolbar component:

```js
function Toolbar({ st }) {
  const cueId = st.playheads[st.activeListId];
  const loc = cueId && st.show ? locate(st.show, cueId) : null;
  const cue = loc ? loc.siblings[loc.index] : null;
  const types = Object.keys(st.descriptors);
  const groupModes = ["timeline", "start_first_enter", "start_first_exit", "playlist"];
  const add = (type, mode) => {
    const location = loc
      ? { list_id: loc.listId, parent_id: loc.parentId, index: loc.index + 1 }
      : undefined;
    postCmd("add_cue", { type, ...(mode ? { mode } : {}), ...(location ? { location } : {}) });
  };
  const del = () => cue && deleteCue(st, cue.id);
  const up = () => loc && loc.index > 0 &&
      moveTo(cue.id, loc.listId, loc.parentId, loc.index - 1);
  const down = () => loc && loc.index < loc.siblings.length - 1 &&
      moveTo(cue.id, loc.listId, loc.parentId, loc.index + 1);
  const indent = () => {   // into the previous sibling when it is a group
    if (!loc || loc.index === 0) return;
    const prev = loc.siblings[loc.index - 1];
    if (prev.group_mode && prev.group_mode !== "none")
      moveTo(cue.id, loc.listId, prev.id, (prev.children || []).length);
  };
  const outdent = () => {  // after its parent, one level up
    if (!loc || !loc.parentId) return;
    const parentLoc = locate(st.show, loc.parentId);
    if (parentLoc) moveTo(cue.id, parentLoc.listId, parentLoc.parentId, parentLoc.index + 1);
  };
  return html`<div class="toolbar">
    <select class="add-select" value="" onChange=${(e) => {
        const v = e.target.value; e.target.value = "";
        if (!v) return;
        if (v.startsWith("group:")) add("group", v.slice(6)); else add(v);
      }}>
      <option value="" disabled selected>${S.add_cue}</option>
      ${types.map((t) => html`<option value=${t}>${t}</option>`)}
      ${groupModes.map((m) => html`<option value=${"group:" + m}>group · ${m.replaceAll("_", " ")}</option>`)}
    </select>
    <button onClick=${del} disabled=${!cue}>${S.delete_cue}</button>
    <button onClick=${up} disabled=${!cue}>↑</button>
    <button onClick=${down} disabled=${!cue}>↓</button>
    <button onClick=${indent} disabled=${!cue} title=${S.indent}>→</button>
    <button onClick=${outdent} disabled=${!cue} title=${S.outdent}>←</button>
    <button onClick=${() => setRenumberOpen(true)}>${S.renumber}</button>
    <span class="spacer"></span>
    <button title=${st.undoLabel || ""} disabled=${!st.undoLabel}
      onClick=${() => postCmd("undo")}>${S.undo}</button>
    <button title=${st.redoLabel || ""} disabled=${!st.redoLabel}
      onClick=${() => postCmd("redo")}>${S.redo}</button>
  </div>`;
}
```

Renumber dialog state is UI-only, module-level in `app.js`:

```js
const uiState = { renumberOpen: false };
function setRenumberOpen(v) { uiState.renumberOpen = v; draw(store.getState()); }


function RenumberModal() {
  if (!uiState.renumberOpen) return null;
  let start = 1, step = 1;
  return html`<div class="modal-backdrop"><div class="modal">
    <p>${S.renumber}</p>
    <label>${S.renumber_start}<input type="number" defaultValue="1"
      onChange=${(e) => (start = parseInt(e.target.value, 10) || 1)} /></label>
    <label>${S.renumber_step}<input type="number" defaultValue="1"
      onChange=${(e) => (step = parseInt(e.target.value, 10) || 1)} /></label>
    <div class="modal-buttons">
      <button onClick=${() => { setRenumberOpen(false); postCmd("renumber", { start, step }); }}>OK</button>
      <button onClick=${() => setRenumberOpen(false)}>${S.cancel}</button>
    </div>
  </div></div>`;
}
```

Keyboard shortcuts — extend the existing `keydown` listener, guarding text inputs:

```js
document.addEventListener("keydown", (e) => {
  const tag = (e.target.tagName || "").toLowerCase();
  if (tag === "input" || tag === "textarea" || tag === "select") return;
  if (e.repeat) return;
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyZ") {
    e.preventDefault();
    postCmd(e.shiftKey ? "redo" : "undo");
    return;
  }
  if (e.code === "Delete") {
    const st = store.getState();
    const id = st.playheads[st.activeListId];
    if (id) deleteCue(st, id);   // same confirm-if-playing path as the toolbar
    return;
  }
  ...  // existing Space / Escape / arrows
});
```

- [ ] **Step 2: Bus panel (buses.js)**

```js
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const throttled = new Map();   // bus_id -> timeout; trailing-edge fader posts
function postLevel(busId, volume) {
  clearTimeout(throttled.get(busId));
  throttled.set(busId, setTimeout(
    () => postCmd("set_bus_level", { bus_id: busId, volume }), 80));
}

function toDb(v) { return v <= 0 ? "-inf" : (20 * Math.log10(v)).toFixed(1) + " dB"; }

// Fader mapping: cubic, matching the OBS mixer's default (position^3 = linear
// volume), so the fader POSITION coincides on both surfaces, not just the value.
function volToPos(v) { return Math.cbrt(Math.max(0, v)); }
function posToVol(p) { return p * p * p; }

const MONITORING = ["none", "monitor_only", "monitor_and_output"];

function BusRow({ bus, live }) {
  const volume = live ? live.volume : bus.volume;
  const mute = live ? live.mute : bus.mute;
  const routing = bus.routing || {};
  const tracks = routing.tracks == null ? 0x3F : routing.tracks;
  const editRouting = (patch) =>
    postCmd("edit_bus", { bus: { id: bus.id, name: bus.name,
                                 routing: { ...routing, ...patch } } });
  return html`<div class="bus-row">
    <input class="bus-name" key=${bus.id + ":" + bus.name} defaultValue=${bus.name}
      onBlur=${(e) => e.target.value !== bus.name &&
        postCmd("edit_bus", { bus: { id: bus.id, name: e.target.value, routing } })} />
    <input type="range" min="0" max="1" step="0.005" value=${volToPos(volume)}
      onInput=${(e) => postLevel(bus.id, posToVol(parseFloat(e.target.value)))} />
    <span class="bus-db">${toDb(volume)}</span>
    <button class=${mute ? "mute on" : "mute"}
      onClick=${() => postCmd("set_bus_level", { bus_id: bus.id, mute: !mute })}>M</button>
    <span class="bus-tracks">
      ${[0, 1, 2, 3, 4, 5].map((i) => html`<label class="track">
        <input type="checkbox" checked=${(tracks & (1 << i)) !== 0}
          onChange=${(e) => editRouting({ tracks: e.target.checked
            ? tracks | (1 << i) : tracks & ~(1 << i) })} />${i + 1}</label>`)}
    </span>
    <select value=${routing.monitoring || "none"}
      onChange=${(e) => editRouting({ monitoring: e.target.value })}>
      ${MONITORING.map((m) => html`<option value=${m}>${m.replaceAll("_", " ")}</option>`)}
    </select>
    ${bus.id !== "main" ? html`<button
      onClick=${() => postCmd("remove_bus", { bus_id: bus.id })}>✕</button>` : null}
  </div>`;
}

export function BusPanel({ st }) {
  if (!st.show) return null;
  return html`<div class="bus-panel">
    <div class="bus-panel-header">${S.buses}
      <button onClick=${() => postCmd("add_bus", { name: "Bus" })}>${S.add_bus}</button>
    </div>
    ${(st.show.buses || []).map((b) =>
      html`<${BusRow} bus=${b} live=${st.busLevels[b.id]} />`)}
  </div>`;
}
```

Wire into `app.js` (`import { BusPanel, setStrings as setBusStrings } from "/buses.js";`,
call `setBusStrings(S)` in boot, render `<${BusPanel} st=${st} />` under the main row)
and render `<${Toolbar} st=${st} />` inside `CueList` above the table (also render it in
the empty-list branch so Add works on an empty show). `RenumberModal` renders next to
`ConfirmModal` in `App`.

`strings.json` adds: `"add_cue": "Add…"`, `"delete_cue": "Delete"`,
`"renumber": "Renumber"`, `"renumber_start": "Start"`, `"renumber_step": "Step"`,
`"undo": "Undo"`, `"redo": "Redo"`, `"indent": "Into group"`,
`"outdent": "Out of group"`, `"buses": "Buses"`, `"add_bus": "Add bus"`,
`"confirm_delete_playing": "The cue is playing. Delete it?"`.

`styles.css` adds: `.toolbar` (flex row, gap, border-bottom), `.spacer`
(`flex:1`), `.bus-panel` (border-top, padding), `.bus-row` (flex row, centered,
gap), `.bus-name` (narrow input), `.bus-db` (fixed width, monospace),
`.mute.on` (accent background), `.track` (inline, small font).

- [ ] **Step 3: Validate in the browser**

Dev server: toolbar renders, Add posts `add_cue` with location after the playhead,
Delete confirms, Up/Down post `move_cue`, Renumber modal posts start/step, Ctrl+Z posts
`undo` (button tooltips show the canned labels), bus panel shows Main + FX with fader,
dB, mute, 6 track checkboxes and monitoring; dragging the fader posts throttled
`set_bus_level`; track toggles post `edit_bus` with the new mask.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui
git commit -m "feat(ui): cue-list toolbar, undo/redo shortcuts and bus panel"
```

---

### Task 13: `RealObsBackend` — spectra_bus source + mixer (libobs; no unit tests, compile-gated)

**Files:**
- Modify: `host/src/real_obs_backend.h`
- Modify: `host/src/real_obs_backend.cpp`

**Interfaces:**
- Consumes: bus seam (Task 5), PoC-validated mechanism (`poc/src/plugin-main.cpp:75-198`).
- Produces: libobs implementation of the 11 new virtuals plus
  `void register_bus_source();` (free function, called from `obs_module_load`,
  Task 14).
- Mechanism decisions (spec left "clock member vs own pump" to the plan):
  - **Own pump thread.** The PoC used member A as the mix clock; that stalls every
    other member when the clock member pauses. One backend-owned thread ticking every
    10 ms drains each member's ring buffer into a wall-clock-sized block and pushes it
    with `obs_source_output_audio`. If the smoke test reveals artifacts, the fallback
    is the PoC's clock-member scheme (this is the only unvalidated delta vs the PoC).
  - Member gain = the private member source's own volume
    (`obs_source_set_volume` / read back with `obs_source_get_volume` inside the
    capture callback) — exactly the PoC's pattern.
  - Native level mirror: `signal_handler_connect` on the bus source's `"volume"` and
    `"mute"` signals; both handlers read current volume+mute and invoke `on_level`
    (fires on the caller's thread — synchronously for programmatic writes, which is
    what `BusManager`'s suppression flag relies on).
  - Members stay as created by `create_media_source` (public + hidden, no channel →
    not in the mixer). If the smoke test shows them in the mixer anyway, switch
    `create_media_source` to `obs_source_create_private` (PoC-validated) — one line.

- [ ] **Step 1: Header additions**

`host/src/real_obs_backend.h`:

```cpp
// This header is plugin-only (never in the test target), so unlike the seam it
// MAY include libobs directly — the bus mix needs obs_source_t, audio_data,
// calldata_t and MAX_AUDIO_CHANNELS for real:
#include <obs.h>
#include <media-io/audio-io.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
...
// Registers the "spectra_bus" source type (OBS_SOURCE_AUDIO input). Call once
// from obs_module_load, before any bus is created.
void register_bus_source();

class RealObsBackend : public ObsBackend {
public:
    ~RealObsBackend() override;
    ...existing overrides...
    SourceHandle create_bus(const std::string& name,
                            std::function<void(float, bool)> on_level) override;
    void destroy_bus(SourceHandle) override;
    void attach_to_bus(SourceHandle bus, SourceHandle member) override;
    void detach_from_bus(SourceHandle bus, SourceHandle member) override;
    void set_member_gain(SourceHandle member, float gain) override;
    float bus_volume(SourceHandle) override;
    void set_bus_volume(SourceHandle, float) override;
    bool bus_mute(SourceHandle) override;
    void set_bus_mute(SourceHandle, bool) override;
    std::uint32_t audio_mixers(SourceHandle) override;
    MonitoringType monitoring(SourceHandle) override;
    void set_source_name(SourceHandle, const std::string&) override;

private:
    struct Member {
        obs_source* source{nullptr};
        std::deque<float> ring[MAX_AUDIO_CHANNELS];   // gain applied at capture
    };
    struct BusState {
        obs_source* source{nullptr};
        std::function<void(float, bool)> on_level;
        std::vector<std::unique_ptr<Member>> members;
    };
    struct CaptureCtx { RealObsBackend* self; BusState* bus; Member* member; };

    static void on_member_audio(void* param, obs_source_t* source,
                                const struct audio_data* audio, bool muted);
    static void on_bus_volume(void* data, calldata_t* cd);
    static void on_bus_mute(void* data, calldata_t* cd);
    void pump_loop();
    void start_pump_if_needed();
    void stop_pump_if_idle();
    BusState* bus_state(SourceHandle h);

    std::mutex bus_mx_;                 // guards buses_/members/rings (audio threads)
    std::map<obs_source*, std::unique_ptr<BusState>> buses_;
    std::map<obs_source*, std::unique_ptr<CaptureCtx>> capture_ctx_;   // member -> ctx
    std::thread pump_;
    std::atomic<bool> pump_running_{false};
    std::size_t mix_channels_{2};
    std::uint32_t mix_rate_{48000};
};
```

- [ ] **Step 2: Implementation**

`host/src/real_obs_backend.cpp` — add (adapting the PoC blocks; includes:
`<obs-module.h>` already present, plus `<util/platform.h>` for `os_gettime_ns`,
`<media-io/audio-io.h>`, `<chrono>`):

```cpp
namespace {
const char* bus_get_name(void*) { return "Spectra Bus"; }
void* bus_create(obs_data_t*, obs_source_t*) { return bzalloc(1); }
void bus_destroy(void* data) { bfree(data); }
struct obs_source_info g_bus_info;
}  // namespace

void register_bus_source() {
    g_bus_info.id = "spectra_bus";
    g_bus_info.type = OBS_SOURCE_TYPE_INPUT;
    g_bus_info.output_flags = OBS_SOURCE_AUDIO;
    g_bus_info.get_name = bus_get_name;
    g_bus_info.create = bus_create;
    g_bus_info.destroy = bus_destroy;
    obs_register_source(&g_bus_info);
}

RealObsBackend::~RealObsBackend() {
    pump_running_ = false;
    if (pump_.joinable()) pump_.join();
}

RealObsBackend::BusState* RealObsBackend::bus_state(SourceHandle h) {
    auto it = buses_.find(static_cast<obs_source*>(h.ptr));
    return it == buses_.end() ? nullptr : it->second.get();
}

void RealObsBackend::on_bus_volume(void* data, calldata_t* cd) {
    auto* bus = static_cast<BusState*>(data);
    (void)cd;
    if (bus->on_level)
        bus->on_level(obs_source_get_volume(bus->source),
                      obs_source_muted(bus->source));
}

void RealObsBackend::on_bus_mute(void* data, calldata_t* cd) { on_bus_volume(data, cd); }

SourceHandle RealObsBackend::create_bus(const std::string& name,
                                        std::function<void(float, bool)> on_level) {
    struct obs_audio_info oai;
    if (obs_get_audio_info(&oai)) {
        mix_rate_ = oai.samples_per_sec;
        mix_channels_ = get_audio_channels(oai.speakers);
    }
    obs_source_t* src = obs_source_create("spectra_bus", name.c_str(), nullptr, nullptr);
    if (!src) return SourceHandle{};
    auto bus = std::make_unique<BusState>();
    bus->source = src;
    bus->on_level = std::move(on_level);
    signal_handler_t* sh = obs_source_get_signal_handler(src);
    signal_handler_connect(sh, "volume", on_bus_volume, bus.get());
    signal_handler_connect(sh, "mute", on_bus_mute, bus.get());
    SourceHandle h{src};
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        buses_[src] = std::move(bus);
    }
    start_pump_if_needed();
    return h;
}

// LOCK ORDER RULE: never call into libobs while holding bus_mx_. The capture
// callback runs under libobs' internal audio_cb_mutex and takes bus_mx_; a
// libobs call under bus_mx_ that also takes audio_cb_mutex (add/remove capture
// callback) would deadlock the engine thread against the audio thread. So:
// mutate the maps under bus_mx_, do libobs calls outside it, and keep the
// extracted Member/CaptureCtx alive (locals) until the callback is removed.

void RealObsBackend::destroy_bus(SourceHandle h) {
    auto* src = static_cast<obs_source*>(h.ptr);
    if (!src) return;
    std::unique_ptr<BusState> bus;
    std::vector<std::unique_ptr<CaptureCtx>> ctxs;   // keep alive past the removals
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        auto it = buses_.find(src);
        if (it == buses_.end()) return;
        bus = std::move(it->second);
        buses_.erase(it);
        for (auto& m : bus->members) {
            auto cit = capture_ctx_.find(m->source);
            if (cit != capture_ctx_.end()) {
                ctxs.push_back(std::move(cit->second));
                capture_ctx_.erase(cit);
            }
        }
    }
    // Members still hanging (instances should have detached already).
    for (auto& ctx : ctxs) {
        obs_source_remove_audio_capture_callback(ctx->member->source, on_member_audio,
                                                 ctx.get());
        obs_source_remove_active_child(src, ctx->member->source);
    }
    signal_handler_t* sh = obs_source_get_signal_handler(src);
    signal_handler_disconnect(sh, "volume", on_bus_volume, bus.get());
    signal_handler_disconnect(sh, "mute", on_bus_mute, bus.get());
    obs_source_release(src);
    stop_pump_if_idle();
}

void RealObsBackend::attach_to_bus(SourceHandle bus_h, SourceHandle member_h) {
    auto* bus_src = static_cast<obs_source*>(bus_h.ptr);
    auto* member = static_cast<obs_source*>(member_h.ptr);
    if (!bus_src || !member) return;
    auto m = std::make_unique<Member>();
    m->source = member;
    auto ctx = std::make_unique<CaptureCtx>();
    CaptureCtx* ctx_raw = ctx.get();
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        auto it = buses_.find(bus_src);
        if (it == buses_.end()) return;
        *ctx = {this, it->second.get(), m.get()};
        it->second->members.push_back(std::move(m));
        capture_ctx_[member] = std::move(ctx);
    }
    // Active child so the media decodes; capture feeds the mix; direct path
    // silenced — the member's audio reaches OBS only through the bus.
    obs_source_add_active_child(bus_src, member);
    obs_source_add_audio_capture_callback(member, on_member_audio, ctx_raw);
    obs_source_set_audio_mixers(member, 0);
    obs_source_set_monitoring_type(member, OBS_MONITORING_TYPE_NONE);
}

void RealObsBackend::detach_from_bus(SourceHandle bus_h, SourceHandle member_h) {
    auto* bus_src = static_cast<obs_source*>(bus_h.ptr);
    auto* member = static_cast<obs_source*>(member_h.ptr);
    if (!bus_src || !member) return;
    std::unique_ptr<CaptureCtx> ctx;   // stays alive until the callback is removed
    std::unique_ptr<Member> m;
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        auto cit = capture_ctx_.find(member);
        if (cit != capture_ctx_.end()) {
            ctx = std::move(cit->second);
            capture_ctx_.erase(cit);
        }
        auto it = buses_.find(bus_src);
        if (it != buses_.end()) {
            auto& ms = it->second->members;
            for (auto mit = ms.begin(); mit != ms.end(); ++mit) {
                if ((*mit)->source == member) {
                    m = std::move(*mit);
                    ms.erase(mit);
                    break;
                }
            }
        }
    }
    if (ctx) obs_source_remove_audio_capture_callback(member, on_member_audio, ctx.get());
    obs_source_remove_active_child(bus_src, member);
}

void RealObsBackend::set_member_gain(SourceHandle member, float gain) {
    if (member) obs_source_set_volume(static_cast<obs_source*>(member.ptr), gain);
}

float RealObsBackend::bus_volume(SourceHandle h) {
    return h ? obs_source_get_volume(static_cast<obs_source*>(h.ptr)) : 0.f;
}
void RealObsBackend::set_bus_volume(SourceHandle h, float v) {
    if (h) obs_source_set_volume(static_cast<obs_source*>(h.ptr), v);
}
bool RealObsBackend::bus_mute(SourceHandle h) {
    return h && obs_source_muted(static_cast<obs_source*>(h.ptr));
}
void RealObsBackend::set_bus_mute(SourceHandle h, bool m) {
    if (h) obs_source_set_muted(static_cast<obs_source*>(h.ptr), m);
}
std::uint32_t RealObsBackend::audio_mixers(SourceHandle h) {
    return h ? obs_source_get_audio_mixers(static_cast<obs_source*>(h.ptr)) : 0;
}
MonitoringType RealObsBackend::monitoring(SourceHandle h) {
    if (!h) return MonitoringType::none;
    switch (obs_source_get_monitoring_type(static_cast<obs_source*>(h.ptr))) {
    case OBS_MONITORING_TYPE_MONITOR_ONLY: return MonitoringType::monitor_only;
    case OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT: return MonitoringType::monitor_and_output;
    default: return MonitoringType::none;
    }
}
void RealObsBackend::set_source_name(SourceHandle h, const std::string& n) {
    if (h) obs_source_set_name(static_cast<obs_source*>(h.ptr), n.c_str());
}

// Capture thread: buffer this member's samples with its gain applied.
// The pump thread drains the rings on a wall clock.
void RealObsBackend::on_member_audio(void* param, obs_source_t* source,
                                     const struct audio_data* audio, bool muted) {
    auto* ctx = static_cast<CaptureCtx*>(param);
    if (!audio->frames) return;
    float gain = muted ? 0.0f : obs_source_get_volume(source);
    std::lock_guard<std::mutex> lk(ctx->self->bus_mx_);
    for (std::size_t ch = 0; ch < ctx->self->mix_channels_; ++ch) {
        const float* in = reinterpret_cast<const float*>(audio->data[ch]);
        if (!in) continue;
        auto& ring = ctx->member->ring[ch];
        for (std::uint32_t i = 0; i < audio->frames; ++i)
            ring.push_back(in[i] * gain);
        while (ring.size() > ctx->self->mix_rate_)   // cap ~1 s
            ring.pop_front();
    }
}

void RealObsBackend::start_pump_if_needed() {
    if (pump_running_.exchange(true)) return;
    if (pump_.joinable()) pump_.join();
    pump_ = std::thread([this] { pump_loop(); });
}

void RealObsBackend::stop_pump_if_idle() {
    std::size_t count;
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        count = buses_.size();
    }
    if (count == 0) {
        pump_running_ = false;
        if (pump_.joinable()) pump_.join();
    }
}

void RealObsBackend::pump_loop() {
    using namespace std::chrono;
    auto last = steady_clock::now();
    std::vector<float> mix[MAX_AUDIO_CHANNELS];
    while (pump_running_) {
        std::this_thread::sleep_for(milliseconds(10));
        auto now = steady_clock::now();
        auto elapsed = duration_cast<microseconds>(now - last).count();
        last = now;
        if (elapsed > 100000) elapsed = 100000;   // cap a stalled tick at 100 ms
        std::uint32_t frames =
            static_cast<std::uint32_t>((static_cast<std::uint64_t>(elapsed) * mix_rate_) / 1000000);
        if (frames == 0) continue;
        std::lock_guard<std::mutex> lk(bus_mx_);
        for (auto& [src, bus] : buses_) {
            if (bus->members.empty()) continue;
            for (std::size_t ch = 0; ch < mix_channels_; ++ch)
                mix[ch].assign(frames, 0.0f);
            for (auto& m : bus->members) {
                for (std::size_t ch = 0; ch < mix_channels_; ++ch) {
                    auto& ring = m->ring[ch];
                    std::size_t n = std::min<std::size_t>(frames, ring.size());
                    for (std::size_t i = 0; i < n; ++i) {
                        mix[ch][i] += ring.front();
                        ring.pop_front();
                    }
                }
            }
            struct obs_source_audio out = {};
            for (std::size_t ch = 0; ch < mix_channels_; ++ch)
                out.data[ch] = reinterpret_cast<const std::uint8_t*>(mix[ch].data());
            out.frames = frames;
            out.format = AUDIO_FORMAT_FLOAT_PLANAR;
            out.samples_per_sec = mix_rate_;
            out.speakers = static_cast<enum speaker_layout>(mix_channels_);
            out.timestamp = os_gettime_ns();
            obs_source_output_audio(src, &out);
        }
    }
}
```

- [ ] **Step 3: Compile gate**

The plugin target does not build until Task 14 rewires `plugin_main.cpp` (ctor changes
from Task 7). Gate this task on the host TEST suite staying green
(`cmake --build host/build --config Debug` + run) and a syntax pass of the new code by
eye; the full plugin compile is Task 14's step. If preferred, compile just this pair by
temporarily commenting the `plugin_main.cpp` entry in the `spectra-obs` source list —
do NOT commit that change.

- [ ] **Step 4: Commit**

```bash
git add host/src/real_obs_backend.h host/src/real_obs_backend.cpp
git commit -m "feat(host): spectra_bus source with capture mix and pump thread (libobs)"
```

---

### Task 14: Plugin wiring — settings, autosave, dialogs, descriptors route

**Files:**
- Modify: `host/src/plugin_main.cpp`
- Modify: `host/src/bridge_server.h`
- Modify: `host/src/bridge_server.cpp`

**Interfaces:**
- Consumes: everything above.
- Produces: the plugin binary. `BridgeServer` ctor becomes
  `BridgeServer(spectra::EngineThread& engine, spectra::EventBus& bus, spectra::CueTypeRegistry& registry, SessionState* session, BusManager* buses, QObject* parent = nullptr)`.

- [ ] **Step 1: BridgeServer transport flows**

`bridge_server.h`: add members `spectra::CueTypeRegistry& registry_;
SessionState* session_; BusManager* buses_;` (+ includes of
`spectra_host/bridge_commands.h` — already there — and forward decl of `BusManager` via
`spectra_host/bus_manager.h` include before Qt), private methods
`void begin_save_show(QPointer<QTcpSocket> sock, const nlohmann::json& body);`
`void begin_pick_file(QPointer<QTcpSocket> sock, const nlohmann::json& body);`
and a small helper `void respond(QPointer<QTcpSocket> sock, const CommandResult& r);`.

`bridge_server.cpp`:

1. Every `engine_.post` that runs `apply_command` builds the context:

```cpp
        engine_.post([this, guard, body](spectra::Engine& e) {
            BridgeContext ctx{e, buses_, session_};
            CommandResult r = apply_command(ctx, body);
            ...unchanged marshal back...
        });
```

   and the snapshot route's post becomes
   `nlohmann::json snap = snapshot_json(e, session_, buses_);` (still on the engine
   thread — `live_levels()` reads the backend there).

2. `handle()`'s `api_cmd` branch intercepts three transport-only commands before
   posting:

```cpp
        const std::string cmd = body.value("cmd", std::string());
        if (cmd == "open_show") { begin_open_show(QPointer<QTcpSocket>(sock), body); return; }
        if (cmd == "save_show") { begin_save_show(QPointer<QTcpSocket>(sock), body); return; }
        if (cmd == "pick_file") { begin_pick_file(QPointer<QTcpSocket>(sock), body); return; }
```

3. `begin_open_show` grows the recovery dialog and the guards:

```cpp
void BridgeServer::begin_open_show(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    std::string path = body.value("path", std::string());
    bool force = body.value("force", false);
    QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
    if (path.empty()) {
        QString sel = QFileDialog::getOpenFileName(main, "Open show", QString(),
                                                   "Spectra shows (*.spectra)");
        if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }
        path = sel.toStdString();
    }
    bool from_autosave = false;
    if (spectra::has_newer_autosave(path)) {
        // Recovery (design §3): a newer autosave exists; offer to restore it.
        auto btn = QMessageBox::question(
            main, "Spectra", "A newer autosave of this show exists. Restore it?",
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (btn == QMessageBox::Cancel) { respond(sock, {false, "cancelled"}); return; }
        from_autosave = btn == QMessageBox::Yes;
    }
    engine_.post([this, sock, path, force, from_autosave](spectra::Engine& e) {
        BridgeContext ctx{e, buses_, session_};
        CommandResult r = open_show_on_engine(ctx, path, force, from_autosave);
        QMetaObject::invokeMethod(this, [this, sock, r] { respond(sock, r); },
                                  Qt::QueuedConnection);
    });
}
```

4. `begin_save_show` — Save / Save As / need_path loop:

```cpp
void BridgeServer::begin_save_show(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    bool save_as = body.value("save_as", false);
    std::optional<std::filesystem::path> path;
    if (body.contains("path")) path = std::filesystem::path(body["path"].get<std::string>());
    if (save_as && !path) {
        QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
        QString sel = QFileDialog::getSaveFileName(main, "Save show", QString(),
                                                   "Spectra shows (*.spectra)");
        if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }
        path = std::filesystem::path(sel.toStdString());
    }
    engine_.post([this, sock, path](spectra::Engine& e) {
        BridgeContext ctx{e, buses_, session_};
        CommandResult r = save_show_on_engine(ctx, path);
        QMetaObject::invokeMethod(this, [this, sock, r] {
            if (!r.ok && r.error == "need_path") {
                // Plain Save on a never-saved show: fall through to Save As once.
                nlohmann::json again = {{"cmd", "save_show"}, {"save_as", true}};
                begin_save_show(sock, again);
                return;
            }
            respond(sock, r);
        }, Qt::QueuedConnection);
    });
}
```

5. `begin_pick_file` — file dialog for the inspector's `file` kind:

```cpp
void BridgeServer::begin_pick_file(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    std::string filters = body.value("filters", std::string());
    QString qf = filters.empty() ? "All files (*.*)"
                                 : QString::fromStdString("Files (" + filters + ")");
    QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
    QString sel = QFileDialog::getOpenFileName(main, "Choose file", QString(), qf);
    if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }
    CommandResult r{true, {}};
    r.data = {{"path", sel.toStdString()}};
    respond(sock, r);
}
```

6. `respond` centralizes the 3a write-and-close pattern:

```cpp
void BridgeServer::respond(QPointer<QTcpSocket> sock, const CommandResult& r) {
    if (!r.ok)
        obs_log(LOG_WARNING, "spectra: cmd failed: %s", r.error.c_str());
    if (!sock) return;
    sock->write(QByteArray::fromStdString(
        http_response(200, "application/json", result_json(r).dump())));
    sock->disconnectFromHost();
}
```

7. `handle()` gains the descriptors route (registry immutable after startup → serve on
   the Qt thread):

```cpp
    case Route::api_descriptors:
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", descriptors_json(registry_).dump())));
        sock->disconnectFromHost();
        return;
```

(include `<spectra_host/bridge_snapshot.h>` already present; add `<QMessageBox>`.)

- [ ] **Step 2: plugin_main wiring**

`host/src/plugin_main.cpp`:

- Globals: `std::unique_ptr<BusManager> g_buses; SessionState g_session;
  QTimer* g_autosave_timer = nullptr; AppSettings g_settings;`
  (include `<spectra_host/bus_manager.h>`, `<spectra_host/bridge_commands.h>`,
  `<QTimer>`, `<util/platform.h>`, `<fstream>`).
- `obs_module_load` registers the bus source:

```cpp
bool obs_module_load(void) {
    register_bus_source();   // before any bus source can be created
    obs_log(LOG_INFO, "spectra host loaded (version %s)", PLUGIN_VERSION);
    return true;
}
```

- `obs_module_post_load` — settings from the config dir (file absent → write defaults,
  self-documenting):

```cpp
    char* cfg = obs_module_config_path("settings.json");
    std::filesystem::path cfg_path = cfg ? cfg : "";
    if (cfg) bfree(cfg);
    if (!cfg_path.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(cfg_path.parent_path(), ec);
        std::ifstream in(cfg_path);
        if (in) {
            nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
            if (!j.is_discarded()) g_settings = app_settings_from_json(j);
            else obs_log(LOG_WARNING, "spectra: settings.json invalid, using defaults");
        } else {
            std::ofstream out(cfg_path);
            out << app_settings_to_json(g_settings).dump(2);
            obs_log(LOG_INFO, "spectra: wrote default settings to %s",
                    cfg_path.string().c_str());
        }
    }
    g_pool = std::make_unique<ChannelPool>(g_settings.pool_lo, g_settings.pool_hi);
    g_buses = std::make_unique<BusManager>(g_backend, *g_pool, g_bus,
                                           g_settings.default_monitoring);
    g_buses->set_warn([](const std::string& w) {
        obs_log(LOG_WARNING, "spectra: %s", w.c_str());
    });
    g_registry.register_type(std::make_shared<AudioCueType>(g_backend, *g_buses));
    g_registry.register_type(
        std::make_shared<VideoCueType>(g_backend, *g_pool, *g_buses));
    g_registry.register_type(std::make_shared<ImageCueType>(g_backend, *g_pool));
    g_engine = std::make_unique<EngineThread>(g_registry, g_bus);
    g_buses->set_poster([](std::function<void(Engine&)> fn) {
        if (g_engine) g_engine->post(std::move(fn));
    });
    {
        Ms fade = g_settings.panic_fade;
        g_engine->post([fade](Engine& e) { e.set_panic_fade(fade); });
    }
```

- Bridge construction gets the new arguments:

```cpp
    g_bridge = new spectra::host::BridgeServer(*g_engine, g_bus, g_registry,
                                               &g_session, g_buses.get());
```

- Autosave timer (Qt thread), after the bridge:

```cpp
    g_autosave_timer = new QTimer();
    g_autosave_timer->setInterval(static_cast<int>(g_settings.autosave_interval.count()));
    QObject::connect(g_autosave_timer, &QTimer::timeout, [] {
        if (!g_engine) return;
        g_engine->post([](Engine& e) {
            BridgeContext ctx{e, g_buses.get(), &g_session};
            autosave_on_engine(ctx);
        });
    });
    g_autosave_timer->start();
```

- `obs_module_unload` order (timer first, buses after the engine joins):

```cpp
    if (g_autosave_timer) { g_autosave_timer->stop(); delete g_autosave_timer; g_autosave_timer = nullptr; }
    ...hotkeys as today...
    if (g_bridge) g_bridge->shutdown();
    if (g_engine) g_engine.reset();     // join; in-flight posts see live bridge + buses
    if (g_bridge) { delete g_bridge; g_bridge = nullptr; }
    g_buses.reset();                    // destroys remaining source-buses
    g_pool.reset();
```

- [ ] **Step 3: Build the plugin**

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

(configure first per state.md's Build section if `host/build-plugin` is missing).
Expected: builds clean. Also re-run both test suites (they must still pass).

- [ ] **Step 4: Commit**

```bash
git add host/src/plugin_main.cpp host/src/bridge_server.h host/src/bridge_server.cpp
git commit -m "feat(plugin): settings from config dir, autosave, save/pick dialogs, bus wiring"
```

---

### Task 15: Smoke test in OBS

**Files:**
- Create: `docs/archive/smoke-test-editing-buses.md`
- Possibly touched by findings: any.

**Interfaces:** consumes the installed plugin; gates the close of plan 3b.

- [ ] **Step 1: Write the checklist**

`docs/archive/smoke-test-editing-buses.md`:

```markdown
# Smoke test — plan 3b (edición + buses)

Build + install per state.md §Build (close OBS before copying the dll; deploy copies
`data\` → ui files travel). Launch the Steam OBS 32.1.1, open the Spectra dock.

## Migración v1 + buses
- [ ] Open show → `test-show.spectra` (v1). Loads without errors; log shows no cue_broken.
- [ ] "Spectra Bus: Main" appears in the OBS Audio Mixer as ONE entry. No per-cue
      entries appear (members invisible).
- [ ] GO on cue 1 (audio loop): sound plays THROUGH the bus (mute the bus in OBS → silence).
- [ ] GO on cue 2 (video): image on program, its audio also through the bus.
- [ ] 2 cues sounding at once: single mixer entry, both audible, no artifacts
      (pump mix). If artifacts: fall back to the PoC clock-member scheme (Task 13 note).

## Espejo del fader
- [ ] Move the Main fader in the OBS mixer → the bus panel fader in the dock follows.
- [ ] Move the fader in the dock → OBS mixer follows. Mute button both ways.
- [ ] Moving a fader marks the show modified (dot appears).

## Edición end-to-end
- [ ] Add… → audio: cue appears selected, number = max+1, broken badge (no file).
- [ ] Inspector → Browse: pick a wav → badge clears after show_edited resync.
- [ ] Edit volume + bus in the inspector; GO respects them.
- [ ] Move up/down; into/out of a group; renumber 10/10.
- [ ] Ctrl+Z undoes each step (tooltips show labels); Ctrl+Shift+Z redoes.
- [ ] Delete a playing cue → confirm dialog → sound stops, cue gone.

## Buses estructurales
- [ ] Add bus "FX"; assign a cue to it in the inspector; GO → audible through FX entry.
- [ ] Rename FX → the OBS mixer entry renames too; undo restores both names.
- [ ] Remove FX while its cue plays → cue stops first, cue reassigned to Main; undo
      restores the bus (not the playback).
- [ ] Tracks checkboxes and monitoring select on the bus panel apply to the mixer entry.
- [ ] Move a fader in OBS, close and reopen the dock (reconnect) → the panel shows the
      REAL current level (`bus_levels` in the snapshot), not the persisted one.

## Ciclo de archivo
- [ ] New (dirty) → confirm modal; Save and continue works; Discard works; Cancel aborts.
- [ ] Save on a new show → native Save As dialog; file created; dot clears.
- [ ] Move a bus fader → Save → reopen the show → fader position restored.
- [ ] Save As to a second file; transport shows the show name from the session path.
- [ ] Open with unsaved changes → confirm modal, then engine guard never trips (log clean).

## Autosave y recovery
- [ ] Edit, wait one autosave interval → `.autosave` file appears next to the show.
- [ ] Kill OBS (task manager), relaunch, Open the show → recovery dialog; Restore →
      recovered edits present and show born dirty (dot on).
- [ ] Open the same show choosing "No" → saved state, no dirty dot.

## Settings
- [ ] First run created `settings.json` under the plugin config dir with defaults.
- [ ] Edit `autosave_interval_ms` to 10000, restart OBS → autosave every 10 s.
- [ ] `panic_fade_ms` change is honored by PANIC.

## Robustez
- [ ] Set `pool_lo`/`pool_hi` to a 1-channel range, open a show with 2 buses → warning
      in log, show keeps running, cues on the dead bus fall back per design.
- [ ] PANIC with cues on two buses fades everything; teardown leaves no mixer ghosts.
- [ ] Unload/reload OBS: no crash on exit (pump thread joins, buses destroyed).
- [ ] Known limitation (documented, no fix in 3b): changing OBS's audio sample rate /
      channels with live buses leaves the mix at the old rate; OBS itself asks for a
      restart on that change. Verify nothing crashes if attempted.
- [ ] Fader positions match between the dock and the OBS mixer at several levels
      (cubic mapping), and the espejo works both ways at those positions.
```

- [ ] **Step 2: Run the checklist against OBS**

Deploy: build RelWithDebInfo, close OBS, copy dll + data per state.md §Instalación,
launch OBS via Steam. Walk every box; keep the OBS log open
(`%AppData%\obs-studio\logs`). Record findings in the checklist file; fix blockers
(each fix = its own commit) and re-run the affected boxes.

- [ ] **Step 3: Commit**

```bash
git add docs/archive/smoke-test-editing-buses.md
git commit -m "docs: smoke-test checklist for editing + buses"
```

---

## Self-review notes (already folded in)

- Spec coverage: §A buses → Tasks 2, 3, 5, 6, 7, 13; §B flag/protocol → Tasks 1, 4, 8,
  9; §C UI → Tasks 10, 11, 12; §D file cycle/AppSettings → Tasks 9, 10, 14; Testing →
  each task + Task 15.
- The spec's "pestañas" in the inspector render as two collapsible sections
  (`<details>`) — same information architecture, less UI machinery; revisit in 3c if
  real tabs are wanted.
- `set_bus_level` responses and `bus_level` SSE both exist: the UI updates only on the
  event (single source of truth).
- Known accepted risks, called out inline: pump-thread mix is the only delta over the
  validated PoC (fallback documented in Task 13); the BusManager suppression flag has a
  benign race with a simultaneous OBS-UI fader move; engine-thread file IO on save.
- Second gap hunt (user-requested, spec vs plan vs code) folded into BOTH documents:
  fade-cue authoring explicitly deferred to 3c (no registered cue-type/descriptor);
  snapshot gains `bus_levels` (current native levels — persisted ones go stale after a
  fader move) via `BusManager::live_levels()`; bus rename now renames the mixer entry
  (`set_source_name` seam + reconcile); group mode editable in the inspector basics;
  bus fader uses OBS's cubic mapping (positions match across surfaces); auto-number
  computed over the whole show (per-list max could collide across lists); `show.name`
  documented as derived/no editor; sample-rate-change limitation documented in the
  smoke checklist.
- Reviewer pass (separate context, verified against the real code) folded in: Task 7
  now updates `test_bridge_snapshot.cpp`'s fixture (old 3-arg AudioCueType ctor would
  break the suite mid-plan); Task 13 restructured so no libobs call runs under
  `bus_mx_` (capture-callback add/remove vs libobs' audio_cb_mutex could deadlock) and
  its header includes libobs explicitly; `show_path` added to the snapshot so the
  transport can derive the show name from the session path (spec §D); Delete key and
  toolbar share the confirm-if-playing path.






