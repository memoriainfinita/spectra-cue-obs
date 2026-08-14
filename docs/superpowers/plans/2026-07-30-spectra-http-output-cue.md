# HTTP output cue — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add an `http` integration cue-type that fires an HTTP request to a named destination on trigger, with async failures surfaced in the panel.

**Architecture:** Mirrors the OSC (s72) and MIDI (s74) integration slices: core gains a named-destination list (`HttpDestination`) + undoable commands; the host gains a pure resolver (`http_request::resolve`), a `HttpSender` seam (fake/real), and an instant fire-and-forget `HttpCueType`. Unlike OSC/MIDI, HTTP is request/response: `QNetworkAccessManager` lives on the GUI thread, `send()` marshals to it, and async errors are attributed to the originating cue via an injected error sink that posts to the engine and emits `cue_error`.

**Tech Stack:** C++17, nlohmann::json, Qt6 (Network), Catch2-style host/core tests, Preact/htm UI (no build step), Python CDP probe + dev_server.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-07-30-spectra-http-output-cue-design.md`.
- No product names in code comments (memory `spectra-no-product-names-in-code`); docs may name them.
- No `format_version` bump — all changes additive.
- Build: prepend `C:\Program Files\CMake\bin` to PATH; use absolute or `-S`/`-B` paths.
- Core tests: `cmake -S core -B core/build && cmake --build core/build --config Debug`, run `core\build\Debug\spectra-core-tests.exe`.
- Host tests: `cmake -S host -B host/build && cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- Plugin build (only in Task 12): the `spectra-obs` target, gated by `BUILD_SPECTRA_PLUGIN=ON`; deps from `poc/.deps`; NEVER pipe the build through `| tail` (it masks compile failures — s73 lesson); redirect `> log 2>&1; echo EXIT=$?`.
- UI: no Preact hooks (codebase rule); pure logic in `.mjs` modules with node tests; custom `Dropdown`, never native `<select>`, for show-driven pickers (CEF rule s33) — `enum` kind excepted (proven in prod).
- Commit style: `feat(core)`/`feat(host)`/`feat(ui)`/`test(...)`, atomic. Co-author/session trailers per session policy.

---

## File Structure

**Core**
- `core/include/spectra/show.h` — add `HttpHeader`, `HttpDestination`, `Show::http_destinations`, `find_http_destination`.
- `core/src/show.cpp` — `find_http_destination` impl.
- `core/src/show_io.cpp` — `http_dest_to_json`/`http_dest_from_json` + serialize.
- `core/include/spectra/commands.h` + `core/src/commands.cpp` — Add/Edit/Remove destination commands.
- `core/include/spectra/engine.h` + `core/src/engine.cpp` — `report_error`.
- `core/tests/test_http_destination.cpp` (new) — model, find, round-trip, commands, report_error.
- `core/CMakeLists.txt` — register the new test.

**Host**
- `host/include/spectra_host/http_request.h` + `host/src/http_request.cpp` — pure `HttpCall`/`ResolvedRequest`/`resolve`.
- `host/include/spectra_host/http_sender.h` — the seam.
- `host/tests/fake_http_sender.h` — fake.
- `host/include/spectra_host/http_cue.h` + `host/src/http_cue.cpp` — cue-type.
- `host/src/real_http_sender.h` + `host/src/real_http_sender.cpp` — plugin-only QNAM impl.
- `host/include/spectra_host/bridge_commands.h` + `host/src/bridge_commands.cpp` — `BridgeContext.http`, `sync_http`, 3 commands.
- `host/src/bridge_server.h` + `host/src/bridge_server.cpp` — ctor gains `HttpSender*`.
- `host/src/plugin_main.cpp` — sender + sink + register + ctx.http + teardown.
- `host/tests/test_http_request.cpp`, `host/tests/test_http_cue.cpp` (new); `host/tests/test_bridge_commands.cpp` (extend).
- `host/CMakeLists.txt` — new sources/tests in lib, test, and plugin targets.

**UI**
- `host/data/ui/http_headers.mjs` + `host/data/ui/http_headers.test.mjs` — pure headers editor logic.
- `host/data/ui/http_destinations.js` — HTTP tab panel.
- `host/data/ui/inspector.js` — `http_destination`, `http_headers`, `text` kinds.
- `host/data/ui/store.js` — `cue_error` → notice.
- `host/data/ui/layout.mjs` + `host/data/ui/layout.test.mjs` — tab in `resolveBottomTab`.
- `host/data/ui/app.js` — tab button + panel branch + strings wiring.
- `host/data/ui/cue_icons.mjs` — `http` icon.
- `host/data/ui/strings.json` — new strings.

**Tools**
- `host/tools/dev_server.py` — http descriptor + destinations + commands.
- `tools/debug/probe_http_cue.py` (new) — offline CDP probe.
- `tools/debug/http_listen.py` (new) — live smoke receiver.

---

### Task 1: Core — HttpDestination model + show_io round-trip

**Files:**
- Modify: `core/include/spectra/show.h`
- Modify: `core/src/show.cpp`
- Modify: `core/src/show_io.cpp`
- Test: `core/tests/test_http_destination.cpp` (create)
- Modify: `core/CMakeLists.txt`

**Interfaces:**
- Produces: `struct spectra::HttpHeader { std::string name; std::string value; };`,
  `struct spectra::HttpDestination { std::string id; std::string name; std::string base_url; std::vector<HttpHeader> headers; };`,
  `std::vector<HttpDestination> Show::http_destinations`, `HttpDestination* Show::find_http_destination(const std::string& id)`.

- [ ] **Step 1: Write the failing test**

Create `core/tests/test_http_destination.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_test_macros.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>

using namespace spectra;

TEST_CASE("http_destination round-trips through show_io") {
    Show s;
    HttpDestination d;
    d.id = "http-1";
    d.name = "Lights";
    d.base_url = "https://api.example.com:8443";
    d.headers = {{"Authorization", "Bearer xyz"}, {"Content-Type", "application/json"}};
    s.http_destinations.push_back(d);

    nlohmann::json j = show_to_json(s);            // returns json, not a string
    ShowParseResult parsed = show_from_json(j);    // takes json, not a string
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.http_destinations.size() == 1);
    const HttpDestination& r = parsed.show.http_destinations[0];
    CHECK(r.id == "http-1");
    CHECK(r.name == "Lights");
    CHECK(r.base_url == "https://api.example.com:8443");
    REQUIRE(r.headers.size() == 2);
    CHECK(r.headers[0].name == "Authorization");
    CHECK(r.headers[0].value == "Bearer xyz");
}

TEST_CASE("find_http_destination returns matching entry or null") {
    Show s;
    s.http_destinations.push_back({"a", "A", "http://x", {}});
    CHECK(s.find_http_destination("a") != nullptr);
    CHECK(s.find_http_destination("missing") == nullptr);
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake -S core -B core/build && cmake --build core/build --config Debug`
Expected: FAIL to compile — `HttpDestination` / `find_http_destination` undefined. (Add the test to CMake in Step 3 first if the build skips it.)

- [ ] **Step 3: Implement the model**

In `core/include/spectra/show.h`, right after `struct OscDestination { ... };` (mold), add:

```cpp
struct HttpHeader {
    std::string name;
    std::string value;
};

// A named HTTP output target (spec 2026-07-30). base_url is scheme://host[:port];
// DNS hostnames are fine (resolved async by the host, unlike OSC's IP literal).
// headers are defaults every http cue against this destination inherits.
struct HttpDestination {
    std::string id;
    std::string name;
    std::string base_url;
    std::vector<HttpHeader> headers;
};
```

In the `struct Show { ... }`, next to `std::vector<OscDestination> osc_destinations;`, add:

```cpp
    std::vector<HttpDestination> http_destinations;
```

