# MIDI/OSC Input Triggers — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let an incoming MIDI or OSC message trigger an action in spectra (Action Button, transport, cue, or any bridge command), assignable by Learn or by hand.

**Architecture:** Bindings (`TriggerBinding{source, action}`) live in the core `Show` (data only, like `Bus`/`OscDestination`); `action` is `{kind, params-opaque}`, an open catalog. The real listener (QUdpSocket + RtMidi, plugin-only) produces an `InboundMessage` and posts it to the engine; matching against `show().triggers` and dispatch run on the engine thread, translating each action to an `apply_command` body — so the four action kinds reuse the existing command dispatch. `EngineThread::post` is thread-safe (mutex+deque), so the RtMidi callback posts directly. Learn and the CC rising-edge state live in `SessionState` (engine-thread-owned).

**Tech Stack:** C++17 (core + host), Catch2 tests, nlohmann::json, Qt6 (`QUdpSocket`, `QTimer` — Qt6::Network already linked), RtMidi (new dep, plugin-only), Preact/htm panel UI, Python `dev_server.py` + CDP probe.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-07-28-spectra-midi-osc-input-design.md`.
- Core stays free of OBS/Qt/RtMidi. Parsing (`parse_midi`, OSC decode) is pure host, in both targets.
- Bindings are core data; `action.params` is opaque JSON. No `format_version` bump (additive).
- Do both protocols. No "v1/later" scope cuts — the action catalog is an open extension point (memory: spectra-no-mvp-philosophy).
- MIDI messages handled: Note-On (velocity 0 = off, ignored), Control Change (rising cross of value ≥ 64), Program Change. Note-Off ignored. Value (velocity/CC) is propagated on `InboundMessage`.
- Multiple bindings may share a source; the dispatcher runs all that match.
- Network safety: a `command` action arriving from a non-loopback OSC datagram is subject to `command_needs_loopback` (mold s69). MIDI is always local.
- RtMidi is plugin-only (never in `spectra-host-tests`), mold `real_osc_sender.cpp`. Windows: define `__WINDOWS_MM__`, link `winmm`.
- No product names in code comments (memory: spectra-no-product-names-in-code).
- CMake not on PATH: prefix `C:\Program Files\CMake\bin`. Use absolute paths / `-S`/`-B`.
- Build/run tests:
  - Core: `cmake -S core -B core/build && cmake --build core/build --config Debug` → run `core\build\Debug\spectra-core-tests.exe`.
  - Host: `cmake -S host -B host/build && cmake --build host/build --config Debug` → run `host\build\Debug\spectra-host-tests.exe`.
  - Filter a tag, e.g. `spectra-host-tests.exe "[trigger]"`.

---

## File Structure

**Core (data only):**
- `core/include/spectra/show.h` — `TriggerSource`, `TriggerAction`, `TriggerBinding`; `Show::triggers`; `find_trigger`.
- `core/src/show.cpp` — `find_trigger` impl.
- `core/src/show_io.cpp` — `trigger_to_json`/`trigger_from_json` + serialize in `show_to_json`/`show_from_json`.
- `core/include/spectra/commands.h` — `AddTriggerCommand`, `EditTriggerCommand` (inline), `RemoveTriggerCommand` (declared).
- `core/src/commands.cpp` — `RemoveTriggerCommand::apply`/`revert`.
- `core/tests/test_trigger.cpp` — round-trip + find + commands + undo.

**Host (logic, pure — both targets):**
- `host/include/spectra_host/inbound_message.h` — `InboundMessage`.
- `host/include/spectra_host/midi_parse.h` + `host/src/midi_parse.cpp` — `parse_midi`.
- `host/src/osc_message.cpp` (+ header) — add `decode_address`.
- `host/include/spectra_host/trigger_input.h` — `TriggerInput` seam.
- `host/tests/fake_trigger_input.h` — fake with `inject`.
- `host/include/spectra_host/trigger_dispatch.h` + `host/src/trigger_dispatch.cpp` — `source_matches`, `action_to_command`, `dispatch_trigger`.
- `host/include/spectra_host/bridge_commands.h` — `SessionState` gains `learning`, `last_captured`, `cc_last`.
- `host/src/bridge_commands.cpp` — `next`/`prev`/`press_button`; trigger commands; learn commands.
- `host/src/app_settings.cpp` + header — `osc_input_port`.
- `host/tests/test_midi_parse.cpp`, `test_trigger_dispatch.cpp`, `test_trigger_commands.cpp`, `test_app_settings.cpp` (extend), `test_bridge_routes.cpp` (extend).

**Host (plugin-only — Qt/RtMidi):**
- `host/third_party/rtmidi/RtMidi.cpp` + `RtMidi.h` — vendored dep.
- `host/src/real_trigger_input.h` + `.cpp` — QUdpSocket + RtMidi listener.
- `host/src/bridge_server.h`/`.cpp` — `set_osc_input_port` handler + osc-port writer + osc listener restart hook.
- `host/src/plugin_main.cpp` — create listener, wire `on_message`→post→dispatch, lifetime.
- `host/CMakeLists.txt` — RtMidi source + `__WINDOWS_MM__` + `winmm` (plugin target only); new pure sources in both targets.

**UI + tooling:**
- `host/data/ui/trigger_source.mjs` + `trigger_source.test.mjs` — pure source formatting + parsing.
- `host/data/ui/triggers.js` — Control panel (bindings list, Learn, action editor).
- `host/data/ui/app.js` — bottom-panel "Control" tab + Learn poll state.
- `host/data/ui/strings.json` — new labels.
- `host/tools/dev_server.py` — triggers in snapshot + commands + simulated inject/learn.
- `tools/debug/probe_trigger.py` — offline CDP probe.
- `tools/debug/osc_send.py` — OSC datagram sender for the real smoke.

---

## Task 1: Core — TriggerBinding data model + persistence

**Files:**
- Modify: `core/include/spectra/show.h`
- Modify: `core/src/show.cpp`
- Modify: `core/src/show_io.cpp`
- Create: `core/tests/test_trigger.cpp`
- Modify: `core/CMakeLists.txt` (add the test file to the core tests executable source list)

**Interfaces:**
- Produces: `struct TriggerSource{std::string kind; int channel; int number; std::string address;}`;
  `struct TriggerAction{std::string kind; nlohmann::json params;}`;
  `struct TriggerBinding{std::string id; TriggerSource source; TriggerAction action; bool enabled;}`;
  `std::vector<TriggerBinding> Show::triggers;`; `TriggerBinding* Show::find_trigger(const std::string& id);`;
  `show_to_json`/`show_from_json` round-trip the `"triggers"` array.

- [ ] **Step 1: Write the failing test**

Create `core/tests/test_trigger.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>

using namespace spectra;

TEST_CASE("trigger bindings round-trip through show json", "[trigger]") {
    Show s;
    TriggerBinding b;
    b.id = "t1";
    b.enabled = true;
    b.source = TriggerSource{"midi_note", 1, 60, ""};
    b.action = TriggerAction{"transport", {{"op", "go"}}};
    s.triggers.push_back(b);

    TriggerBinding b2;
    b2.id = "t2";
    b2.source = TriggerSource{"osc", 0, 0, "/spectra/go"};
    b2.action = TriggerAction{"cue", {{"cue_id", "c9"}, {"mode", "select"}}};
    s.triggers.push_back(b2);

    nlohmann::json j = show_to_json(s);
    REQUIRE(j["triggers"].size() == 2);
    REQUIRE(j["triggers"][0]["source"]["kind"] == "midi_note");
    REQUIRE(j["triggers"][0]["source"]["number"] == 60);
    REQUIRE(j["triggers"][0]["action"]["kind"] == "transport");
    REQUIRE(j["triggers"][1]["source"]["address"] == "/spectra/go");

    ShowParseResult r = show_from_json(j);
    REQUIRE(r.ok);
    Show back = r.show;
    REQUIRE(back.triggers.size() == 2);
    TriggerBinding* f = back.find_trigger("t1");
    REQUIRE(f != nullptr);
    REQUIRE(f->source.channel == 1);
    REQUIRE(f->action.params["op"] == "go");
    REQUIRE(back.find_trigger("t2")->source.address == "/spectra/go");
    REQUIRE(back.find_trigger("nope") == nullptr);
}

TEST_CASE("a show with no triggers key loads as empty", "[trigger]") {
    ShowParseResult r = show_from_json(nlohmann::json{{"format_version", 1}});
    REQUIRE(r.ok);
    REQUIRE(r.show.triggers.empty());
}
```

Add `tests/test_trigger.cpp` to the `add_executable(spectra-core-tests ...)` list in `core/CMakeLists.txt` (after the last existing test entry). `show.cpp`/`show_io.cpp` are already in the `spectra-core` library.

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" -S core -B core/build && "C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug`
Expected: compile error — `TriggerSource`/`TriggerAction`/`TriggerBinding`/`triggers`/`find_trigger` undefined.

