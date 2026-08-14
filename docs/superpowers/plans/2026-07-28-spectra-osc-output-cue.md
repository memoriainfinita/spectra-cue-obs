# OSC Output Cue — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add an `osc` integration cue-type that, when triggered, emits an OSC message over UDP to a named destination.

**Architecture:** Named OSC destinations live in the core `Show` (data only, like `Bus`); the cue is params-opaque. Encoding is a self-contained pure host module (`osc_message`, no external library) covering OSC 1.0 types `i`/`f`/`s`/`T`/`F`. Sending goes through an `OscSender` seam (fake in tests, `QUdpSocket` real) that owns a live destinations map synced from the show. All send/sync runs on the engine thread. The cue-type mirrors the existing `ObsCueType` (instant, fire-and-forget).

**Tech Stack:** C++17 (core + host), Catch2 tests, nlohmann::json, Qt6 (`QUdpSocket`, `QHostAddress` — already linked), Preact/htm panel UI, Python `dev_server.py` + CDP probe.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-07-27-spectra-osc-output-cue-design.md`.
- No external OSC library. The encoder is our own pure module, verified byte-for-byte.
- Core stays free of OBS/Qt. `osc_message`, `osc_sender`, `osc_cue` are host-side.
- The cue is params-opaque: the core gains **only** the destinations list, no `osc` cue-type.
- Arg types: `i` (int32), `f` (float32), `s` (string), `T` (true), `F` (false). `T`/`F` carry no payload.
- OSC 1.0 encoding: OSC-strings are null-terminated and null-padded to a multiple of 4 bytes; the type-tag string starts with `,`; `i`/`f` are 4-byte big-endian; every atom is 32-bit aligned.
- IP-literal destinations only in v1 (`QHostAddress` must parse the host); no hostname/DNS on the send path.
- No new dependencies. No product names in code comments (memory: spectra-no-product-names-in-code).
- CMake not on PATH: prefix `C:\Program Files\CMake\bin` when needed. Use absolute paths / `-S`/`-B`.
- Build/run tests:
  - Core: `cmake -S core -B core/build && cmake --build core/build --config Debug` → run `core\build\Debug\spectra-core-tests.exe`.
  - Host: `cmake -S host -B host/build && cmake --build host/build --config Debug` → run `host\build\Debug\spectra-host-tests.exe`.
  - Filter a Catch2 tag, e.g. `spectra-host-tests.exe "[osc]"`.

---

## File Structure

**Core (data only):**
- `core/include/spectra/show.h` — add `struct OscDestination`, `Show::osc_destinations`, `find_osc_destination`.
- `core/src/show.cpp` — `find_osc_destination` impl.
- `core/src/show_io.cpp` — `osc_dest_to_json`/`osc_dest_from_json` + serialize in `show_to_json`/`show_from_json`.
- `core/include/spectra/commands.h` — `AddOscDestinationCommand`, `EditOscDestinationCommand` (inline), `RemoveOscDestinationCommand` (declared).
- `core/src/commands.cpp` — `RemoveOscDestinationCommand::apply`/`revert`.
- `core/tests/test_osc_destination.cpp` — new; round-trip + find + commands + undo.

**Host (logic):**
- `host/include/spectra_host/osc_message.h` + `host/src/osc_message.cpp` — pure encoder (`OscArg`, `parse_args`, `encode`).
- `host/include/spectra_host/osc_sender.h` — `OscSender` seam interface.
- `host/tests/fake_osc_sender.h` — records calls; in-memory destination map.
- `host/src/real_osc_sender.h` + `host/src/real_osc_sender.cpp` — plugin-only `QUdpSocket` impl.
- `host/include/spectra_host/osc_cue.h` + `host/src/osc_cue.cpp` — `OscCueType` / `OscCueInstance`.
- `host/tests/test_osc_message.cpp`, `host/tests/test_osc_cue.cpp`.
- `host/src/bridge_commands.cpp` (+ `host/include/spectra_host/bridge_commands.h`) — destination commands + `BridgeContext.osc` + sync.
- `host/src/bridge_server.h` / `host/src/bridge_server.cpp` — take `OscSender*`, pass into `BridgeContext`.
- `host/src/plugin_main.cpp` — create sender before registry, register `OscCueType`, pass to bridge, sync on load, lifetime.
- `host/CMakeLists.txt` — new sources in host-tests + plugin target.

**UI + tooling:**
- `host/data/ui/osc_args.mjs` + `host/data/ui/osc_args.test.mjs` — pure arg-list editor logic.
- `host/data/ui/osc_destinations.js` — destinations manager panel (mold: `buses.js`).
- `host/data/ui/inspector.js` — `osc_destination` + `osc_args` field kinds.
- `host/data/ui/app.js` — bottom-panel "OSC" tab.
- `host/data/ui/cue_icons.mjs` — `osc` icon.
- `host/data/ui/strings.json` — new labels.
- `host/tools/dev_server.py` — destination commands + snapshot field.
- `tools/debug/probe_osc_cue.py` — offline CDP probe.

---

## Task 1: Core — OscDestination data model + persistence

**Files:**
- Modify: `core/include/spectra/show.h`
- Modify: `core/src/show.cpp`
- Modify: `core/src/show_io.cpp`
- Create: `core/tests/test_osc_destination.cpp`
- Modify: `core/CMakeLists.txt` (add the test file to the core tests executable source list)

**Interfaces:**
- Produces: `struct spectra::OscDestination { std::string id; std::string name; std::string host; int port; };`;
  `std::vector<OscDestination> Show::osc_destinations;`; `OscDestination* Show::find_osc_destination(const std::string& id);`;
  `show_to_json`/`show_from_json` round-trip the `"osc_destinations"` array.

- [ ] **Step 1: Write the failing test**

Create `core/tests/test_osc_destination.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>

using namespace spectra;

TEST_CASE("osc destinations round-trip through show json", "[osc_dest]") {
    Show s;
    OscDestination d;
    d.id = "d1"; d.name = "Lights"; d.host = "192.168.1.50"; d.port = 8000;
    s.osc_destinations.push_back(d);

    nlohmann::json j = show_to_json(s);
    REQUIRE(j["osc_destinations"].size() == 1);
    REQUIRE(j["osc_destinations"][0]["host"] == "192.168.1.50");
    REQUIRE(j["osc_destinations"][0]["port"] == 8000);

    // show_from_json returns ShowParseResult{ok, show, error} and migrates forward.
    ShowParseResult r = show_from_json(j);
    REQUIRE(r.ok);
    Show back = r.show;
    REQUIRE(back.osc_destinations.size() == 1);
    OscDestination* f = back.find_osc_destination("d1");
    REQUIRE(f != nullptr);
    REQUIRE(f->name == "Lights");
    REQUIRE(f->host == "192.168.1.50");
    REQUIRE(f->port == 8000);
    REQUIRE(back.find_osc_destination("nope") == nullptr);
}

TEST_CASE("a show with no osc_destinations key loads as empty", "[osc_dest]") {
    ShowParseResult r = show_from_json(nlohmann::json{{"format_version", 1}});
    REQUIRE(r.ok);
    REQUIRE(r.show.osc_destinations.empty());
}
```

Add `tests/test_osc_destination.cpp` to the `add_executable(spectra-core-tests ...)` source list in `core/CMakeLists.txt` (after `tests/test_corner_pin.cpp`, the last entry ~line 57). `show.cpp`/`show_io.cpp`/`commands.cpp` are already in the `spectra-core` library — no lib change.

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" -S core -B core/build && "C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug`
Expected: compile error — `OscDestination` / `osc_destinations` / `find_osc_destination` undefined.