And next to the `find_osc_destination` declaration add:

```cpp
    HttpDestination* find_http_destination(const std::string& id);
```

In `core/src/show.cpp`, mirror `find_osc_destination`:

```cpp
HttpDestination* Show::find_http_destination(const std::string& id) {
    for (auto& d : http_destinations)
        if (d.id == id) return &d;
    return nullptr;
}
```

In `core/src/show_io.cpp`, next to `osc_dest_to_json`/`osc_dest_from_json` (lines ~90-110) add:

```cpp
nlohmann::json http_dest_to_json(const HttpDestination& d) {
    nlohmann::json headers = nlohmann::json::array();
    for (const HttpHeader& h : d.headers)
        headers.push_back({{"name", h.name}, {"value", h.value}});
    return {{"id", d.id}, {"name", d.name}, {"base_url", d.base_url}, {"headers", headers}};
}

HttpDestination http_dest_from_json(const nlohmann::json& j) {
    HttpDestination d;
    d.id = j.value("id", new_id());
    d.name = j.value("name", "");
    d.base_url = j.value("base_url", "");
    for (const auto& jh : j.value("headers", nlohmann::json::array()))
        d.headers.push_back({jh.value("name", ""), jh.value("value", "")});
    return d;
}
```

In `show_to_json` (next to the `osc_destinations` block, line ~374):

```cpp
    j["http_destinations"] = nlohmann::json::array();
    for (const HttpDestination& d : show.http_destinations)
        j["http_destinations"].push_back(http_dest_to_json(d));
```

In `show_from_json` (next to line ~450):

```cpp
        for (const auto& jd : j.value("http_destinations", nlohmann::json::array()))
            s.http_destinations.push_back(http_dest_from_json(jd));
```

Add the test to `core/CMakeLists.txt` in the test sources list (next to the other `test_osc_*` entries).

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Expected: PASS (all cases, no regression).

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/show.h core/src/show.cpp core/src/show_io.cpp core/tests/test_http_destination.cpp core/CMakeLists.txt
git commit -m "feat(core): HttpDestination model + show_io round-trip"
```

---

### Task 2: Core — HTTP destination commands (add/edit/remove) with undo

**Files:**
- Modify: `core/include/spectra/commands.h`
- Modify: `core/src/commands.cpp`
- Test: `core/tests/test_http_destination.cpp` (extend)

**Interfaces:**
- Consumes: `HttpDestination`, `Show::find_http_destination` (Task 1).
- Produces: `AddHttpDestinationCommand(HttpDestination)`, `EditHttpDestinationCommand(HttpDestination before, HttpDestination after)`, `RemoveHttpDestinationCommand(std::string id)`.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_http_destination.cpp`:

```cpp
#include <spectra/commands.h>

TEST_CASE("remove http destination undo restores it with same id") {
    Show s;
    s.http_destinations.push_back({"h1", "One", "http://a", {}});
    s.http_destinations.push_back({"h2", "Two", "http://b", {}});

    RemoveHttpDestinationCommand cmd("h1");
    cmd.apply(s);
    CHECK(s.http_destinations.size() == 1);
    CHECK(s.find_http_destination("h1") == nullptr);

    cmd.revert(s);
    REQUIRE(s.http_destinations.size() == 2);
    HttpDestination* back = s.find_http_destination("h1");
    REQUIRE(back != nullptr);
    CHECK(back->name == "One");
    CHECK(s.http_destinations[0].id == "h1");  // restored at original index
}

TEST_CASE("edit http destination applies and reverts") {
    Show s;
    s.http_destinations.push_back({"h1", "One", "http://a", {}});
    HttpDestination before = s.http_destinations[0];
    HttpDestination after = before;
    after.base_url = "https://b";
    EditHttpDestinationCommand cmd(before, after);
    cmd.apply(s);
    CHECK(s.find_http_destination("h1")->base_url == "https://b");
    cmd.revert(s);
    CHECK(s.find_http_destination("h1")->base_url == "http://a");
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL — command classes undefined.

- [ ] **Step 3: Implement the commands**

In `core/include/spectra/commands.h`, after `RemoveOscDestinationCommand` (line ~274), mirror the OSC trio:

```cpp
class AddHttpDestinationCommand : public Command {
public:
    explicit AddHttpDestinationCommand(HttpDestination dest) : dest_(std::move(dest)) {}
    void apply(Show& show) override { show.http_destinations.push_back(dest_); }
    void revert(Show& show) override {
        show.http_destinations.erase(
            std::remove_if(show.http_destinations.begin(), show.http_destinations.end(),
                           [this](const HttpDestination& d) { return d.id == dest_.id; }),
            show.http_destinations.end());
    }
    std::string label() const override { return "Add HTTP destination " + dest_.name; }

private:
    HttpDestination dest_;
};

class EditHttpDestinationCommand : public Command {
public:
    EditHttpDestinationCommand(HttpDestination before, HttpDestination after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (HttpDestination* d = show.find_http_destination(after_.id)) *d = after_;
    }
    void revert(Show& show) override {
        if (HttpDestination* d = show.find_http_destination(before_.id)) *d = before_;
    }
    std::string label() const override { return "Edit HTTP destination " + after_.name; }

private:
    HttpDestination before_, after_;
};