- [ ] **Step 3: Add the structs and Show members**

In `core/include/spectra/show.h`, after the `OscDestination` struct (ends `};` near line 43), add:

```cpp
// A control-surface message that activates a binding. Pure protocol data; the
// host opens the sockets/MIDI ports. `kind` is "midi_note" / "midi_cc" /
// "midi_pc" / "osc". MIDI uses channel (1..16) + number (note or cc/program #);
// OSC uses address.
struct TriggerSource {
    std::string kind;
    int channel{0};
    int number{0};
    std::string address;
};

// What a binding runs. Open catalog: "action_button" / "transport" / "cue" /
// "command". `params` is opaque per kind (the host executes it) — the core never
// learns the catalog, so adding a kind is host-only.
struct TriggerAction {
    std::string kind;
    nlohmann::json params = nlohmann::json::object();
};

// One input binding: a source maps to an action. Several may share a source.
struct TriggerBinding {
    std::string id;
    TriggerSource source;
    TriggerAction action;
    bool enabled{true};
};
```

In the `Show` struct, next to `std::vector<OscDestination> osc_destinations;`, add:

```cpp
    std::vector<TriggerBinding> triggers;
```

and next to `OscDestination* find_osc_destination(const std::string& id);` declare:

```cpp
    TriggerBinding* find_trigger(const std::string& id);
```

- [ ] **Step 4: Implement find + serialization**

In `core/src/show.cpp`, after `Show::find_osc_destination`, add:

```cpp
TriggerBinding* Show::find_trigger(const std::string& id) {
    for (TriggerBinding& t : triggers)
        if (t.id == id) return &t;
    return nullptr;
}
```

In `core/src/show_io.cpp`, after `osc_dest_from_json`, add:

```cpp
nlohmann::json trigger_to_json(const TriggerBinding& t) {
    return {
        {"id", t.id},
        {"enabled", t.enabled},
        {"source", {{"kind", t.source.kind}, {"channel", t.source.channel},
                    {"number", t.source.number}, {"address", t.source.address}}},
        {"action", {{"kind", t.action.kind}, {"params", t.action.params}}},
    };
}

TriggerBinding trigger_from_json(const nlohmann::json& j) {
    TriggerBinding t;
    t.id = j.value("id", new_id());
    t.enabled = j.value("enabled", true);
    const auto& js = j.value("source", nlohmann::json::object());
    t.source.kind = js.value("kind", "");
    t.source.channel = js.value("channel", 0);
    t.source.number = js.value("number", 0);
    t.source.address = js.value("address", "");
    const auto& ja = j.value("action", nlohmann::json::object());
    t.action.kind = ja.value("kind", "");
    t.action.params = ja.value("params", nlohmann::json::object());
    return t;
}
```

In `show_to_json`, right after the `osc_destinations` block (~line 310), add:

```cpp
    j["triggers"] = nlohmann::json::array();
    for (const TriggerBinding& t : show.triggers) j["triggers"].push_back(trigger_to_json(t));
```

In `show_from_json`, right after the `osc_destinations` loop (~line 380), add:

```cpp
        for (const auto& jt : j.value("triggers", nlohmann::json::array()))
            s.triggers.push_back(trigger_from_json(jt));
```

Mirror how `osc_dest_to_json`/`osc_dest_from_json` are forward-declared/placed in this file, if the style needs it.

- [ ] **Step 5: Run test to verify it passes**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[trigger]"`
Expected: PASS (2 cases).

- [ ] **Step 6: Run the full core suite (no regression)**

Run: `core\build\Debug\spectra-core-tests.exe`
Expected: all PASS.

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/src/show_io.cpp core/tests/test_trigger.cpp core/CMakeLists.txt
git commit -m "feat(core): TriggerBinding data model + show_io round-trip"
```

---

## Task 2: Core — trigger commands (add/edit/remove + undo)

**Files:**
- Modify: `core/include/spectra/commands.h`
- Modify: `core/src/commands.cpp`
- Modify: `core/tests/test_trigger.cpp`

**Interfaces:**
- Consumes: `TriggerBinding`, `Show::triggers`, `Show::find_trigger` (Task 1).
- Produces: `AddTriggerCommand(TriggerBinding)`, `EditTriggerCommand(TriggerBinding before, TriggerBinding after)`, `RemoveTriggerCommand(std::string id)`. All `spectra::Command`s; remove restores same id + index on `revert`.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_trigger.cpp`:

```cpp
#include <spectra/commands.h>

TEST_CASE("add/edit/remove trigger commands with undo", "[trigger]") {
    Show s;
    TriggerBinding b;
    b.id = "t1";
    b.source = TriggerSource{"midi_note", 1, 60, ""};
    b.action = TriggerAction{"transport", {{"op", "go"}}};

    AddTriggerCommand add(b);
    add.apply(s);
    REQUIRE(s.triggers.size() == 1);

    TriggerBinding after = b;
    after.action.params = {{"op", "panic"}};
    EditTriggerCommand edit(b, after);
    edit.apply(s);
    REQUIRE(s.find_trigger("t1")->action.params["op"] == "panic");
    edit.revert(s);
    REQUIRE(s.find_trigger("t1")->action.params["op"] == "go");

    RemoveTriggerCommand rm("t1");
    rm.apply(s);
    REQUIRE(s.find_trigger("t1") == nullptr);
    rm.revert(s);
    REQUIRE(s.find_trigger("t1") != nullptr);
    REQUIRE(s.find_trigger("t1")->source.number == 60);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug`
Expected: compile error — the three command classes are undefined.

- [ ] **Step 3: Declare the commands**

In `core/include/spectra/commands.h`, after `RemoveOscDestinationCommand` (~line 274), add:

```cpp
class AddTriggerCommand : public Command {
public:
    explicit AddTriggerCommand(TriggerBinding t) : trigger_(std::move(t)) {}
    void apply(Show& show) override { show.triggers.push_back(trigger_); }
    void revert(Show& show) override {
        show.triggers.erase(
            std::remove_if(show.triggers.begin(), show.triggers.end(),
                           [this](const TriggerBinding& t) { return t.id == trigger_.id; }),
            show.triggers.end());
    }
    std::string label() const override { return "Add trigger"; }

private:
    TriggerBinding trigger_;
};

class EditTriggerCommand : public Command {
public:
    EditTriggerCommand(TriggerBinding before, TriggerBinding after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (TriggerBinding* t = show.find_trigger(after_.id)) *t = after_;
    }
    void revert(Show& show) override {
        if (TriggerBinding* t = show.find_trigger(before_.id)) *t = before_;
    }
    std::string label() const override { return "Edit trigger"; }

private:
    TriggerBinding before_, after_;
};

// No default to reassign to (like OSC destinations): remove drops the binding,
// revert re-inserts it (same id, same index).
class RemoveTriggerCommand : public Command {
public:
    explicit RemoveTriggerCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove trigger"; }

private:
    std::string id_;
    std::optional<TriggerBinding> removed_;
    std::size_t index_{0};
};
```

- [ ] **Step 4: Implement remove apply/revert**

In `core/src/commands.cpp`, after `RemoveOscDestinationCommand::revert`, add:

```cpp
void RemoveTriggerCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.triggers.size(); ++i) {
        if (show.triggers[i].id == id_) {
            index_ = i;
            removed_ = show.triggers[i];
            show.triggers.erase(show.triggers.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveTriggerCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.triggers.size());
        show.triggers.insert(show.triggers.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}
```

