# MIDI Output Cue + LED Feedback Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a `midi` output cue-type that emits MIDI messages to named output ports, and an LED-feedback runtime that lights control-surface LEDs from spectra state.

**Architecture:** Mirrors the OSC output cue (s72): params-opaque cue-type + pure encoder + `MidiSender` seam (fake records / real RtMidiOut) + named destinations at show level, synced to the sender. Feedback is a standalone `FeedbackBinding` collection driven by a `FeedbackDriver` that subscribes to the `EventBus`, posts to the engine thread to evaluate state, and sends MIDI on change (mirror of the trigger dispatch, s73).

**Tech Stack:** C++17 (core lib, host lib), Catch2 amalgamated tests, RtMidi 6 vendored (`host/third_party/rtmidi`, classes usable unqualified per s73), Qt6 (plugin only), Preact/htm ES-module UI, nlohmann::json.

## Global Constraints

- Build: prepend `C:\Program Files\CMake\bin` to PATH; use absolute paths or `-S`/`-B`.
- Core tests: `cmake -S core -B core/build` + `cmake --build core/build --config Debug`, run `core\build\Debug\spectra-core-tests.exe`.
- Host tests: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- No product names in code comments (docs OK).
- No `format_version` bump: all additions are additive.
- New MIDI types this slice: `note_on`, `note_off`, `cc`, `program_change` only.
- Channel model is 1..16 (mapped to 0..15 in the status byte); data bytes 0..127.
- Plugin-only Qt/RtMidi code never enters the test target (`spectra-obs` target gated by `BUILD_SPECTRA_PLUGIN`).
- Commit after each task with the shown message.

---

### Task 1: Core — `MidiDestination` data + serialization

**Files:**
- Modify: `core/include/spectra/show.h` (add struct near `OscDestination` line 43; add vector line 112; add `find_midi_destination` decl line 120)
- Modify: `core/src/show.cpp` (add `find_midi_destination` after `find_osc_destination` line 81)
- Modify: `core/src/show_io.cpp` (add helpers after `osc_dest_from_json` line 101; wire in `show_to_json` line 335 and `show_from_json` line 407)
- Test: `core/tests/test_midi_destination.cpp` (new)
- Modify: `core/CMakeLists.txt` (add `tests/test_midi_destination.cpp` to the test sources, mirroring `tests/test_osc_destination.cpp`)