// No default destination to reassign to (like OSC): removing drops it and revert
// re-inserts at the same index; cues keep a dangling id and degrade to broken.
class RemoveHttpDestinationCommand : public Command {
public:
    explicit RemoveHttpDestinationCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove HTTP destination"; }

private:
    std::string id_;
    std::optional<HttpDestination> removed_;
    std::size_t index_{0};
};
```

In `core/src/commands.cpp`, mirror `RemoveOscDestinationCommand::apply/revert`:

```cpp
void RemoveHttpDestinationCommand::apply(Show& show) {
    auto& v = show.http_destinations;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i].id == id_) {
            index_ = i;
            removed_ = v[i];
            v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

void RemoveHttpDestinationCommand::revert(Show& show) {
    if (!removed_) return;
    auto& v = show.http_destinations;
    std::size_t at = std::min(index_, v.size());
    v.insert(v.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_http_destination.cpp
git commit -m "feat(core): add/edit/remove HTTP destination commands"
```

---

### Task 3: Core — Engine::report_error

**Files:**
- Modify: `core/include/spectra/engine.h`
- Modify: `core/src/engine.cpp`
- Test: `core/tests/test_http_destination.cpp` (extend) or the engine test file if events are easier to observe there.

**Interfaces:**
- Produces: `void Engine::report_error(const std::string& cue_id, const std::string& message);` — emits exactly one `cue_error`, does NOT mark the cue broken.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_http_destination.cpp`:

```cpp
#include <spectra/engine.h>
#include <spectra/registry.h>
#include <spectra/clock.h>
#include <spectra/events.h>

TEST_CASE("Engine::report_error emits cue_error without marking broken") {
    Clock clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine(clock, registry, bus);

    std::vector<Event> seen;
    bus.subscribe([&](const Event& e) { seen.push_back(e); });

    engine.report_error("cue-9", "http POST http://x -> 500");

    REQUIRE(seen.size() == 1);
    CHECK(seen[0].type == EventType::cue_error);
    CHECK(seen[0].cue_id == "cue-9");
    CHECK(seen[0].message == "http POST http://x -> 500");
    // report_error must NOT also emit cue_broken (that is mark_broken's job).
    for (const Event& e : seen) CHECK(e.type != EventType::cue_broken);
}
```

(Verify the `Engine` constructor signature `Engine(clock, registry, bus)` against the real header — s73 used `Engine{clock,registry,bus}`. Adjust the fixture if the real ctor differs.)

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL — `report_error` undefined.

- [ ] **Step 3: Implement it**

In `core/include/spectra/engine.h`, add a public declaration (near the other public methods, not the private `emit`/`mark_broken` at lines ~210-212):

```cpp
    // Emit a transient error against a cue (e.g. an async network failure whose
    // cue instance already finished). Unlike mark_broken it does NOT flag the
    // cue broken — it is a notice, not a validity change.
    void report_error(const std::string& cue_id, const std::string& message);
```

In `core/src/engine.cpp`, near `mark_broken` (line ~993):

```cpp
void Engine::report_error(const std::string& cue_id, const std::string& message) {
    emit(EventType::cue_error, cue_id, message);
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_http_destination.cpp
git commit -m "feat(core): Engine::report_error emits transient cue_error"
```

---

### Task 4: Host — http_request pure resolver

**Files:**
- Create: `host/include/spectra_host/http_request.h`
- Create: `host/src/http_request.cpp`
- Test: `host/tests/test_http_request.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `spectra::HttpHeader`, `spectra::HttpDestination` (Task 1).
- Produces: `spectra::host::http_request::{HttpCall, ResolvedRequest, resolve}`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_http_request.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_test_macros.hpp>
#include <spectra_host/http_request.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("resolve joins base_url and path with exactly one slash") {
    HttpDestination d; d.base_url = "https://api.example.com/";
    http_request::HttpCall c; c.method = "GET"; c.path = "/v1/x";
    CHECK(http_request::resolve(d, c).url == "https://api.example.com/v1/x");

    d.base_url = "https://api.example.com";
    c.path = "v1/x";
    CHECK(http_request::resolve(d, c).url == "https://api.example.com/v1/x");

    c.path = "";
    CHECK(http_request::resolve(d, c).url == "https://api.example.com");
}

TEST_CASE("resolve merges default headers with cue overrides case-insensitively") {
    HttpDestination d;
    d.headers = {{"Authorization", "Bearer d"}, {"Content-Type", "text/plain"}};
    http_request::HttpCall c;
    c.method = "POST";
    c.headers = {{"content-type", "application/json"}, {"X-Extra", "1"}};
    auto r = http_request::resolve(d, c);

    // Authorization from default, Content-Type overridden by cue, X-Extra added.
    REQUIRE(r.headers.size() == 3);
    auto find = [&](const std::string& n) -> std::string {
        for (auto& h : r.headers) {
            std::string a = h.name, b = n;
            for (char& ch : a) ch = (char)std::tolower((unsigned char)ch);
            for (char& ch : b) ch = (char)std::tolower((unsigned char)ch);
            if (a == b) return h.value;
        }
        return "<none>";
    };
    CHECK(find("authorization") == "Bearer d");
    CHECK(find("content-type") == "application/json");
    CHECK(find("x-extra") == "1");
}

TEST_CASE("resolve passes method and body through") {
    HttpDestination d; d.base_url = "http://x";
    http_request::HttpCall c; c.method = "PUT"; c.body = "{\"a\":1}";
    auto r = http_request::resolve(d, c);
    CHECK(r.method == "PUT");
    CHECK(r.body == "{\"a\":1}");
}
```

- [ ] **Step 2: Run to verify it fails**

In `host/CMakeLists.txt` there is NO separate host library: the `spectra-host-tests` target (lines
~20-78) compiles both the `src/*.cpp` and `tests/*.cpp` files together, and the `spectra-obs` plugin
target (lines ~97-136) lists its own copy of the src files. So add:
- `src/http_request.cpp` to `spectra-host-tests` sources (next to `src/osc_message.cpp`, line ~31) **and**
  to `spectra-obs` sources (next to `src/osc_message.cpp`, line ~119).
- `tests/test_http_request.cpp` to `spectra-host-tests` (next to `tests/test_osc_message.cpp`, line ~71).
Run: `cmake -S host -B host/build && cmake --build host/build --config Debug`
Expected: FAIL — `http_request.h` missing.

- [ ] **Step 3: Implement it**

Create `host/include/spectra_host/http_request.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

#include <spectra/show.h>   // HttpHeader, HttpDestination

namespace spectra::host::http_request {

// The per-cue half of an HTTP request (opaque cue params, decoded).
struct HttpCall {
    std::string method;
    std::string path;
    std::vector<spectra::HttpHeader> headers;
    std::string body;
};

// A fully resolved request, ready to fire. Pure result of dest + call.
struct ResolvedRequest {
    std::string url;
    std::string method;
    std::vector<spectra::HttpHeader> headers;
    std::string body;
};

// Join base_url + path (exactly one slash), merge default headers with the
// cue's (cue wins, case-insensitive by name), pass method/body through.
ResolvedRequest resolve(const spectra::HttpDestination& dest, const HttpCall& call);

}  // namespace spectra::host::http_request
```

Create `host/src/http_request.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/http_request.h>

#include <algorithm>
#include <cctype>

namespace spectra::host::http_request {

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

ResolvedRequest resolve(const spectra::HttpDestination& dest, const HttpCall& call) {
    ResolvedRequest r;

    std::string base = dest.base_url;
    while (!base.empty() && base.back() == '/') base.pop_back();
    if (call.path.empty()) {
        r.url = base;
    } else {
        std::string path = call.path;
        if (path.front() != '/') path = "/" + path;
        r.url = base + path;
    }

    r.headers = dest.headers;
    for (const auto& h : call.headers) {
        auto it = std::find_if(r.headers.begin(), r.headers.end(),
            [&](const spectra::HttpHeader& e) { return lower(e.name) == lower(h.name); });
        if (it != r.headers.end())
            it->value = h.value;         // override the default's value, keep its name
        else
            r.headers.push_back(h);
    }

    r.method = call.method;
    r.body = call.body;
    return r;
}

}  // namespace spectra::host::http_request
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/http_request.h host/src/http_request.cpp host/tests/test_http_request.cpp host/CMakeLists.txt
git commit -m "feat(host): pure http_request resolver (url join + header merge)"
```

---

### Task 5: Host — HttpSender seam + HttpCueType

**Files:**
- Create: `host/include/spectra_host/http_sender.h`
- Create: `host/tests/fake_http_sender.h`
- Create: `host/include/spectra_host/http_cue.h`
- Create: `host/src/http_cue.cpp`
- Test: `host/tests/test_http_cue.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `http_request::{HttpCall, ResolvedRequest, resolve}` (Task 4).
- Produces: `class HttpSender` with `set_destinations(...)` and `bool send(dest_id, HttpCall, cue_id)`; `class HttpCueType(HttpSender&)` id `"http"`.

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_http_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_test_macros.hpp>
#include <spectra_host/http_cue.h>
#include "fake_http_sender.h"

using namespace spectra;
using namespace spectra::host;
using nlohmann::json;

static Cue make_http_cue(json params) {
    Cue c = Cue::make("1", "http");
    c.params = std::move(params);
    return c;
}

TEST_CASE("http cue validate accepts a well-formed cue") {
    FakeHttpSender fake;
    HttpCueType t(fake);
    CHECK(t.validate(make_http_cue({{"destination", "h1"}, {"method", "POST"}})));
    CHECK_FALSE(t.validate(make_http_cue({{"method", "POST"}})));            // no destination
    CHECK_FALSE(t.validate(make_http_cue({{"destination", "h1"}, {"method", "FOO"}})));  // bad method
    CHECK_FALSE(t.validate(make_http_cue(
        {{"destination", "h1"}, {"method", "GET"}, {"headers", "notarray"}})));
}

TEST_CASE("http cue start sends the resolved request with the cue id") {
    FakeHttpSender fake;
    fake.set_destinations({{"h1", "One", "https://x", {{"Authorization", "Bearer d"}}}});
    HttpCueType t(fake);
    Cue cue = make_http_cue({{"destination", "h1"}, {"method", "POST"},
                             {"path", "/go"}, {"body", "hi"},
                             {"headers", json::array({{{"name", "X"}, {"value", "1"}}})}});
    cue.id = "cue-7";

    CueTypeCallbacks cb;
    bool finished = false;
    cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(cue, cb);
    inst->start();

    REQUIRE(fake.sent.size() == 1);
    CHECK(fake.sent[0].cue_id == "cue-7");
    CHECK(fake.sent[0].req.url == "https://x/go");
    CHECK(fake.sent[0].req.method == "POST");
    CHECK(fake.sent[0].req.body == "hi");
    CHECK(finished);
}

TEST_CASE("http cue start reports on_error for unknown destination but still finishes") {
    FakeHttpSender fake;  // no destinations
    HttpCueType t(fake);
    Cue cue = make_http_cue({{"destination", "missing"}, {"method", "GET"}});
    CueTypeCallbacks cb;
    std::string err;
    bool finished = false;
    cb.on_error = [&](const std::string& m) { err = m; };
    cb.on_finished = [&] { finished = true; };
    t.create_instance(cue, cb)->start();
    CHECK(err.find("unknown destination") != std::string::npos);
    CHECK(finished);
}
```

(Verify `Cue::make("1","http")` and `CueTypeCallbacks` field names against the real headers — mold: `host/tests/test_osc_cue.cpp`. Adjust the fixture if names differ.)

- [ ] **Step 2: Run to verify it fails**

In `host/CMakeLists.txt`, mirroring `osc_cue`: add `src/http_cue.cpp` to `spectra-host-tests` sources
(next to `src/osc_cue.cpp`, line ~32) **and** to `spectra-obs` sources (next to `src/osc_cue.cpp`, line
~120); add `tests/test_http_cue.cpp` to `spectra-host-tests` (next to `tests/test_osc_cue.cpp`, line ~72).
Run: `cmake --build host/build --config Debug`
Expected: FAIL — `http_cue.h`/`http_sender.h` missing.

- [ ] **Step 3: Implement seam, fake, and cue-type**

Create `host/include/spectra_host/http_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

#include <spectra/show.h>                     // HttpDestination
#include <spectra_host/http_request.h>        // HttpCall

namespace spectra::host {

// The only network-touching seam for HTTP output. Owns the live destination map
// (synced from the show). The real impl fires via QNetworkAccessManager on the
// GUI thread; the fake records calls. send() carries the originating cue_id so an
// ASYNC failure can be attributed to its cue after the cue instance is gone.
class HttpSender {
public:
    virtual ~HttpSender() = default;
    virtual void set_destinations(const std::vector<spectra::HttpDestination>& dests) = 0;
    // false if dest_id is unknown (sync). HTTP success/failure is async, not here.
    virtual bool send(const std::string& dest_id,
                      const http_request::HttpCall& call,
                      const std::string& cue_id) = 0;
};

}  // namespace spectra::host
```

Create `host/tests/fake_http_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <string>
#include <vector>

#include <spectra_host/http_sender.h>

namespace spectra::host {

struct FakeHttpSender : HttpSender {
    std::map<std::string, spectra::HttpDestination> map;
    struct Sent { std::string cue_id; http_request::ResolvedRequest req; };
    std::vector<Sent> sent;

    void set_destinations(const std::vector<spectra::HttpDestination>& dests) override {
        map.clear();
        for (const auto& d : dests) map[d.id] = d;
    }
    bool send(const std::string& dest_id, const http_request::HttpCall& call,
              const std::string& cue_id) override {
        auto it = map.find(dest_id);
        if (it == map.end()) return false;
        sent.push_back({cue_id, http_request::resolve(it->second, call)});
        return true;
    }
};

}  // namespace spectra::host
```

Create `host/include/spectra_host/http_cue.h` (mold: `osc_cue.h`):

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra_host/http_sender.h>

namespace spectra::host {

// Fires an HTTP request on trigger. Instant, fire-and-forget (mold: OscCueType).
// The request is resolved pure and sent through the HttpSender seam.
class HttpCueType : public spectra::CueType {
public:
    explicit HttpCueType(HttpSender& sender) : sender_(sender) {}
    std::string id() const override { return "http"; }
    spectra::PropertyDescriptor descriptor() const override;
    bool validate(const spectra::Cue& cue) const override;
    nlohmann::json default_params() const override;
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return spectra::Ms{0};
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) override;

private:
    HttpSender& sender_;
};

}  // namespace spectra::host
```

Create `host/src/http_cue.cpp` (mold: `osc_cue.cpp`):

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/http_cue.h>

#include <set>

namespace spectra::host {

using nlohmann::json;

namespace {
const std::set<std::string>& methods() {
    static const std::set<std::string> m{"GET", "POST", "PUT", "PATCH", "DELETE"};
    return m;
}

class HttpCueInstance : public spectra::CueInstance {
public:
    HttpCueInstance(HttpSender& sender, std::string cue_id, json params,
                    spectra::CueTypeCallbacks cb)
        : sender_(sender), cue_id_(std::move(cue_id)),
          params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        const std::string dest = params_.value("destination", "");
        http_request::HttpCall call;
        call.method = params_.value("method", "GET");
        call.path = params_.value("path", "");
        call.body = params_.value("body", "");
        for (const auto& h : params_.value("headers", json::array()))
            call.headers.push_back({h.value("name", ""), h.value("value", "")});
        if (!sender_.send(dest, call, cue_id_) && cb_.on_error)
            cb_.on_error("http: unknown destination '" + dest + "'");
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    HttpSender& sender_;
    std::string cue_id_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor HttpCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"destination", "Destination", "http_destination", nlohmann::json::object()},
        {"method", "Method", "enum",
         {{"values", {"GET", "POST", "PUT", "PATCH", "DELETE"}}}},
        {"path", "Path", "string", nlohmann::json::object()},
        {"headers", "Headers", "http_headers", nlohmann::json::object()},
        {"body", "Body", "text", nlohmann::json::object()},
    };
    return d;
}

nlohmann::json HttpCueType::default_params() const {
    return {{"method", "GET"}, {"path", "/"},
            {"headers", nlohmann::json::array()}, {"body", ""}};
}

bool HttpCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object()) return false;
    const std::string dest = cue.params.value("destination", "");
    const std::string method = cue.params.value("method", "");
    if (dest.empty()) return false;
    if (methods().find(method) == methods().end()) return false;
    if (cue.params.contains("headers")) {
        const auto& hs = cue.params["headers"];
        if (!hs.is_array()) return false;
        for (const auto& h : hs)
            if (!h.is_object() || !h.contains("name")) return false;
    }
    return true;
}

std::unique_ptr<spectra::CueInstance> HttpCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<HttpCueInstance>(sender_, cue.id, cue.params,
                                             std::move(callbacks));
}

}  // namespace spectra::host
```

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/http_sender.h host/tests/fake_http_sender.h host/include/spectra_host/http_cue.h host/src/http_cue.cpp host/tests/test_http_cue.cpp host/CMakeLists.txt
git commit -m "feat(host): HttpSender seam + HttpCueType (fire-and-forget)"
```

---

### Task 6: Host bridge — sync_http + destination commands + BridgeContext

**Files:**
- Modify: `host/include/spectra_host/bridge_commands.h`
- Modify: `host/src/bridge_commands.cpp`
- Modify: `host/src/bridge_server.h`
- Modify: `host/src/bridge_server.cpp`
- Test: `host/tests/test_bridge_commands.cpp` (extend)

**Interfaces:**
- Consumes: `HttpSender` (Task 5), the destination commands (Task 2).
- Produces: `BridgeContext.http`; commands `add_http_destination`/`edit_http_destination`/`remove_http_destination`; `sync_http(ctx)`.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_bridge_commands.cpp` (mold: the OSC destination command tests already there):

```cpp
TEST_CASE("add/edit/remove http destination via bridge commands") {
    // Build a BridgeContext with a FakeHttpSender (mold: the OSC test fixture).
    // ... engine/registry/bus setup identical to the OSC case ...
    FakeHttpSender http;
    // ctx wires http = &http (see Step 3 for the field).

    auto add = apply_command(ctx, {{"cmd", "add_http_destination"},
        {"name", "Lights"}, {"base_url", "https://api.example.com"}});
    REQUIRE(add.ok);
    std::string id = add.data.value("destination_id", "");
    REQUIRE(!id.empty());
    REQUIRE(engine.show().http_destinations.size() == 1);
    CHECK(http.map.count(id) == 1);   // sender synced

    auto bad = apply_command(ctx, {{"cmd", "add_http_destination"},
        {"name", "Bad"}, {"base_url", "ftp://x"}});
    CHECK_FALSE(bad.ok);              // scheme must be http/https

    auto edit = apply_command(ctx, {{"cmd", "edit_http_destination"},
        {"destination", {{"id", id}, {"base_url", "https://b"}}}});
    REQUIRE(edit.ok);
    CHECK(engine.show().find_http_destination(id)->base_url == "https://b");

    auto rem = apply_command(ctx, {{"cmd", "remove_http_destination"},
        {"destination_id", id}});
    REQUIRE(rem.ok);
    CHECK(engine.show().http_destinations.empty());
    CHECK(http.map.count(id) == 0);   // sender re-synced
}
```

- [ ] **Step 2: Run to verify it fails**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — commands + `BridgeContext.http` undefined.

- [ ] **Step 3: Implement it**

In `host/include/spectra_host/bridge_commands.h`, extend `BridgeContext` (line ~38-44):

```cpp
    HttpSender* http{nullptr}; // HTTP output sender; synced with show.http_destinations
```

(Add `#include <spectra_host/http_sender.h>` at the top of the header.)

In `host/src/bridge_commands.cpp`, next to `sync_osc` (line ~90):

```cpp
void sync_http(BridgeContext& ctx) {
    if (ctx.http) ctx.http->set_destinations(ctx.engine.show().http_destinations);
}
```

After the `remove_osc_destination` block (line ~417), add the three HTTP commands (mold: OSC, with base_url/scheme validation instead of host/port):

```cpp
        if (cmd == "add_http_destination") {
            std::string base = body.value("base_url", std::string());
            if (base.rfind("http://", 0) != 0 && base.rfind("https://", 0) != 0)
                return {false, "base_url must start with http:// or https://"};
            spectra::HttpDestination d;
            d.id = spectra::new_id();
            d.name = body.value("name", std::string("Destination"));
            d.base_url = base;
            for (const auto& jh : body.value("headers", nlohmann::json::array()))
                d.headers.push_back({jh.value("name", ""), jh.value("value", "")});
            std::string id = d.id;
            engine.execute_command(std::make_unique<spectra::AddHttpDestinationCommand>(std::move(d)));
            sync_http(ctx);
            CommandResult r{true, {}};
            r.data = {{"destination_id", id}};
            return r;
        }
        if (cmd == "edit_http_destination") {
            if (!body.contains("destination") || !body["destination"].is_object())
                return {false, "missing destination"};
            const auto& jd = body["destination"];
            spectra::HttpDestination* cur =
                engine.show().find_http_destination(jd.value("id", std::string()));
            if (!cur) return {false, "no such destination"};
            std::string base = jd.value("base_url", cur->base_url);
            if (base.rfind("http://", 0) != 0 && base.rfind("https://", 0) != 0)
                return {false, "base_url must start with http:// or https://"};
            spectra::HttpDestination after = *cur;
            after.name = jd.value("name", after.name);
            after.base_url = base;
            if (jd.contains("headers")) {
                after.headers.clear();
                for (const auto& jh : jd["headers"])
                    after.headers.push_back({jh.value("name", ""), jh.value("value", "")});
            }
            engine.execute_command(
                std::make_unique<spectra::EditHttpDestinationCommand>(*cur, std::move(after)));
            sync_http(ctx);
            return {true, {}};
        }
        if (cmd == "remove_http_destination") {
            std::string id = body.value("destination_id", std::string());
            if (id.empty()) return {false, "missing destination_id"};
            if (!engine.show().find_http_destination(id)) return {false, "no such destination"};
            engine.execute_command(std::make_unique<spectra::RemoveHttpDestinationCommand>(id));
            sync_http(ctx);
            return {true, {}};
        }
```

Near the OSC sync after load (line ~713), add `sync_http(ctx);`.

In `host/src/bridge_server.h`: add `HttpSender* http` to the constructor param list (line ~40, after
`MidiSender* midi`, before `QObject* parent`) and a `HttpSender* http_{nullptr};` member.

In `host/src/bridge_server.cpp`:
- Update the constructor definition signature (line ~42-45) to take `HttpSender* http` in the same
  position, and initialize `http_(http)` in the member-init list (mold: `osc_(osc)`/`midi_(midi)`).
- **All THREE `BridgeContext` aggregate-init sites must append `, http_`** — they are currently
  `BridgeContext ctx{e, buses_, session_, osc_, midi_};` at lines **219** (command dispatch), **319**
  (open_show), and **347** (save_show). The dispatch site (219) is the critical one: without `http_`
  there, `sync_http` is a no-op and the real sender never receives destinations. Result at each site:

```cpp
            BridgeContext ctx{e, buses_, session_, osc_, midi_, http_};
```

(`BridgeContext.http` is the last field and defaults to `nullptr`, so appending is positionally safe.)

- [ ] **Step 4: Run to verify it passes**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bridge_commands.h host/src/bridge_commands.cpp host/src/bridge_server.h host/src/bridge_server.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): bridge HTTP destination commands + sync_http"
```

---

### Task 7: UI — http_headers pure module

**Files:**
- Create: `host/data/ui/http_headers.mjs`
- Test: `host/data/ui/http_headers.test.mjs`

**Interfaces:**
- Produces: `parseHeaders`, `addHeader`, `removeHeader`, `setName`, `setValue` — immutable-array ops (mold: `osc_args.mjs`).

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/http_headers.test.mjs`:

```javascript
import assert from "node:assert";
import test from "node:test";
import { parseHeaders, addHeader, removeHeader, setName, setValue } from "./http_headers.mjs";

test("parseHeaders coerces non-arrays to empty", () => {
  assert.deepEqual(parseHeaders(undefined), []);
  assert.deepEqual(parseHeaders([{ name: "A", value: "1" }]), [{ name: "A", value: "1" }]);
});

test("add/remove/setName/setValue are immutable", () => {
  let h = [];
  h = addHeader(h);
  assert.deepEqual(h, [{ name: "", value: "" }]);
  h = setName(h, 0, "Content-Type");
  h = setValue(h, 0, "application/json");
  assert.deepEqual(h, [{ name: "Content-Type", value: "application/json" }]);
  h = removeHeader(h, 0);
  assert.deepEqual(h, []);
});
```

- [ ] **Step 2: Run to verify it fails**

Run: `node --test host/data/ui/http_headers.test.mjs`
Expected: FAIL — module missing.

- [ ] **Step 3: Implement it**

Create `host/data/ui/http_headers.mjs`:

```javascript
// Pure logic for the HTTP headers editor. No DOM. Mold: osc_args.mjs — every op
// returns a new array.
export function parseHeaders(value) {
  return Array.isArray(value) ? value : [];
}

export function addHeader(headers) {
  return [...headers, { name: "", value: "" }];
}

export function removeHeader(headers, i) {
  return headers.filter((_, k) => k !== i);
}

export function setName(headers, i, name) {
  return headers.map((h, k) => (k === i ? { ...h, name } : h));
}

export function setValue(headers, i, value) {
  return headers.map((h, k) => (k === i ? { ...h, value } : h));
}
```

- [ ] **Step 4: Run to verify it passes**

Run: `node --test host/data/ui/http_headers.test.mjs`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/http_headers.mjs host/data/ui/http_headers.test.mjs
git commit -m "feat(ui): http_headers pure module"
```

---

### Task 8: UI — inspector kinds + cue_error notice + icon

**Files:**
- Modify: `host/data/ui/inspector.js`
- Modify: `host/data/ui/store.js`
- Modify: `host/data/ui/cue_icons.mjs`
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `http_headers.mjs` (Task 7), `show.http_destinations` (snapshot).

- [ ] **Step 1: Add the inspector cases**

In `host/data/ui/inspector.js`, import the headers helpers near the `osc_args` import:

```javascript
import { parseHeaders, addHeader, removeHeader, setName, setValue } from "/http_headers.mjs";
```

After the `osc_args` case (line ~341), add three cases (mold: `osc_destination` for the dropdown, `osc_args` for the list, `string` for the textarea):

```javascript
    case "http_destination": {
      const dests = (st.show && st.show.http_destinations) || [];
      return html`<label>${prop.label}<${Dropdown} id=${cue.id + ":httpdest"}
        value=${value || ""} placeholder=${S.http_pick_dest || "Destination"}
        options=${dests.map((d) => ({ value: d.id, label: d.name || d.base_url }))}
        onChange=${set} /></label>`;
    }
    case "http_headers": {
      const headers = parseHeaders(value);
      return html`<label>${prop.label}
        <div class="http-headers">
          ${headers.map((hd, i) => html`
            <div class="http-header-row">
              <input type="text" value=${hd.name} placeholder=${S.http_header_name || "Name"}
                onChange=${(e) => set(setName(headers, i, e.target.value))} />
              <input type="text" value=${hd.value} placeholder=${S.http_header_value || "Value"}
                onChange=${(e) => set(setValue(headers, i, e.target.value))} />
              <button class="http-header-rm" title=${S.remove || "Remove"}
                onClick=${() => set(removeHeader(headers, i))}>x</button>
            </div>`)}
          <button class="http-header-add"
            onClick=${() => set(addHeader(headers))}>${S.http_add_header || "+ header"}</button>
        </div>
      </label>`;
    }
    case "text":
      return html`<label>${prop.label}<textarea class="http-body" rows="4"
        value=${value || ""}
        onChange=${(e) => set(e.target.value)}></textarea></label>`;
```

- [ ] **Step 2: Add the cue_error notice**

In `host/data/ui/store.js`, inside `applyEvent`'s switch (near `cue_broken`, line ~113), add:

```javascript
        case "cue_error":
          this.setNotice(ev.message);
          return;
```

`setNotice` is a sibling method on the store object (`store.js:45-48`), so it must be reached via
`this.setNotice` — a bare `setNotice(...)` would be undefined. This is safe: `applyEvent` is always
called as `store.applyEvent(ev)` (`app.js:887`), so `this` is the store (same pattern as `refreshObsEnv`
calling `this.setObsEnv`, `store.js:41`).

- [ ] **Step 3: Add the icon + strings**

In `host/data/ui/cue_icons.mjs`, add `"http"` to the `KNOWN` set (line ~7):

```javascript
const KNOWN = new Set(["audio", "video", "image", "control", "obs", "osc", "midi", "http"]);
```

and add an `http` entry to the `ICONS` map (a globe glyph, Lucide-style, monochrome via the existing
`svg()` helper — mold: the `osc`/`midi` entries):

```javascript
  http: svg('<circle cx="12" cy="12" r="10"/><path d="M2 12h20"/>' +
            '<path d="M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"/>'),
```

Do NOT touch `cue_icons.test.mjs`: `osc`/`midi` added no assertions there (the "ICONS has an SVG for
every key" list at line ~31 is a fixed set that excludes them), so `http` follows the same precedent.

In `host/data/ui/strings.json`, add:

```json
  "tab_http": "HTTP",
  "http_pick_dest": "Destination",
  "http_header_name": "Name",
  "http_header_value": "Value",
  "http_add_header": "+ header",
  "http_name": "Name",
  "http_base_url": "Base URL",
  "http_add_dest": "Add destination",
```

- [ ] **Step 4: Sanity-check strings.json is valid JSON**

Run: `node -e "JSON.parse(require('fs').readFileSync('host/data/ui/strings.json','utf8')); console.log('ok')"`
Expected: `ok` (a trailing comma or dup key would throw). No cue_icons node test is run — the icon
change adds no assertion (osc/midi set the precedent).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/store.js host/data/ui/cue_icons.mjs host/data/ui/strings.json
git commit -m "feat(ui): http inspector kinds + cue_error notice + icon"
```

---

### Task 9: UI — HTTP destinations panel + tab wiring

**Files:**
- Create: `host/data/ui/http_destinations.js`
- Modify: `host/data/ui/layout.mjs`
- Modify: `host/data/ui/layout.test.mjs`
- Modify: `host/data/ui/app.js`

**Interfaces:**
- Consumes: `http_headers.mjs` (Task 7), the bridge HTTP commands (Task 6).

- [ ] **Step 1: Write the failing layout test**

In `host/data/ui/layout.test.mjs`, add (mold: the osc/midi cases):

```javascript
test("resolveBottomTab: http honored", () => {
  assert.equal(resolveBottomTab("http", false, false, false), "http");
});
```

- [ ] **Step 2: Run to verify it fails**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — falls through to `"inspector"`.

- [ ] **Step 3: Wire the tab**

In `host/data/ui/layout.mjs`, in `resolveBottomTab` (line ~59-68), add after the `midi` line:

```javascript
  if (chosen === "http") return "http";
```

Create `host/data/ui/http_destinations.js` (mold: `osc_destinations.js`, with name + base_url + a headers editor reusing `http_headers.mjs`):

```javascript
// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { parseHeaders, addHeader, removeHeader, setName, setValue } from "/http_headers.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Named HTTP output targets (base_url + default headers). Mold: osc_destinations.js.
export function HttpDestinationsPanel({ st }) {
  if (!st.show) return null;
  const dests = st.show.http_destinations || [];
  const edit = (d, patch) =>
    postCmd("edit_http_destination", {
      destination: { id: d.id, name: d.name, base_url: d.base_url, headers: d.headers || [], ...patch },
    });
  return html`<div class="http-dests">
    ${dests.map((d) => {
      const headers = parseHeaders(d.headers);
      return html`
      <div class="http-dest-row">
        <input type="text" value=${d.name} placeholder=${S.http_name || "Name"}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" value=${d.base_url} placeholder=${S.http_base_url || "Base URL"}
          onChange=${(e) => edit(d, { base_url: e.target.value })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_http_destination", { destination_id: d.id })}>x</button>
        <div class="http-dest-headers">
          ${headers.map((hd, i) => html`
            <div class="http-header-row">
              <input type="text" value=${hd.name} placeholder=${S.http_header_name || "Name"}
                onChange=${(e) => edit(d, { headers: setName(headers, i, e.target.value) })} />
              <input type="text" value=${hd.value} placeholder=${S.http_header_value || "Value"}
                onChange=${(e) => edit(d, { headers: setValue(headers, i, e.target.value) })} />
              <button onClick=${() => edit(d, { headers: removeHeader(headers, i) })}>x</button>
            </div>`)}
          <button onClick=${() => edit(d, { headers: addHeader(headers) })}>${S.http_add_header || "+ header"}</button>
        </div>
      </div>`;
    })}
    <button onClick=${() => postCmd("add_http_destination", { name: "Destination", base_url: "https://" })}>
      ${S.http_add_dest || "Add destination"}</button>
  </div>`;
}
```

In `host/data/ui/app.js`: import `HttpDestinationsPanel` and its `setStrings as setHttpStrings` near the OSC import; call `setHttpStrings(S)` in `boot()` (next to `setOscStrings(S)`, line ~894); add the tab button after the MIDI button (line ~703):

```javascript
        <button class=${tab === "http" ? "active" : ""}
          onClick=${() => setBottomTab("http")}>${S.tab_http || "HTTP"}</button>
```

and the panel branch after the `midi` branch (line ~726):

```javascript
        : tab === "http"
        ? html`<${HttpDestinationsPanel} st=${st} />`
```

- [ ] **Step 4: Add CSS (parity with OSC)**

The HTTP elements (used both here and in the Task 8 inspector) need styles, or they render unstyled —
`styles.css` already has `.osc-args`/`.osc-dest-row` (lines ~134-146). Append the HTTP equivalents to
`host/data/ui/styles.css` (mold: the osc rules, same CSS variables):

```css
.http-dests { display: flex; flex-direction: column; gap: 6px; padding: 6px; }
.http-dest-row { display: flex; flex-direction: column; gap: 6px; }
.http-dest-row > input[type="text"] { background: var(--row); color: var(--text); }
.http-dest-headers { display: flex; flex-direction: column; gap: 4px; padding-left: 12px; }
.http-headers { display: flex; flex-direction: column; gap: 4px; }
.http-header-row { display: flex; align-items: center; gap: 6px; }
.http-header-row input { flex: 1; min-width: 0; background: var(--row); color: var(--text); }
.http-header-rm, .http-header-add { flex: 0 0 auto; background: var(--row); color: var(--text); }
.http-header-add { align-self: flex-start; }
.http-body { width: 100%; box-sizing: border-box; background: var(--row); color: var(--text);
             font-family: monospace; resize: vertical; }
```

- [ ] **Step 5: Run to verify the tab test passes**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: PASS.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/http_destinations.js host/data/ui/layout.mjs host/data/ui/layout.test.mjs host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): HTTP destinations panel + tab wiring + styles"
```

---

### Task 10: dev_server + offline CDP probe

**Files:**
- Modify: `host/tools/dev_server.py`
- Create: `tools/debug/probe_http_cue.py`

**Interfaces:**
- Consumes: everything above, exercised offline against `dev_server`.

- [ ] **Step 1: Extend dev_server**

In `host/tools/dev_server.py`: add `"http_destinations": []` to the snapshot `show` (next to `osc_destinations`, line ~57). Add the `http` descriptor (next to the `osc` descriptor, line ~206):

```python
    "http": {"schema_version": 1, "default_fade_param": None, "properties": [
        {"key": "destination", "label": "Destination", "kind": "http_destination", "extra": {}},
        {"key": "method", "label": "Method", "kind": "enum",
         "extra": {"values": ["GET", "POST", "PUT", "PATCH", "DELETE"]}},
        {"key": "path", "label": "Path", "kind": "string", "extra": {}},
        {"key": "headers", "label": "Headers", "kind": "http_headers", "extra": {}},
        {"key": "body", "label": "Body", "kind": "text", "extra": {}}]},