- [ ] **Step 3: Add the struct and Show members**

In `core/include/spectra/show.h`, immediately after the `Bus` struct (the block ending with `};` near the `Bus::main()` helper), add:

```cpp
// A named OSC output target (spec 2026-07-27). Pure data; the host resolves it
// to a socket endpoint. Referenced by an osc cue's params.destination.
struct OscDestination {
    std::string id;
    std::string name;
    std::string host;   // IP literal in v1
    int port{0};
};
```

In the `Show` struct, next to `std::vector<Bus> buses;`, add:

```cpp
    std::vector<OscDestination> osc_destinations;
```

and next to `Bus* find_bus(const std::string& id);` declare:

```cpp
    OscDestination* find_osc_destination(const std::string& id);
```

- [ ] **Step 4: Implement find + serialization**

In `core/src/show.cpp`, after `Show::find_bus` (ends at the line with `return nullptr;` / `}`), add:

```cpp
OscDestination* Show::find_osc_destination(const std::string& id) {
    for (OscDestination& d : osc_destinations)
        if (d.id == id) return &d;
    return nullptr;
}
```

In `core/src/show_io.cpp`, after `bus_from_json` (near line 88), add:

```cpp
nlohmann::json osc_dest_to_json(const OscDestination& d) {
    return {{"id", d.id}, {"name", d.name}, {"host", d.host}, {"port", d.port}};
}

OscDestination osc_dest_from_json(const nlohmann::json& j) {
    OscDestination d;
    d.id = j.value("id", new_id());
    d.name = j.value("name", "");
    d.host = j.value("host", "");
    d.port = j.value("port", 0);
    return d;
}
```

In `show_to_json`, right after the buses block (`for (const Bus& b : show.buses) j["buses"].push_back(bus_to_json(b));`, ~line 295), add:

```cpp
    j["osc_destinations"] = nlohmann::json::array();
    for (const OscDestination& d : show.osc_destinations) j["osc_destinations"].push_back(osc_dest_to_json(d));
```

In `show_from_json`, right after the buses loop (~line 362-363), add:

```cpp
        for (const auto& jd : j.value("osc_destinations", nlohmann::json::array()))
            s.osc_destinations.push_back(osc_dest_from_json(jd));
```

(No `format_version` bump: the field is additive and optional — absent means empty, so old shows load unchanged.)

If `osc_dest_to_json`/`osc_dest_from_json` need forward declaration to match the file's style, mirror exactly how `bus_to_json`/`bus_from_json` are declared/placed in this file.

- [ ] **Step 5: Run test to verify it passes**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[osc_dest]"`
Expected: PASS (2 test cases).

- [ ] **Step 6: Run the full core suite (no regression)**

Run: `core\build\Debug\spectra-core-tests.exe`
Expected: all PASS.

- [ ] **Step 7: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/src/show_io.cpp core/tests/test_osc_destination.cpp core/CMakeLists.txt
git commit -m "feat(core): OscDestination data model + show_io round-trip"
```

---

## Task 2: Core — destination commands (add/edit/remove + undo)

**Files:**
- Modify: `core/include/spectra/commands.h`
- Modify: `core/src/commands.cpp`
- Modify: `core/tests/test_osc_destination.cpp`

**Interfaces:**
- Consumes: `OscDestination`, `Show::osc_destinations`, `Show::find_osc_destination` (Task 1).
- Produces: `AddOscDestinationCommand(OscDestination)`, `EditOscDestinationCommand(OscDestination before, OscDestination after)`, `RemoveOscDestinationCommand(std::string id)`. All are `spectra::Command`s; remove restores the destination (same id, same index) on `revert`.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_osc_destination.cpp`:

```cpp
#include <spectra/commands.h>

TEST_CASE("add/edit/remove osc destination commands with undo", "[osc_dest]") {
    Show s;
    OscDestination d; d.id = "d1"; d.name = "Lights"; d.host = "10.0.0.5"; d.port = 9000;

    AddOscDestinationCommand add(d);
    add.apply(s);
    REQUIRE(s.osc_destinations.size() == 1);

    OscDestination after = d; after.name = "Console"; after.port = 8001;
    EditOscDestinationCommand edit(d, after);
    edit.apply(s);
    REQUIRE(s.find_osc_destination("d1")->name == "Console");
    REQUIRE(s.find_osc_destination("d1")->port == 8001);
    edit.revert(s);
    REQUIRE(s.find_osc_destination("d1")->name == "Lights");

    RemoveOscDestinationCommand rm("d1");
    rm.apply(s);
    REQUIRE(s.find_osc_destination("d1") == nullptr);
    rm.revert(s);
    REQUIRE(s.find_osc_destination("d1") != nullptr);
    REQUIRE(s.find_osc_destination("d1")->name == "Lights");
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug`
Expected: compile error — the three command classes are undefined.

- [ ] **Step 3: Declare the commands**

In `core/include/spectra/commands.h`, after `EditBusCommand` / `RemoveBusCommand` (around line 226), add:

```cpp
class AddOscDestinationCommand : public Command {
public:
    explicit AddOscDestinationCommand(OscDestination dest) : dest_(std::move(dest)) {}
    void apply(Show& show) override { show.osc_destinations.push_back(dest_); }
    void revert(Show& show) override {
        show.osc_destinations.erase(
            std::remove_if(show.osc_destinations.begin(), show.osc_destinations.end(),
                           [this](const OscDestination& d) { return d.id == dest_.id; }),
            show.osc_destinations.end());
    }
    std::string label() const override { return "Add OSC destination " + dest_.name; }

private:
    OscDestination dest_;
};

class EditOscDestinationCommand : public Command {
public:
    EditOscDestinationCommand(OscDestination before, OscDestination after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (OscDestination* d = show.find_osc_destination(after_.id)) *d = after_;
    }
    void revert(Show& show) override {
        if (OscDestination* d = show.find_osc_destination(before_.id)) *d = before_;
    }
    std::string label() const override { return "Edit OSC destination " + after_.name; }

private:
    OscDestination before_, after_;
};

// No default destination to reassign to (unlike buses): removing just drops the
// destination and revert re-inserts it (same id, same index); cues that
// referenced it keep a dangling id and degrade to broken until re-pointed.
class RemoveOscDestinationCommand : public Command {
public:
    explicit RemoveOscDestinationCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove OSC destination"; }

private:
    std::string id_;
    std::optional<OscDestination> removed_;
    std::size_t index_{0};
};
```

- [ ] **Step 4: Implement remove apply/revert**

In `core/src/commands.cpp`, after `RemoveBusCommand::revert` (ends ~line 49), add:

```cpp
void RemoveOscDestinationCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.osc_destinations.size(); ++i) {
        if (show.osc_destinations[i].id == id_) {
            index_ = i;
            removed_ = show.osc_destinations[i];
            show.osc_destinations.erase(show.osc_destinations.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveOscDestinationCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.osc_destinations.size());
        show.osc_destinations.insert(show.osc_destinations.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}
```

- [ ] **Step 5: Run test to verify it passes**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "[osc_dest]"`
Expected: PASS (3 cases).

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_osc_destination.cpp
git commit -m "feat(core): add/edit/remove OSC destination commands with undo"
```

---

## Task 3: Host — pure OSC encoder (`osc_message`)