**Interfaces:**
- Produces: `struct spectra::MidiDestination { std::string id; std::string name; std::string port_name; };`; `MidiDestination* Show::find_midi_destination(const std::string& id);`; `Show::midi_destinations` (`std::vector<MidiDestination>`); free functions `nlohmann::json spectra::midi_dest_to_json(const MidiDestination&)` and `MidiDestination spectra::midi_dest_from_json(const nlohmann::json&)` (declare them alongside the existing `osc_dest_*` in `show_io.cpp`'s anonymous/namespace scope — same visibility as `osc_dest_to_json`).

- [ ] **Step 1: Write the failing test**

```cpp
// core/tests/test_midi_destination.cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>

using namespace spectra;

TEST_CASE("find_midi_destination returns the matching destination or null", "[midi_dest]") {
    Show s;
    s.midi_destinations.push_back({"m1", "Launchpad", "Launchpad MK2"});
    REQUIRE(s.find_midi_destination("m1") != nullptr);
    REQUIRE(s.find_midi_destination("m1")->port_name == "Launchpad MK2");
    REQUIRE(s.find_midi_destination("nope") == nullptr);
}

TEST_CASE("midi_destinations round-trip through show_io", "[midi_dest]") {
    Show s;
    s.midi_destinations.push_back({"m1", "Launchpad", "Launchpad MK2"});
    ShowParseResult r = show_from_json(show_to_json(s));   // show_io.h entry points
    REQUIRE(r.ok);
    REQUIRE(r.show.midi_destinations.size() == 1);
    REQUIRE(r.show.midi_destinations[0].id == "m1");
    REQUIRE(r.show.midi_destinations[0].name == "Launchpad");
    REQUIRE(r.show.midi_destinations[0].port_name == "Launchpad MK2");
}
```

Serializer entry points (verified `core/include/spectra/show_io.h:22-23`): `nlohmann::json show_to_json(const Show&)` and `ShowParseResult show_from_json(nlohmann::json)`.

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake -S core -B core/build && cmake --build core/build --config Debug`
Expected: FAIL to compile — `midi_destinations`/`find_midi_destination` undefined.

- [ ] **Step 3: Add the struct, vector, and finder**

In `core/include/spectra/show.h`, after the `OscDestination` struct (line 43):

```cpp
// A named MIDI output target (spec 2026-07-29). Pure data; the host resolves
// port_name to a physical output port. Referenced by a midi cue's
// params.destination and by FeedbackOutput.destination.
struct MidiDestination {
    std::string id;
    std::string name;
    std::string port_name;   // matched against the enumerated output port names
};
```

In `Show` (after `std::vector<OscDestination> osc_destinations;`, line 112):

```cpp
    std::vector<MidiDestination> midi_destinations;
```

Declaration next to `find_osc_destination` (line 120):

```cpp
    MidiDestination* find_midi_destination(const std::string& id);
```

In `core/src/show.cpp`, after `find_osc_destination` (line 81):

```cpp
MidiDestination* Show::find_midi_destination(const std::string& id) {
    for (MidiDestination& d : midi_destinations)
        if (d.id == id) return &d;
    return nullptr;
}
```

- [ ] **Step 4: Add serialization**

In `core/src/show_io.cpp`, after `osc_dest_from_json` (line 101):

```cpp
nlohmann::json midi_dest_to_json(const MidiDestination& d) {
    return {{"id", d.id}, {"name", d.name}, {"port_name", d.port_name}};
}

MidiDestination midi_dest_from_json(const nlohmann::json& j) {
    MidiDestination d;
    d.id = j.value("id", new_id());
    d.name = j.value("name", "");
    d.port_name = j.value("port_name", "");
    return d;
}
```

In `show_to_json`, after the `osc_destinations` block (line 335):

```cpp
    j["midi_destinations"] = nlohmann::json::array();
    for (const MidiDestination& d : show.midi_destinations)
        j["midi_destinations"].push_back(midi_dest_to_json(d));
```

In `show_from_json`, after the `osc_destinations` loop (line 407):

```cpp
        for (const auto& jd : j.value("midi_destinations", nlohmann::json::array()))
            s.midi_destinations.push_back(midi_dest_from_json(jd));
```

- [ ] **Step 5: Register the test file** in `core/CMakeLists.txt` next to `tests/test_osc_destination.cpp`.

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[midi_dest]"`
Expected: PASS (2 test cases).

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/src/show_io.cpp core/tests/test_midi_destination.cpp core/CMakeLists.txt
git commit -m "feat(core): MidiDestination data + serialization"
```

---

### Task 2: Core — MIDI destination commands

**Files:**
- Modify: `core/include/spectra/commands.h` (add three classes after `RemoveOscDestinationCommand` line 274)
- Modify: `core/src/commands.cpp` (add `RemoveMidiDestinationCommand::apply/revert` after `RemoveOscDestinationCommand`'s, line 65)
- Test: `core/tests/test_midi_destination.cpp` (append)

**Interfaces:**
- Consumes: `MidiDestination`, `Show::find_midi_destination` (Task 1).
- Produces: `spectra::AddMidiDestinationCommand(MidiDestination)`, `spectra::EditMidiDestinationCommand(MidiDestination before, MidiDestination after)`, `spectra::RemoveMidiDestinationCommand(std::string id)`.

- [ ] **Step 1: Write the failing test** (append to `test_midi_destination.cpp`)

```cpp
#include <spectra/commands.h>

TEST_CASE("Add/Edit/Remove MidiDestinationCommand with undo", "[midi_dest][cmd]") {
    Show s;
    UndoStack stack;

    stack.execute(std::make_unique<AddMidiDestinationCommand>(
        MidiDestination{"m1", "Pad", "Port A"}), s);
    REQUIRE(s.midi_destinations.size() == 1);

    MidiDestination before = *s.find_midi_destination("m1");
    MidiDestination after = before; after.port_name = "Port B";
    stack.execute(std::make_unique<EditMidiDestinationCommand>(before, after), s);
    REQUIRE(s.find_midi_destination("m1")->port_name == "Port B");
    stack.undo(s);
    REQUIRE(s.find_midi_destination("m1")->port_name == "Port A");

    stack.execute(std::make_unique<RemoveMidiDestinationCommand>("m1"), s);
    REQUIRE(s.find_midi_destination("m1") == nullptr);
    stack.undo(s);
    REQUIRE(s.find_midi_destination("m1") != nullptr);   // re-inserted at same index
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — command classes undefined.

- [ ] **Step 3: Add the command classes** in `core/include/spectra/commands.h` after `RemoveOscDestinationCommand` (line 274):

```cpp
class AddMidiDestinationCommand : public Command {
public:
    explicit AddMidiDestinationCommand(MidiDestination dest) : dest_(std::move(dest)) {}
    void apply(Show& show) override { show.midi_destinations.push_back(dest_); }
    void revert(Show& show) override {
        show.midi_destinations.erase(
            std::remove_if(show.midi_destinations.begin(), show.midi_destinations.end(),
                           [this](const MidiDestination& d) { return d.id == dest_.id; }),
            show.midi_destinations.end());
    }
    std::string label() const override { return "Add MIDI destination " + dest_.name; }

private:
    MidiDestination dest_;
};

class EditMidiDestinationCommand : public Command {
public:
    EditMidiDestinationCommand(MidiDestination before, MidiDestination after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (MidiDestination* d = show.find_midi_destination(after_.id)) *d = after_;
    }
    void revert(Show& show) override {
        if (MidiDestination* d = show.find_midi_destination(before_.id)) *d = before_;
    }
    std::string label() const override { return "Edit MIDI destination " + after_.name; }

private:
    MidiDestination before_, after_;
};

// No default to reassign to (like OSC destinations): remove drops the destination,
// revert re-inserts it (same id, same index); cues/feedback that referenced it keep
// a dangling id until re-pointed.
class RemoveMidiDestinationCommand : public Command {
public:
    explicit RemoveMidiDestinationCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove MIDI destination"; }

private:
    std::string id_;
    std::optional<MidiDestination> removed_;
    std::size_t index_{0};
};
```

- [ ] **Step 4: Add the out-of-line apply/revert** in `core/src/commands.cpp` after `RemoveOscDestinationCommand::revert` (line 65):

```cpp
void RemoveMidiDestinationCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.midi_destinations.size(); ++i) {
        if (show.midi_destinations[i].id == id_) {
            index_ = i;
            removed_ = show.midi_destinations[i];
            show.midi_destinations.erase(show.midi_destinations.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

void RemoveMidiDestinationCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.midi_destinations.size());
        show.midi_destinations.insert(show.midi_destinations.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[midi_dest]"`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_midi_destination.cpp
git commit -m "feat(core): MIDI destination add/edit/remove commands"
```

---

### Task 3: Core — `FeedbackBinding` data + serialization

**Files:**
- Modify: `core/include/spectra/show.h` (add three structs after `TriggerBinding` line 70; add vector line 113; add `find_feedback` decl line 121)
- Modify: `core/src/show.cpp` (add `find_feedback` after `find_trigger` line 86)
- Modify: `core/src/show_io.cpp` (add helpers after `trigger_from_json`; wire into `show_to_json`/`show_from_json` after the `triggers` lines 337/409)
- Test: `core/tests/test_feedback.cpp` (new)
- Modify: `core/CMakeLists.txt` (register `tests/test_feedback.cpp`)

**Interfaces:**
- Produces: `struct FeedbackState { std::string kind; nlohmann::json params = nlohmann::json::object(); };`; `struct FeedbackOutput { std::string destination; std::string type; int channel{1}; int number{0}; int on_value{127}; int off_value{0}; };`; `struct FeedbackBinding { std::string id; FeedbackState state; FeedbackOutput output; bool enabled{true}; };`; `FeedbackBinding* Show::find_feedback(const std::string& id);`; `Show::feedback` (`std::vector<FeedbackBinding>`); `feedback_to_json`/`feedback_from_json`.

- [ ] **Step 1: Write the failing test**

```cpp
// core/tests/test_feedback.cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>

using namespace spectra;

static FeedbackBinding sample() {
    FeedbackBinding b;
    b.id = "f1";
    b.state = FeedbackState{"cue", {{"cue_id", "c9"}}};
    b.output = FeedbackOutput{"m1", "note_on", 1, 40, 127, 0};
    return b;
}

TEST_CASE("find_feedback returns the binding or null", "[feedback]") {
    Show s;
    s.feedback.push_back(sample());
    REQUIRE(s.find_feedback("f1") != nullptr);
    REQUIRE(s.find_feedback("f1")->output.number == 40);
    REQUIRE(s.find_feedback("nope") == nullptr);
}

TEST_CASE("feedback round-trips through show_io", "[feedback]") {
    Show s;
    s.feedback.push_back(sample());
    ShowParseResult r = show_from_json(show_to_json(s));
    REQUIRE(r.ok);
    REQUIRE(r.show.feedback.size() == 1);
    const FeedbackBinding& b = r.show.feedback[0];
    REQUIRE(b.state.kind == "cue");
    REQUIRE(b.state.params.value("cue_id", std::string()) == "c9");
    REQUIRE(b.output.type == "note_on");
    REQUIRE(b.output.channel == 1);
    REQUIRE(b.output.on_value == 127);
    REQUIRE(b.output.off_value == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — feedback types undefined.

- [ ] **Step 3: Add the structs, vector, finder**

In `core/include/spectra/show.h`, after `TriggerBinding` (line 70):

```cpp
// Feedback to control surfaces (spec 2026-07-29): a spectra state drives a MIDI
// output message so a surface LED reflects it. Reverse of TriggerBinding.
struct FeedbackState {
    std::string kind;   // "cue" / "action_button" / "transport"
    nlohmann::json params = nlohmann::json::object();   // opaque per kind
};
struct FeedbackOutput {
    std::string destination;   // MidiDestination id
    std::string type;          // "note_on" / "cc"
    int channel{1};            // 1..16
    int number{0};             // note or cc number
    int on_value{127};         // velocity / cc value when active
    int off_value{0};          // when inactive
};
struct FeedbackBinding {
    std::string id;
    FeedbackState state;
    FeedbackOutput output;
    bool enabled{true};
};
```

In `Show` after `std::vector<TriggerBinding> triggers;` (line 113):

```cpp
    std::vector<FeedbackBinding> feedback;
```

Declaration after `find_trigger` (line 121):

```cpp
    FeedbackBinding* find_feedback(const std::string& id);
```

In `core/src/show.cpp` after `find_trigger` (line 86):

```cpp
FeedbackBinding* Show::find_feedback(const std::string& id) {
    for (FeedbackBinding& f : feedback)
        if (f.id == id) return &f;
    return nullptr;
}
```

- [ ] **Step 4: Add serialization** in `core/src/show_io.cpp` after `trigger_from_json`:

```cpp
nlohmann::json feedback_to_json(const FeedbackBinding& f) {
    return {
        {"id", f.id},
        {"enabled", f.enabled},
        {"state", {{"kind", f.state.kind}, {"params", f.state.params}}},
        {"output", {{"destination", f.output.destination}, {"type", f.output.type},
                    {"channel", f.output.channel}, {"number", f.output.number},
                    {"on_value", f.output.on_value}, {"off_value", f.output.off_value}}},
    };
}

FeedbackBinding feedback_from_json(const nlohmann::json& j) {
    FeedbackBinding f;
    f.id = j.value("id", new_id());
    f.enabled = j.value("enabled", true);
    const auto& st = j.value("state", nlohmann::json::object());
    f.state.kind = st.value("kind", "");
    f.state.params = st.value("params", nlohmann::json::object());
    const auto& o = j.value("output", nlohmann::json::object());
    f.output.destination = o.value("destination", "");
    f.output.type = o.value("type", "note_on");
    f.output.channel = o.value("channel", 1);
    f.output.number = o.value("number", 0);
    f.output.on_value = o.value("on_value", 127);
    f.output.off_value = o.value("off_value", 0);
    return f;
}
```

Wire into `show_to_json` after the `triggers` block (line 337):

```cpp
    j["feedback"] = nlohmann::json::array();
    for (const FeedbackBinding& f : show.feedback) j["feedback"].push_back(feedback_to_json(f));
```

Wire into `show_from_json` after the `triggers` loop (line 409):

```cpp
        for (const auto& jf : j.value("feedback", nlohmann::json::array()))
            s.feedback.push_back(feedback_from_json(jf));
```

- [ ] **Step 5: Register the test file** in `core/CMakeLists.txt`.

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[feedback]"`
Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/src/show_io.cpp core/tests/test_feedback.cpp core/CMakeLists.txt
git commit -m "feat(core): FeedbackBinding data + serialization"
```

---

### Task 4: Core — Feedback commands

**Files:**
- Modify: `core/include/spectra/commands.h` (after `RemoveTriggerCommand` line 321)
- Modify: `core/src/commands.cpp` (add `RemoveFeedbackCommand::apply/revert` after the trigger one, line 83)
- Test: `core/tests/test_feedback.cpp` (append)

**Interfaces:**
- Consumes: `FeedbackBinding`, `Show::find_feedback` (Task 3).
- Produces: `AddFeedbackCommand(FeedbackBinding)`, `EditFeedbackCommand(FeedbackBinding before, FeedbackBinding after)`, `RemoveFeedbackCommand(std::string id)`.

- [ ] **Step 1: Write the failing test** (append)

```cpp
#include <spectra/commands.h>

TEST_CASE("Add/Edit/Remove FeedbackCommand with undo", "[feedback][cmd]") {
    Show s;
    UndoStack stack;
    stack.execute(std::make_unique<AddFeedbackCommand>(sample()), s);
    REQUIRE(s.feedback.size() == 1);

    FeedbackBinding before = *s.find_feedback("f1");
    FeedbackBinding after = before; after.output.number = 41;
    stack.execute(std::make_unique<EditFeedbackCommand>(before, after), s);
    REQUIRE(s.find_feedback("f1")->output.number == 41);
    stack.undo(s);
    REQUIRE(s.find_feedback("f1")->output.number == 40);

    stack.execute(std::make_unique<RemoveFeedbackCommand>("f1"), s);
    REQUIRE(s.find_feedback("f1") == nullptr);
    stack.undo(s);
    REQUIRE(s.find_feedback("f1") != nullptr);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile.

- [ ] **Step 3: Add the command classes** in `commands.h` after `RemoveTriggerCommand` (line 321):

```cpp
class AddFeedbackCommand : public Command {
public:
    explicit AddFeedbackCommand(FeedbackBinding f) : fb_(std::move(f)) {}
    void apply(Show& show) override { show.feedback.push_back(fb_); }
    void revert(Show& show) override {
        show.feedback.erase(
            std::remove_if(show.feedback.begin(), show.feedback.end(),
                           [this](const FeedbackBinding& f) { return f.id == fb_.id; }),
            show.feedback.end());
    }
    std::string label() const override { return "Add feedback"; }

private:
    FeedbackBinding fb_;
};

class EditFeedbackCommand : public Command {
public:
    EditFeedbackCommand(FeedbackBinding before, FeedbackBinding after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (FeedbackBinding* f = show.find_feedback(after_.id)) *f = after_;
    }
    void revert(Show& show) override {
        if (FeedbackBinding* f = show.find_feedback(before_.id)) *f = before_;
    }
    std::string label() const override { return "Edit feedback"; }

private:
    FeedbackBinding before_, after_;
};

class RemoveFeedbackCommand : public Command {
public:
    explicit RemoveFeedbackCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove feedback"; }

private:
    std::string id_;
    std::optional<FeedbackBinding> removed_;
    std::size_t index_{0};
};
```

- [ ] **Step 4: Add apply/revert** in `commands.cpp` after `RemoveTriggerCommand::revert` (line 83):

```cpp
void RemoveFeedbackCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.feedback.size(); ++i) {
        if (show.feedback[i].id == id_) {
            index_ = i;
            removed_ = show.feedback[i];
            show.feedback.erase(show.feedback.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

void RemoveFeedbackCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.feedback.size());
        show.feedback.insert(show.feedback.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[feedback]"`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_feedback.cpp
git commit -m "feat(core): feedback add/edit/remove commands"
```

---

### Task 5: Host — `midi_message` pure encoder

**Files:**
- Create: `host/include/spectra_host/midi_message.h`
- Create: `host/src/midi_message.cpp`
- Test: `host/tests/test_midi_message.cpp` (new)
- Modify: `host/CMakeLists.txt` — there is no host lib; shared sources are compiled into each target. Add `src/midi_message.cpp` to BOTH the `add_executable(spectra-host-tests ...)` list (next to `src/osc_message.cpp`, line ~31) and the `add_library(spectra-obs MODULE ...)` list (line ~112). Add `tests/test_midi_message.cpp` to the `spectra-host-tests` list (line ~68).

**Interfaces:**
- Produces: `struct spectra::host::MidiMsg { std::string type; int channel{1}; int number{0}; int value{0}; };`; `std::vector<std::byte> spectra::host::midi_message::encode(const MidiMsg&);` (empty vector for an unknown type).

- [ ] **Step 1: Write the failing test**

```cpp
// host/tests/test_midi_message.cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/midi_message.h>

using namespace spectra::host;

static std::vector<int> bytes(const MidiMsg& m) {
    std::vector<int> out;
    for (std::byte b : midi_message::encode(m))
        out.push_back(static_cast<int>(static_cast<unsigned char>(b)));
    return out;
}

TEST_CASE("encode note_on: status|ch, note, velocity", "[midi_msg]") {
    REQUIRE(bytes({"note_on", 1, 60, 100}) == std::vector<int>{0x90, 60, 100});
    REQUIRE(bytes({"note_on", 16, 60, 100}) == std::vector<int>{0x9F, 60, 100});
}
TEST_CASE("encode note_off uses 0x80 and velocity 0", "[midi_msg]") {
    REQUIRE(bytes({"note_off", 1, 60, 100}) == std::vector<int>{0x80, 60, 0});
}
TEST_CASE("encode cc: 0xB0|ch, number, value", "[midi_msg]") {
    REQUIRE(bytes({"cc", 2, 7, 127}) == std::vector<int>{0xB1, 7, 127});
}
TEST_CASE("encode program_change: 0xC0|ch, number (2 bytes)", "[midi_msg]") {
    REQUIRE(bytes({"program_change", 1, 5, 99}) == std::vector<int>{0xC0, 5});
}
TEST_CASE("encode clamps data to 0..127 and unknown type is empty", "[midi_msg]") {
    REQUIRE(bytes({"note_on", 1, 200, 200}) == std::vector<int>{0x90, 127, 127});
    REQUIRE(bytes({"bogus", 1, 1, 1}).empty());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL to compile — header missing.

- [ ] **Step 3: Write the header**

```cpp
// host/include/spectra_host/midi_message.h
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace spectra::host {

// One outbound MIDI message. `type`: "note_on" / "note_off" / "cc" /
// "program_change". channel 1..16; number/value 0..127 (clamped on encode).
struct MidiMsg {
    std::string type;
    int channel{1};
    int number{0};
    int value{0};
};

namespace midi_message {
// Encode to raw MIDI bytes. note_on/note_off/cc are 3 bytes, program_change 2.
// note_off forces velocity 0; program_change ignores value. Unknown type -> empty.
std::vector<std::byte> encode(const MidiMsg& m);
}  // namespace midi_message

}  // namespace spectra::host
```

- [ ] **Step 4: Write the implementation**

```cpp
// host/src/midi_message.cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_message.h>

#include <algorithm>

namespace spectra::host::midi_message {

namespace {
std::byte b(int v) { return std::byte{static_cast<unsigned char>(v & 0xFF)}; }
int clamp7(int v) { return std::clamp(v, 0, 127); }
int status(int high_nibble, int channel) {
    int ch = std::clamp(channel, 1, 16) - 1;   // 1..16 -> 0..15
    return high_nibble | ch;
}
}  // namespace

std::vector<std::byte> encode(const MidiMsg& m) {
    std::vector<std::byte> out;
    if (m.type == "note_on") {
        out = {b(status(0x90, m.channel)), b(clamp7(m.number)), b(clamp7(m.value))};
    } else if (m.type == "note_off") {
        out = {b(status(0x80, m.channel)), b(clamp7(m.number)), b(0)};
    } else if (m.type == "cc") {
        out = {b(status(0xB0, m.channel)), b(clamp7(m.number)), b(clamp7(m.value))};
    } else if (m.type == "program_change") {
        out = {b(status(0xC0, m.channel)), b(clamp7(m.number))};
    }
    return out;   // unknown type -> empty
}

}  // namespace spectra::host::midi_message
```

- [ ] **Step 5: Register files** in `host/CMakeLists.txt` (src + test), mirroring `osc_message`.

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[midi_msg]"`
Expected: PASS (5 cases).

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/midi_message.h host/src/midi_message.cpp host/tests/test_midi_message.cpp host/CMakeLists.txt
git commit -m "feat(host): pure MIDI message encoder"
```

---

### Task 6: Host — `MidiSender` seam + `FakeMidiSender` + `MidiCueType`

**Files:**
- Create: `host/include/spectra_host/midi_sender.h`
- Create: `host/tests/fake_midi_sender.h`
- Create: `host/include/spectra_host/midi_cue.h`
- Create: `host/src/midi_cue.cpp`
- Test: `host/tests/test_midi_cue.cpp` (new)
- Modify: `host/CMakeLists.txt` (add `src/midi_cue.cpp` to BOTH `spectra-host-tests` (line ~32) and `spectra-obs` (line ~113) source lists, mirroring `src/osc_cue.cpp`; add `tests/test_midi_cue.cpp` to `spectra-host-tests`, line ~69)

**Interfaces:**
- Consumes: `MidiDestination` (Task 1), `MidiMsg`/`midi_message::encode` (Task 5), `spectra::CueType`/`CueInstance`/`CueTypeCallbacks`/`PropertyDescriptor` (existing, see `osc_cue.h`).
- Produces: `class spectra::host::MidiSender { virtual void set_destinations(const std::vector<spectra::MidiDestination>&)=0; virtual bool send(const std::string& dest_id, const std::vector<std::byte>&)=0; };`; `class MidiCueType : public spectra::CueType` with `id()=="midi"`.

- [ ] **Step 1: Write the failing test**

```cpp
// host/tests/test_midi_cue.cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_midi_sender.h"
#include <spectra_host/midi_cue.h>

using namespace spectra;
using namespace spectra::host;

static Cue midi_cue(nlohmann::json params) {
    Cue c = spectra::Cue::make("1", "midi");   // factory, per test_osc_cue.cpp:11
    c.params = std::move(params);
    return c;
}

TEST_CASE("MidiCueType validate rejects bad params", "[midi_cue]") {
    FakeMidiSender snd;
    MidiCueType t{snd};
    REQUIRE_FALSE(t.validate(midi_cue({})));                                  // no destination
    REQUIRE_FALSE(t.validate(midi_cue({{"destination","m1"},
        {"messages", {{{"type","bogus"},{"channel",1},{"number",1},{"value",1}}}}})));
    REQUIRE(t.validate(midi_cue({{"destination","m1"},
        {"messages", {{{"type","note_on"},{"channel",1},{"number",60},{"value",100}}}})));
}

TEST_CASE("MidiCueType start encodes each message and sends to the destination", "[midi_cue]") {
    FakeMidiSender snd;
    snd.set_destinations({{"m1", "Pad", "Port A"}});
    MidiCueType t{snd};
    Cue c = midi_cue({{"destination","m1"},
        {"messages", {
            {{"type","note_on"},{"channel",1},{"number",60},{"value",100}},
            {{"type","cc"},{"channel",1},{"number",7},{"value",64}}}}});
    bool finished = false;
    CueTypeCallbacks cb; cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(c, cb);
    REQUIRE(inst->start());
    REQUIRE(finished);
    REQUIRE(snd.sent.size() == 2);
    REQUIRE(snd.sent[0]["dest"] == "m1");
    REQUIRE(snd.sent[0]["bytes"][0] == 0x90);
    REQUIRE(snd.sent[1]["bytes"][0] == 0xB0);
}

TEST_CASE("MidiCueType reports an error for an unknown destination", "[midi_cue]") {
    FakeMidiSender snd;   // no destinations registered
    MidiCueType t{snd};
    std::string err;
    CueTypeCallbacks cb; cb.on_error = [&](const std::string& e) { err = e; };
    auto inst = t.create_instance(midi_cue({{"destination","zz"},
        {"messages", {{{"type","note_on"},{"channel",1},{"number",1},{"value",1}}}}}), cb);
    inst->start();
    REQUIRE(err.find("zz") != std::string::npos);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — headers missing.

- [ ] **Step 3: Write the seam** `host/include/spectra_host/midi_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include <spectra/show.h>   // MidiDestination

namespace spectra::host {

// The only MIDI-output seam. Owns the live destination map (synced from the
// show) and sends raw MIDI bytes. Real impl uses RtMidiOut; the fake records.
// All calls happen on the engine thread (single-threaded).
class MidiSender {
public:
    virtual ~MidiSender() = default;
    virtual void set_destinations(const std::vector<spectra::MidiDestination>& dests) = 0;
    // Resolve dest_id -> port and send. false if the id is unknown or the port is closed.
    virtual bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) = 0;
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the fake** `host/tests/fake_midi_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <nlohmann/json.hpp>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

struct FakeMidiSender : MidiSender {
    std::map<std::string, spectra::MidiDestination> map;
    std::vector<nlohmann::json> sent;

    void set_destinations(const std::vector<spectra::MidiDestination>& dests) override {
        map.clear();
        for (const auto& d : dests) map[d.id] = d;
    }
    bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) override {
        nlohmann::json jb = nlohmann::json::array();
        for (std::byte b : bytes) jb.push_back(static_cast<int>(static_cast<unsigned char>(b)));
        auto it = map.find(dest_id);
        sent.push_back({{"dest", dest_id},
                        {"port", it == map.end() ? "" : it->second.port_name},
                        {"bytes", jb}});
        return it != map.end();
    }
};

}  // namespace spectra::host
```

- [ ] **Step 5: Write the cue-type header** `host/include/spectra_host/midi_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// Emits MIDI messages on trigger. Instant, fire-and-forget (mold: OscCueType).
// Messages are encoded pure and sent through the MidiSender seam.
class MidiCueType : public spectra::CueType {
public:
    explicit MidiCueType(MidiSender& sender) : sender_(sender) {}
    std::string id() const override { return "midi"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    MidiSender& sender_;
};

}  // namespace spectra::host
```

- [ ] **Step 6: Write the cue-type impl** `host/src/midi_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_cue.h>
#include <spectra_host/midi_message.h>

namespace spectra::host {

using nlohmann::json;

namespace {
bool valid_type(const std::string& t) {
    return t == "note_on" || t == "note_off" || t == "cc" || t == "program_change";
}

class MidiCueInstance : public spectra::CueInstance {
public:
    MidiCueInstance(MidiSender& sender, json params, spectra::CueTypeCallbacks cb)
        : sender_(sender), params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        const std::string dest = params_.value("destination", "");
        bool ok = true;
        for (const auto& jm : params_.value("messages", json::array())) {
            MidiMsg m;
            m.type = jm.value("type", "");
            m.channel = jm.value("channel", 1);
            m.number = jm.value("number", 0);
            m.value = jm.value("value", 0);
            std::vector<std::byte> bytes = midi_message::encode(m);
            if (bytes.empty()) continue;
            if (!sender_.send(dest, bytes)) ok = false;
        }
        if (!ok && cb_.on_error) cb_.on_error("midi: unknown destination '" + dest + "'");
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    MidiSender& sender_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor MidiCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"destination", "Destination", "midi_destination", nlohmann::json::object()},
        {"messages", "Messages", "midi_messages", nlohmann::json::object()},
    };
    return d;
}

nlohmann::json MidiCueType::default_params() const {
    return {{"messages", nlohmann::json::array()}};
}

bool MidiCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object()) return false;
    if (cue.params.value("destination", std::string()).empty()) return false;
    if (cue.params.contains("messages")) {
        const auto& ms = cue.params["messages"];
        if (!ms.is_array()) return false;
        for (const auto& m : ms) {
            if (!m.is_object() || !valid_type(m.value("type", std::string()))) return false;
            int ch = m.value("channel", 1);
            if (ch < 1 || ch > 16) return false;
        }
    }
    return true;
}

std::unique_ptr<spectra::CueInstance> MidiCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<MidiCueInstance>(sender_, cue.params, std::move(callbacks));
}

}  // namespace spectra::host
```

Note: confirm `PropertyDescriptor::properties` element order/shape against `osc_cue.cpp:44-48` (id, label, kind, options) and match it exactly.

- [ ] **Step 7: Register files** in `host/CMakeLists.txt`.

- [ ] **Step 8: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[midi_cue]"`
Expected: PASS.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/midi_sender.h host/tests/fake_midi_sender.h host/include/spectra_host/midi_cue.h host/src/midi_cue.cpp host/tests/test_midi_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): MidiSender seam + MIDI output cue-type"
```

---

### Task 7: Host — MIDI destination bridge commands + sync

**Files:**
- Modify: `host/include/spectra_host/bridge_commands.h` (add `MidiSender* midi{nullptr};` to `BridgeContext`, line 41)
- Modify: `host/src/bridge_commands.cpp` (add `sync_midi` near `sync_osc` line 89; add three command handlers near the osc ones line 357-400; call `sync_midi` in `open_show_on_engine` near line 636)
- Test: `host/tests/test_bridge_commands.cpp` (append; mold the osc-destination command tests)

**Interfaces:**
- Consumes: `MidiSender` (Task 6), MIDI destination commands (Task 2).
- Produces: `void spectra::host::sync_midi(BridgeContext&)`; commands `add_midi_destination` (body `{name, port_name}` → `{destination_id}`), `edit_midi_destination` (body `{destination:{id,name,port_name}}`), `remove_midi_destination` (body `{destination_id}`); `BridgeContext.midi`.

- [ ] **Step 1: Write the failing test** (append to `test_bridge_commands.cpp`; find the existing osc-destination command test and mirror it)

```cpp
TEST_CASE("add/edit/remove_midi_destination mutate the show and sync the sender", "[cmd][midi]") {
    // Fixture: reuse the file's existing engine + FakeMidiSender wired into BridgeContext.midi.
    FakeMidiSender midi;
    // ... build BridgeContext ctx with &midi as the .midi member (mold the osc fixture) ...

    auto add = apply_command(ctx, {{"cmd","add_midi_destination"},{"name","Pad"},{"port_name","Port A"}});
    REQUIRE(add.ok);
    std::string id = add.data.value("destination_id", std::string());
    REQUIRE(ctx.engine.show().find_midi_destination(id) != nullptr);
    REQUIRE(midi.map.count(id) == 1);              // sync ran

    auto edit = apply_command(ctx, {{"cmd","edit_midi_destination"},
        {"destination", {{"id",id},{"name","Pad2"},{"port_name","Port B"}}}});
    REQUIRE(edit.ok);
    REQUIRE(ctx.engine.show().find_midi_destination(id)->port_name == "Port B");
    REQUIRE(midi.map[id].port_name == "Port B");

    auto rem = apply_command(ctx, {{"cmd","remove_midi_destination"},{"destination_id",id}});
    REQUIRE(rem.ok);
    REQUIRE(ctx.engine.show().find_midi_destination(id) == nullptr);
    REQUIRE(midi.map.count(id) == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — commands unknown / `.midi` member missing.

- [ ] **Step 3: Add the context member** in `bridge_commands.h` (line 41, after `osc`):

```cpp
    MidiSender* midi{nullptr};   // MIDI output sender; kept synced with show.midi_destinations
```

Add the include at the top: `#include <spectra_host/midi_sender.h>`.

- [ ] **Step 4: Add `sync_midi`** in `bridge_commands.cpp` after `sync_osc` (line 91):

```cpp
// MIDI destinations are pure data; syncing the sender is a plain reassign from
// the show. Runs on the engine thread, same as sends.
void sync_midi(BridgeContext& ctx) {
    if (ctx.midi) ctx.midi->set_destinations(ctx.engine.show().midi_destinations);
}
```

Declare it in the header if `sync_osc` is declared there; otherwise keep it file-local like `sync_osc` (match `sync_osc`'s linkage).

- [ ] **Step 5: Add the three handlers** in `bridge_commands.cpp` after the `remove_osc_destination` handler (line 400):

```cpp
        if (cmd == "add_midi_destination") {
            spectra::MidiDestination d;
            d.id = spectra::new_id();
            d.name = body.value("name", std::string("Destination"));
            d.port_name = body.value("port_name", std::string());
            std::string id = d.id;
            engine.execute_command(std::make_unique<spectra::AddMidiDestinationCommand>(std::move(d)));
            sync_midi(ctx);
            CommandResult r{true, {}};
            r.data = {{"destination_id", id}};
            return r;
        }
        if (cmd == "edit_midi_destination") {
            if (!body.contains("destination") || !body["destination"].is_object())
                return {false, "missing destination"};
            const auto& jd = body["destination"];
            spectra::MidiDestination* cur = engine.show().find_midi_destination(jd.value("id", std::string()));
            if (!cur) return {false, "no such destination"};
            spectra::MidiDestination after = *cur;
            after.name = jd.value("name", after.name);
            after.port_name = jd.value("port_name", after.port_name);
            engine.execute_command(
                std::make_unique<spectra::EditMidiDestinationCommand>(*cur, std::move(after)));
            sync_midi(ctx);
            return {true, {}};
        }
        if (cmd == "remove_midi_destination") {
            std::string id = body.value("destination_id", std::string());
            if (id.empty()) return {false, "missing destination_id"};
            if (!engine.show().find_midi_destination(id)) return {false, "no such destination"};
            engine.execute_command(std::make_unique<spectra::RemoveMidiDestinationCommand>(id));
            sync_midi(ctx);
            return {true, {}};
        }
```

- [ ] **Step 6: Sync on load** — in `open_show_on_engine`, after `sync_osc(ctx);` (line 636):

```cpp
    sync_midi(ctx);   // the loaded show's MIDI destinations reach the sender's map
```

- [ ] **Step 7: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[midi]"`
Expected: PASS.

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/bridge_commands.h host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): MIDI destination bridge commands + sync"
```

---

### Task 8: Host — Feedback bridge commands

**Files:**
- Modify: `host/src/bridge_commands.cpp` (add handlers after the midi-destination ones)
- Test: `host/tests/test_bridge_commands.cpp` (append)

**Interfaces:**
- Consumes: feedback commands (Task 4).
- Produces: `add_feedback` (body `{state:{kind,params}, output:{destination,type,channel,number,on_value,off_value}}` → `{feedback_id}`), `edit_feedback` (body `{feedback:{id,...}}`), `remove_feedback` (body `{feedback_id}`).

- [ ] **Step 1: Write the failing test** (append)

```cpp
TEST_CASE("add/edit/remove_feedback mutate the show", "[cmd][feedback]") {
    // reuse the file's engine fixture (BridgeContext ctx)
    auto add = apply_command(ctx, {{"cmd","add_feedback"},
        {"state", {{"kind","cue"},{"params",{{"cue_id","c9"}}}}},
        {"output", {{"destination","m1"},{"type","note_on"},{"channel",1},
                    {"number",40},{"on_value",127},{"off_value",0}}}});
    REQUIRE(add.ok);
    std::string id = add.data.value("feedback_id", std::string());
    REQUIRE(ctx.engine.show().find_feedback(id) != nullptr);

    auto edit = apply_command(ctx, {{"cmd","edit_feedback"},
        {"feedback", {{"id",id},{"enabled",false},
            {"state",{{"kind","cue"},{"params",{{"cue_id","c9"}}}}},
            {"output",{{"destination","m1"},{"type","note_on"},{"channel",1},
                       {"number",41},{"on_value",127},{"off_value",0}}}}}});
    REQUIRE(edit.ok);
    REQUIRE(ctx.engine.show().find_feedback(id)->output.number == 41);
    REQUIRE_FALSE(ctx.engine.show().find_feedback(id)->enabled);

    auto rem = apply_command(ctx, {{"cmd","remove_feedback"},{"feedback_id",id}});
    REQUIRE(rem.ok);
    REQUIRE(ctx.engine.show().find_feedback(id) == nullptr);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — commands unknown.

- [ ] **Step 3: Add a JSON→FeedbackBinding helper + handlers** in `bridge_commands.cpp` after the midi-destination handlers. First a file-local parser near `sync_midi`:

```cpp
spectra::FeedbackBinding feedback_from_body(const nlohmann::json& j, std::string id) {
    spectra::FeedbackBinding f;
    f.id = std::move(id);
    f.enabled = j.value("enabled", true);
    const auto& st = j.value("state", nlohmann::json::object());
    f.state.kind = st.value("kind", "");
    f.state.params = st.value("params", nlohmann::json::object());
    const auto& o = j.value("output", nlohmann::json::object());
    f.output.destination = o.value("destination", "");
    f.output.type = o.value("type", "note_on");
    f.output.channel = o.value("channel", 1);
    f.output.number = o.value("number", 0);
    f.output.on_value = o.value("on_value", 127);
    f.output.off_value = o.value("off_value", 0);
    return f;
}
```

Handlers:

```cpp
        if (cmd == "add_feedback") {
            spectra::FeedbackBinding f = feedback_from_body(body, spectra::new_id());
            if (f.state.kind.empty()) return {false, "missing state.kind"};
            std::string id = f.id;
            engine.execute_command(std::make_unique<spectra::AddFeedbackCommand>(std::move(f)));
            CommandResult r{true, {}};
            r.data = {{"feedback_id", id}};
            return r;
        }
        if (cmd == "edit_feedback") {
            if (!body.contains("feedback") || !body["feedback"].is_object())
                return {false, "missing feedback"};
            const auto& jf = body["feedback"];
            spectra::FeedbackBinding* cur = engine.show().find_feedback(jf.value("id", std::string()));
            if (!cur) return {false, "no such feedback"};
            spectra::FeedbackBinding after = feedback_from_body(jf, cur->id);
            engine.execute_command(std::make_unique<spectra::EditFeedbackCommand>(*cur, std::move(after)));
            return {true, {}};
        }
        if (cmd == "remove_feedback") {
            std::string id = body.value("feedback_id", std::string());
            if (id.empty()) return {false, "missing feedback_id"};
            if (!engine.show().find_feedback(id)) return {false, "no such feedback"};
            engine.execute_command(std::make_unique<spectra::RemoveFeedbackCommand>(id));
            return {true, {}};
        }
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[feedback]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): feedback bridge commands"
```

---

### Task 9: Host — `resolve_button_cue` + `feedback_active`

**Files:**
- Create: `host/include/spectra_host/feedback.h`
- Create: `host/src/feedback.cpp` (this task adds the two pure-ish helpers; Task 10 adds `FeedbackDriver` to the same files)
- Modify: `host/src/bridge_commands.cpp` (refactor `press_button` line 120-130 to call `resolve_button_cue`)
- Test: `host/tests/test_feedback_runtime.cpp` (new)
- Modify: `host/CMakeLists.txt` (add `src/feedback.cpp` to BOTH `spectra-host-tests` and `spectra-obs` source lists; add `tests/test_feedback_runtime.cpp` to `spectra-host-tests`)

**Interfaces:**
- Consumes: `spectra::Show`, `spectra::Engine`, `FeedbackState` (Task 3).
- Produces: `std::string spectra::host::resolve_button_cue(const spectra::Show& show, int page, int row, int col);` (cue id, or "" if none); `bool spectra::host::feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state);`.

- [ ] **Step 1: Write the failing test**

```cpp
// host/tests/test_feedback_runtime.cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/cue_type.h>
#include <spectra_host/feedback.h>

using namespace spectra;
using namespace spectra::host;

namespace {
// Minimal always-running cue-type so live_count(cue) > 0 after a trigger.
struct HoldInstance : CueInstance {
    bool start() override { return true; }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const Curve&, Ms) override {}
    std::optional<Ms> duration() const override { return std::nullopt; }
};
struct HoldCueType : CueType {
    std::string id() const override { return "hold"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    nlohmann::json default_params() const override { return nlohmann::json::object(); }
    std::optional<Ms> duration_of(const Cue&) const override { return std::nullopt; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return std::make_unique<HoldInstance>();
    }
};
struct Fx {
    class Clk : public Clock { public: Ms now() const override { return t; } Ms t{0}; } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
};
}  // namespace

TEST_CASE("resolve_button_cue finds the cell's cue in the active set", "[fb_rt]") {
    Show s;
    ButtonSet set; set.id = "s1"; 
    ButtonSlot slot; slot.page = 0; slot.row = 1; slot.col = 2; slot.cue_ref = "c9";
    set.layout.push_back(slot);
    s.button_sets.push_back(set);
    s.active_set_id = "s1";
    REQUIRE(resolve_button_cue(s, 0, 1, 2) == "c9");
    REQUIRE(resolve_button_cue(s, 0, 0, 0) == "");
}

TEST_CASE("feedback_active: transport reflects pause state", "[fb_rt]") {
    Fx f;
    REQUIRE_FALSE(feedback_active(f.engine, FeedbackState{"transport", {{"op","pause"}}}));
    f.engine.pause_all();
    REQUIRE(feedback_active(f.engine, FeedbackState{"transport", {{"op","pause"}}}));
}

TEST_CASE("feedback_active: cue reflects a live instance", "[fb_rt]") {
    Fx f;
    f.registry.register_type(std::make_shared<HoldCueType>());
    Cue c = Cue::make("1", "hold");           // factory; the HoldCueType stays live
    c.id = "c9";
    f.engine.show().active_list()->cues.push_back(c);   // default show has an active list
    f.engine.trigger("c9", TriggerMode::direct);        // start an instance now
    f.engine.tick();
    REQUIRE(feedback_active(f.engine, FeedbackState{"cue", {{"cue_id","c9"}}}));
}
```

(`active_list()` is non-null on a default-constructed show+engine — see `core/tests/test_choke.cpp:19`. `TriggerMode::direct` starts an out-of-sequence instance — see `core/tests/test_action_buttons.cpp:97`.)

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL to compile — `feedback.h` missing.

- [ ] **Step 3: Write the header** `host/include/spectra_host/feedback.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <spectra/show.h>

namespace spectra { class Engine; }

namespace spectra::host {

// Resolve an Action Buttons cell (in the active set) to its cue id, or "".
// Shared by press_button and feedback (spec 2026-07-29).
std::string resolve_button_cue(const spectra::Show& show, int page, int row, int col);

// True when the feedback state is currently "on": cue -> a live instance;
// transport -> paused (op "resume"/"play" inverts); action_button -> the cell's
// cue is live.
bool feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state);

}  // namespace spectra::host
```

- [ ] **Step 4: Write the impl** `host/src/feedback.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/feedback.h>
#include <spectra/engine.h>

namespace spectra::host {

std::string resolve_button_cue(const spectra::Show& show, int page, int row, int col) {
    for (const spectra::ButtonSet& s : show.button_sets) {
        if (s.id != show.active_set_id) continue;
        for (const spectra::ButtonSlot& b : s.layout) {
            if (b.page == page && b.row == row && b.col == col)
                return !b.cue_ref.empty() ? b.cue_ref : (b.cue ? b.cue->id : std::string());
        }
    }
    return {};
}

bool feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state) {
    if (state.kind == "cue")
        return engine.live_count(state.params.value("cue_id", std::string())) > 0;
    if (state.kind == "transport") {
        bool paused = engine.snapshot().transport_paused;
        std::string op = state.params.value("op", std::string("pause"));
        return (op == "resume" || op == "play") ? !paused : paused;
    }
    if (state.kind == "action_button") {
        std::string cue = resolve_button_cue(engine.show(),
            state.params.value("page", 0), state.params.value("row", 0),
            state.params.value("col", 0));
        return !cue.empty() && engine.live_count(cue) > 0;
    }
    return false;
}

}  // namespace spectra::host
```

- [ ] **Step 5: Refactor `press_button`** in `bridge_commands.cpp` (line 120-130) to reuse the helper:

```cpp
        if (cmd == "press_button") {
            int page = body.value("page", 0), row = body.value("row", 0), col = body.value("col", 0);
            std::string cue_id = resolve_button_cue(engine.show(), page, row, col);
            if (cue_id.empty()) return {false, "no button/cue at cell"};
            // ... unchanged tail that triggers cue_id ...
        }
```

Add `#include <spectra_host/feedback.h>` to `bridge_commands.cpp`. Keep the existing tail (whatever it does with `cue_id`) intact.

- [ ] **Step 6: Register files** in `host/CMakeLists.txt`.

- [ ] **Step 7: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[fb_rt]"`
Expected: PASS. Also run the full suite once to confirm the `press_button` refactor did not regress: `host\build\Debug\spectra-host-tests.exe`.

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/feedback.h host/src/feedback.cpp host/src/bridge_commands.cpp host/tests/test_feedback_runtime.cpp host/CMakeLists.txt
git commit -m "feat(host): resolve_button_cue + feedback_active"
```

---

### Task 10: Host — `FeedbackDriver`

**Files:**
- Modify: `host/include/spectra_host/feedback.h` (add the class)
- Modify: `host/src/feedback.cpp` (add the impl)
- Test: `host/tests/test_feedback_runtime.cpp` (append)

**Interfaces:**
- Consumes: `feedback_active` (Task 9), `MidiSender` (Task 6), `midi_message::encode` (Task 5), `spectra::EngineThread`, `spectra::EventBus`.
- Produces: `class spectra::host::FeedbackDriver { FeedbackDriver(spectra::EngineThread& eng, spectra::EventBus& bus, MidiSender& midi); ~FeedbackDriver(); void reevaluate(spectra::Engine& engine, bool reset); void resync(); };`.

Design: the bus listener runs on the engine thread but without `Engine&`, so it posts to the engine thread (mold: the trigger handler `plugin_main.cpp:217`). `reevaluate` walks `engine.show().feedback`, diffs each binding against a per-id cache, and sends note/cc on change. `resync()` posts a reset re-evaluation (used on hotplug).

- [ ] **Step 1: Write the failing test** (append)

```cpp
#include <spectra/engine_thread.h>
#include "fake_midi_sender.h"
#include <spectra_host/midi_sender.h>

TEST_CASE("FeedbackDriver: reevaluate sends on transition and dedupes", "[fb_rt][driver]") {
    Fx f;
    FakeMidiSender midi;
    midi.set_destinations({{"m1","Pad","Port A"}});
    FeedbackDriver drv{midi};   // test-only ctor: no bus/thread, call reevaluate directly

    FeedbackBinding b;
    b.id = "fb1"; b.state = FeedbackState{"transport", {{"op","pause"}}};
    b.output = FeedbackOutput{"m1","note_on",1,40,127,0};
    f.engine.show().feedback.push_back(b);

    drv.reevaluate(f.engine, true);           // initial: transport not paused -> off (velocity 0)
    REQUIRE(midi.sent.size() == 1);
    REQUIRE(midi.sent.back()["bytes"][2] == 0);
    drv.reevaluate(f.engine, false);          // no change -> no send
    REQUIRE(midi.sent.size() == 1);
    f.engine.pause_all();
    drv.reevaluate(f.engine, false);          // now paused -> on (velocity 127)
    REQUIRE(midi.sent.size() == 2);
    REQUIRE(midi.sent.back()["bytes"][2] == 127);
}
```

Note on the constructor: to keep this a pure unit test, give `FeedbackDriver` a second constructor `FeedbackDriver(MidiSender& midi)` that does NOT subscribe to a bus (no EngineThread), exposing `reevaluate` directly. The bus/post wiring is exercised live in Task 17. The subscribing constructor delegates the send logic to the same private method.

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `FeedbackDriver` undefined.

- [ ] **Step 3: Add the class to `feedback.h`**:

```cpp
#include <cstdint>
#include <map>

namespace spectra { class Engine; class EngineThread; class EventBus; }

namespace spectra::host {
class MidiSender;

class FeedbackDriver {
public:
    // Live wiring: subscribe to the bus; relevant events post a reevaluate to
    // the engine thread (where Engine& and the MidiSender are safe to touch).
    FeedbackDriver(spectra::EngineThread& eng, spectra::EventBus& bus, MidiSender& midi);
    // Test wiring: no bus/thread; call reevaluate() directly.
    explicit FeedbackDriver(MidiSender& midi);
    ~FeedbackDriver();

    // Walk show.feedback, diff against the cache, send note/cc on change.
    // reset=true clears the cache first (forces a full resend for LED sync).
    void reevaluate(spectra::Engine& engine, bool reset);
    // Post a reset reevaluate to the engine thread (used after a port rescan).
    void resync();

private:
    static bool relevant(int event_type);   // EventType cast to int
    spectra::EngineThread* eng_{nullptr};
    spectra::EventBus* bus_{nullptr};
    MidiSender& midi_;
    std::uint64_t sub_{0};
    std::map<std::string, bool> last_;   // binding id -> last active
};

}  // namespace spectra::host
```

- [ ] **Step 4: Add the impl to `feedback.cpp`**:

```cpp
#include <spectra_host/midi_sender.h>
#include <spectra_host/midi_message.h>
#include <spectra/engine_thread.h>
#include <spectra/events.h>

namespace spectra::host {

FeedbackDriver::FeedbackDriver(MidiSender& midi) : midi_(midi) {}

FeedbackDriver::FeedbackDriver(spectra::EngineThread& eng, spectra::EventBus& bus, MidiSender& midi)
    : eng_(&eng), bus_(&bus), midi_(midi) {
    sub_ = bus_->subscribe([this](const spectra::Event& e) {
        if (!relevant(static_cast<int>(e.type))) return;
        bool reset = (e.type == spectra::EventType::show_loaded);
        eng_->post([this, reset](spectra::Engine& en) { reevaluate(en, reset); });
    });
}

FeedbackDriver::~FeedbackDriver() {
    if (bus_ && sub_) bus_->unsubscribe(sub_);
}

bool FeedbackDriver::relevant(int t) {
    using E = spectra::EventType;
    switch (static_cast<E>(t)) {
    case E::cue_started: case E::cue_stopped: case E::cue_finished: case E::cue_devamped:
    case E::cue_paused: case E::cue_resumed:
    case E::transport_paused: case E::transport_resumed:
    case E::active_set_changed: case E::active_list_changed:
    case E::show_loaded:
        return true;
    default:
        return false;   // ignore cue_progress, bus_level, playhead_moved, ...
    }
}

void FeedbackDriver::reevaluate(spectra::Engine& engine, bool reset) {
    if (reset) last_.clear();
    for (const spectra::FeedbackBinding& b : engine.show().feedback) {
        if (!b.enabled) continue;
        bool active = feedback_active(engine, b.state);
        auto it = last_.find(b.id);
        if (it != last_.end() && it->second == active) continue;   // no change
        last_[b.id] = active;
        MidiMsg m;
        m.type = b.output.type;
        m.channel = b.output.channel;
        m.number = b.output.number;
        m.value = active ? b.output.on_value : b.output.off_value;
        std::vector<std::byte> bytes = midi_message::encode(m);
        if (!bytes.empty()) midi_.send(b.output.destination, bytes);
    }
}

void FeedbackDriver::resync() {
    if (eng_) eng_->post([this](spectra::Engine& en) { reevaluate(en, true); });
}

}  // namespace spectra::host
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[driver]"`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/feedback.h host/src/feedback.cpp host/tests/test_feedback_runtime.cpp
git commit -m "feat(host): FeedbackDriver (bus-driven, engine-thread evaluate)"
```

---

### Task 11: Plugin — `RealMidiSender` (RtMidiOut + hotplug rescan)

**Files:**
- Create: `host/src/real_midi_sender.h`
- Create: `host/src/real_midi_sender.cpp`
- Modify: `host/CMakeLists.txt` (add `src/real_midi_sender.cpp` to the `spectra-obs` plugin target only, next to `real_osc_sender.cpp` / `real_trigger_input.cpp`)

**Interfaces:**
- Consumes: `MidiSender` (Task 6), RtMidi (`#include <RtMidi.h>`, `RtMidiOut` usable unqualified as in `real_trigger_input.cpp`).
- Produces: `class spectra::host::RealMidiSender : public MidiSender` with an extra `bool rescan();` (reopen ports if the count changed; returns true if it changed).

- [ ] **Step 1: Write the header** `host/src/real_midi_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: includes RtMidi (never in the test target).
#include <map>
#include <memory>
#include <string>

#include <RtMidi.h>
#include <spectra_host/midi_sender.h>

namespace spectra::host {

// Sends raw MIDI over RtMidiOut. All calls come from the engine thread. Holds one
// open RtMidiOut per destination whose port_name matches an enumerated port.
// rescan() re-resolves after hotplug (mold: RealTriggerInput's input rescan).
class RealMidiSender : public MidiSender {
public:
    void set_destinations(const std::vector<spectra::MidiDestination>& dests) override;
    bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) override;
    bool rescan();   // reopen if the port count changed; true if it did

private:
    void resolve();  // (re)open each destination's port by name
    struct Out {
        std::string port_name;
        std::unique_ptr<RtMidiOut> out;   // null if the port is not present
    };
    std::vector<spectra::MidiDestination> dests_;
    std::map<std::string, Out> map_;   // dest_id -> open port
    unsigned int ports_seen_{static_cast<unsigned int>(-1)};
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the impl** `host/src/real_midi_sender.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_midi_sender.h"

namespace spectra::host {

void RealMidiSender::set_destinations(const std::vector<spectra::MidiDestination>& dests) {
    dests_ = dests;
    resolve();
}

void RealMidiSender::resolve() {
    map_.clear();
    try {
        RtMidiOut probe;
        unsigned int n = probe.getPortCount();
        ports_seen_ = n;
        for (const auto& d : dests_) {
            Out o; o.port_name = d.port_name;
            for (unsigned int i = 0; i < n; ++i) {
                if (probe.getPortName(i) == d.port_name) {
                    o.out = std::make_unique<RtMidiOut>();
                    o.out->openPort(i);
                    break;
                }
            }
            map_[d.id] = std::move(o);
        }
    } catch (const RtMidiError&) {
        // Enumeration failed; leave map_ empty, retry on next rescan.
    }
}

bool RealMidiSender::rescan() {
    try {
        RtMidiOut probe;
        unsigned int n = probe.getPortCount();
        if (n == ports_seen_) return false;
        resolve();   // sets ports_seen_ = n
        return true;
    } catch (const RtMidiError&) {
        return false;
    }
}

bool RealMidiSender::send(const std::string& dest_id, const std::vector<std::byte>& bytes) {
    auto it = map_.find(dest_id);
    if (it == map_.end() || !it->second.out) return false;
    std::vector<unsigned char> msg;
    msg.reserve(bytes.size());
    for (std::byte b : bytes) msg.push_back(static_cast<unsigned char>(b));
    try {
        it->second.out->sendMessage(&msg);
    } catch (const RtMidiError&) {
        return false;
    }
    return true;
}

}  // namespace spectra::host
```

- [ ] **Step 3: Register in CMake** — add `src/real_midi_sender.cpp` to the `spectra-obs` target sources only (same list as `real_osc_sender.cpp`).

- [ ] **Step 4: Verify it compiles in the plugin build** (full plugin build happens in Task 17; here just confirm no syntax error by configuring the plugin target). Deferred to Task 17's build. No unit test (RtMidi is hardware).

- [ ] **Step 5: Commit**

```bash
git add host/src/real_midi_sender.h host/src/real_midi_sender.cpp host/CMakeLists.txt
git commit -m "feat(host): RealMidiSender (RtMidiOut + hotplug rescan)"
```

---

### Task 12: Plugin — `list_midi_ports` route + wiring in `plugin_main`

**Files:**
- Modify: `host/include/spectra_host/bridge_routes.h` (add `api_midi_ports` to the `Route` enum)
- Modify: `host/src/bridge_routes.cpp` (map `GET /api/midi_ports` in `route_request`)
- Modify: `host/src/bridge_server.h` (constructor param + members: `MidiSender* midi_`, `midi_ports_` provider + setter)
- Modify: `host/src/bridge_server.cpp` (`case Route::api_midi_ports`; append `midi_` to the 3 `BridgeContext ctx{...}` sites, lines 210/310/338)
- Modify: `host/src/plugin_main.cpp` (globals + wiring)

**Interfaces:**
- Consumes: `RealMidiSender` (Task 11), `MidiCueType` (Task 6), `FeedbackDriver` (Task 10), `MidiSender`/`BridgeContext.midi` (Task 7).
- Produces: `Route::api_midi_ports`; `BridgeServer::set_midi_ports_provider(std::function<std::vector<std::string>()>)`; route `GET /api/midi_ports` -> `{"ports":[...]}`.

- [ ] **Step 1a: Add the Route enum value + mapping.** In `bridge_routes.h`, add `api_midi_ports,` to the `Route` enum next to `api_descriptors`. In `bridge_routes.cpp` `route_request`, after the `/api/descriptors` mapping (line 30-31):

```cpp
    if (r.path == "/api/midi_ports" && r.method == "GET")
        return header_token_ok(r, token) ? Route::api_midi_ports : Route::forbidden;
```

- [ ] **Step 1b: Add the constructor param + members** in `bridge_server.h`. Constructor (line 40) becomes:

```cpp
                 BusManager* buses, ObsBackend& obs, OscSender* osc, MidiSender* midi,
                 QObject* parent = nullptr);
```
Add members next to `OscSender* osc_{nullptr};` (line 75):
```cpp
    MidiSender* midi_{nullptr};
    std::function<std::vector<std::string>()> midi_ports_;
```
Add the setter next to `set_osc_port_writer` (line 51):
```cpp
    void set_midi_ports_provider(std::function<std::vector<std::string>()> p) { midi_ports_ = std::move(p); }
```
Add `#include <spectra_host/midi_sender.h>` and `#include <functional>`/`#include <vector>` if not present. In `bridge_server.cpp`, store the new param in the constructor initializer list next to `osc_(osc)`.

- [ ] **Step 1c: Serve the route** in `bridge_server.cpp` handle() switch, molding the `Route::api_descriptors` case (line 150) which responds synchronously without an engine hop:

```cpp
    case Route::api_midi_ports: {
        nlohmann::json ports = nlohmann::json::array();
        if (midi_ports_) for (const auto& n : midi_ports_()) ports.push_back(n);
        sock->write(QByteArray::fromStdString(
            http_response(200, "application/json", nlohmann::json{{"ports", ports}}.dump())));
        sock->disconnectFromHost();
        return;
    }
```

- [ ] **Step 1d: Wire `ctx.midi`** — append `midi_` to each `BridgeContext ctx{e, buses_, session_, osc_};` in `bridge_server.cpp` (lines 210, 310, 338):

```cpp
            BridgeContext ctx{e, buses_, session_, osc_, midi_};
```

- [ ] **Step 2: Add the plugin globals** in `plugin_main.cpp` near `g_osc` (line 52) and `g_triggers` (line 60):

```cpp
#include "real_midi_sender.h"
#include <spectra_host/midi_cue.h>
#include <spectra_host/feedback.h>
// ...
std::unique_ptr<RealMidiSender> g_midi;
std::unique_ptr<spectra::host::FeedbackDriver> g_feedback;
QTimer* g_midi_rescan = nullptr;
```

- [ ] **Step 3: Register the cue-type + feedback driver** near `g_osc` registration (line 143-144):

```cpp
    g_midi = std::make_unique<RealMidiSender>();
    g_registry.register_type(std::make_shared<MidiCueType>(*g_midi));
```

After the engine + bridge exist (the engine is `g_engine`, an `EngineThread`; `g_bus` is the `EventBus`), create the driver:

```cpp
    g_feedback = std::make_unique<spectra::host::FeedbackDriver>(*g_engine, g_bus, *g_midi);
```

- [ ] **Step 4: Pass the sender to the bridge** — in `plugin_main.cpp`, the `BridgeServer` is constructed at line 190-191:
```cpp
    g_bridge = new spectra::host::BridgeServer(*g_engine, g_bus, g_registry,
                                               &g_session, g_buses.get(), g_backend, g_osc.get());
```
Add `g_midi.get()` after `g_osc.get()` (matching the new constructor param from Step 1b):
```cpp
    g_bridge = new spectra::host::BridgeServer(*g_engine, g_bus, g_registry,
                                               &g_session, g_buses.get(), g_backend,
                                               g_osc.get(), g_midi.get());
```
The `ctx.midi` wiring inside the bridge is already done in Step 1d. (The trigger dispatch at line 218 and autosave at line 247 build their own `BridgeContext` without `midi`; they do not send MIDI, so leaving `midi` defaulted to `nullptr` there is correct.)

- [ ] **Step 5: Provide the ports provider + rescan timer** after `g_bridge` starts:

```cpp
    g_bridge->set_midi_ports_provider([]() -> std::vector<std::string> {
        std::vector<std::string> names;
        try {
            RtMidiOut probe;
            unsigned int n = probe.getPortCount();
            for (unsigned int i = 0; i < n; ++i) names.push_back(probe.getPortName(i));
        } catch (const RtMidiError&) {}
        return names;
    });

    // Output-port hotplug: rescan on a timer; on change, resync feedback LEDs.
    g_midi_rescan = new QTimer();
    g_midi_rescan->setInterval(1500);
    QObject::connect(g_midi_rescan, &QTimer::timeout, [] {
        if (g_midi && g_midi->rescan() && g_feedback) g_feedback->resync();
    });
    g_midi_rescan->start();
```

Add `#include <RtMidi.h>` to `plugin_main.cpp` if not already present.

- [ ] **Step 6: Teardown** — in the module unload path (where `g_triggers`/`g_osc` are torn down), stop the timer and reset in the right order: stop `g_midi_rescan`, destroy `g_feedback` (unsubscribes from the bus) BEFORE the engine is joined/destroyed, then `g_midi`. Mirror the existing teardown ordering (the trigger listener is stopped before the engine join).

- [ ] **Step 7: Build check** deferred to Task 17 (full plugin build). Commit.

```bash
git add host/src/bridge_server.h host/src/bridge_server.cpp host/src/plugin_main.cpp
git commit -m "feat(plugin): wire MIDI sender, cue-type, feedback driver, ports route"
```

---

### Task 13: UI — `midi_messages.mjs` pure module + node test

**Files:**
- Create: `host/data/ui/midi_messages.mjs`
- Test: `host/data/ui/midi_messages.test.mjs` (new)

**Interfaces:**
- Produces: `TYPES` (`["note_on","note_off","cc","program_change"]`), `parseMessages(value)`, `addMessage(msgs)`, `removeMessage(msgs,i)`, `setField(msgs,i,field,value)` — immutable-array ops (mold `osc_args.mjs`).

- [ ] **Step 1: Write the failing test**

```js
// host/data/ui/midi_messages.test.mjs
import assert from "node:assert";
import { TYPES, parseMessages, addMessage, removeMessage, setField } from "./midi_messages.mjs";

assert.deepStrictEqual(TYPES, ["note_on", "note_off", "cc", "program_change"]);
assert.deepStrictEqual(parseMessages(null), []);
let m = addMessage([]);
assert.strictEqual(m.length, 1);
assert.strictEqual(m[0].type, "note_on");
m = setField(m, 0, "number", 60);
assert.strictEqual(m[0].number, 60);
m = setField(m, 0, "type", "cc");
assert.strictEqual(m[0].type, "cc");
m = removeMessage(m, 0);
assert.strictEqual(m.length, 0);
console.log("midi_messages.mjs OK");
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node host/data/ui/midi_messages.test.mjs`
Expected: FAIL — module not found.

- [ ] **Step 3: Write the module**

```js
// host/data/ui/midi_messages.mjs
// Pure logic for the MIDI messages editor. No DOM. Immutable-array style
// (mirrors osc_args.mjs / the sends editor).
export const TYPES = ["note_on", "note_off", "cc", "program_change"];

export function parseMessages(value) {
  return Array.isArray(value) ? value : [];
}

export function addMessage(msgs) {
  return [...msgs, { type: "note_on", channel: 1, number: 60, value: 100 }];
}

export function removeMessage(msgs, i) {
  return msgs.filter((_, k) => k !== i);
}

export function setField(msgs, i, field, value) {
  return msgs.map((m, k) => (k === i ? { ...m, [field]: value } : m));
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node host/data/ui/midi_messages.test.mjs`
Expected: `midi_messages.mjs OK`.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/midi_messages.mjs host/data/ui/midi_messages.test.mjs
git commit -m "feat(ui): midi_messages pure module"
```

---

### Task 14: UI — MIDI tab + inspector fields + icon + strings

**Files:**
- Create: `host/data/ui/midi_destinations.js`
- Modify: `host/data/ui/api.js` (add `getMidiPorts()` GET helper, mold `getDescriptors` line 33-37)
- Modify: `host/data/ui/inspector.js` (add field kinds `midi_destination` and `midi_messages`, molding the `osc_destination` and `osc_args` cases)
- Modify: `host/data/ui/layout.mjs` (add `if (chosen === "midi") return "midi";` in `resolveBottomTab`, line 64)
- Modify: `host/data/ui/app.js` (import panel + setStrings; fetch ports at init; add the "MIDI" tab button near the OSC one line 698; render `MidiDestinationsPanel` in the tab switch line 717; register the `midi` cue icon)
- Modify: `host/data/ui/strings.json` (add keys)

**Interfaces:**
- Consumes: `postCmd` (`/api.js`), `/api/midi_ports` route (Task 12), `midi_destination`/`midi_messages` inspector kinds.

- [ ] **Step 1: Write `midi_destinations.js`** (mold `osc_destinations.js`). No hooks — the codebase's components are stateless and import only `h`+`htm` (verified: no file imports `useState`/`useEffect`). The live port list arrives as the `ports` prop, fetched by `app.js` (Step 4); the port field is a free-text `input` with a `<datalist>` for the dropdown, so it works even when `ports` is empty:

```js
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Named MIDI output targets (port_name). Mold: osc_destinations.js. `ports` is
// the enumerated output-port name list (from /api/midi_ports via app.js).
export function MidiDestinationsPanel({ st, ports = [] }) {
  if (!st.show) return null;
  const dests = st.show.midi_destinations || [];
  const edit = (d, patch) =>
    postCmd("edit_midi_destination", {
      destination: { id: d.id, name: d.name, port_name: d.port_name, ...patch },
    });
  return html`<div class="midi-dests">
    ${dests.map((d) => html`
      <div class="midi-dest-row">
        <input type="text" value=${d.name} placeholder=${S.midi_name || "Name"}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" list="midi-port-list" value=${d.port_name}
          placeholder=${S.midi_port || "Output port"}
          onChange=${(e) => edit(d, { port_name: e.target.value })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_midi_destination", { destination_id: d.id })}>✕</button>
      </div>`)}
    <datalist id="midi-port-list">
      ${ports.map((p) => html`<option value=${p}></option>`)}
    </datalist>
    <button onClick=${() => postCmd("add_midi_destination", { name: "Destination", port_name: ports[0] || "" })}>
      ${S.midi_add_dest || "Add destination"}</button>
  </div>`;
}
```

- [ ] **Step 2: Add inspector field kinds** in `inspector.js` — find the `case "osc_destination":` and `case "osc_args":` blocks and add siblings:
  - `midi_destination`: identical to `osc_destination` but reads `st.show.midi_destinations` for the `Dropdown` options and commits the chosen destination id.
  - `midi_messages`: mold `osc_args` but with the four MIDI types and channel/number/value inputs; use `midi_messages.mjs` for the array ops. Import `import { TYPES, parseMessages, addMessage, removeMessage, setField } from "/midi_messages.mjs";`. Each row: a `Dropdown` of `TYPES` + numeric inputs for `channel` (1..16), `number` (0..127), `value` (0..127; hidden for `program_change`).

Reproduce the exact `osc_args` row JSX with the field set swapped. (Read `inspector.js`'s `osc_args` case and transcribe it with the MIDI fields.)

- [ ] **Step 3: `resolveBottomTab`** in `layout.mjs` line 64, add above the `osc` line:

```js
  if (chosen === "midi") return "midi";
```

- [ ] **Step 3b: Add the GET helper** in `api.js`, molding `getDescriptors` (line 33-37):

```js
export async function getMidiPorts() {
  const res = await fetch("/api/midi_ports", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("midi_ports " + res.status);
  return res.json();   // { ports: [...] }
}
```

- [ ] **Step 4: Wire the tab in `app.js`**:
  - Import (line 8 area): `import { MidiDestinationsPanel, setStrings as setMidiStrings } from "/midi_destinations.js";` and add `getMidiPorts` to the existing `/api.js` import.
  - Call `setMidiStrings(strings)` wherever the other `setStrings` are called.
  - Fetch ports once at init, next to where `getDescriptors()` is awaited during startup, and stash into the app's ui state object (the same object that already holds `uiState.previewState`/`uiState.learningId`):
    ```js
    getMidiPorts().then((j) => { uiState.midiPorts = j.ports || []; /* trigger a re-render as the file does after async loads */ }).catch(() => {});
    ```
    Match the file's existing "update state then re-render" idiom (e.g. how it stores descriptors). If ports must live in the render scope, follow the same channel the descriptors use.
  - Tab button after the OSC button (line 699):
    ```js
    <button class=${tab === "midi" ? "active" : ""}
      onClick=${() => setBottomTab("midi")}>${S.tab_midi || "MIDI"}</button>
    ```
  - Panel render after the `osc` branch (line 718), passing the ports prop:
    ```js
    : tab === "midi"
    ? html`<${MidiDestinationsPanel} st=${st} ports=${uiState.midiPorts || []} />`
    ```
  - Register the `midi` cue icon wherever the cue-type icons are mapped (grep `osc` in the icon map; add a `midi` glyph in the same emoji-free style as the others).

- [ ] **Step 5: Add strings** in `strings.json`:

```json
"tab_midi": "MIDI",
"midi_name": "Name",
"midi_port": "Output port",
"midi_add_dest": "Add destination"
```

- [ ] **Step 6: Manual smoke of the module** (offline probe covers the DOM in Task 16). Commit.

```bash
git add host/data/ui/midi_destinations.js host/data/ui/api.js host/data/ui/inspector.js host/data/ui/layout.mjs host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(ui): MIDI tab, destination manager, inspector fields, icon"
```

---

### Task 15: UI — Feedback tab

**Files:**
- Create: `host/data/ui/feedback.js`
- Modify: `host/data/ui/layout.mjs` (`if (chosen === "feedback") return "feedback";`)
- Modify: `host/data/ui/app.js` (import + "Feedback" tab button + panel render)
- Modify: `host/data/ui/strings.json` (keys)

**Interfaces:**
- Consumes: `postCmd`, `st.show.feedback`, `st.show.midi_destinations`.

- [ ] **Step 1: Write `feedback.js`** (mold `osc_destinations.js` + the state/output editors). A row per binding: a state-kind `Dropdown` (`cue`/`action_button`/`transport`) with kind-specific param inputs, an output block (destination `Dropdown` from `st.show.midi_destinations`, type `Dropdown` `note_on`/`cc`, channel/number/on_value/off_value inputs), an enabled checkbox, and a remove button; plus an "Add feedback" button.

```js
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const STATE_KINDS = ["cue", "action_button", "transport"];
const OUT_TYPES = ["note_on", "cc"];

export function FeedbackPanel({ st }) {
  if (!st.show) return null;
  const rows = st.show.feedback || [];
  const dests = st.show.midi_destinations || [];
  const edit = (f, patch) =>
    postCmd("edit_feedback", { feedback: { ...f, ...patch } });
  const editOut = (f, patch) => edit(f, { output: { ...f.output, ...patch } });
  const editState = (f, patch) => edit(f, { state: { ...f.state, ...patch } });
  const num = (e) => parseInt(e.target.value, 10);
  return html`<div class="feedback-panel">
    ${rows.map((f) => html`
      <div class="feedback-row">
        <input type="checkbox" checked=${f.enabled}
          onChange=${(e) => edit(f, { enabled: e.target.checked })} />
        <select value=${f.state.kind}
          onChange=${(e) => editState(f, { kind: e.target.value, params: {} })}>
          ${STATE_KINDS.map((k) => html`<option value=${k}>${k}</option>`)}
        </select>
        ${f.state.kind === "cue"
          ? html`<input type="text" placeholder="cue id" value=${f.state.params.cue_id || ""}
              onChange=${(e) => editState(f, { params: { cue_id: e.target.value } })} />`
          : f.state.kind === "action_button"
          ? html`<input type="number" placeholder="page" value=${f.state.params.page || 0}
                onChange=${(e) => editState(f, { params: { ...f.state.params, page: num(e) } })} />
              <input type="number" placeholder="row" value=${f.state.params.row || 0}
                onChange=${(e) => editState(f, { params: { ...f.state.params, row: num(e) } })} />
              <input type="number" placeholder="col" value=${f.state.params.col || 0}
                onChange=${(e) => editState(f, { params: { ...f.state.params, col: num(e) } })} />`
          : html`<select value=${f.state.params.op || "pause"}
              onChange=${(e) => editState(f, { params: { op: e.target.value } })}>
                <option value="pause">paused</option><option value="resume">running</option>
              </select>`}
        <select value=${f.output.destination}
          onChange=${(e) => editOut(f, { destination: e.target.value })}>
          ${dests.map((d) => html`<option value=${d.id}>${d.name}</option>`)}
        </select>
        <select value=${f.output.type} onChange=${(e) => editOut(f, { type: e.target.value })}>
          ${OUT_TYPES.map((t) => html`<option value=${t}>${t}</option>`)}
        </select>
        <input type="number" min="1" max="16" value=${f.output.channel}
          onChange=${(e) => editOut(f, { channel: num(e) })} title="ch" />
        <input type="number" min="0" max="127" value=${f.output.number}
          onChange=${(e) => editOut(f, { number: num(e) })} title="note/cc" />
        <input type="number" min="0" max="127" value=${f.output.on_value}
          onChange=${(e) => editOut(f, { on_value: num(e) })} title="on" />
        <input type="number" min="0" max="127" value=${f.output.off_value}
          onChange=${(e) => editOut(f, { off_value: num(e) })} title="off" />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_feedback", { feedback_id: f.id })}>✕</button>
      </div>`)}
    <button onClick=${() => postCmd("add_feedback", {
      state: { kind: "cue", params: {} },
      output: { destination: dests[0] ? dests[0].id : "", type: "note_on",
                channel: 1, number: 0, on_value: 127, off_value: 0 } })}>
      ${S.feedback_add || "Add feedback"}</button>
  </div>`;
}
```

Note: this uses native `<select>` (the s33 rule warns native selects can corrupt Preact commits in the CEF). If the probe or live smoke shows corruption, swap these for the project `Dropdown` component (mold the OSC tab's usage). Start with native for brevity; the TODO to migrate already exists.

- [ ] **Step 2: `resolveBottomTab`** in `layout.mjs`, add:

```js
  if (chosen === "feedback") return "feedback";
```

- [ ] **Step 3: Wire in `app.js`**:
  - Import: `import { FeedbackPanel, setStrings as setFeedbackStrings } from "/feedback.js";`
  - `setFeedbackStrings(strings)` with the others.
  - Tab button after the MIDI one:
    ```js
    <button class=${tab === "feedback" ? "active" : ""}
      onClick=${() => setBottomTab("feedback")}>${S.tab_feedback || "Feedback"}</button>
    ```
  - Panel render:
    ```js
    : tab === "feedback"
    ? html`<${FeedbackPanel} st=${st} />`
    ```

- [ ] **Step 4: Strings** in `strings.json`:

```json
"tab_feedback": "Feedback",
"feedback_add": "Add feedback"
```

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/feedback.js host/data/ui/layout.mjs host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(ui): Feedback tab (LED bindings)"
```

---

### Task 16: Offline verification — full test suites + CDP probe

**Files:**
- Create: `tools/debug/probe_midi_feedback.py` (mold `tools/debug/probe_trigger.py`)

- [ ] **Step 1: Run core + host suites**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: all PASS, no regression vs the s73 baseline (core 845/231, host 1152/290 — expect higher counts).

- [ ] **Step 2: Run node module tests**

Run: `node host/data/ui/midi_messages.test.mjs`
Expected: OK.

- [ ] **Step 3: Write the CDP probe** `tools/debug/probe_midi_feedback.py` (mold `probe_trigger.py`): against the dev_server, load the panel with `--window-size 1400,1400`, and exercise:
  - open the **MIDI** tab, `add_midi_destination`, verify a row appears;
  - create a `midi` cue from the palette, open its inspector, verify the `midi_destination` dropdown + a `midi_messages` row add;
  - open the **Feedback** tab, `add_feedback`, verify a row appears and `edit_feedback` commits;
  - assert no `Runtime.exceptionThrown` throughout (mold the probe's exception listener).

Follow the CDP traps in `state.md` (double-nested `Runtime.evaluate` result, fresh `Page.navigate` before each drag gesture, `awaitPromise:true`+`returnByValue:true`).

- [ ] **Step 4: Run the probe**

Run: `python tools/debug/probe_midi_feedback.py`
Expected: PROBE OK, no exceptions.

- [ ] **Step 5: Commit**

```bash
git add tools/debug/probe_midi_feedback.py
git commit -m "test(ui): CDP probe for MIDI tab, cue, feedback tab"
```

---

### Task 17: Plugin build + deploy + live smoke with loopMIDI

**Files:** none (build + deploy + manual/automated smoke)

**Interfaces:** consumes the whole slice.

- [ ] **Step 1: Configure + build the plugin**

Run (single line, absolute `<repo>`):
```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
```
Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs > build.log 2>&1; echo EXIT=$?`
Expected: `EXIT=0`. (Do NOT pipe through `tail` — that masks the compiler exit code, s73 lesson.) Confirm the fresh `.dll` by mtime and by grepping the binary for the new literals: `press_button`, `add_midi_destination`, `add_feedback`, `midi_ports`, `OSC input on port` (regression), and that `real_midi_sender`/`midi_cue`/`feedback` object files are in the build.

- [ ] **Step 2: Install loopMIDI** (virtual MIDI port, so MIDI in+out can be exercised without hardware). Download + silent-install loopMIDI (Tobias Erichsen); create one virtual port named e.g. `spectra-loop`. The assistant may install it; record the exact steps in the smoke note.

- [ ] **Step 3: Deploy** — close OBS cleanly (never `-Force`; s73 lesson — a forced kill triggers Safe Mode on next launch). Copy `host/build-plugin/RelWithDebInfo/spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (back up the prior dll with a timestamp), and copy the changed `data/ui` files (`midi_destinations.js`, `midi_messages.mjs`, `feedback.js`, `api.js`, `inspector.js`, `layout.mjs`, `app.js`, `strings.json`) to the install `data\`. Relaunch OBS (Steam), choose Normal launch.

- [ ] **Step 4: Verify the log** shows `bridge on`, `OSC input on port 9000` (regression), and no crash. Confirm `/api/midi_ports` returns the loopMIDI port (fetch via the bridge token, mold the s73 smoke).

- [ ] **Step 5: MIDI-out smoke** — via the bridge: `add_midi_destination` with `port_name` = the loopMIDI port; create a `midi` cue targeting it with a `note_on` message; GO the cue; confirm the note arrives on the loopMIDI port using a MIDI monitor listening on the same virtual port (a small Python `mido`/`python-rtmidi` listener in `tools/debug/`, or an existing monitor). Confirm the exact 3 bytes.

- [ ] **Step 6: MIDI-in smoke (closes the s73 gap)** — send a MIDI note into the loopMIDI port from a sender (Python `python-rtmidi` out). With a trigger bound (s73) to that note, confirm the action fires (e.g., transport pause). This exercises `RtMidi -> parse_midi -> dispatch` end-to-end for the first time.

- [ ] **Step 7: Feedback smoke** — add a `feedback` binding (state `transport`, op `pause`, output to the loopMIDI port, `note_on` ch1 note40 on127/off0). Toggle transport pause via the bridge; confirm the monitor receives `note_on 40 127` on pause and `note_on 40 0` on resume. Then a `cue`-state binding: GO a long cue and confirm the LED-on message; stop it and confirm the off message.

- [ ] **Step 8: Record the smoke result** in `state.md` (History, session note) and update the Plan/TODO. Commit any smoke tooling added under `tools/debug/`.

```bash
git add tools/debug/  state.md
git commit -m "docs: record MIDI output + feedback live smoke (point 7 slice 3)"
```

---

## Self-Review

**Spec coverage:**
- A. MIDI runtime: destinations (T1/T2), seam+encoder (T5/T6), real sender + hotplug (T11), ports query (T12). ✓
- B. MIDI-out cue: cue-type (T6), inspector fields + tab (T14). ✓
- C. Feedback: model+commands (T3/T4/T8), feedback_active+resolve_button_cue (T9), FeedbackDriver (T10), UI tab (T15). ✓
- D. Wiring: plugin_main (T12). ✓
- Persistence + snapshot via show_io: T1 (midi_dest) + T3 (feedback). ✓
- Verification: offline+probe (T16), live smoke incl. loopMIDI closing the s73 MIDI-in gap (T17). ✓
- Hotplug decision (a): T11 rescan + T12 timer + FeedbackDriver.resync (T10). ✓

**Placeholder scan (post gap-check):** verified against code and fixed inline —
- T1/T3 round-trip tests now use the real entry points `show_to_json`/`show_from_json` (were the non-existent `write_show_to_string`/`read_show_from_string`).
- Snapshot delivery to the UI confirmed: `bridge_snapshot.cpp:47` embeds `show_to_json(engine.show())`, so T1/T3 reach `st.show.midi_destinations`/`st.show.feedback` with no extra snapshot work.
- `PropertyDescriptor` item shape confirmed `{key,label,kind,extra}` (`bridge_snapshot.cpp:36`), matching the MidiCueType descriptor.
- T12 route made concrete: `Route::api_midi_ports` enum + `route_request` mapping + `handle()` case (mold `api_descriptors`), not a fictional `if (path==...)`/`json_response`.
- T12 `ctx.midi` wiring made concrete: `BridgeServer` constructor gains `MidiSender* midi`, the 3 `BridgeContext ctx{...}` sites (lines 210/310/338) append `midi_`, and `plugin_main` passes `g_midi.get()`.
- T14 removed preact hooks (`useState`/`useEffect`) — the codebase uses none; ports now arrive as a prop via a new `api.js` `getMidiPorts()` helper fetched at init (mold `getDescriptors`), with a free-text + `<datalist>` field that degrades gracefully when empty.

The remaining "read the mold and transcribe" pointer (T14 Step 2, the `osc_args` inspector case) is a locate-the-exact-code instruction, not a vague placeholder. No `TODO`/`TBD`.

**Type consistency:** `MidiDestination{id,name,port_name}`, `FeedbackState{kind,params}`, `FeedbackOutput{destination,type,channel,number,on_value,off_value}`, `FeedbackBinding{id,state,output,enabled}`, `MidiMsg{type,channel,number,value}`, `MidiSender::{set_destinations,send}`, `FeedbackDriver::{reevaluate(engine,reset),resync}` are used identically across tasks. Command names `Add/Edit/RemoveMidiDestinationCommand`, `Add/Edit/RemoveFeedbackCommand` consistent. Bridge command names `add/edit/remove_midi_destination`, `add/edit/remove_feedback`, `midi_ports` consistent between host tasks and UI tasks.