```

Add command handlers (next to the OSC ones, line ~422, mold identical, base_url instead of host/port):

```python
            elif cmd.get("cmd") == "add_http_destination":
                dests = SNAPSHOT["show"].setdefault("http_destinations", [])
                did = "http-dest-%d" % (len(dests) + 1)
                dests.append({"id": did, "name": cmd.get("name", "Destination"),
                              "base_url": cmd.get("base_url", "https://"),
                              "headers": cmd.get("headers", [])})
                resp["data"] = {"destination_id": did}
                GENERATION += 1
            elif cmd.get("cmd") == "edit_http_destination":
                jd = cmd.get("destination", {})
                for d in SNAPSHOT["show"].get("http_destinations", []):
                    if d["id"] == jd.get("id"):
                        d.update({k: jd[k] for k in ("name", "base_url", "headers") if k in jd})
                        break
                GENERATION += 1
            elif cmd.get("cmd") == "remove_http_destination":
                dests = SNAPSHOT["show"].get("http_destinations", [])
                SNAPSHOT["show"]["http_destinations"] = [
                    d for d in dests if d["id"] != cmd.get("destination_id")]
                GENERATION += 1
```

- [ ] **Step 2: Write the probe**

Create `tools/debug/probe_http_cue.py` (mold: `tools/debug/probe_osc_cue.py`). It must, against a fresh `Page.navigate` per gesture and reading `msg.result.result.value` with `awaitPromise:true, returnByValue:true` (state.md CDP traps):
1. Open the HTTP tab, click "Add destination", set name/base_url + one default header via `edit_http_destination`.
2. Create an `http` cue (via the create palette or `add_cue`), select it.
3. In the inspector set `destination`, `method`, `path`, one header, and `body`; round-trip through `edit_cue` and assert the snapshot params.
4. Assert no `Runtime.exceptionThrown` throughout.

Reuse the OSC probe's scaffolding verbatim; only the command names, kinds, and asserted fields change.

- [ ] **Step 3: Run the probe**

Start dev_server, then run the probe (mold: how `probe_osc_cue.py` is launched — headless Chrome `--window-size 1400,1400`).
Expected: PROBE OK, zero exceptions.

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py tools/debug/probe_http_cue.py
git commit -m "test(ui): dev_server http support + offline CDP probe"
```