- [ ] **Step 5: Run test to verify it passes**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[trigger]"`
Expected: PASS (3 cases).

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_trigger.cpp
git commit -m "feat(core): add/edit/remove trigger commands with undo"
```

---

## Task 3: Host — InboundMessage + pure MIDI parse + OSC address decode

**Files:**
- Create: `host/include/spectra_host/inbound_message.h`
- Create: `host/include/spectra_host/midi_parse.h`
- Create: `host/src/midi_parse.cpp`
- Modify: `host/include/spectra_host/osc_message.h` (add `decode_address`)
- Modify: `host/src/osc_message.cpp` (impl)
- Create: `host/tests/test_midi_parse.cpp`
- Modify: `host/CMakeLists.txt` (add `src/midi_parse.cpp` to BOTH targets; `tests/test_midi_parse.cpp` to `spectra-host-tests`)

**Interfaces:**
- Produces:
  - `struct spectra::host::InboundMessage { spectra::TriggerSource source; int value{0}; bool from_loopback{true}; };`
  - `std::optional<InboundMessage> spectra::host::parse_midi(const std::vector<unsigned char>& bytes);`
  - `std::optional<std::string> spectra::host::osc_message::decode_address(const std::vector<std::byte>& datagram);`

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_midi_parse.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/midi_parse.h>
#include <spectra_host/osc_message.h>

using namespace spectra::host;

TEST_CASE("note-on parses to midi_note with velocity as value", "[trigger][midi]") {
    auto m = parse_midi({0x91, 60, 100});   // channel 2, note 60, vel 100
    REQUIRE(m.has_value());
    REQUIRE(m->source.kind == "midi_note");
    REQUIRE(m->source.channel == 2);
    REQUIRE(m->source.number == 60);
    REQUIRE(m->value == 100);
}

TEST_CASE("note-on with velocity 0 is a note-off and yields nothing", "[trigger][midi]") {
    REQUIRE_FALSE(parse_midi({0x90, 60, 0}).has_value());
}

TEST_CASE("note-off status yields nothing", "[trigger][midi]") {
    REQUIRE_FALSE(parse_midi({0x80, 60, 64}).has_value());
}

TEST_CASE("control change parses to midi_cc with value", "[trigger][midi]") {
    auto m = parse_midi({0xB0, 7, 127});    // channel 1, cc 7, value 127
    REQUIRE(m.has_value());
    REQUIRE(m->source.kind == "midi_cc");
    REQUIRE(m->source.channel == 1);
    REQUIRE(m->source.number == 7);
    REQUIRE(m->value == 127);
}

TEST_CASE("program change parses to midi_pc", "[trigger][midi]") {
    auto m = parse_midi({0xC3, 5});         // channel 4, program 5
    REQUIRE(m.has_value());
    REQUIRE(m->source.kind == "midi_pc");
    REQUIRE(m->source.channel == 4);
    REQUIRE(m->source.number == 5);
}

TEST_CASE("short or unknown midi yields nothing", "[trigger][midi]") {
    REQUIRE_FALSE(parse_midi({0x90, 60}).has_value());   // missing velocity
    REQUIRE_FALSE(parse_midi({0xF0}).has_value());       // sysex, unsupported
    REQUIRE_FALSE(parse_midi({}).has_value());
}

TEST_CASE("osc decode_address reads the padded address string", "[trigger][osc]") {
    // "/go\0" + ",\0\0\0"
    std::vector<std::byte> d;
    for (unsigned char c : {'/','g','o',0, ',',0,0,0}) d.push_back(std::byte{c});
    auto a = osc_message::decode_address(d);
    REQUIRE(a.has_value());
    REQUIRE(*a == "/go");
}

TEST_CASE("osc decode_address rejects a datagram not starting with slash", "[trigger][osc]") {
    std::vector<std::byte> d;
    for (unsigned char c : {'x','\0','\0','\0'}) d.push_back(std::byte{c});
    REQUIRE_FALSE(osc_message::decode_address(d).has_value());
}
```

Add `src/midi_parse.cpp` to BOTH source lists in `host/CMakeLists.txt` (`spectra-host-tests` near `src/osc_message.cpp`, and `spectra-obs` near `src/osc_message.cpp`); add `tests/test_midi_parse.cpp` to `spectra-host-tests`.

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build && "C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: compile error — `inbound_message.h`/`midi_parse.h`/`decode_address` missing.

- [ ] **Step 3: Write InboundMessage**

Create `host/include/spectra_host/inbound_message.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/show.h>   // TriggerSource

namespace spectra::host {

// A normalized incoming control message (MIDI or OSC). `value` carries
// velocity / CC value (0 otherwise) for future continuous actions;
// `from_loopback` gates network-origin command actions (MIDI is always local).
struct InboundMessage {
    spectra::TriggerSource source;
    int value{0};
    bool from_loopback{true};
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the MIDI parser**

Create `host/include/spectra_host/midi_parse.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include <spectra_host/inbound_message.h>

namespace spectra::host {

// Parse one MIDI channel-voice message. Returns nothing for note-off (incl.
// note-on velocity 0), unsupported status, or truncated input.
std::optional<InboundMessage> parse_midi(const std::vector<unsigned char>& bytes);

}  // namespace spectra::host
```

Create `host/src/midi_parse.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_parse.h>

namespace spectra::host {

std::optional<InboundMessage> parse_midi(const std::vector<unsigned char>& bytes) {
    if (bytes.empty()) return std::nullopt;
    const unsigned char status = bytes[0];
    const int channel = (status & 0x0F) + 1;   // 1..16
    const unsigned char hi = status & 0xF0;

    InboundMessage m;
    m.from_loopback = true;   // physical device

    if (hi == 0x90) {                          // note-on
        if (bytes.size() < 3) return std::nullopt;
        if (bytes[2] == 0) return std::nullopt; // velocity 0 == note-off
        m.source = spectra::TriggerSource{"midi_note", channel, bytes[1], ""};
        m.value = bytes[2];
        return m;
    }
    if (hi == 0x80) return std::nullopt;       // note-off
    if (hi == 0xB0) {                          // control change
        if (bytes.size() < 3) return std::nullopt;
        m.source = spectra::TriggerSource{"midi_cc", channel, bytes[1], ""};
        m.value = bytes[2];
        return m;
    }
    if (hi == 0xC0) {                          // program change
        if (bytes.size() < 2) return std::nullopt;
        m.source = spectra::TriggerSource{"midi_pc", channel, bytes[1], ""};
        return m;
    }
    return std::nullopt;                        // everything else unsupported
}

}  // namespace spectra::host
```

- [ ] **Step 5: Add OSC address decode**

In `host/include/spectra_host/osc_message.h`, inside `namespace osc_message`, add:

```cpp
// Read the leading OSC-string (address) from a datagram. Nothing if it is
// empty or does not start with '/'. Args are not decoded here (v1 dispatch
// matches on address); the encoder/decoder can be extended when a continuous
// OSC action needs the values.
std::optional<std::string> decode_address(const std::vector<std::byte>& datagram);
```

Add `#include <optional>` to that header if absent.

In `host/src/osc_message.cpp`, add inside `namespace spectra::host::osc_message`:

```cpp
std::optional<std::string> decode_address(const std::vector<std::byte>& datagram) {
    std::string s;
    for (std::byte b : datagram) {
        char c = static_cast<char>(std::to_integer<unsigned char>(b));
        if (c == '\0') break;
        s.push_back(c);
    }
    if (s.empty() || s[0] != '/') return std::nullopt;
    return s;
}
```

Add `#include <optional>` to the .cpp if absent.

- [ ] **Step 6: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[trigger]"`
Expected: PASS (8 cases).

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/inbound_message.h host/include/spectra_host/midi_parse.h host/src/midi_parse.cpp host/include/spectra_host/osc_message.h host/src/osc_message.cpp host/tests/test_midi_parse.cpp host/CMakeLists.txt
git commit -m "feat(host): InboundMessage + pure MIDI parse + OSC address decode"
```

---

## Task 4: Host — TriggerInput seam + fake + dispatch_trigger + SessionState

**Files:**
- Create: `host/include/spectra_host/trigger_input.h`
- Create: `host/tests/fake_trigger_input.h`
- Create: `host/include/spectra_host/trigger_dispatch.h`
- Create: `host/src/trigger_dispatch.cpp`
- Modify: `host/include/spectra_host/bridge_commands.h` (`SessionState` gains fields)
- Create: `host/tests/test_trigger_dispatch.cpp`
- Modify: `host/CMakeLists.txt` (add `src/trigger_dispatch.cpp` to BOTH targets; `tests/test_trigger_dispatch.cpp` to `spectra-host-tests`)

**Interfaces:**
- Consumes: `InboundMessage` (Task 3), `apply_command` + `BridgeContext` (`bridge_commands.h`), `command_needs_loopback` (`bridge_routes.h`), `TriggerBinding` (Task 1).
- Produces:
  - `class TriggerInput { using Handler=std::function<void(const InboundMessage&)>; virtual void set_handler(Handler)=0; virtual void start()=0; virtual void stop()=0; };`
  - `struct FakeTriggerInput : TriggerInput` with `void inject(const InboundMessage&)`.
  - `bool source_matches(const spectra::TriggerSource& binding, const spectra::TriggerSource& incoming);`
  - `nlohmann::json action_to_command(const spectra::TriggerAction&);`
  - `void dispatch_trigger(BridgeContext& ctx, const InboundMessage& msg);`
  - `SessionState` gains `bool learning; std::optional<InboundMessage> last_captured; std::map<std::string,int> cc_last;`

- [ ] **Step 1: Extend SessionState**

In `host/include/spectra_host/bridge_commands.h`, add includes `#include <map>`, `#include <optional>`, `#include <spectra_host/inbound_message.h>`. Change `SessionState` to:

```cpp
struct SessionState {
    std::filesystem::path show_path;   // empty = never saved
    // Input-trigger runtime state (engine-thread-owned, never persisted):
    bool learning{false};                              // Learn mode armed
    std::optional<InboundMessage> last_captured;       // last message while learning
    std::map<std::string, int> cc_last;                // CC rising-edge state, key "ch:number"
};
```

- [ ] **Step 2: Write the seam + fake**