**Files:**
- Create: `host/include/spectra_host/osc_message.h`
- Create: `host/src/osc_message.cpp`
- Create: `host/tests/test_osc_message.cpp`
- Modify: `host/CMakeLists.txt` (add `src/osc_message.cpp` to `spectra-host-tests` and to the `spectra-obs` plugin target; add `tests/test_osc_message.cpp` to `spectra-host-tests`)

**Interfaces:**
- Produces:
  - `struct spectra::host::OscArg { char type; std::int32_t i; float f; std::string s; };`
  - `using OscArgs = std::vector<OscArg>;`
  - `OscArgs osc_message::parse_args(const nlohmann::json& args_json);`
  - `std::vector<std::byte> osc_message::encode(const std::string& address, const OscArgs& args);`

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_osc_message.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/osc_message.h>

using namespace spectra::host;

static std::vector<unsigned char> bytes(const std::vector<std::byte>& v) {
    std::vector<unsigned char> out;
    for (std::byte b : v) out.push_back(static_cast<unsigned char>(b));
    return out;
}

TEST_CASE("encode address with no args pads address and emits comma type-tag", "[osc]") {
    auto b = bytes(osc_message::encode("/go", {}));
    // "/go\0" (4) + ",\0\0\0" (4)
    std::vector<unsigned char> want = {'/','g','o',0, ',',0,0,0};
    REQUIRE(b == want);
}

TEST_CASE("encode int32 is big-endian and 4-byte aligned", "[osc]") {
    OscArgs args = { OscArg{'i', 1, 0.0f, ""} };
    auto b = bytes(osc_message::encode("/x", args));
    // "/x\0\0" + ",i\0\0" + 00 00 00 01
    std::vector<unsigned char> want = {'/','x',0,0, ',','i',0,0, 0,0,0,1};
    REQUIRE(b == want);
}

TEST_CASE("encode float32 matches IEEE-754 big-endian", "[osc]") {
    OscArgs args = { OscArg{'f', 0, 1.0f, ""} };
    auto b = bytes(osc_message::encode("/x", args));
    // 1.0f = 0x3F800000
    std::vector<unsigned char> want = {'/','x',0,0, ',','f',0,0, 0x3F,0x80,0x00,0x00};
    REQUIRE(b == want);
}

TEST_CASE("encode string arg is padded to 4 bytes", "[osc]") {
    OscArgs args = { OscArg{'s', 0, 0.0f, "hi"} };
    auto b = bytes(osc_message::encode("/x", args));
    // "/x\0\0" + ",s\0\0" + "hi\0\0"
    std::vector<unsigned char> want = {'/','x',0,0, ',','s',0,0, 'h','i',0,0};
    REQUIRE(b == want);
}

TEST_CASE("T and F add only a type-tag char, no payload", "[osc]") {
    OscArgs args = { OscArg{'T',0,0.0f,""}, OscArg{'F',0,0.0f,""} };
    auto b = bytes(osc_message::encode("/x", args));
    // "/x\0\0" + ",TF\0"  (no payload bytes)
    std::vector<unsigned char> want = {'/','x',0,0, ',','T','F',0};
    REQUIRE(b == want);
}

TEST_CASE("parse_args maps json types and forces float even for integral value", "[osc]") {
    nlohmann::json j = nlohmann::json::array({
        {{"type","i"},{"value",5}},
        {{"type","f"},{"value",2}},          // integral JSON, must become float32
        {{"type","s"},{"value","hello"}},
        {{"type","T"}},
        {{"type","F"}},
    });
    OscArgs a = osc_message::parse_args(j);
    REQUIRE(a.size() == 5);
    REQUIRE(a[0].type == 'i'); REQUIRE(a[0].i == 5);
    REQUIRE(a[1].type == 'f'); REQUIRE(a[1].f == Catch::Approx(2.0f));
    REQUIRE(a[2].type == 's'); REQUIRE(a[2].s == "hello");
    REQUIRE(a[3].type == 'T');
    REQUIRE(a[4].type == 'F');
}
```

Add both files to `host/CMakeLists.txt`: `src/osc_message.cpp` into the `spectra-host-tests` source list (near `src/obs_cue.cpp`) and into the `spectra-obs` target (near `src/obs_cue.cpp`); `tests/test_osc_message.cpp` into `spectra-host-tests` (near `tests/test_obs_cue.cpp`).

- [ ] **Step 2: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build && "C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: compile error — `osc_message.h` missing.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/osc_message.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// One typed OSC argument. `type` is the OSC type-tag char: 'i','f','s','T','F'.
// T/F carry no value.
struct OscArg {
    char type{'i'};
    std::int32_t i{0};
    float f{0.0f};
    std::string s;
};
using OscArgs = std::vector<OscArg>;

namespace osc_message {

// Map the panel's [{type,value},...] param form to typed args. An 'f' whose JSON
// value is integral is still taken as float32 (the type-tag decides, not JSON).
OscArgs parse_args(const nlohmann::json& args_json);

// Encode an OSC 1.0 message: padded address, ',' type-tag string, then payloads.
std::vector<std::byte> encode(const std::string& address, const OscArgs& args);

}  // namespace osc_message
}  // namespace spectra::host
```

- [ ] **Step 4: Write the implementation**

Create `host/src/osc_message.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/osc_message.h>

#include <cstring>

namespace spectra::host::osc_message {

namespace {
void put_bytes(std::vector<std::byte>& out, const void* p, std::size_t n) {
    const auto* b = static_cast<const std::byte*>(p);
    out.insert(out.end(), b, b + n);
}
void pad4(std::vector<std::byte>& out) {
    while (out.size() % 4 != 0) out.push_back(std::byte{0});
}
void put_string(std::vector<std::byte>& out, const std::string& s) {
    put_bytes(out, s.data(), s.size());
    out.push_back(std::byte{0});   // terminator
    pad4(out);
}
void put_i32_be(std::vector<std::byte>& out, std::int32_t v) {
    std::uint32_t u = static_cast<std::uint32_t>(v);
    out.push_back(std::byte{static_cast<unsigned char>((u >> 24) & 0xFF)});
    out.push_back(std::byte{static_cast<unsigned char>((u >> 16) & 0xFF)});
    out.push_back(std::byte{static_cast<unsigned char>((u >> 8) & 0xFF)});
    out.push_back(std::byte{static_cast<unsigned char>(u & 0xFF)});
}
void put_f32_be(std::vector<std::byte>& out, float f) {
    std::uint32_t u;
    std::memcpy(&u, &f, 4);
    put_i32_be(out, static_cast<std::int32_t>(u));
}
}  // namespace

OscArgs parse_args(const nlohmann::json& args_json) {
    OscArgs args;
    if (!args_json.is_array()) return args;
    for (const auto& j : args_json) {
        if (!j.is_object() || !j.contains("type")) continue;
        OscArg a;
        a.type = j.value("type", std::string("i")).empty() ? 'i' : j["type"].get<std::string>()[0];
        switch (a.type) {
            case 'i': a.i = j.value("value", 0); break;
            case 'f': a.f = j.value("value", 0.0); break;   // integral JSON -> float
            case 's': a.s = j.value("value", std::string()); break;
            case 'T': case 'F': break;                      // no value
            default: continue;                              // unknown type dropped
        }
        args.push_back(std::move(a));
    }
    return args;
}

std::vector<std::byte> encode(const std::string& address, const OscArgs& args) {
    std::vector<std::byte> out;
    put_string(out, address);

    std::string tag = ",";
    for (const auto& a : args) tag.push_back(a.type);
    put_string(out, tag);

    for (const auto& a : args) {
        switch (a.type) {
            case 'i': put_i32_be(out, a.i); break;
            case 'f': put_f32_be(out, a.f); break;
            case 's': put_string(out, a.s); break;
            case 'T': case 'F': break;   // tag-only
            default: break;
        }
    }
    return out;
}

}  // namespace spectra::host::osc_message
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[osc]"`
Expected: PASS (6 cases).

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/osc_message.h host/src/osc_message.cpp host/tests/test_osc_message.cpp host/CMakeLists.txt
git commit -m "feat(host): pure OSC 1.0 message encoder (i/f/s/T/F)"
```

---

## Task 4: Host — OscSender seam + fake + OscCueType

**Files:**
- Create: `host/include/spectra_host/osc_sender.h`
- Create: `host/tests/fake_osc_sender.h`
- Create: `host/include/spectra_host/osc_cue.h`
- Create: `host/src/osc_cue.cpp`
- Create: `host/tests/test_osc_cue.cpp`
- Modify: `host/CMakeLists.txt` (add `src/osc_cue.cpp` to `spectra-host-tests` and `spectra-obs`; add `tests/test_osc_cue.cpp` to `spectra-host-tests`)

**Interfaces:**
- Consumes: `osc_message::parse_args`/`encode` (Task 3); `spectra::OscDestination` (Task 1); `spectra::CueType`, `CueInstance`, `CueTypeCallbacks`, `Cue::make`.
- Produces:
  - `class spectra::host::OscSender { virtual void set_destinations(const std::vector<spectra::OscDestination>&) = 0; virtual bool send(const std::string& dest_id, const std::vector<std::byte>& datagram) = 0; };`
  - `class spectra::host::OscCueType : public spectra::CueType` constructed with `(OscSender&)`, id `"osc"`.
  - `struct FakeOscSender : OscSender` (test util) with `std::vector<nlohmann::json> sent;`.

- [ ] **Step 1: Write the seam + fake**

Create `host/include/spectra_host/osc_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include <spectra/show.h>   // OscDestination