---

### Task 11: Plugin — RealHttpSender + wiring

**Files:**
- Create: `host/src/real_http_sender.h`
- Create: `host/src/real_http_sender.cpp`
- Modify: `host/src/plugin_main.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `HttpSender` (Task 5), `Engine::report_error` (Task 3), the bridge ctor param (Task 6).

- [ ] **Step 1: Implement RealHttpSender (no Q_OBJECT — use qnam_ as the marshaling context)**

Create `host/src/real_http_sender.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: may include Qt directly (never in the test target).
#include <functional>
#include <map>
#include <string>

#include <QNetworkAccessManager>

#include <spectra_host/http_sender.h>

namespace spectra::host {

// Fires HTTP requests via QNetworkAccessManager. QNAM is async and needs an event
// loop, so it lives on the GUI thread (unlike RealOscSender's stack UDP socket).
// send() runs on the engine thread and marshals the resolved request to the GUI
// thread (invokeMethod with qnam_ as context). Async failures call error_sink_.
class RealHttpSender : public HttpSender {
public:
    // error_sink is called (on the GUI thread) with (cue_id, message) on failure.
    explicit RealHttpSender(std::function<void(const std::string&, const std::string&)> error_sink);
    ~RealHttpSender() override;

    void set_destinations(const std::vector<spectra::HttpDestination>& dests) override;
    bool send(const std::string& dest_id, const http_request::HttpCall& call,
              const std::string& cue_id) override;

private:
    void fire(const http_request::ResolvedRequest& req, const std::string& cue_id);  // GUI thread