Create `host/include/spectra_host/trigger_input.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>

#include <spectra_host/inbound_message.h>

namespace spectra::host {

// The only real-world seam for control input. The real impl opens QUdpSocket +
// RtMidi and calls the handler on the Qt / RtMidi thread; the fake injects.
class TriggerInput {
public:
    virtual ~TriggerInput() = default;
    using Handler = std::function<void(const InboundMessage&)>;
    virtual void set_handler(Handler handler) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
};

}  // namespace spectra::host
```

Create `host/tests/fake_trigger_input.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/trigger_input.h>

namespace spectra::host {

struct FakeTriggerInput : TriggerInput {
    Handler handler;
    void set_handler(Handler h) override { handler = std::move(h); }
    void start() override {}
    void stop() override {}
    void inject(const InboundMessage& m) { if (handler) handler(m); }
};

}  // namespace spectra::host
```

- [ ] **Step 3: Write the failing dispatch test**

Create `host/tests/test_trigger_dispatch.cpp`. The engine harness mirrors `EngineFixture` in `test_bridge_commands.cpp` (`Engine{clock, registry, bus}` — three args; `Clock` is a pure virtual with `Ms now()`):

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <filesystem>
#include <spectra/engine.h>          // pulls in Clock, CueTypeRegistry, EventBus, Show
#include <spectra_host/bridge_commands.h>
#include <spectra_host/trigger_dispatch.h>

using namespace spectra;
using namespace spectra::host;

namespace {
struct TrigFixture {
    class Clk : public Clock { public: Ms now() const override { return t; } Ms t{0}; } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
    SessionState session;
    BridgeContext ctx{engine, nullptr, &session, nullptr};
};

TriggerBinding note_action(int note, TriggerAction a) {
    TriggerBinding b;
    b.id = "b" + std::to_string(note);
    b.source = TriggerSource{"midi_note", 1, note, ""};
    b.action = std::move(a);
    return b;
}
}  // namespace

TEST_CASE("source_matches: midi by channel+number, osc by address", "[trigger]") {
    REQUIRE(source_matches(TriggerSource{"midi_note",1,60,""}, TriggerSource{"midi_note",1,60,""}));
    REQUIRE_FALSE(source_matches(TriggerSource{"midi_note",1,60,""}, TriggerSource{"midi_note",2,60,""}));
    REQUIRE_FALSE(source_matches(TriggerSource{"midi_note",1,60,""}, TriggerSource{"midi_cc",1,60,""}));
    REQUIRE(source_matches(TriggerSource{"osc",0,0,"/go"}, TriggerSource{"osc",0,0,"/go"}));
    REQUIRE_FALSE(source_matches(TriggerSource{"osc",0,0,"/go"}, TriggerSource{"osc",0,0,"/stop"}));
}

TEST_CASE("action_to_command translates each kind", "[trigger]") {
    REQUIRE(action_to_command(TriggerAction{"transport",{{"op","panic"}}})["cmd"] == "panic");
    auto cue = action_to_command(TriggerAction{"cue",{{"cue_id","c1"},{"mode","select"}}});
    REQUIRE(cue["cmd"] == "select"); REQUIRE(cue["cue_id"] == "c1");
    auto go = action_to_command(TriggerAction{"cue",{{"cue_id","c1"},{"mode","go"}}});
    REQUIRE(go["cmd"] == "play_cue");
    auto btn = action_to_command(TriggerAction{"action_button",{{"page",0},{"row",1},{"col",2}}});
    REQUIRE(btn["cmd"] == "press_button"); REQUIRE(btn["row"] == 1);
    auto cmd = action_to_command(TriggerAction{"command",{{"command","edit_cue"},{"args",{{"x",1}}}}});
    REQUIRE(cmd["cmd"] == "edit_cue"); REQUIRE(cmd["x"] == 1);
}

TEST_CASE("dispatch runs matching enabled bindings, skips disabled", "[trigger]") {
    TrigFixture f;
    // Enabled: note 60 -> pause (observable via snapshot). Disabled: note 60 -> resume.
    f.engine.show().triggers.push_back(note_action(60, TriggerAction{"transport",{{"op","pause"}}}));
    auto off = note_action(60, TriggerAction{"transport",{{"op","resume"}}});
    off.id = "off"; off.enabled = false;
    f.engine.show().triggers.push_back(off);

    InboundMessage m; m.source = TriggerSource{"midi_note",1,60,""}; m.value = 100;
    dispatch_trigger(f.ctx, m);
    REQUIRE(f.engine.snapshot().transport_paused);   // pause ran; disabled resume did not
}

TEST_CASE("cc dispatches only on rising cross of 64", "[trigger]") {
    TrigFixture f;
    TriggerBinding b;
    b.id = "cc"; b.source = TriggerSource{"midi_cc",1,7,""};
    b.action = TriggerAction{"transport",{{"op","pause"}}};
    f.engine.show().triggers.push_back(b);

    InboundMessage low;  low.source = b.source;  low.value = 10;
    InboundMessage high; high.source = b.source; high.value = 100;
    dispatch_trigger(f.ctx, low);
    REQUIRE(f.session.cc_last["1:7"] == 10);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);   // no cross yet
    dispatch_trigger(f.ctx, high);
    REQUIRE(f.session.cc_last["1:7"] == 100);
    REQUIRE(f.engine.snapshot().transport_paused);         // rising cross fired pause
}

TEST_CASE("learn captures and does not dispatch", "[trigger]") {
    TrigFixture f;
    f.session.learning = true;
    f.engine.show().triggers.push_back(note_action(60, TriggerAction{"transport",{{"op","pause"}}}));

    InboundMessage m; m.source = TriggerSource{"midi_note",1,60,""}; m.value = 77;
    dispatch_trigger(f.ctx, m);
    REQUIRE(f.session.last_captured.has_value());
    REQUIRE(f.session.last_captured->source.number == 60);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);   // captured, not dispatched
}

TEST_CASE("network command action is gated; local one runs", "[trigger]") {
    TrigFixture f;
    f.engine.load_show(Show{});   // a loaded show so save_show has something to write
    auto tmp = std::filesystem::temp_directory_path() / "spectra_gate_test.spectra";
    std::error_code ec; std::filesystem::remove(tmp, ec);
    // save_show is command_needs_loopback. A network trigger must be skipped.
    TriggerBinding b;
    b.id = "sv"; b.source = TriggerSource{"osc",0,0,"/save"};
    b.action = TriggerAction{"command", {{"command","save_show"},{"args",{{"path", tmp.string()}}}}};
    f.engine.show().triggers.push_back(b);

    InboundMessage net; net.source = b.source; net.from_loopback = false;
    dispatch_trigger(f.ctx, net);
    REQUIRE_FALSE(std::filesystem::exists(tmp));   // gated: not saved
    InboundMessage loc; loc.source = b.source; loc.from_loopback = true;
    dispatch_trigger(f.ctx, loc);
    REQUIRE(std::filesystem::exists(tmp));         // local: saved
    std::filesystem::remove(tmp, ec);
}
```

Add `src/trigger_dispatch.cpp` to BOTH targets and `tests/test_trigger_dispatch.cpp` to `spectra-host-tests` in `host/CMakeLists.txt`.

- [ ] **Step 4: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: compile error — `trigger_dispatch.h` missing.

- [ ] **Step 5: Write the dispatch header + impl**

Create `host/include/spectra_host/trigger_dispatch.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <nlohmann/json.hpp>
#include <spectra/show.h>
#include <spectra_host/inbound_message.h>

namespace spectra::host {

struct BridgeContext;   // bridge_commands.h

// True if a binding source matches an incoming source (midi: channel+number;
// osc: address; kind must be equal).
bool source_matches(const spectra::TriggerSource& binding, const spectra::TriggerSource& incoming);

// Translate an action into an apply_command body ({"cmd":...} plus params).
nlohmann::json action_to_command(const spectra::TriggerAction& action);

// Match `msg` against ctx.engine.show().triggers and run every enabled match.
// Learn captures instead of dispatching; CC fires on a rising cross of 64;
// a network-origin `command` obeys command_needs_loopback.
void dispatch_trigger(BridgeContext& ctx, const InboundMessage& msg);

}  // namespace spectra::host
```

Create `host/src/trigger_dispatch.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/trigger_dispatch.h>

#include <string>

#include <spectra/engine.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bridge_routes.h>   // command_needs_loopback