namespace spectra::host {

// The only network-touching seam for OSC output. Owns the live destination map
// (synced from the show) and sends datagrams. Real impl uses a UDP socket; the
// fake records calls. All calls happen on the engine thread (single-threaded).
class OscSender {
public:
    virtual ~OscSender() = default;
    virtual void set_destinations(const std::vector<spectra::OscDestination>& dests) = 0;
    // Resolve dest_id -> endpoint and send. false if the id is unknown.
    virtual bool send(const std::string& dest_id, const std::vector<std::byte>& datagram) = 0;
};

}  // namespace spectra::host
```

Create `host/tests/fake_osc_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <nlohmann/json.hpp>
#include <spectra_host/osc_sender.h>

namespace spectra::host {

struct FakeOscSender : OscSender {
    std::map<std::string, spectra::OscDestination> map;
    std::vector<nlohmann::json> sent;   // one entry per send() call

    void set_destinations(const std::vector<spectra::OscDestination>& dests) override {
        map.clear();
        for (const auto& d : dests) map[d.id] = d;
    }
    bool send(const std::string& dest_id, const std::vector<std::byte>& datagram) override {
        auto it = map.find(dest_id);
        nlohmann::json bytes = nlohmann::json::array();
        for (std::byte b : datagram) bytes.push_back(static_cast<int>(static_cast<unsigned char>(b)));
        sent.push_back({{"dest", dest_id},
                        {"host", it == map.end() ? "" : it->second.host},
                        {"port", it == map.end() ? 0 : it->second.port},
                        {"bytes", bytes}});
        return it != map.end();
    }
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the failing test**

Create `host/tests/test_osc_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_osc_sender.h"
#include <spectra_host/osc_cue.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>

using namespace spectra::host;

static spectra::Cue osc_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "osc");
    c.params = std::move(params);
    return c;
}

TEST_CASE("osc cue-type identity and defaults", "[osc]") {
    FakeOscSender s;
    OscCueType t(s);
    REQUIRE(t.id() == "osc");
    REQUIRE(t.default_params()["address"] == "/");
    REQUIRE(t.duration_of(osc_cue({{"destination","d1"},{"address","/go"}})) == spectra::Ms{0});
}

TEST_CASE("osc cue validate is structural", "[osc]") {
    FakeOscSender s;
    OscCueType t(s);
    REQUIRE(t.validate(osc_cue({{"destination","d1"},{"address","/go"}})));
    REQUIRE(t.validate(osc_cue({{"destination","d1"},{"address","/go"},
                                {"args", nlohmann::json::array({{{"type","i"},{"value",1}}})}})));
    REQUIRE_FALSE(t.validate(osc_cue({{"address","/go"}})));                 // no destination
    REQUIRE_FALSE(t.validate(osc_cue({{"destination","d1"},{"address","go"}})));  // no leading /
    REQUIRE_FALSE(t.validate(osc_cue({{"destination","d1"},{"address","/go"},
                                {"args", nlohmann::json::array({{{"value",1}}})}})));  // arg has no type
}

TEST_CASE("osc cue start encodes and sends to the resolved destination", "[osc]") {
    FakeOscSender s;
    spectra::OscDestination d; d.id = "d1"; d.host = "10.0.0.9"; d.port = 9000;
    s.set_destinations({d});
    OscCueType t(s);

    bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_finished = [&]{ finished = true; };
    auto inst = t.create_instance(osc_cue({{"destination","d1"},{"address","/go"}}), cb);
    REQUIRE(inst->start());
    REQUIRE(finished);
    REQUIRE(s.sent.size() == 1);
    REQUIRE(s.sent[0]["dest"] == "d1");
    REQUIRE(s.sent[0]["host"] == "10.0.0.9");
    // "/go\0" + ",\0\0\0" = 8 bytes
    REQUIRE(s.sent[0]["bytes"].size() == 8);
}

TEST_CASE("osc cue start to an unknown destination reports error but still finishes", "[osc]") {
    FakeOscSender s;   // empty map
    OscCueType t(s);
    std::string err; bool finished = false;
    spectra::CueTypeCallbacks cb;
    cb.on_error = [&](const std::string& m){ err = m; };
    cb.on_finished = [&]{ finished = true; };
    auto inst = t.create_instance(osc_cue({{"destination","gone"},{"address","/go"}}), cb);
    REQUIRE(inst->start());
    REQUIRE_FALSE(err.empty());
    REQUIRE(finished);
}
```

Add `src/osc_cue.cpp` and `tests/test_osc_cue.cpp` to `host/CMakeLists.txt` (same two lists as Task 3; `test_osc_cue.cpp` only in `spectra-host-tests`).

- [ ] **Step 3: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build && "C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: compile error — `osc_cue.h` missing.

- [ ] **Step 4: Write the cue-type header**

Create `host/include/spectra_host/osc_cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/osc_sender.h>

namespace spectra::host {

// Emits an OSC message on trigger. Instant, fire-and-forget (mold: the obs
// cue-type). The message is encoded pure and sent through the OscSender seam.
class OscCueType : public spectra::CueType {
public:
    explicit OscCueType(OscSender& sender) : sender_(sender) {}
    std::string id() const override { return "osc"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    OscSender& sender_;
};

}  // namespace spectra::host
```

- [ ] **Step 5: Write the cue-type implementation**

Create `host/src/osc_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/osc_cue.h>
#include <spectra_host/osc_message.h>

namespace spectra::host {

using nlohmann::json;

namespace {
bool valid_type(const std::string& t) {
    return t == "i" || t == "f" || t == "s" || t == "T" || t == "F";
}

class OscCueInstance : public spectra::CueInstance {
public:
    OscCueInstance(OscSender& sender, json params, spectra::CueTypeCallbacks cb)
        : sender_(sender), params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        const std::string dest = params_.value("destination", "");
        const std::string address = params_.value("address", "/");
        OscArgs args = osc_message::parse_args(params_.value("args", json::array()));
        std::vector<std::byte> bytes = osc_message::encode(address, args);
        if (!sender_.send(dest, bytes) && cb_.on_error)
            cb_.on_error("osc: unknown destination '" + dest + "'");
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    OscSender& sender_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor OscCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"destination", "Destination", "osc_destination", nlohmann::json::object()},
        {"address", "Address", "string", nlohmann::json::object()},
        {"args", "Arguments", "osc_args", nlohmann::json::object()},
    };
    return d;
}

nlohmann::json OscCueType::default_params() const {
    return {{"address", "/"}, {"args", nlohmann::json::array()}};
}

bool OscCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object()) return false;
    const std::string dest = cue.params.value("destination", "");
    const std::string address = cue.params.value("address", "");
    if (dest.empty()) return false;
    if (address.empty() || address[0] != '/') return false;
    if (cue.params.contains("args")) {
        const auto& a = cue.params["args"];
        if (!a.is_array()) return false;
        for (const auto& arg : a) {
            if (!arg.is_object() || !arg.contains("type")) return false;
            const std::string t = arg.value("type", "");
            if (!valid_type(t)) return false;
            if ((t == "i" || t == "f" || t == "s") && !arg.contains("value")) return false;
        }
    }
    return true;
}

std::unique_ptr<spectra::CueInstance> OscCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<OscCueInstance>(sender_, cue.params, std::move(callbacks));
}

}  // namespace spectra::host
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[osc]"`
Expected: PASS (all osc cases from Tasks 3 + 4).

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/osc_sender.h host/tests/fake_osc_sender.h host/include/spectra_host/osc_cue.h host/src/osc_cue.cpp host/tests/test_osc_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): OscSender seam + osc cue-type (encode + send)"
```

---

## Task 5: Host — destination bridge commands + BridgeContext sync

**Files:**
- Modify: `host/include/spectra_host/bridge_commands.h` (add `OscSender* osc` to `BridgeContext`)
- Modify: `host/src/bridge_commands.cpp` (handle `add/edit/remove_osc_destination`; sync after commands and on open)
- Modify: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: destination commands (Task 2), `OscSender`/`FakeOscSender` (Task 4).
- Produces: bridge commands `add_osc_destination`, `edit_osc_destination`, `remove_osc_destination`; `BridgeContext` gains `OscSender* osc`; after any destination command and after `open_show`, `ctx.osc->set_destinations(engine.show().osc_destinations)` runs.

- [ ] **Step 1: Read the existing shape**

Open `host/include/spectra_host/bridge_commands.h` and find the `BridgeContext` struct (fields `engine`, `buses`, `session`). Open `host/src/bridge_commands.cpp` and find the `add_bus`/`edit_bus`/`remove_bus` handlers (~lines 283-321), the `open_show_on_engine` sync calls (~lines 527, 540), and `apply_command`'s signature (it receives `BridgeContext& ctx`).

- [ ] **Step 2: Write the failing test**

In `host/tests/test_bridge_commands.cpp`, mirror how existing tests build a `BridgeContext` and call `apply_command`. Add a `FakeOscSender` to the context and add:

```cpp
#include "fake_osc_sender.h"

TEST_CASE("add/edit/remove osc destination via bridge and sender stays synced", "[bridge][osc]") {
    // Build engine/context exactly as the neighbouring bridge-command tests do,
    // then attach the fake sender:
    FakeOscSender osc;
    // ... existing harness: EngineThread-less Engine `e`, BridgeContext ctx{e, buses, session};
    ctx.osc = &osc;

    CommandResult add = apply_command(ctx, {{"cmd","add_osc_destination"},
        {"name","Lights"},{"host","10.0.0.5"},{"port",9000}});
    REQUIRE(add.ok);
    std::string id = add.data["destination_id"];
    REQUIRE(e.show().osc_destinations.size() == 1);
    REQUIRE(osc.map.count(id) == 1);                       // synced

    REQUIRE(apply_command(ctx, {{"cmd","edit_osc_destination"},
        {"destination", {{"id",id},{"name","Console"},{"host","10.0.0.6"},{"port",8001}}}}).ok);
    REQUIRE(e.show().find_osc_destination(id)->port == 8001);
    REQUIRE(osc.map[id].host == "10.0.0.6");               // re-synced

    CommandResult bad = apply_command(ctx, {{"cmd","add_osc_destination"},
        {"name","X"},{"host","10.0.0.5"},{"port",99999}});
    REQUIRE_FALSE(bad.ok);                                 // port out of range

    REQUIRE(apply_command(ctx, {{"cmd","remove_osc_destination"},{"destination_id",id}}).ok);
    REQUIRE(e.show().osc_destinations.empty());
    REQUIRE(osc.map.empty());                              // synced
}
```

(Match the exact harness names used by the surrounding tests in this file; the assertions above are the contract.)

- [ ] **Step 3: Run test to verify it fails**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug`
Expected: compile error — `BridgeContext` has no `osc`; commands unknown.

- [ ] **Step 4: Add the field**

In `bridge_commands.h`, add to `BridgeContext`:

```cpp
    OscSender* osc{nullptr};   // OSC output sender; kept synced with show.osc_destinations
```

Add `#include <spectra_host/osc_sender.h>` to that header.

- [ ] **Step 5: Implement the handlers + sync helper**

In `bridge_commands.cpp`, add near the top (after includes) a helper:

```cpp
static void sync_osc(BridgeContext& ctx) {
    if (ctx.osc) ctx.osc->set_destinations(ctx.engine.show().osc_destinations);
}
```

Call `sync_osc(ctx);` at the end of `open_show_on_engine` (right where `ctx.buses->sync_native_to_show(...)` is called). Then, in `apply_command`, alongside the `add_bus`/`edit_bus`/`remove_bus` blocks, add:

```cpp
        if (cmd == "add_osc_destination") {
            std::string host = body.value("host", std::string());
            int port = body.value("port", 0);
            if (host.empty()) return {false, "missing host"};
            if (port < 1 || port > 65535) return {false, "port out of range (1..65535)"};
            spectra::OscDestination d;
            d.id = spectra::new_id();
            d.name = body.value("name", std::string("Destination"));
            d.host = host;
            d.port = port;
            std::string id = d.id;
            engine.execute_command(std::make_unique<spectra::AddOscDestinationCommand>(std::move(d)));
            sync_osc(ctx);
            CommandResult r{true, {}};
            r.data = {{"destination_id", id}};
            return r;
        }
        if (cmd == "edit_osc_destination") {
            if (!body.contains("destination") || !body["destination"].is_object())
                return {false, "missing destination"};
            const auto& jd = body["destination"];
            spectra::OscDestination* cur = engine.show().find_osc_destination(jd.value("id", std::string()));
            if (!cur) return {false, "no such destination"};
            std::string host = jd.value("host", cur->host);
            int port = jd.value("port", cur->port);
            if (host.empty()) return {false, "missing host"};
            if (port < 1 || port > 65535) return {false, "port out of range (1..65535)"};
            spectra::OscDestination after = *cur;
            after.name = jd.value("name", after.name);
            after.host = host;
            after.port = port;
            engine.execute_command(
                std::make_unique<spectra::EditOscDestinationCommand>(*cur, std::move(after)));
            sync_osc(ctx);
            return {true, {}};
        }
        if (cmd == "remove_osc_destination") {
            std::string id = body.value("destination_id", std::string());
            if (id.empty()) return {false, "missing destination_id"};
            if (!engine.show().find_osc_destination(id)) return {false, "no such destination"};
            engine.execute_command(std::make_unique<spectra::RemoveOscDestinationCommand>(id));
            sync_osc(ctx);
            return {true, {}};
        }
```

(If `apply_command` reaches these via a local `engine` reference like the bus handlers do — `auto& engine = ctx.engine;` — reuse it; otherwise use `ctx.engine`.)

- [ ] **Step 6: Run tests to verify they pass**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[osc]"`
Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/bridge_commands.h host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): OSC destination bridge commands + sender sync"
```

---

## Task 6: Host — real UDP sender + plugin wiring

**Files:**
- Create: `host/src/real_osc_sender.h`
- Create: `host/src/real_osc_sender.cpp`
- Modify: `host/src/bridge_server.h` / `host/src/bridge_server.cpp` (accept `OscSender*`, put it in `BridgeContext`)
- Modify: `host/src/plugin_main.cpp` (create sender before registry, register `OscCueType`, pass to bridge, sync on load, lifetime)
- Modify: `host/CMakeLists.txt` (add `src/real_osc_sender.cpp` to the `spectra-obs` target only)

**Interfaces:**
- Consumes: `OscSender` (Task 4), `BridgeContext.osc` (Task 5).
- Produces: `class RealOscSender : public OscSender` (UDP via `QUdpSocket`); the plugin registers `OscCueType`, owns a `RealOscSender`, and the bridge threads it into every `BridgeContext`.

This task is plugin-only (Qt/OBS) — verified by building the plugin target, not by unit tests.

- [ ] **Step 1: Write the real sender header**

Create `host/src/real_osc_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: may include Qt directly (never in the test target).
#include <map>
#include <QHostAddress>