    std::map<std::string, spectra::HttpDestination> map_;   // engine thread only
    QNetworkAccessManager* qnam_;                           // GUI thread
    std::function<void(const std::string&, const std::string&)> error_sink_;
};

}  // namespace spectra::host
```

Create `host/src/real_http_sender.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_http_sender.h"

#include <QByteArray>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QString>
#include <QUrl>

#include <spectra_host/http_request.h>

namespace spectra::host {

static QByteArray qb(const std::string& s) {
    return QByteArray(s.data(), static_cast<qsizetype>(s.size()));
}

RealHttpSender::RealHttpSender(
    std::function<void(const std::string&, const std::string&)> error_sink)
    : qnam_(new QNetworkAccessManager()), error_sink_(std::move(error_sink)) {}

RealHttpSender::~RealHttpSender() { delete qnam_; }  // GUI thread; cancels pending replies

void RealHttpSender::set_destinations(const std::vector<spectra::HttpDestination>& dests) {
    map_.clear();
    for (const auto& d : dests) map_[d.id] = d;
}

bool RealHttpSender::send(const std::string& dest_id, const http_request::HttpCall& call,
                          const std::string& cue_id) {
    auto it = map_.find(dest_id);
    if (it == map_.end()) return false;
    http_request::ResolvedRequest req = http_request::resolve(it->second, call);
    std::string cid = cue_id;
    // Marshal to the GUI thread where qnam_ lives.
    QMetaObject::invokeMethod(qnam_, [this, req, cid]() { fire(req, cid); },
                              Qt::QueuedConnection);
    return true;
}

void RealHttpSender::fire(const http_request::ResolvedRequest& req, const std::string& cue_id) {
    QNetworkRequest qreq{QUrl(QString::fromStdString(req.url))};
    for (const auto& h : req.headers)
        qreq.setRawHeader(qb(h.name), qb(h.value));
    QNetworkReply* reply = qnam_->sendCustomRequest(qreq, qb(req.method), qb(req.body));
    // qnam_ as context: if it is destroyed, the connection is dropped safely.
    QObject::connect(reply, &QNetworkReply::finished, qnam_,
                     [this, reply, cue_id, method = req.method, url = req.url]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            error_sink_(cue_id, "http " + method + " " + url + " -> " +
                                reply->errorString().toStdString());
        } else if (status < 200 || status >= 300) {
            error_sink_(cue_id, "http " + method + " " + url + " -> " + std::to_string(status));
        }
        reply->deleteLater();
    });
}

}  // namespace spectra::host
```

- [ ] **Step 2: Wire it into plugin_main**

In `host/src/plugin_main.cpp`:
- Declare the global near `g_osc`/`g_midi` (line ~55): `std::unique_ptr<RealHttpSender> g_http;`
- Create it right after `g_midi`/`MidiCueType` registration (line ~152), with the sink posting to the engine:

```cpp
    g_http = std::make_unique<RealHttpSender>(
        [](const std::string& cue_id, const std::string& msg) {
            if (g_engine)
                g_engine->post([cue_id, msg](spectra::Engine& e) { e.report_error(cue_id, msg); });
        });
    g_registry.register_type(std::make_shared<HttpCueType>(*g_http));