namespace spectra::host {

bool source_matches(const spectra::TriggerSource& b, const spectra::TriggerSource& in) {
    if (b.kind != in.kind) return false;
    if (b.kind == "osc") return b.address == in.address;
    return b.channel == in.channel && b.number == in.number;
}

nlohmann::json action_to_command(const spectra::TriggerAction& a) {
    const auto& p = a.params;
    if (a.kind == "transport")
        return {{"cmd", p.value("op", std::string("go"))}};
    if (a.kind == "cue") {
        std::string mode = p.value("mode", std::string("go"));
        return {{"cmd", mode == "select" ? "select" : "play_cue"},
                {"cue_id", p.value("cue_id", std::string())}};
    }
    if (a.kind == "action_button")
        return {{"cmd", "press_button"}, {"page", p.value("page", 0)},
                {"row", p.value("row", 0)}, {"col", p.value("col", 0)}};
    if (a.kind == "command") {
        nlohmann::json body = p.value("args", nlohmann::json::object());
        if (!body.is_object()) body = nlohmann::json::object();
        body["cmd"] = p.value("command", std::string());
        return body;
    }
    return nlohmann::json::object();
}

static std::string cc_key(const spectra::TriggerSource& s) {
    return std::to_string(s.channel) + ":" + std::to_string(s.number);
}

void dispatch_trigger(BridgeContext& ctx, const InboundMessage& msg) {
    // Learn: capture, do not dispatch.
    if (ctx.session && ctx.session->learning) {
        ctx.session->last_captured = msg;
        return;
    }
    // CC rising-edge: fire only when crossing up through 64.
    if (msg.source.kind == "midi_cc" && ctx.session) {
        std::string k = cc_key(msg.source);
        int prev = 0;
        auto it = ctx.session->cc_last.find(k);
        if (it != ctx.session->cc_last.end()) prev = it->second;
        ctx.session->cc_last[k] = msg.value;
        if (!(prev < 64 && msg.value >= 64)) return;
    }
    for (const auto& b : ctx.engine.show().triggers) {
        if (!b.enabled) continue;
        if (!source_matches(b.source, msg.source)) continue;
        nlohmann::json body = action_to_command(b.action);
        const std::string cmd = body.value("cmd", std::string());
        if (cmd.empty()) continue;
        if (!msg.from_loopback && command_needs_loopback(cmd)) continue;  // network gate
        apply_command(ctx, body);
    }
}

}  // namespace spectra::host
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[trigger]"`
Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/trigger_input.h host/tests/fake_trigger_input.h host/include/spectra_host/trigger_dispatch.h host/src/trigger_dispatch.cpp host/include/spectra_host/bridge_commands.h host/tests/test_trigger_dispatch.cpp host/CMakeLists.txt
git commit -m "feat(host): TriggerInput seam + dispatch_trigger + session learn/cc state"
```

---

## Task 5: Host — new execution commands (next / prev / press_button)

**Files:**
- Modify: `host/src/bridge_commands.cpp`
- Modify: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `Engine::select_next`/`select_prev`/`trigger` (existing), `Show::active_set`, `ButtonSlot`.
- Produces: bridge commands `next`, `prev`, `press_button {page,row,col}`.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_bridge_commands.cpp`. Use the existing `EngineFixture` and `two_cue_show()` helpers already in this file. `two_cue_show()` has no button set, so create one first for `press_button`:

```cpp
TEST_CASE("press_button triggers the slot's cue in the active set", "[bridge][trigger]") {
    EngineFixture f;
    Show s = two_cue_show();
    ButtonSet set; set.id = "S"; set.name = "Set";
    s.button_sets = {set};
    s.active_set_id = "S";
    f.engine.load_show(s);
    // Assign a reference button at (0,0,0) to cue c1, then press it.
    REQUIRE(apply_command(f.ctx, {{"cmd","set_button"},{"action","assign_ref"},
        {"page",0},{"row",0},{"col",0},{"cue_id","c1"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd","press_button"},{"page",0},{"row",0},{"col",0}}).ok);
    // A missing cell fails cleanly:
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd","press_button"},{"page",9},{"row",9},{"col",9}}).ok);
}

TEST_CASE("next and prev move the playhead", "[bridge][trigger]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd","next"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd","prev"}}).ok);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: `unknown command` for `press_button`/`next`/`prev`.

- [ ] **Step 3: Implement the commands**

In `host/src/bridge_commands.cpp`, inside `apply_command`, next to the `go`/`panic` handlers (~line 104), add:

```cpp
        if (cmd == "next") { engine.select_next(); return {true, {}}; }
        if (cmd == "prev") { engine.select_prev(); return {true, {}}; }
        if (cmd == "press_button") {
            int page = body.value("page", 0), row = body.value("row", 0), col = body.value("col", 0);
            spectra::ButtonSet* set = engine.show().active_set();
            if (!set) return {false, "no active set"};
            const spectra::ButtonSlot* slot = nullptr;
            for (const auto& s : set->layout)
                if (s.page == page && s.row == row && s.col == col) { slot = &s; break; }
            if (!slot) return {false, "no button at cell"};
            std::string cue_id = !slot->cue_ref.empty() ? slot->cue_ref
                               : (slot->cue ? slot->cue->id : std::string());
            if (cue_id.empty()) return {false, "button has no cue"};
            engine.trigger(cue_id, spectra::TriggerMode::direct);
            return {true, {}};
        }
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[bridge]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): next/prev/press_button commands for trigger actions"
```

---

## Task 6: Host — trigger bridge commands + Learn + osc_input_port setting

**Files:**
- Modify: `host/include/spectra_host/app_settings.h` (add `osc_input_port`)
- Modify: `host/src/app_settings.cpp` (json round-trip)
- Modify: `host/tests/test_app_settings.cpp`
- Modify: `host/src/bridge_commands.cpp` (trigger + learn commands)
- Modify: `host/src/bridge_routes.cpp` (`set_osc_input_port` needs loopback)
- Modify: `host/tests/test_bridge_routes.cpp`
- Modify: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: trigger core commands (Task 2), `SessionState` fields (Task 4), `command_needs_loopback`.
- Produces: bridge commands `add_trigger`/`edit_trigger`/`remove_trigger`, `learn_start`/`learn_stop`/`learn_poll`; `AppSettings::osc_input_port{9000}`; `command_needs_loopback("set_osc_input_port") == true`.

- [ ] **Step 1: Add the setting (failing test first)**

In `host/tests/test_app_settings.cpp`, add to the round-trip test an assertion that `osc_input_port` survives a to_json/from_json cycle and defaults to 9000. Then in `host/include/spectra_host/app_settings.h` add to `AppSettings`:

```cpp
    int osc_input_port{9000};
```

In `host/src/app_settings.cpp`, in `app_settings_to_json` add `{"osc_input_port", s.osc_input_port}` and in `app_settings_from_json` add `a.osc_input_port = j.value("osc_input_port", 9000);` (mirror `network_port`).

- [ ] **Step 2: Gate set_osc_input_port to loopback (failing test first)**

In `host/tests/test_bridge_routes.cpp`, add `REQUIRE(command_needs_loopback("set_osc_input_port"));`. In `host/src/bridge_routes.cpp`, `command_needs_loopback` is a chained `||` expression (~line 89); change its last line so it reads:

```cpp
bool command_needs_loopback(const std::string& cmd) {
    return cmd == "open_show" || cmd == "save_show" ||
           cmd == "pick_file" || cmd == "import_media" ||
           cmd == "set_network_port" || cmd == "set_osc_input_port";   // host config: booth-only
}
```

- [ ] **Step 3: Write the trigger + learn command tests**

Append to `host/tests/test_bridge_commands.cpp` (use `EngineFixture`; `f.session` is the `SessionState`). Add `#include <spectra_host/inbound_message.h>` at the top of the file if not already present:

```cpp
TEST_CASE("add/edit/remove trigger via bridge with undo", "[bridge][trigger]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult add = apply_command(f.ctx, {{"cmd","add_trigger"},
        {"source", {{"kind","midi_note"},{"channel",1},{"number",60}}},
        {"action", {{"kind","transport"},{"params",{{"op","go"}}}}}});
    REQUIRE(add.ok);
    std::string id = add.data["trigger_id"];
    REQUIRE(f.engine.show().triggers.size() == 1);

    REQUIRE(apply_command(f.ctx, {{"cmd","edit_trigger"},
        {"trigger", {{"id",id},{"enabled",false},
                     {"source", {{"kind","midi_note"},{"channel",1},{"number",62}}},
                     {"action", {{"kind","transport"},{"params",{{"op","panic"}}}}}}}}).ok);
    REQUIRE(f.engine.show().find_trigger(id)->source.number == 62);
    REQUIRE_FALSE(f.engine.show().find_trigger(id)->enabled);

    REQUIRE(apply_command(f.ctx, {{"cmd","remove_trigger"},{"trigger_id",id}}).ok);
    REQUIRE(f.engine.show().triggers.empty());
    REQUIRE(apply_command(f.ctx, {{"cmd","undo"}}).ok);
    REQUIRE(f.engine.show().triggers.size() == 1);   // remove undone
}

TEST_CASE("learn start/poll/stop cycle", "[bridge][trigger]") {
    EngineFixture f;
    REQUIRE(apply_command(f.ctx, {{"cmd","learn_start"}}).ok);
    REQUIRE(f.session.learning);
    CommandResult empty = apply_command(f.ctx, {{"cmd","learn_poll"}});
    REQUIRE(empty.ok);
    REQUIRE(empty.data.value("captured", true) == false);   // nothing yet
    f.session.last_captured = InboundMessage{spectra::TriggerSource{"midi_note",1,64,""}, 90, true};
    CommandResult got = apply_command(f.ctx, {{"cmd","learn_poll"}});
    REQUIRE(got.data["captured"] == true);
    REQUIRE(got.data["source"]["number"] == 64);
    REQUIRE(apply_command(f.ctx, {{"cmd","learn_stop"}}).ok);
    REQUIRE_FALSE(f.session.learning);
}
```