#include <spectra_host/osc_sender.h>

namespace spectra::host {

// Sends OSC datagrams over UDP. All calls come from the engine thread
// (set_destinations after commands, send in cue start), so no locking is needed.
// NOTE: EngineThread is a std::thread with no Qt event loop, so we do NOT hold a
// QUdpSocket member (a QObject created on the main thread and used/destroyed from
// the engine thread would break Qt's thread affinity). send() creates a local
// QUdpSocket on the stack instead: born and destroyed on the calling (engine)
// thread, and writeDatagram needs no bind or event loop. Cue triggers fire at
// human rates, so per-send socket creation is negligible.
class RealOscSender : public OscSender {
public:
    void set_destinations(const std::vector<spectra::OscDestination>& dests) override;
    bool send(const std::string& dest_id, const std::vector<std::byte>& datagram) override;

private:
    struct Endpoint { QHostAddress addr; quint16 port{0}; bool valid{false}; };
    std::map<std::string, Endpoint> map_;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the real sender implementation**

Create `host/src/real_osc_sender.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_osc_sender.h"

#include <QUdpSocket>

namespace spectra::host {

void RealOscSender::set_destinations(const std::vector<spectra::OscDestination>& dests) {
    map_.clear();
    for (const auto& d : dests) {
        Endpoint e;
        e.valid = e.addr.setAddress(QString::fromStdString(d.host));  // IP literal only
        e.port = static_cast<quint16>(d.port);
        map_[d.id] = e;
    }
}

bool RealOscSender::send(const std::string& dest_id, const std::vector<std::byte>& datagram) {
    auto it = map_.find(dest_id);
    if (it == map_.end() || !it->second.valid) return false;
    QUdpSocket socket;   // local: created + destroyed on this (engine) thread
    socket.writeDatagram(reinterpret_cast<const char*>(datagram.data()),
                         static_cast<qint64>(datagram.size()),
                         it->second.addr, it->second.port);
    return true;
}

}  // namespace spectra::host
```

- [ ] **Step 3: Thread the sender through the bridge**

In `host/src/bridge_server.h`, add an `OscSender*` constructor parameter and member (mirror how `BusManager*` is taken and stored). In `bridge_server.cpp`, wherever a `BridgeContext` is constructed (`BridgeContext ctx{e, buses_, session_};`), set `ctx.osc = osc_;`. Search for every `BridgeContext ctx{` in the file and set `.osc` on each (there are several — snapshot, command, open, save handlers). Add `#include <spectra_host/osc_sender.h>` to `bridge_server.h`.

- [ ] **Step 4: Wire the plugin**

In `host/src/plugin_main.cpp`:

Add includes near the others:
```cpp
#include <spectra_host/osc_cue.h>
#include "real_osc_sender.h"
```

Add a global next to `g_buses` (in the anonymous namespace):
```cpp
std::unique_ptr<RealOscSender> g_osc;
```

In `obs_module_post_load`, before the registry block, create it:
```cpp
    g_osc = std::make_unique<RealOscSender>();
```

Register the cue-type alongside the others (after `ObsCueType`):
```cpp
    g_registry.register_type(std::make_shared<OscCueType>(*g_osc));
```

Pass the sender to the bridge constructor (extend the `BridgeServer(...)` call with `g_osc.get()`, matching the new parameter added in Step 3):
```cpp
    g_bridge = new spectra::host::BridgeServer(*g_engine, g_bus, g_registry,
                                               &g_session, g_buses.get(), g_backend, g_osc.get());
```

Sync on initial load: the show is empty at start, but keep the invariant explicit by syncing right after the engine is created:
```cpp
    g_engine->post([](Engine& e) { /* show starts empty; sync happens on open_show */ });
```
(No action needed here beyond the sync already wired in `open_show_on_engine` from Task 5; a fresh show has no destinations.)

In `obs_module_unload`, release the sender AFTER the engine join (so in-flight sends stay valid), next to `g_buses.reset();`:
```cpp
    g_buses.reset();
    g_osc.reset();
    g_pool.reset();
```

Add `src/real_osc_sender.cpp` to the `spectra-obs` target source list in `host/CMakeLists.txt` (near `src/obs_cue.cpp`). Do NOT add it to `spectra-host-tests`.

- [ ] **Step 5: Build the host test target (no regression) and the plugin**

Run: `"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: all PASS. Note: `bridge_server.cpp` is **plugin-only** (not in the `spectra-host-tests` source list — the tests exercise `apply_command` directly, not `BridgeServer`), so the constructor signature change does not touch the test build.

Then configure + build the plugin (from `state.md` → Plugin OBS), replacing `<repo>` with the absolute project root:
```
"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll` builds clean.

- [ ] **Step 6: Commit**

```bash
git add host/src/real_osc_sender.h host/src/real_osc_sender.cpp host/src/bridge_server.h host/src/bridge_server.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(host): real UDP OSC sender + register osc cue-type"
```

---

## Task 7: UI — osc_args pure module

**Files:**
- Create: `host/data/ui/osc_args.mjs`
- Create: `host/data/ui/osc_args.test.mjs`

**Interfaces:**
- Produces (ES module):
  - `parseArgs(value)` → array of `{type, value}` (defensive: non-array → `[]`).
  - `addArg(args)` → args + a new `{type:"f", value:0}`.
  - `removeArg(args, i)`.
  - `setType(args, i, type)` → changes type; drops `value` for `T`/`F`, sets a sane default otherwise.
  - `setValue(args, i, value)`.
  - `TYPES` = `["i","f","s","T","F"]`.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/osc_args.test.mjs`:

```js
import assert from "node:assert";
import { parseArgs, addArg, removeArg, setType, setValue, TYPES } from "./osc_args.mjs";

assert.deepEqual(parseArgs(null), []);
assert.deepEqual(parseArgs([{ type: "i", value: 3 }]), [{ type: "i", value: 3 }]);

let a = addArg([]);
assert.equal(a.length, 1);
assert.equal(a[0].type, "f");

a = setValue(a, 0, 2.5);
assert.equal(a[0].value, 2.5);

a = setType(a, 0, "s");
assert.equal(a[0].type, "s");
assert.equal(a[0].value, "");        // sane default for string

a = setType(a, 0, "T");
assert.equal(a[0].type, "T");
assert.equal(a[0].value, undefined); // T/F carry no value

a = addArg(a);
assert.equal(a.length, 2);
a = removeArg(a, 0);
assert.equal(a.length, 1);

assert.deepEqual(TYPES, ["i", "f", "s", "T", "F"]);
console.log("osc_args ok");
```

- [ ] **Step 2: Run test to verify it fails**

Run: `node host/data/ui/osc_args.test.mjs`
Expected: FAIL — module not found.

- [ ] **Step 3: Write the module**

Create `host/data/ui/osc_args.mjs`:

```js
// Pure logic for the OSC arguments editor. No DOM. Mirrors the sends editor's
// immutable-array style: every op returns a new array.
export const TYPES = ["i", "f", "s", "T", "F"];

export function parseArgs(value) {
  return Array.isArray(value) ? value : [];
}

function defaultValue(type) {
  if (type === "s") return "";
  if (type === "T" || type === "F") return undefined;
  return 0; // i, f
}

export function addArg(args) {
  return [...args, { type: "f", value: 0 }];
}

export function removeArg(args, i) {
  return args.filter((_, k) => k !== i);
}

export function setType(args, i, type) {
  return args.map((a, k) => {
    if (k !== i) return a;
    const v = defaultValue(type);
    return v === undefined ? { type } : { type, value: v };
  });
}

export function setValue(args, i, value) {
  return args.map((a, k) => (k === i ? { ...a, value } : a));
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `node host/data/ui/osc_args.test.mjs`
Expected: prints `osc_args ok`.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/osc_args.mjs host/data/ui/osc_args.test.mjs
git commit -m "feat(ui): pure osc_args editor module"
```

---

## Task 8: UI — inspector fields, destinations manager, tab, icon, strings

**Files:**
- Modify: `host/data/ui/inspector.js` (kinds `osc_destination`, `osc_args`)
- Create: `host/data/ui/osc_destinations.js` (manager panel)
- Modify: `host/data/ui/app.js` (bottom "OSC" tab)
- Modify: `host/data/ui/cue_icons.mjs` (osc icon)
- Modify: `host/data/ui/strings.json` (labels)

**Interfaces:**
- Consumes: `osc_args.mjs` (Task 7); snapshot `show.osc_destinations`; commands `add/edit/remove_osc_destination`, `edit_cue`.
- Produces: the osc cue inspector renders a destination `Dropdown`, an address input, and an args editor; a new bottom tab hosts the destinations manager.

- [ ] **Step 1: Add the inspector field kinds**

In `host/data/ui/inspector.js`, inside the `switch (prop.kind)`, add before the `default:` case. First import at the top of the file:

```js
import { parseArgs, addArg, removeArg, setType, setValue, TYPES } from "/osc_args.mjs";
```

Add the destination case (mold: the `bus` case, but `Dropdown` + from the show's destinations). The renderer is `TypeField({ cue, prop, buses, st, store })`, so `st`, `Dropdown`, `S`, `value`, and `set` are all in scope; read destinations from `st.show.osc_destinations`. Use a block (`{ ... }`) because it declares a local:

```js
    case "osc_destination": {
      const dests = (st.show && st.show.osc_destinations) || [];
      return html`<label>${prop.label}<${Dropdown} id=${cue.id + ":dest"}
        value=${value || ""} placeholder=${S.osc_pick_dest || "Destination"}
        options=${dests.map((d) => ({ value: d.id, label: d.name || d.host }))}
        onChange=${set} /></label>`;
    }
    case "osc_args": {
      const args = parseArgs(value);
      return html`<label>${prop.label}
        <div class="osc-args">
          ${args.map((a, i) => html`
            <div class="osc-arg-row">
              <${Dropdown} id=${cue.id + ":arg:" + i}
                value=${a.type}
                options=${TYPES.map((t) => ({ value: t, label: t }))}
                onChange=${(t) => set(setType(args, i, t))} />
              ${a.type === "s"
                ? html`<input type="text" value=${a.value ?? ""}
                    onChange=${(e) => set(setValue(args, i, e.target.value))} />`
                : a.type === "i" || a.type === "f"
                ? html`<input type="number" step=${a.type === "f" ? "any" : "1"}
                    value=${a.value ?? 0}
                    onChange=${(e) => set(setValue(args, i,
                      a.type === "i" ? parseInt(e.target.value, 10) : parseFloat(e.target.value)))} />`
                : null}
              <button class="osc-arg-rm" title=${S.remove || "Remove"}
                onClick=${() => set(removeArg(args, i))}>x</button>
            </div>`)}
          <button class="osc-arg-add" onClick=${() => set(addArg(args))}>${S.osc_add_arg || "+ arg"}</button>
        </div>
      </label>`;
    }
```

- [ ] **Step 2: Write the destinations manager panel**

Create `host/data/ui/osc_destinations.js` (mold: `buses.js`, with name/host/port fields):

```js
import { html } from "/vendor/preact.mjs";

let S = {};
export function setStrings(s) { S = s; }

export function OscDestinationsPanel({ st, postCmd }) {
  const dests = st.show.osc_destinations || [];
  const edit = (d, patch) =>
    postCmd("edit_osc_destination", { destination: { id: d.id, name: d.name, host: d.host, port: d.port, ...patch } });
  return html`<div class="osc-dests">
    ${dests.map((d) => html`
      <div class="osc-dest-row">
        <input type="text" value=${d.name} placeholder=${S.osc_name || "Name"}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" value=${d.host} placeholder=${S.osc_host || "Host (IP)"}
          onChange=${(e) => edit(d, { host: e.target.value })} />
        <input type="number" min="1" max="65535" value=${d.port} placeholder=${S.osc_port || "Port"}
          onChange=${(e) => edit(d, { port: parseInt(e.target.value, 10) })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_osc_destination", { destination_id: d.id })}>✕</button>
      </div>`)}
    <button onClick=${() => postCmd("add_osc_destination", { name: "Destination", host: "127.0.0.1", port: 8000 })}>
      ${S.osc_add_dest || "Add destination"}</button>
  </div>`;
}
```

- [ ] **Step 3: Mount the tab in app.js**

In `host/data/ui/app.js`:

Import near the other panels:
```js
import { OscDestinationsPanel, setStrings as setOscStrings } from "/osc_destinations.js";
```
Call `setOscStrings(S);` wherever the other `setStrings(...)` calls run.

Add a tab button after the `buses` tab button (~line 672-674):
```js
        <button class=${tab === "osc" ? "active" : ""}
          onClick=${() => setBottomTab("osc")}>${S.tab_osc || "OSC"}</button>
```

Add the panel body after the `buses` body branch:
```js
        : tab === "osc"
        ? html`<${OscDestinationsPanel} st=${st} postCmd=${postCmd} />`
```

(Match the exact chained-ternary shape already in the file. The `buses` tab is always available — add `osc` the same way, not gated by cue type.)

- [ ] **Step 4: Add the icon and strings**

In `host/data/ui/cue_icons.mjs`, add an `osc` entry to `ICONS` (an inline SVG string; mold any existing entry, e.g. a small network/broadcast glyph). Keep the same viewBox/size as its neighbours.

In `host/data/ui/strings.json`, add:
```json
  "tab_osc": "OSC",
  "osc_pick_dest": "Destination",
  "osc_add_arg": "+ arg",
  "osc_add_dest": "Add destination",
  "osc_name": "Name",
  "osc_host": "Host (IP)",
  "osc_port": "Port",
  "remove": "Remove"
```
(If `remove` already exists, do not duplicate it.)

- [ ] **Step 5: Verify JS is syntactically loadable**

Run: `node --check host/data/ui/osc_destinations.js && node --check host/data/ui/inspector.js && node --check host/data/ui/app.js`
Expected: no output (syntax OK). Full behaviour is verified by the probe in Task 9.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/osc_destinations.js host/data/ui/app.js host/data/ui/cue_icons.mjs host/data/ui/strings.json
git commit -m "feat(ui): osc cue inspector fields + destinations manager tab"
```

---

## Task 9: dev_server + offline CDP probe

**Files:**
- Modify: `host/tools/dev_server.py` (serve `osc_destinations` in the snapshot; handle `add/edit/remove_osc_destination`)
- Create: `tools/debug/probe_osc_cue.py`

**Interfaces:**
- Consumes: the panel UI (Task 8), the bridge command shapes (Task 5).
- Produces: an offline probe that drives dev_server headless and asserts the osc cue round-trips (add destination, create osc cue, set destination/address/args, `edit_cue` persists).

- [ ] **Step 1: Extend dev_server**

In `host/tools/dev_server.py`, find where the in-memory show snapshot is built and where commands are dispatched (mold: how `add_bus`/`edit_bus`/`remove_bus` are handled — search for `"add_bus"`). Add an `osc_destinations` list to the show state (default `[]`, included in the snapshot's `show`), and handle the three commands:
- `add_osc_destination`: append `{id: new_id, name, host, port}`, return `{destination_id: id}`.
- `edit_osc_destination`: find by `destination.id`, update fields.
- `remove_osc_destination`: drop by `destination_id`.
`edit_cue` is already generic here — no change. Emit `show_edited`/refresh exactly as the bus commands do.

- [ ] **Step 2: Write the probe**

Create `tools/debug/probe_osc_cue.py`, mirroring `tools/debug/probe_automation_pan.py` (the offline CDP probe pattern: launch Chrome headless against dev_server, drive via CDP `Runtime.evaluate` with `awaitPromise:true, returnByValue:true`, read results from `msg.result.result.value`, use `--window-size 1400,1400`). The probe must:
1. Load the panel, `add_osc_destination` (host `127.0.0.1`, port 9000), assert it appears in `st.show.osc_destinations`.
2. `add_cue` type `osc`, select it.
3. `edit_cue` setting `params.destination` to the new id, `params.address` to `/scene/3/go`, `params.args` to `[{type:"i",value:3},{type:"f",value:0.5},{type:"T"}]`.
4. Re-read the snapshot; assert the cue's params round-tripped (destination id, address, three args with the right types/values).
5. Assert no exceptions via the protocol-level listener (mold: `obs_listen.py`/existing probes).
Print `PROBE OK` on success, non-zero exit on any failed assertion.

- [ ] **Step 3: Run the probe**

Run: `python tools/debug/probe_osc_cue.py`
Expected: `PROBE OK` (dev_server started by the probe or already running per the probe's convention).

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py tools/debug/probe_osc_cue.py
git commit -m "test(ui): dev_server osc destinations + offline CDP probe"
```

---

## Task 10: Build, deploy, smoke

**Files:** none (build + install + manual verification).

- [ ] **Step 1: Full offline verification**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe
node host/data/ui/osc_args.test.mjs
python tools/debug/probe_osc_cue.py
```
Expected: core all PASS, host all PASS, `osc_args ok`, `PROBE OK`.

- [ ] **Step 2: Build the plugin fresh**

Run the plugin configure + build from Task 6 Step 5. Confirm `spectra-obs.dll` is newer than the sources and contains the new symbols:
```
powershell -Command "Select-String -Path host/build-plugin/RelWithDebInfo/spectra-obs.dll -Pattern 'osc' -Encoding Byte -ErrorAction SilentlyContinue | Out-Null; (Get-Item host/build-plugin/RelWithDebInfo/spectra-obs.dll).LastWriteTime"
```
(Any freshness check is fine; the point is a clean rebuild after edits.)

- [ ] **Step 3: Deploy (close OBS first — the dll is locked while it runs)**

Back up the installed dll with a dated `.bak`, then copy the new dll and the changed UI files into the install dir `%ProgramData%\obs-studio\plugins\spectra-obs\` (`bin\64bit\spectra-obs.dll` + `data\ui\` for `inspector.js`, `osc_destinations.js`, `app.js`, `osc_args.mjs`, `cue_icons.mjs`, `strings.json`). I close and relaunch OBS (memory: spectra-i-close-obs); relaunch gracefully (not `Stop-Process -Force`).

- [ ] **Step 4: Smoke (user)**

Ask the user to: add an OSC destination (their light desk IP:port) in the new OSC tab; create an `osc` cue in a group with an address and args; trigger it; confirm the desk receives the message. Capture the result.

- [ ] **Step 5: Commit any smoke fixes, then update state.md**

Add a History entry for the session (what shipped, commits, smoke result) and mark the OSC-output slice of point 7. Commit `state.md`.

---

## Self-Review

**Spec coverage:**
- §1 data model → Task 1. §2 cue-type/execution/encoder/seam/threading/IP-literal/lifetime → Tasks 3,4,6. §3 persistence → Task 1. §4 bridge/commands/sync/snapshot → Tasks 5,6. §5 UI (kinds, manager, tab, palette-by-registry, icon, strings) → Tasks 7,8. §6 testing (core, encoder byte-vectors, cue-type, commands, ui module, dev_server, probe) → Tasks 1,2,3,4,5,7,9. Gap-checks (RemoveOscDestination no-fallback, no-op CueInstance methods, UI-only kinds, registry-driven palette, IP-literal, lifetime) → Tasks 2,4,8,6.
- One consciously deferred spec item: `T`/`F`/`blob` beyond i/f/s/T/F — but `T`/`F` ARE implemented here; only blob/arrays/timetags are deferred (out of scope, spec-stated).

**Placeholder scan:** every code step carries real code; the two "match the surrounding harness" notes (Task 5 Step 2, Task 9) point at exact mold files and give the concrete assertions/behaviour to hit — not vague TODOs.

**Type consistency:** `OscDestination{id,name,host,port}` used identically in core, seam, fake, real, bridge, UI. `OscArg{type,i,f,s}` + `parse_args`/`encode` signatures match between `osc_message.h`, `osc_cue.cpp`, and tests. Bridge command names (`add/edit/remove_osc_destination`, keys `destination`/`destination_id`, result `destination_id`) match between Task 5 handlers, Task 8 UI, and Task 9 dev_server/probe. Field kinds `osc_destination`/`osc_args` match between `osc_cue.cpp` descriptor and `inspector.js`.