```

- Pass `g_http.get()` to the `BridgeServer` constructor (line ~203, after `g_midi.get()`).
- In the autosave `BridgeContext` (line ~239) HTTP can stay `nullptr` (autosave does not touch it); if the aggregate now requires it positionally, append `, g_http.get()`.
- Teardown: add `g_http.reset();` right after `g_midi.reset();` (line ~306). This is after the engine
  join (`g_engine.reset()` at line ~300), which is correct and safe: (a) `obs_module_unload` runs
  synchronously on the GUI thread, so no QNAM reply callback can interleave during unload — deleting
  `qnam_` in `~RealHttpSender` cancels every pending reply (they were connected with `qnam_` as context),
  so no late sink call fires; (b) even if one could, the sink's `if (g_engine)` guard is already null
  after line 300, making `g_engine->post` a no-op rather than a use-after-free.

- [ ] **Step 3: Build the plugin (never pipe through tail)**

Add `src/real_http_sender.cpp` (plugin target only, near `src/real_osc_sender.cpp` line ~104) and confirm `src/http_request.cpp` + `src/http_cue.cpp` are in the plugin target (lines ~119-120). Then:

```bash
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" \
  -D BUILD_SPECTRA_PLUGIN=ON \
  -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs > build.log 2>&1; echo EXIT=$?