- [ ] **Step 4: Run tests to verify they fail**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: compile / `unknown command` failures.

- [ ] **Step 5: Implement the commands**

In `host/src/bridge_commands.cpp`, add `#include <spectra_host/trigger_dispatch.h>` is not needed here; add a small source parser helper near the top (anonymous namespace):

```cpp
spectra::TriggerBinding trigger_from_body(const nlohmann::json& j) {
    spectra::TriggerBinding t;
    t.id = j.value("id", spectra::new_id());
    t.enabled = j.value("enabled", true);
    const auto& js = j.value("source", nlohmann::json::object());
    t.source = spectra::TriggerSource{js.value("kind", std::string()), js.value("channel", 0),
                                      js.value("number", 0), js.value("address", std::string())};
    const auto& ja = j.value("action", nlohmann::json::object());
    t.action = spectra::TriggerAction{ja.value("kind", std::string()),
                                      ja.value("params", nlohmann::json::object())};
    return t;
}
```

Then, alongside the OSC destination handlers, add:

```cpp
        if (cmd == "add_trigger") {
            spectra::TriggerBinding t = trigger_from_body(body);
            t.id = spectra::new_id();
            std::string id = t.id;
            engine.execute_command(std::make_unique<spectra::AddTriggerCommand>(std::move(t)));
            CommandResult r{true, {}};
            r.data = {{"trigger_id", id}};
            return r;
        }
        if (cmd == "edit_trigger") {
            if (!body.contains("trigger") || !body["trigger"].is_object())
                return {false, "missing trigger"};
            spectra::TriggerBinding after = trigger_from_body(body["trigger"]);
            spectra::TriggerBinding* cur = engine.show().find_trigger(after.id);
            if (!cur) return {false, "no such trigger"};
            engine.execute_command(
                std::make_unique<spectra::EditTriggerCommand>(*cur, std::move(after)));
            return {true, {}};
        }
        if (cmd == "remove_trigger") {
            std::string id = body.value("trigger_id", std::string());
            if (id.empty()) return {false, "missing trigger_id"};
            if (!engine.show().find_trigger(id)) return {false, "no such trigger"};
            engine.execute_command(std::make_unique<spectra::RemoveTriggerCommand>(id));
            return {true, {}};
        }
        if (cmd == "learn_start") {
            if (ctx.session) { ctx.session->learning = true; ctx.session->last_captured.reset(); }
            return {true, {}};
        }
        if (cmd == "learn_stop") {
            if (ctx.session) ctx.session->learning = false;
            return {true, {}};
        }
        if (cmd == "learn_poll") {
            CommandResult r{true, {}};
            if (ctx.session && ctx.session->last_captured) {
                const auto& s = ctx.session->last_captured->source;
                r.data = {{"captured", true},
                          {"source", {{"kind", s.kind}, {"channel", s.channel},
                                      {"number", s.number}, {"address", s.address}}}};
            } else {
                r.data = {{"captured", false}};
            }
            return r;
        }
```

(No `sync` call — dispatch reads the live show. Triggers are edited with these dedicated commands, not the generic `edit_cue`.)

Note: `set_osc_input_port` is handled transport-side in Task 7 (mirror `set_network_port`, which lives in `bridge_server.cpp`, not `apply_command`).

- [ ] **Step 6: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: all PASS.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/app_settings.h host/src/app_settings.cpp host/tests/test_app_settings.cpp host/src/bridge_commands.cpp host/src/bridge_routes.cpp host/tests/test_bridge_routes.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): trigger + learn bridge commands; osc_input_port setting"
```

---

## Task 7: Plugin — vendor RtMidi, real listener, wiring, lifetime

**Files:**
- Create: `host/third_party/rtmidi/RtMidi.cpp`, `host/third_party/rtmidi/RtMidi.h`
- Create: `host/src/real_trigger_input.h`, `host/src/real_trigger_input.cpp`
- Modify: `host/src/bridge_server.h`/`.cpp` (`set_osc_input_port` handler + osc-port writer + restart hook)
- Modify: `host/src/plugin_main.cpp` (create listener, wire on_message→post→dispatch, lifetime)
- Modify: `host/CMakeLists.txt` (RtMidi source + `__WINDOWS_MM__` + `winmm`, plugin target only)

Plugin-only (Qt/OBS/RtMidi) — verified by building the plugin, not by unit tests.

- [ ] **Step 1: Vendor RtMidi**

Fetch the two amalgamated files into `host/third_party/rtmidi/` (RtMidi is MIT — compatible with GPL-3.0). From the repo root:

```bash
mkdir -p host/third_party/rtmidi
curl -L -o host/third_party/rtmidi/RtMidi.h  https://raw.githubusercontent.com/thestk/rtmidi/master/RtMidi.h
curl -L -o host/third_party/rtmidi/RtMidi.cpp https://raw.githubusercontent.com/thestk/rtmidi/master/RtMidi.cpp
```

If the machine has no network, obtain `RtMidi.h`/`RtMidi.cpp` (a tagged release, e.g. 6.0.0) by hand and place them there. Verify both files exist and `RtMidi.h` declares `class RtMidiIn`.

- [ ] **Step 2: CMake — build RtMidi into the plugin only**

In `host/CMakeLists.txt`, inside the `if(BUILD_SPECTRA_PLUGIN)` block, add `third_party/rtmidi/RtMidi.cpp` and `src/real_trigger_input.cpp` to the `add_library(spectra-obs MODULE ...)` source list. After the existing `target_link_libraries(spectra-obs ...)` line, add:

```cmake
    target_include_directories(spectra-obs PRIVATE third_party/rtmidi)
    if(WIN32)
        target_compile_definitions(spectra-obs PRIVATE __WINDOWS_MM__)
        target_link_libraries(spectra-obs PRIVATE winmm)
    endif()
```

Do NOT add RtMidi or `real_trigger_input.cpp` to `spectra-host-tests`.

- [ ] **Step 3: Write the real listener header**

Create `host/src/real_trigger_input.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: Qt + RtMidi.
#include <memory>
#include <vector>

#include <QObject>
#include <QUdpSocket>
#include <QTimer>

#include <spectra_host/trigger_input.h>

class RtMidiIn;

namespace spectra::host {

// Opens a UDP socket (OSC) on the Qt thread and one RtMidiIn per MIDI input
// port, re-scanned on a timer for hotplug. Parsed messages go to the handler
// (which posts to the engine). Lives on the Qt main thread.
class RealTriggerInput : public QObject, public TriggerInput {
    Q_OBJECT
public:
    explicit RealTriggerInput(int osc_port, QObject* parent = nullptr);
    ~RealTriggerInput() override;
    void set_handler(Handler handler) override { handler_ = std::move(handler); }
    void start() override;
    void stop() override;

private:
    void on_osc_ready();
    void rescan_midi();
    static void midi_callback(double, std::vector<unsigned char>* msg, void* user);