```

Expected: EXIT=0. Confirm the dll is fresh (mtime) and carries the new string literals — `grep`-for-literals on the dll (mold: s73/s74): `add_http_destination`, `edit_http_destination`, and `http: unknown destination`. (These are string constants guaranteed to survive in the binary; method names like `report_error` may be inlined/mangled, so do not rely on them.)

- [ ] **Step 4: Commit**

```bash
git add host/src/real_http_sender.h host/src/real_http_sender.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(plugin): RealHttpSender (QNAM on GUI thread) + wiring"
```

---

### Task 12: Deploy + live smoke

**Files:**
- Create: `tools/debug/http_listen.py`
- (No source changes; deploy + verify.)

- [ ] **Step 1: Write the smoke receiver**

Create `tools/debug/http_listen.py` — a minimal `http.server` that logs method, path, headers, and body for every request and can be told to return a chosen status (default 200; a route that returns 500 for the non-2xx test).

- [ ] **Step 2: Deploy the plugin + UI**

Close OBS cleanly (never `Stop-Process -Force` — s73 lesson: it triggers Safe Mode). Copy `host/build-plugin/RelWithDebInfo/spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (back up the existing dll with a timestamp) and the changed UI files to `...\data\ui\`. Relaunch OBS with CDP:

```
obs64.exe --disable-updater --remote-debugging-port=9222
```

(CWD in `...\bin\64bit`.) Confirm the log shows `spectra host loaded` + `bridge on <port>` and no crash.

- [ ] **Step 3: Live smoke (assistant-driven, no hardware needed)**

Connect to the live CEF per the verified recipe (memory `spectra-obs-cdp-backend-recipe`: `:9222`, `suppress_origin`, ephemeral bridge port from the CDP target url, token from `window.SPECTRA_TOKEN`, `x-spectra-token`). Then:
1. `add_http_destination` name "Local", base_url `http://127.0.0.1:8137` (the receiver), one default header.
2. Create an `http` cue POST `/hook` with a body and a custom header; fire it via the bridge. Assert the receiver logged the composed URL (`http://127.0.0.1:8137/hook`), merged headers, and body.
3. Point a cue at a dead port → assert the panel shows a `cue_error` notice (the async sink path).
4. Point a cue at the receiver's `/fail` (returns 500) → assert a non-2xx `cue_error` notice.

- [ ] **Step 4: Record the result**

No commit needed for the smoke itself (receiver is a debug tool):

```bash
git add tools/debug/http_listen.py
git commit -m "test(debug): local HTTP receiver for live smoke"
```

Then update `state.md` (History entry for the session + mark the HTTP-out TODO done) as the closing step.

---

## Self-Review

**Spec coverage:**
- §1 model → Task 1. §1 commands → Task 2. Engine::report_error (§2) → Task 3. §2 pure resolver → Task 4. §2 seam + cue-type → Task 5. §4 bridge/sync/BridgeContext → Task 6. §5 http_headers module → Task 7. §5 inspector kinds + cue_error notice + icon → Task 8. §5 panel + tab wiring (gap-check 2) → Task 9. §7 dev_server + probe → Task 10. §2/§6 RealHttpSender + plugin wiring → Task 11. §7 live smoke + receiver → Task 12. All spec sections covered.

**Placeholder scan:** The probe (Task 10 Step 2) and the receiver (Task 12 Step 1) are described, not coded, because they are near-verbatim copies of existing `probe_osc_cue.py` and a stock `http.server`; the executing agent copies the mold. Every C++/JS step carries full code.

**Type consistency:** `HttpDestination{id,name,base_url,headers}` and `HttpHeader{name,value}` consistent across core/host/UI/dev_server. `HttpSender::send(dest_id, HttpCall, cue_id)` identical in seam, fake, real, and cue instance. `http_request::resolve` signature identical across Task 4/5/11. `report_error(cue_id, message)` identical in Task 3 and Task 11 sink. Tab id `"http"` consistent in layout.mjs, app.js, resolveBottomTab test.