    int osc_port_;
    Handler handler_;
    QUdpSocket* socket_{nullptr};
    QTimer* rescan_{nullptr};
    std::vector<std::unique_ptr<RtMidiIn>> midi_;
    unsigned int midi_ports_open_{0};
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the real listener implementation**

Create `host/src/real_trigger_input.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_trigger_input.h"

#include <RtMidi.h>

#include <spectra_host/midi_parse.h>
#include <spectra_host/osc_message.h>

namespace spectra::host {

RealTriggerInput::RealTriggerInput(int osc_port, QObject* parent)
    : QObject(parent), osc_port_(osc_port) {}

RealTriggerInput::~RealTriggerInput() { stop(); }

void RealTriggerInput::start() {
    // OSC: bind to AnyIPv4 so LAN senders (e.g. tablets) reach it (spec s69).
    socket_ = new QUdpSocket(this);
    if (!socket_->bind(QHostAddress::AnyIPv4, static_cast<quint16>(osc_port_)))
        obs_log_warn_osc_port_in_use();   // see note below
    QObject::connect(socket_, &QUdpSocket::readyRead, this, &RealTriggerInput::on_osc_ready);

    // MIDI: open all ports now, then poll for hotplug.
    rescan_midi();
    rescan_ = new QTimer(this);
    rescan_->setInterval(1500);
    QObject::connect(rescan_, &QTimer::timeout, this, &RealTriggerInput::rescan_midi);
    rescan_->start();
}

void RealTriggerInput::stop() {
    if (rescan_) { rescan_->stop(); rescan_->deleteLater(); rescan_ = nullptr; }
    midi_.clear();          // closes each RtMidiIn
    midi_ports_open_ = 0;
    if (socket_) { socket_->close(); socket_->deleteLater(); socket_ = nullptr; }
}

void RealTriggerInput::on_osc_ready() {
    while (socket_ && socket_->hasPendingDatagrams()) {
        QByteArray buf;
        buf.resize(static_cast<int>(socket_->pendingDatagramSize()));
        QHostAddress from;
        socket_->readDatagram(buf.data(), buf.size(), &from);
        std::vector<std::byte> bytes;
        bytes.reserve(static_cast<std::size_t>(buf.size()));
        for (char c : buf) bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
        auto addr = osc_message::decode_address(bytes);
        if (!addr || !handler_) continue;
        InboundMessage m;
        m.source = spectra::TriggerSource{"osc", 0, 0, *addr};
        m.value = 0;
        m.from_loopback = from.isLoopback();
        handler_(m);
    }
}

void RealTriggerInput::midi_callback(double, std::vector<unsigned char>* msg, void* user) {
    auto* self = static_cast<RealTriggerInput*>(user);
    if (!msg || !self->handler_) return;
    if (auto m = parse_midi(*msg)) self->handler_(*m);   // posts to engine; thread-safe
}

void RealTriggerInput::rescan_midi() {
    // Probe count via a throwaway input; reopen all if it changed.
    try {
        RtMidiIn probe;
        unsigned int n = probe.getPortCount();
        if (n == midi_ports_open_) return;
        midi_.clear();
        for (unsigned int i = 0; i < n; ++i) {
            auto in = std::make_unique<RtMidiIn>();
            in->openPort(i);
            in->ignoreTypes(true, true, true);   // drop sysex/timing/sense
            in->setCallback(&RealTriggerInput::midi_callback, this);
            midi_.push_back(std::move(in));
        }
        midi_ports_open_ = n;
    } catch (const RtMidiError&) {
        // A device vanished mid-scan; try again next tick.
    }
}

}  // namespace spectra::host
```

Replace `obs_log_warn_osc_port_in_use()` with a real `obs_log(LOG_WARNING, "spectra: OSC input port %d in use; OSC input disabled", osc_port_);` — include `<obs-module.h>` and `<plugin-support.h>` at the top like `bridge_server.cpp` does, and on bind failure leave `socket_` deleted (set to nullptr) so `on_osc_ready` never fires. (Concretely: `if (!socket_->bind(...)) { obs_log(LOG_WARNING, ...); socket_->deleteLater(); socket_ = nullptr; return; }` before connecting the signal.)

- [ ] **Step 5: set_osc_input_port + osc-port writer in the bridge**

In `host/src/bridge_server.h`, add a member and setter mirroring `port_writer_`:

```cpp
    void set_osc_port_writer(std::function<bool(int)> w) { osc_port_writer_ = std::move(w); }
private:
    std::function<bool(int)> osc_port_writer_;
```

In `host/src/bridge_server.cpp`, in `handle`'s `api_cmd` branch, next to the `set_network_port` block (~line 192), add:

```cpp
        if (cmd == "set_osc_input_port") {
            int p = body.value("port", 0);
            bool ok = p >= 1 && p <= 65535 && osc_port_writer_ && osc_port_writer_(p);
            respond(QPointer<QTcpSocket>(sock), {ok, ok ? std::string() : "invalid_port"});
            return;
        }
```

(This is gated already: `command_needs_loopback("set_osc_input_port")` is true from Task 6, so the loopback check at line 186 rejects it from the LAN before reaching here.)

- [ ] **Step 6: Wire the plugin**

In `host/src/plugin_main.cpp`:

Add includes:
```cpp
#include <spectra_host/trigger_dispatch.h>
#include "real_trigger_input.h"
```

Add a global next to `g_bridge` (anonymous namespace):
```cpp
std::unique_ptr<spectra::host::RealTriggerInput> g_triggers;
```

In `obs_module_post_load`, AFTER `g_bridge->start(...)` and the hotkey registration, create and wire the listener:
```cpp
    g_triggers = std::make_unique<spectra::host::RealTriggerInput>(g_settings.osc_input_port);
    g_triggers->set_handler([](const spectra::host::InboundMessage& m) {
        if (!g_engine) return;
        g_engine->post([m](spectra::Engine& e) {
            spectra::host::BridgeContext ctx{e, g_buses.get(), &g_session, g_osc.get()};
            spectra::host::dispatch_trigger(ctx, m);
        });
    });
    g_triggers->start();
    g_bridge->set_osc_port_writer([](int port) -> bool {
        if (port < 1 || port > 65535 || g_settings_path.empty()) return false;
        g_settings.osc_input_port = port;
        return spectra::host::write_app_settings(g_settings_path, g_settings);
    });
```

In `obs_module_unload`, stop the listener FIRST (before the engine join), next to `g_bridge->shutdown();`:
```cpp
    if (g_triggers) g_triggers->stop();     // stop posting before the engine joins
    if (g_bridge) g_bridge->shutdown();
    ...
    if (g_engine) g_engine.reset();          // join
    g_triggers.reset();                      // destroy listener after join
```

- [ ] **Step 7: Build the host tests (no regression) and the plugin**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: all PASS (test target unchanged; RtMidi/listener are plugin-only).

Then build the plugin (from `state.md` → Plugin OBS), replacing `<repo>`:
```
"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `spectra-obs.dll` builds clean; symbols `real_trigger_input`/`parse_midi`/`dispatch_trigger` present.

- [ ] **Step 8: Commit**

```bash
git add host/third_party/rtmidi host/src/real_trigger_input.h host/src/real_trigger_input.cpp host/src/bridge_server.h host/src/bridge_server.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(plugin): RtMidi + QUdpSocket trigger listener wired to dispatch"
```

---

## Task 8: UI — pure trigger_source module

**Files:**
- Create: `host/data/ui/trigger_source.mjs`
- Create: `host/data/ui/trigger_source.test.mjs`

**Interfaces:**
- Produces (ES module): `formatSource(source) -> string`, `noteName(number) -> string`, `emptySource(kind) -> source`.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/trigger_source.test.mjs`:

```javascript
import { formatSource, noteName, emptySource } from "./trigger_source.mjs";
import assert from "node:assert";

// noteName: MIDI 60 = C3 (Yamaha convention: 60 -> C3)
assert.equal(noteName(60), "C3");
assert.equal(noteName(61), "C#3");

assert.equal(formatSource({ kind: "midi_note", channel: 1, number: 60 }), "Note C3 · ch 1");
assert.equal(formatSource({ kind: "midi_cc", channel: 2, number: 7 }), "CC 7 · ch 2");
assert.equal(formatSource({ kind: "midi_pc", channel: 1, number: 5 }), "Program 5 · ch 1");
assert.equal(formatSource({ kind: "osc", address: "/spectra/go" }), "OSC /spectra/go");
assert.equal(formatSource(null), "—");

assert.deepEqual(emptySource("osc"), { kind: "osc", channel: 0, number: 0, address: "" });

console.log("trigger_source.test.mjs OK");
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node host/data/ui/trigger_source.test.mjs`
Expected: FAIL — module not found.

- [ ] **Step 3: Write the module**

Create `host/data/ui/trigger_source.mjs`:

```javascript
// Pure formatting/helpers for trigger sources. No DOM.
const NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];

export function noteName(number) {
  const n = ((number % 12) + 12) % 12;
  const octave = Math.floor(number / 12) - 2;   // 60 -> C3
  return NAMES[n] + octave;
}

export function formatSource(s) {
  if (!s || !s.kind) return "—";
  switch (s.kind) {
    case "midi_note": return `Note ${noteName(s.number)} · ch ${s.channel}`;
    case "midi_cc": return `CC ${s.number} · ch ${s.channel}`;
    case "midi_pc": return `Program ${s.number} · ch ${s.channel}`;
    case "osc": return `OSC ${s.address}`;
    default: return "—";
  }
}

export function emptySource(kind) {
  return { kind, channel: 0, number: 0, address: "" };
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node host/data/ui/trigger_source.test.mjs`
Expected: `trigger_source.test.mjs OK`.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/trigger_source.mjs host/data/ui/trigger_source.test.mjs
git commit -m "feat(ui): pure trigger_source formatting module"
```

---

## Task 9: UI — Control panel tab (bindings + Learn + action editor)

**Files:**
- Create: `host/data/ui/triggers.js`
- Modify: `host/data/ui/app.js` (bottom-panel "Control" tab + Learn poll)
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `formatSource`/`emptySource` (Task 8); snapshot `show.triggers`; commands `add_trigger`/`edit_trigger`/`remove_trigger`/`learn_start`/`learn_stop`/`learn_poll`; `postCmd`, `Dropdown`, `S` (strings) from the app.
- Produces: `TriggersPanel` component rendered under a new "Control" bottom-panel tab.

- [ ] **Step 1: Read the molds**

Open `host/data/ui/osc_destinations.js` (manager panel: list + add/edit/remove via `postCmd`) and `host/data/ui/app.js` around the bottom-tab wiring (search `BusPanel` and the tab that renders it, and `resolveBottomTab`). Note how `Dropdown` is imported and used (regla s33). Note how `st.snapshot.show` is read.

- [ ] **Step 2: Write the panel**

Create `host/data/ui/triggers.js` (mold `osc_destinations.js`), a `TriggersPanel({ st, postCmd, S })` that:
- lists `st.snapshot.show.triggers`, each row: `formatSource(t.source)` · action summary · an Enabled checkbox · a **Learn** button · a **Remove** button;
- **Learn**: on click, `postCmd("learn_start")` then set a module-level flag so `app.js` begins polling `learn_poll` (Step 3); when a capture returns, patch the row's `source` and `postCmd("edit_trigger", {trigger})`, then `postCmd("learn_stop")`;
- **action editor** per row: a `Dropdown` for `action.kind` (`transport`/`cue`/`action_button`/`command`) and kind-specific fields — `transport`: `Dropdown` of op (`go`/`panic`/`pause`/`resume`/`next`/`prev`); `cue`: `Dropdown` of `st.snapshot.show` cues (id→number/name) + `Dropdown` of mode (`go`/`select`); `action_button`: number inputs page/row/col; `command`: text input for command + a textarea for JSON args (parsed on commit, invalid → row marked, no post);
- **+ Add** button: `postCmd("add_trigger", { source: emptySource("midi_note"), action: { kind: "transport", params: { op: "go" } } })`.

Use `html` (htm/Preact) exactly as `osc_destinations.js` does. Commit each field change with `postCmd("edit_trigger", { trigger })` carrying the whole updated binding (mold: how `osc_destinations.js` commits an edited destination).

- [ ] **Step 3: Add the tab + Learn poll in app.js**

In `host/data/ui/app.js`:
- import `TriggersPanel` from `/triggers.js`;
- add a **"Control"** bottom-panel tab next to the OSC/Buses tabs (mirror how the OSC tab was added — the registry-free tab list plus `resolveBottomTab`);
- add Learn poll state: when the triggers panel arms Learn, run a `setInterval(120ms)` that `postCmd("learn_poll")`; when the result has `captured:true`, hand the `source` to the panel's pending-learn callback and clear the interval (mold: the warp-preview `preview_state` poll from s65 — `setWarpPreview` interval management).

- [ ] **Step 4: Add strings**

In `host/data/ui/strings.json`, add labels: `control_tab` ("Control"), `add_trigger` ("Add binding"), `learn` ("Learn"), `learning` ("Listening…"), `trigger_enabled` ("On"), `action_kind` ("Action"), `op` ("Command"), `remove` (reuse existing), plus action-kind labels. Match the existing key style.

- [ ] **Step 5: Sanity-run the node module test again (no regression)**

Run: `node host/data/ui/trigger_source.test.mjs`
Expected: OK. (JS panel wiring is exercised by the CDP probe in Task 10.)

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/triggers.js host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(ui): Control tab — trigger bindings manager with Learn"
```

---

## Task 10: Tooling — dev_server support + offline CDP probe

**Files:**
- Modify: `host/tools/dev_server.py`
- Create: `tools/debug/probe_trigger.py`

**Interfaces:**
- dev_server serves `triggers` in the snapshot `show` and handles `add/edit/remove_trigger`, `learn_start`/`learn_stop`/`learn_poll` (with a simulated capture), mirroring how it handles OSC destination commands.

- [ ] **Step 1: Extend dev_server**

In `host/tools/dev_server.py`, add `"triggers": []` to the snapshot `show` object (next to `osc_destinations`). Handle the new commands by mutating the in-memory snapshot and emitting `show_edited` (mold: the OSC destination command handling from s72). For Learn, add a debug hook: `learn_start` sets a flag, and a query/command `__inject_capture` (probe-only) stores a fake `source`; `learn_poll` returns `{captured:true, source}` once, then `{captured:false}`.

- [ ] **Step 2: Write the probe**

Create `tools/debug/probe_trigger.py` (mold `tools/debug/probe_osc_cue.py`): launch headless Chrome against the dev_server, then assert:
- the **Control** tab renders and lists 0 bindings;
- clicking **+ Add** posts `add_trigger` and a row appears;
- setting the action to transport/panic posts `edit_trigger` with `action.kind=="transport"`;
- clicking **Learn** posts `learn_start`; after a simulated capture the row's source updates and `edit_trigger` + `learn_stop` are posted;
- **Remove** posts `remove_trigger`;
- no exceptions via `Runtime.exceptionThrown` (mold: the s28 CDP traps in `state.md`).

- [ ] **Step 3: Run the probe**

Run: `python tools/debug/probe_trigger.py`
Expected: `PROBE OK` with all assertions passing (re-run the dev_server fresh; the snapshot mutates between probes — `state.md` note).

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py tools/debug/probe_trigger.py
git commit -m "test(ui): dev_server triggers + offline CDP probe"
```

---

## Task 11: Deploy + real smoke (OSC + MIDI)

**Files:**
- Create: `tools/debug/osc_send.py` (OSC datagram sender for the smoke)
- Deploy: `spectra-obs.dll` + changed `data/ui/*`

**Interfaces:** none (integration).

- [ ] **Step 1: Write an OSC sender**

Create `tools/debug/osc_send.py`: encode an OSC message (address only is enough) and `sendto` a UDP datagram to `127.0.0.1:<osc_input_port>`. Example: `python tools/debug/osc_send.py /spectra/go`.

```python
import socket, sys

def osc_string(text):
    b = text.encode() + b"\0"           # ASCII + null terminator
    b += b"\0" * ((4 - len(b) % 4) % 4)  # pad to a multiple of 4 bytes
    return b

def osc_message(addr):
    return osc_string(addr) + osc_string(",")   # address + empty type-tag

addr = sys.argv[1] if len(sys.argv) > 1 else "/spectra/go"
port = int(sys.argv[2]) if len(sys.argv) > 2 else 9000
socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(osc_message(addr), ("127.0.0.1", port))
print("sent", addr, "to", port)
```

- [ ] **Step 2: Deploy the plugin + UI**

Close OBS (the dll is locked while it runs — memory: authorized to close/relaunch OBS). Back up the current dll with a dated `.bak`, copy `host/build-plugin/RelWithDebInfo/spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\`, and copy the changed `host/data/ui/*` (`triggers.js`, `trigger_source.mjs`, `app.js`, `strings.json`) into the install `data/ui/`. Relaunch OBS (Steam).

- [ ] **Step 3: Smoke — OSC input**

In the panel's **Control** tab, add a binding, click **Learn**, run `python tools/debug/osc_send.py /spectra/go`, confirm the source captures as `OSC /spectra/go`. Set the action to transport → GO. Send `/spectra/go` again and confirm the show fires GO. Then bind a `cue` action and confirm the datagram triggers that cue.

- [ ] **Step 4: Smoke — MIDI input**

With a MIDI controller (or a virtual port), add a binding, click **Learn**, press a pad/key, confirm the source captures as `Note … · ch …`. Assign transport GO and confirm pressing the pad fires GO. Bind a CC to `next` and confirm turning the knob past halfway advances the playhead (and does not re-fire while held high). Bind a note to an **Action Button** cell and confirm it presses that button's cue.

- [ ] **Step 5: Record the smoke result**

If both smokes pass, note it. If anything fails, debug with `systematic-debugging` (OBS log + `tools/debug/obs_netlisten.py` against the live CEF, per `state.md`), fix, redeploy, re-smoke.

- [ ] **Step 6: Commit the tool + update state**

```bash
git add tools/debug/osc_send.py
git commit -m "test(host): OSC sender tool for input smoke"
```

Then update `state.md` (History entry for this session + close the TODO items) as the session-closing step.

---

## Self-Review

- **Spec coverage:** core model (T1) · core commands (T2) · pure parse/decode (T3) · seam+fake+dispatch+session state (T4) · missing exec commands next/prev/press_button (T5) · trigger+learn bridge commands + osc_input_port (T6) · RtMidi+listener+wiring+lifetime (T7) · UI pure module (T8) · Control tab+Learn (T9) · dev_server+probe (T10) · deploy+smoke (T11). Every spec section maps to a task.
- **Gate:** `command_needs_loopback` replicated in `dispatch_trigger` (T4) and `set_osc_input_port` gated (T6/T7).
- **Threading:** listener posts to engine; dispatch reads live show; `post` is mutex-guarded (verified). Learn/cc state in `SessionState`.
- **No copy/sync of bindings** — dispatch reads `show().triggers` directly (no `set_bindings`).
- **Types:** `TriggerSource`/`TriggerAction`/`TriggerBinding` (core) consistent across T1–T9; `InboundMessage` consistent T3–T7; `dispatch_trigger`/`action_to_command`/`source_matches` signatures consistent T4/T7.
- **RtMidi** isolated to the plugin target (T7), pure parse in both targets (T3). Acquisition step explicit (T7 S1).
