# Phase 5b — `serial` capability — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give plugins a `serial` capability — `list`, `open`, `write`, `close` — over real Windows COM ports, with the same ownership, event and safety model the other eight capabilities already have.

**Architecture:** A pure `SerialCapability` (no Qt, no Win32) drives a `SerialPort` seam, exactly as `TcpCapability` drives `TcpConnection`. Tests run against a fake seam. The real seam, `RealSerialPort`, is a `QObject` that owns one dedicated reader thread per open port doing overlapped `ReadFile`, and marshals every event back to the Qt thread. Enumeration lives on the factory because the capability compiles into a test target that cannot link Win32.

**Tech Stack:** C++17, Catch2 (amalgamated), nlohmann::json, Qt6 Core (`QMetaObject::invokeMethod` only), Win32 (`CreateFile`/`ReadFile`/`WriteFile`/`SetCommState`/`SetCommTimeouts`, registry, SetupAPI), Python 3 for `dev_server` and the CDP probe.

**Spec:** `docs/superpowers/specs/2026-08-08-spectra-serial-capability-design.md`. Every `[hueco N]` reference below points at a section of that spec.

## Global Constraints

- Build: CMake is not on the session PATH — prepend `C:\Program Files\CMake\bin`. Use absolute `-S`/`-B` paths; the shell CWD varies between calls.
- Host tests: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- Host baseline before this plan: **1731 assertions in 424 test cases**. It must only go up.
- A comma inside a Catch2 `TEST_CASE` name breaks the filter: either escape it or run the whole suite and read the totals. Prefer running the whole suite.
- Every file starts with `// SPDX-License-Identifier: GPL-3.0` (`.cpp`/`.h`) or `# SPDX-License-Identifier: GPL-3.0` (`.py`).
- Comments explain *why*, in English, and never name other products.
- Commits: English, conventional prefixes (`feat:`, `test:`, `fix:`, `docs:`), one per task minimum. Always commit on `master`, never a feature branch.
- Byte payloads cross the wire as arrays of integers 0-255, decoded with the shared `bytes_from_json` / `bytes_to_json` (`capability_registry.h`).
- Error strings come from the shared vocabulary only: `bad_args`, `busy`, `not_found`, `denied`, `timeout`, `too_large`, `closed`, `unknown_method`.
- Write ceiling: **65536 bytes** per `serial.write` ([hueco 15]). It coexists with a second, independent limit: the panel refuses a `plugin_call` body over 1 MB (`plugin_api.js:54`), and a byte costs about four characters as a JSON integer, so 64 KB of payload is roughly 250 KB on the wire. Anyone raising one ceiling has to look at the other.
- Read chunk: **4096 bytes** per event ([hueco 14]).
- No JS panel work: `ctx.capability` is a generic Proxy (`plugin_api.js:82`). The only JS touched in this plan is the probe fixture plugin.
- Do not add `serial` to `plugin_capability_needs_loopback` (`bridge_routes.cpp:127`). It is an allow-list; absence is what makes the capability booth-only, and `test_bridge_routes.cpp:152` already asserts it.

## File Structure

| File | Responsibility |
|---|---|
| `host/include/spectra_host/serial_port.h` (create) | The seam: `SerialEvent`, `SerialConfig`, `SerialPortInfo`, `SerialPort`, `SerialPortFactory`. No Qt, no Win32. |
| `host/include/spectra_host/serial_capability.h` (create) | `SerialCapability`: ownership table, method dispatch. |
| `host/src/serial_capability.cpp` (create) | Its implementation. Pure; compiled into both targets. |
| `host/tests/fake_serial_port.h` (create) | `FakeSerialState` + fake port and factory, driven by tests. |
| `host/tests/test_serial_capability.cpp` (create) | The capability's tests. |
| `host/src/real_serial_port.h` / `.cpp` (create) | Win32 implementation. Plugin target only. |
| `host/CMakeLists.txt` (modify) | Sources for both targets; `setupapi` link. |
| `host/src/plugin_main.cpp` (modify) | Global factory + `caps.add("serial", …)`. |
| `host/tools/dev_server.py` (modify) | Fake `serial` for the offline probe. |
| `host/tools/fixtures/plugins/probe-plugin/main.mjs` (modify) | Probe hooks that call the capability. |
| `tools/debug/probe_serial.py` (create) | The offline CDP probe. |

---

### Task 1: The seam, the fake, and `list`

**Files:**
- Create: `host/include/spectra_host/serial_port.h`
- Create: `host/include/spectra_host/serial_capability.h`
- Create: `host/src/serial_capability.cpp`
- Create: `host/tests/fake_serial_port.h`
- Test: `host/tests/test_serial_capability.cpp`
- Modify: `host/CMakeLists.txt` (sources of `spectra-host-tests`)

**Interfaces:**
- Produces: `SerialEvent{Kind{open,data,closed}, data, error}`, `SerialConfig{baud,data_bits,parity,stop_bits,flow}`, `SerialPortInfo{path,name}`, `SerialPort::{open,write,on_event}`, `SerialPortFactory::{create,list}`, `SerialCapability(SerialPortFactory*, EventSink)`.
- Consumes: `Capability`, `CapabilityCall`, `CapabilityResult`, the `kErr*` constants and `bytes_from_json`/`bytes_to_json` from `spectra_host/capability_registry.h`.

- [ ] **Step 1: Write the seam header**

`host/include/spectra_host/serial_port.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct SerialEvent {
    enum class Kind { open, data, closed };
    Kind kind{Kind::open};
    std::vector<unsigned char> data;   // kind == data
    std::string error;                 // kind == closed, empty for a clean close
};

// What a port is configured with. Defaults are the ones a piece of show gear is
// most likely to want if the plugin says nothing.
struct SerialConfig {
    int baud{9600};
    int data_bits{8};
    std::string parity{"none"};   // none | even | odd
    int stop_bits{1};             // 1 | 2
    std::string flow{"none"};     // none | hardware | software
};

struct SerialPortInfo {
    std::string path;   // COM3
    std::string name;   // descriptive; falls back to path, never empty
};

// One serial port. open() returns immediately: CreateFile has no asynchronous
// form, so the real implementation opens on its own reader thread and the answer
// comes back as an event like every other slow thing in this phase.
//
// write() is synchronous but bounded: the implementation caps how long it will
// wait, because a device holding flow control off would otherwise block the Qt
// thread. On expiry it sets error to "timeout" and part of the bytes may already
// be on the wire; anything else that goes wrong sets "closed".
class SerialPort {
public:
    virtual ~SerialPort() = default;
    virtual void open(const std::string& path, const SerialConfig& cfg) = 0;
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual void on_event(std::function<void(const SerialEvent&)> h) = 0;
};

// Enumeration lives here rather than in the capability because the capability is
// compiled into the test target, which links neither Win32 nor Qt.
class SerialPortFactory {
public:
    virtual ~SerialPortFactory() = default;
    virtual std::unique_ptr<SerialPort> create() = 0;
    virtual std::vector<SerialPortInfo> list() = 0;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the fake**

`host/tests/fake_serial_port.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/serial_port.h>

namespace spectra::host {

struct FakeSerialState {
    struct Opened {
        std::string path;
        SerialConfig cfg;
    };
    std::vector<Opened> opens;
    std::vector<std::vector<unsigned char>> writes;
    std::vector<std::function<void(const SerialEvent&)>> handlers;
    std::vector<SerialPortInfo> ports{{"COM3", "Test port (COM3)"}};
    std::string write_error;   // non-empty makes the next write fail with it

    // Drives the port the way the device would.
    void fire(std::size_t idx, const SerialEvent& e) {
        if (idx < handlers.size() && handlers[idx]) handlers[idx](e);
    }
};

class FakeSerialPort : public SerialPort {
public:
    FakeSerialPort(FakeSerialState* st, std::size_t idx) : st_(st), idx_(idx) {}
    void open(const std::string& path, const SerialConfig& cfg) override {
        st_->opens.push_back({path, cfg});
    }
    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        if (!st_->write_error.empty()) { error = st_->write_error; return false; }
        st_->writes.push_back(data);
        return true;
    }
    void on_event(std::function<void(const SerialEvent&)> h) override {
        if (st_->handlers.size() <= idx_) st_->handlers.resize(idx_ + 1);
        st_->handlers[idx_] = std::move(h);
    }

private:
    FakeSerialState* st_;
    std::size_t idx_;
};

class FakeSerialPortFactory : public SerialPortFactory {
public:
    explicit FakeSerialPortFactory(FakeSerialState* st) : st_(st) {}
    std::unique_ptr<SerialPort> create() override {
        return std::make_unique<FakeSerialPort>(st_, next_++);
    }
    std::vector<SerialPortInfo> list() override { return st_->ports; }

private:
    FakeSerialState* st_;
    std::size_t next_{0};
};

}  // namespace spectra::host
```

- [ ] **Step 3: Write the failing test**

`host/tests/test_serial_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/serial_capability.h>

#include "fake_serial_port.h"

using namespace spectra::host;

namespace {
CapabilityCall serial_call(const std::string& method, nlohmann::json args,
                           const std::string& ref = "p#1",
                           const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "serial";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("serial list comes from the seam because the capability cannot link Win32") {
    FakeSerialState st;
    st.ports = {{"COM3", "Test port (COM3)"}, {"COM7", "COM7"}};
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    auto r = cap.call(serial_call("list", nlohmann::json::object(), ""));
    REQUIRE(r.ok);
    REQUIRE(r.result["ports"].size() == 2);
    REQUIRE(r.result["ports"][0]["path"] == "COM3");
    REQUIRE(r.result["ports"][0]["name"] == "Test port (COM3)");
    REQUIRE(r.result["ports"][1]["name"] == "COM7");
}

TEST_CASE("serial refuses a method it does not have") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("flush", nlohmann::json::object())).error ==
            std::string(kErrUnknownMethod));
}

TEST_CASE("serial does not implement close because the registry intercepts it") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    // CapabilityRegistry::dispatch routes "close" to close_ref before any
    // capability code runs, so handling it here would be dead code.
    REQUIRE(cap.call(serial_call("close", nlohmann::json::object())).error ==
            std::string(kErrUnknownMethod));
}
```

- [ ] **Step 4: Add both new sources to the test target**

In `host/CMakeLists.txt`, in the source list of `spectra-host-tests`, next to `src/tcp_capability.cpp` and `tests/test_tcp_capability.cpp`:

```cmake
    src/serial_capability.cpp
    tests/test_serial_capability.cpp
```

- [ ] **Step 5: Run the build to verify it fails**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
```
Expected: FAIL — `serial_capability.h` not found, `serial_capability.cpp` missing.

- [ ] **Step 6: Write the capability header**

`host/include/spectra_host/serial_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/serial_port.h>

namespace spectra::host {

// Serial for plugins: projectors, dongles, motor controllers -- the parked half
// of show control that never moved to a network socket. Booth-only, because it
// is a device on this machine and not a thing on the network.
class SerialCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    SerialCapability(SerialPortFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Port {
        std::string client;
        std::string plugin;
        std::string ref;
        std::string path;
        bool opened{false};   // set by the open event; write before it is closed
        std::unique_ptr<SerialPort> port;
    };

    CapabilityResult do_list(const CapabilityCall& c);
    CapabilityResult do_open(const CapabilityCall& c);
    CapabilityResult do_write(const CapabilityCall& c);

    SerialPortFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Port>> ports_;
    std::mutex mutex_;
};

}  // namespace spectra::host
```

- [ ] **Step 7: Write the minimal implementation**

`host/src/serial_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/serial_capability.h>

#include <algorithm>

namespace spectra::host {

CapabilityResult SerialCapability::call(const CapabilityCall& c) {
    if (c.method == "list") return do_list(c);
    if (c.method == "open") return do_open(c);
    if (c.method == "write") return do_write(c);
    // "close" never reaches here: CapabilityRegistry::dispatch turns it into
    // close_ref before any capability code runs.
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult SerialCapability::do_list(const CapabilityCall&) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : factory_->list())
        arr.push_back({{"path", p.path}, {"name", p.name.empty() ? p.path : p.name}});
    return CapabilityResult::good(nlohmann::json{{"ports", std::move(arr)}});
}

CapabilityResult SerialCapability::do_open(const CapabilityCall&) {
    return CapabilityResult::bad(kErrUnknownMethod);   // Task 2
}

CapabilityResult SerialCapability::do_write(const CapabilityCall&) {
    return CapabilityResult::bad(kErrUnknownMethod);   // Task 2
}

void SerialCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    ports_.erase(std::remove_if(ports_.begin(), ports_.end(),
                                [&](const std::unique_ptr<Port>& x) {
                                    return (client.empty() || x->client == client) &&
                                           (plugin.empty() || x->plugin == plugin);
                                }),
                 ports_.end());
}

void SerialCapability::close_ref(const std::string& client, const std::string& plugin,
                                 const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    ports_.erase(std::remove_if(ports_.begin(), ports_.end(),
                                [&](const std::unique_ptr<Port>& x) {
                                    return x->client == client && x->plugin == plugin &&
                                           x->ref == ref;
                                }),
                 ports_.end());
}

}  // namespace spectra::host
```

- [ ] **Step 8: Run the suite to verify it passes**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: PASS, totals above the 1731/424 baseline.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/serial_port.h host/include/spectra_host/serial_capability.h host/src/serial_capability.cpp host/tests/fake_serial_port.h host/tests/test_serial_capability.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): serial seam and port enumeration for plugins"
```

---

### Task 2: `open` — validation, exclusivity, registration order

**Files:**
- Modify: `host/src/serial_capability.cpp` (`do_open`)
- Test: `host/tests/test_serial_capability.cpp`

**Interfaces:**
- Consumes: everything Task 1 produced.
- Produces: `open` accepting `{path, baud, data_bits, parity, stop_bits, flow}`, returning `ok` with a null result; failures `bad_args` and `busy`.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_serial_capability.cpp`:

```cpp
TEST_CASE("opening hands the seam the path and the defaults a plugin omitted") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    REQUIRE(st.opens.size() == 1);
    REQUIRE(st.opens[0].path == "COM3");
    REQUIRE(st.opens[0].cfg.baud == 9600);
    REQUIRE(st.opens[0].cfg.data_bits == 8);
    REQUIRE(st.opens[0].cfg.parity == "none");
    REQUIRE(st.opens[0].cfg.stop_bits == 1);
    REQUIRE(st.opens[0].cfg.flow == "none");
}

TEST_CASE("every port parameter reaches the seam as given") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", "com7"},
                                          {"baud", 115200},
                                          {"data_bits", 7},
                                          {"parity", "even"},
                                          {"stop_bits", 2},
                                          {"flow", "hardware"}})).ok);
    REQUIRE(st.opens[0].path == "COM7");   // normalised on the way in
    REQUIRE(st.opens[0].cfg.baud == 115200);
    REQUIRE(st.opens[0].cfg.data_bits == 7);
    REQUIRE(st.opens[0].cfg.parity == "even");
    REQUIRE(st.opens[0].cfg.stop_bits == 2);
    REQUIRE(st.opens[0].cfg.flow == "hardware");
}

TEST_CASE("a path that is not a COM port is refused before it reaches the OS") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    // The \\.\ namespace holds more than serial ports, and a capability called
    // serial has no business reaching a raw disk through a typo.
    for (const char* bad : {"PhysicalDrive0", "COM", "COM3x", "", "..\\PhysicalDrive0"})
        REQUIRE(cap.call(serial_call("open", {{"path", bad}})).error ==
                std::string(kErrBadArgs));
    REQUIRE(st.opens.empty());
}

TEST_CASE("port parameters outside their sets are refused") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"baud", 0}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"data_bits", 9}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"parity", "mark"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"stop_bits", 3}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"flow", "xon"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "")).error ==
            std::string(kErrBadArgs));
    REQUIRE(st.opens.empty());
}

TEST_CASE("a second owner of the same port is told busy instead of racing the driver") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);

    // A different panel, and a different plugin, are both the normal case: the
    // port is exclusive to the machine, not to the owner.
    auto other = serial_call("open", {{"path", "COM3"}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).error == std::string(kErrBusy));
    REQUIRE(st.opens.size() == 1);
}

TEST_CASE("the same port spelled in another case is still the same port") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);

    // Windows does not care about the case and neither can the exclusivity
    // check, or two plugins end up holding one device.
    auto other = serial_call("open", {{"path", "com3"}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).error == std::string(kErrBusy));
}

TEST_CASE("a ref that is already open cannot be reopened") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", "COM4"}}, "p#1")).error ==
            std::string(kErrBadArgs));
}

TEST_CASE("the port is registered before it is opened so an instant failure is not lost") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    SerialCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);

    // Firing from inside open() is what a port that fails instantly does. If
    // registration happened afterwards the event would land in a table that does
    // not know this ref yet and be dropped as "not alive".
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});
    REQUIRE(pushed.size() == 1);
}
```

- [ ] **Step 2: Run the tests to verify they fail**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: FAIL — `open` still answers `unknown_method`.

- [ ] **Step 3: Implement `do_open`**

In `host/src/serial_capability.cpp`, add the helpers above `do_open` and replace the stub:

```cpp
namespace {

// COM<n> and nothing else. The \\.\ namespace the real implementation prefixes
// also names physical drives and pipes, and "serial" is not a licence to reach
// them by accident.
// Normalises as it validates: COM3 and com3 are one device to Windows, so
// leaving the case alone would put two rows in the table for one port and the
// exclusivity check below would wave the second one through.
bool valid_com_path(const std::string& in, std::string& out) {
    if (in.size() < 4) return false;
    std::string p = in;
    for (auto& ch : p) ch = static_cast<char>(::toupper(static_cast<unsigned char>(ch)));
    if (p.compare(0, 3, "COM") != 0) return false;
    if (!std::all_of(p.begin() + 3, p.end(),
                     [](unsigned char ch) { return ch >= '0' && ch <= '9'; }))
        return false;
    out = p;
    return true;
}

bool read_int(const nlohmann::json& args, const char* key, int& out) {
    if (!args.contains(key)) return true;
    if (!args[key].is_number_integer()) return false;
    out = args[key].get<int>();
    return true;
}

bool read_enum(const nlohmann::json& args, const char* key,
               std::initializer_list<const char*> allowed, std::string& out) {
    if (!args.contains(key)) return true;
    if (!args[key].is_string()) return false;
    const std::string v = args[key].get<std::string>();
    if (std::none_of(allowed.begin(), allowed.end(),
                     [&](const char* a) { return v == a; }))
        return false;
    out = v;
    return true;
}

const char* kind_name(SerialEvent::Kind k) {
    switch (k) {
        case SerialEvent::Kind::open: return "open";
        case SerialEvent::Kind::data: return "data";
        case SerialEvent::Kind::closed: return "closed";
    }
    return "closed";
}

}  // namespace

CapabilityResult SerialCapability::do_open(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("path") || !c.args["path"].is_string())
        return CapabilityResult::bad(kErrBadArgs);
    std::string path;
    if (!valid_com_path(c.args["path"].get<std::string>(), path))
        return CapabilityResult::bad(kErrBadArgs);

    SerialConfig cfg;
    if (!read_int(c.args, "baud", cfg.baud) || cfg.baud <= 0)
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_int(c.args, "data_bits", cfg.data_bits) || cfg.data_bits < 5 ||
        cfg.data_bits > 8)
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_int(c.args, "stop_bits", cfg.stop_bits) ||
        (cfg.stop_bits != 1 && cfg.stop_bits != 2))
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_enum(c.args, "parity", {"none", "even", "odd"}, cfg.parity))
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_enum(c.args, "flow", {"none", "hardware", "software"}, cfg.flow))
        return CapabilityResult::bad(kErrBadArgs);

    auto port = std::make_unique<Port>();
    port->client = c.client;
    port->plugin = c.plugin;
    port->ref = c.ref;
    port->path = path;
    port->port = factory_->create();
    if (!port->port) return CapabilityResult::bad(kErrDenied);

    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    port->port->on_event([this, client, plugin, ref](const SerialEvent& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = std::find_if(ports_.begin(), ports_.end(),
                                   [&](const std::unique_ptr<Port>& x) {
                                       return x->client == client && x->plugin == plugin &&
                                              x->ref == ref;
                                   });
            if (it == ports_.end()) return;   // owner departed; nothing to tell
            if (e.kind == SerialEvent::Kind::open) (*it)->opened = true;
            if (e.kind == SerialEvent::Kind::closed) (*it)->opened = false;
        }
        if (!sink_) return;
        nlohmann::json payload{{"event", kind_name(e.kind)}};
        if (e.kind == SerialEvent::Kind::data)
            payload["data"] = bytes_to_json(e.data.data(), e.data.size());
        if (e.kind == SerialEvent::Kind::closed) payload["error"] = e.error;
        sink_(client, nlohmann::json{{"type", "plugin_event"},
                                     {"plugin", plugin},
                                     {"capability", "serial"},
                                     {"ref", ref},
                                     {"payload", std::move(payload)}});
    });

    SerialPort* raw = port->port.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool taken = std::any_of(ports_.begin(), ports_.end(),
                                       [&](const std::unique_ptr<Port>& x) {
                                           return x->path == path;
                                       });
        if (taken) return CapabilityResult::bad(kErrBusy);
        const bool dup = std::any_of(ports_.begin(), ports_.end(),
                                     [&](const std::unique_ptr<Port>& x) {
                                         return x->client == c.client &&
                                                x->plugin == c.plugin && x->ref == c.ref;
                                     });
        if (dup) return CapabilityResult::bad(kErrBadArgs);
        ports_.push_back(std::move(port));
    }
    // After registration, for the same reason TcpCapability::do_connect does it:
    // a port that fails instantly would otherwise fire into a table that does not
    // know it yet.
    raw->open(path, cfg);
    return CapabilityResult::good();
}
```

Add `#include <cctype>` and `#include <initializer_list>` to the includes.

- [ ] **Step 4: Run the tests to verify they pass**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: PASS, all sections.

- [ ] **Step 5: Commit**

```bash
git add host/src/serial_capability.cpp host/tests/test_serial_capability.cpp
git commit -m "feat(capabilities): serial open with validated parameters and one owner per port"
```

---

### Task 3: Events and ownership

**Files:**
- Test: `host/tests/test_serial_capability.cpp`
- Modify: `host/src/serial_capability.cpp` only if a test fails

**Interfaces:**
- Consumes: the handler written in Task 2.
- Produces: the `plugin_event` envelope `{type, plugin, capability:"serial", ref, payload}` with payload `{event:"open"|"data"|"closed", data?, error?}`.

This task is mostly verification of what Task 2 wired. Write the tests first anyway: if any fails, the handler is wrong and this is where it gets fixed.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_serial_capability.cpp`:

```cpp
TEST_CASE("the three things a port does all arrive on the ref that opened it") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    SerialCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);

    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {65, 66}, ""});
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});

    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[0]["capability"] == "serial");
    REQUIRE(pushed[0]["ref"] == "p#1");
    REQUIRE(pushed[0]["plugin"] == "p");
    REQUIRE(pushed[0]["payload"]["event"] == "open");
    REQUIRE(pushed[1]["payload"]["event"] == "data");
    REQUIRE(pushed[1]["payload"]["data"] == nlohmann::json::array({65, 66}));
    REQUIRE(pushed[2]["payload"]["event"] == "closed");
    REQUIRE(pushed[2]["payload"]["error"] == "denied");
}

TEST_CASE("a panel leaving drops its ports and silences them") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    int pushes = 0;
    SerialCapability cap(&factory,
                         [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {1}, ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("disabling a plugin closes its ports on every panel at once") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    int pushes = 0;
    SerialCapability cap(&factory,
                         [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", "COM4"}}, "p#2", "cli2")).ok);

    // The empty client axis is what reload_plugin and disable_plugin use.
    cap.release("", "p");
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {1}, ""});
    st.fire(1, SerialEvent{SerialEvent::Kind::data, {2}, ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("closing one port leaves the other panel's port alive") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<std::string> clients;
    SerialCapability cap(&factory, [&clients](const std::string& c, const nlohmann::json&) {
        clients.push_back(c);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", "COM4"}}, "p#1", "cli2")).ok);

    cap.close_ref("cli1", "p", "p#1");
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {1}, ""});
    st.fire(1, SerialEvent{SerialEvent::Kind::data, {2}, ""});
    REQUIRE(clients == std::vector<std::string>{"cli2"});
}

TEST_CASE("a closed port frees its path for the next owner") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1")).ok);
    cap.close_ref("cli1", "p", "p#1");
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#2")).ok);
}
```

- [ ] **Step 2: Run the tests**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: PASS. If any fails, fix `do_open`'s handler in `host/src/serial_capability.cpp` until it passes — do not weaken the test.

- [ ] **Step 3: Commit**

```bash
git add host/tests/test_serial_capability.cpp host/src/serial_capability.cpp
git commit -m "test(capabilities): serial events and ownership across panels and plugins"
```

---

### Task 4: `write`

**Files:**
- Modify: `host/src/serial_capability.cpp` (`do_write`)
- Test: `host/tests/test_serial_capability.cpp`

**Interfaces:**
- Produces: `write` accepting `{ref?, data}`; `ok`, or `bad_args` / `not_found` / `closed` / `too_large` / `timeout`.

- [ ] **Step 1: Write the failing tests**

Append to `host/tests/test_serial_capability.cpp`:

```cpp
TEST_CASE("writing after the port announced itself reaches the seam") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});

    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1, 2, 3}}}, "")).ok);
    REQUIRE(st.writes.size() == 1);
    REQUIRE(st.writes[0] == std::vector<unsigned char>{1, 2, 3});
}

TEST_CASE("writing before the open event says closed rather than pretending") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);

    // The ref exists; the port is not usable yet. A plugin waits for "open".
    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrClosed));
    REQUIRE(st.writes.empty());
}

TEST_CASE("writing to a ref nobody opened says not_found") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(serial_call("write", {{"ref", "p#9"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("a device that stopped accepting bytes says timeout and not closed") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    st.write_error = "timeout";

    // The two are different repairs: timeout means part of the bytes are on the
    // wire and the stream needs resyncing; closed means the port is gone.
    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrTimeout));
}

TEST_CASE("a port that went away while open says closed on the next write") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    // A USB adapter unplugged mid-show: the entry stays until the plugin closes,
    // so the answer is closed rather than not_found.
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});

    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrClosed));
}

TEST_CASE("a write above the documented ceiling is refused whole") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});

    nlohmann::json big = nlohmann::json::array();
    for (int i = 0; i < 65537; ++i) big.push_back(0);
    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", big}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrTooLarge));
    REQUIRE(st.writes.empty());
}

TEST_CASE("serial write refuses data that is not a byte array") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});

    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", "hi"}}, "")).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {300}}}, "")).error ==
            std::string(kErrBadArgs));
}
```

- [ ] **Step 2: Run the tests to verify they fail**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: FAIL — `write` still answers `unknown_method`.

- [ ] **Step 3: Implement `do_write`**

Replace the stub in `host/src/serial_capability.cpp`:

```cpp
namespace {
// One write is one bounded act. 64 KB at 9600 baud is already about a minute on
// the wire, which is why the timeout below is a normal ending and not a rarity.
constexpr std::size_t kMaxWrite = 65536;
}  // namespace

CapabilityResult SerialCapability::do_write(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);
    if (data.size() > kMaxWrite) return CapabilityResult::bad(kErrTooLarge);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(ports_.begin(), ports_.end(), [&](const std::unique_ptr<Port>& x) {
        return x->client == c.client && x->plugin == c.plugin && x->ref == ref;
    });
    if (it == ports_.end()) return CapabilityResult::bad(kErrNotFound);
    if (!(*it)->opened) return CapabilityResult::bad(kErrClosed);

    std::string error;
    if (!(*it)->port->write(data, error))
        return CapabilityResult::bad(error == "timeout" ? kErrTimeout : kErrClosed);
    return CapabilityResult::good();
}
```

Add `#include <cstddef>` to the includes.

- [ ] **Step 4: Run the whole suite**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: PASS. Record the new totals; they replace the 1731/424 baseline in `state.md`.

- [ ] **Step 5: Commit**

```bash
git add host/src/serial_capability.cpp host/tests/test_serial_capability.cpp
git commit -m "feat(capabilities): bounded serial writes with timeout distinct from closed"
```

---

### Task 5: The Win32 seam and the wiring

**Files:**
- Create: `host/src/real_serial_port.h`, `host/src/real_serial_port.cpp`
- Modify: `host/CMakeLists.txt` (sources of `spectra-obs`, `setupapi` link)
- Modify: `host/src/plugin_main.cpp`

**Interfaces:**
- Consumes: `SerialPort`, `SerialPortFactory`, `SerialConfig`, `SerialEvent` from Task 1.
- Produces: `RealSerialPort`, `RealSerialPortFactory` — the only implementations that touch hardware.

No unit test is possible here: the file falls outside the test target, like every other `real_*`. Its verification is the deferred live smoke. Build success is the gate for this task.

- [ ] **Step 1: Write the header**

`host/src/real_serial_port.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <QObject>
#include <windows.h>

#include <spectra_host/serial_port.h>

namespace spectra::host {

// A COM port with one dedicated reader thread.
//
// The thread is its own and never the global pool: FsCapability is handed a
// runner backed by QThreadPool, and reusing it here would park a pool thread on
// a blocking read for as long as the port is open, starving the work it was
// meant for.
//
// Events are marshalled to the Qt thread, where every other capability's
// delivery already runs. The destructor cancels and joins before anything else
// is released: Qt drops queued events aimed at a dead object, but that says
// nothing about a thread still running while the object is being destroyed.
//
// PRECONDITION, and it is invisible: this object must be constructed on the Qt
// thread. A queued invokeMethod delivers into the thread the object lives in,
// so one built anywhere else would post events into a thread with no event loop
// and every single one would be silently lost. It holds today because
// SerialCapability::do_open calls the factory, and capability dispatch runs on
// the Qt thread.
class RealSerialPort : public QObject, public SerialPort {
    Q_OBJECT
public:
    RealSerialPort();
    ~RealSerialPort() override;
    void open(const std::string& path, const SerialConfig& cfg) override;
    bool write(const std::vector<unsigned char>& data, std::string& error) override;
    void on_event(std::function<void(const SerialEvent&)> h) override;

private:
    void run(std::string path, SerialConfig cfg);
    void emit_event(const SerialEvent& e);

    HANDLE handle_{INVALID_HANDLE_VALUE};
    HANDLE cancel_{nullptr};
    std::thread reader_;
    std::mutex write_mutex_;
    std::atomic<bool> stop_{false};
    std::function<void(const SerialEvent&)> handler_;
};

class RealSerialPortFactory : public SerialPortFactory {
public:
    std::unique_ptr<SerialPort> create() override;
    std::vector<SerialPortInfo> list() override;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the implementation**

`host/src/real_serial_port.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_serial_port.h"

// initguid before devguid so GUID_DEVCLASS_PORTS is defined in this object file
// rather than looked for at link time; without it MSVC can answer with an
// LNK2001 that reads like a missing library.
#include <initguid.h>
#include <setupapi.h>
#include <devguid.h>

#include <QMetaObject>

namespace spectra::host {
namespace {

// Reads end on a short gap rather than on the first byte: at 115200 baud a read
// that returns whatever arrived first would emit thousands of events a second
// and the queue would spend the busiest moment discarding.
constexpr DWORD kReadGapMs = 20;
constexpr DWORD kReadWindowMs = 50;
// A write is allowed a fixed grace plus a per-byte allowance; the point is that
// a device holding flow control off cannot hold the Qt thread forever.
constexpr DWORD kWriteConstMs = 2000;
constexpr DWORD kWritePerByteMs = 1;
constexpr DWORD kReadChunk = 4096;

std::string open_error_name(DWORD err) {
    if (err == ERROR_ACCESS_DENIED || err == ERROR_SHARING_VIOLATION) return "busy";
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return "not_found";
    return "denied";
}

bool configure(HANDLE h, const SerialConfig& cfg) {
    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) return false;
    dcb.BaudRate = static_cast<DWORD>(cfg.baud);
    dcb.ByteSize = static_cast<BYTE>(cfg.data_bits);
    dcb.Parity = cfg.parity == "even" ? EVENPARITY
               : cfg.parity == "odd"  ? ODDPARITY
                                      : NOPARITY;
    dcb.fParity = cfg.parity != "none" ? TRUE : FALSE;
    dcb.StopBits = cfg.stop_bits == 2 ? TWOSTOPBITS : ONESTOPBIT;
    dcb.fBinary = TRUE;
    const bool hw = cfg.flow == "hardware";
    const bool sw = cfg.flow == "software";
    dcb.fOutxCtsFlow = hw ? TRUE : FALSE;
    dcb.fRtsControl = hw ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
    dcb.fOutX = sw ? TRUE : FALSE;
    dcb.fInX = sw ? TRUE : FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    if (!SetCommState(h, &dcb)) return false;

    COMMTIMEOUTS to{};
    to.ReadIntervalTimeout = kReadGapMs;
    to.ReadTotalTimeoutConstant = kReadWindowMs;
    to.ReadTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant = kWriteConstMs;
    to.WriteTotalTimeoutMultiplier = kWritePerByteMs;
    return SetCommTimeouts(h, &to) != 0;
}

}  // namespace

RealSerialPort::RealSerialPort() {
    cancel_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

RealSerialPort::~RealSerialPort() {
    stop_ = true;
    if (cancel_) SetEvent(cancel_);
    if (handle_ != INVALID_HANDLE_VALUE) CancelIoEx(handle_, nullptr);
    if (reader_.joinable()) reader_.join();
    if (handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
    if (cancel_) CloseHandle(cancel_);
}

void RealSerialPort::on_event(std::function<void(const SerialEvent&)> h) {
    handler_ = std::move(h);
}

void RealSerialPort::emit_event(const SerialEvent& e) {
    QMetaObject::invokeMethod(this, [this, e]() {
        if (handler_) handler_(e);
    }, Qt::QueuedConnection);
}

void RealSerialPort::open(const std::string& path, const SerialConfig& cfg) {
    reader_ = std::thread(&RealSerialPort::run, this, path, cfg);
}

void RealSerialPort::run(std::string path, SerialConfig cfg) {
    const std::string dev = "\\\\.\\" + path;
    HANDLE h = CreateFileA(dev.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        emit_event(SerialEvent{SerialEvent::Kind::closed, {}, open_error_name(GetLastError())});
        return;
    }
    if (!configure(h, cfg)) {
        CloseHandle(h);
        emit_event(SerialEvent{SerialEvent::Kind::closed, {}, "denied"});
        return;
    }
    {
        std::lock_guard<std::mutex> lock(write_mutex_);
        handle_ = h;   // published before the announcement, so a write that
                       // follows the open event finds it
    }
    emit_event(SerialEvent{SerialEvent::Kind::open, {}, ""});

    // Its own OVERLAPPED and its own event: reads and writes share the handle
    // from two threads, which is only legal while each operation carries its own.
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::vector<unsigned char> buf(kReadChunk);
    std::string exit_error;
    while (!stop_) {
        DWORD n = 0;
        ResetEvent(ov.hEvent);
        if (!ReadFile(h, buf.data(), kReadChunk, &n, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING) { exit_error = "denied"; break; }
            HANDLE waits[2] = {ov.hEvent, cancel_};
            const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (w != WAIT_OBJECT_0) { CancelIoEx(h, &ov); break; }
            if (!GetOverlappedResult(h, &ov, &n, FALSE)) { exit_error = "denied"; break; }
        }
        if (n > 0)
            emit_event(SerialEvent{SerialEvent::Kind::data,
                                   std::vector<unsigned char>(buf.begin(), buf.begin() + n),
                                   ""});
    }
    CloseHandle(ov.hEvent);
    if (!stop_) emit_event(SerialEvent{SerialEvent::Kind::closed, {}, exit_error});
}

bool RealSerialPort::write(const std::vector<unsigned char>& data, std::string& error) {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (handle_ == INVALID_HANDLE_VALUE) { error = "closed"; return false; }
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::size_t sent = 0;
    bool ok = true;
    while (sent < data.size()) {
        DWORD n = 0;
        ResetEvent(ov.hEvent);
        if (!WriteFile(handle_, data.data() + sent,
                       static_cast<DWORD>(data.size() - sent), &n, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING) { error = "closed"; ok = false; break; }
            if (!GetOverlappedResult(handle_, &ov, &n, TRUE)) {
                error = "closed";
                ok = false;
                break;
            }
        }
        // A short write with no error is the timeout expiring: part of the bytes
        // are already on the wire and the plugin has to resync, so it is told a
        // different word than "closed".
        if (n == 0) { error = "timeout"; ok = false; break; }
        sent += n;
    }
    CloseHandle(ov.hEvent);
    return ok;
}

std::unique_ptr<SerialPort> RealSerialPortFactory::create() {
    return std::make_unique<RealSerialPort>();
}

std::vector<SerialPortInfo> RealSerialPortFactory::list() {
    std::vector<SerialPortInfo> out;
    HKEY key{};
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ,
                      &key) != ERROR_SUCCESS)
        return out;
    for (DWORD i = 0;; ++i) {
        char name[256];
        BYTE value[256];
        DWORD nlen = sizeof(name);
        DWORD vlen = sizeof(value);
        DWORD type = 0;
        if (RegEnumValueA(key, i, name, &nlen, nullptr, &type, value, &vlen) != ERROR_SUCCESS)
            break;
        if (type != REG_SZ) continue;
        // The API does not promise a terminator on the value it hands back.
        if (vlen >= sizeof(value)) vlen = sizeof(value) - 1;
        value[vlen] = 0;
        SerialPortInfo info;
        info.path = reinterpret_cast<const char*>(value);
        info.name = info.path;   // replaced below when the device has a friendly name
        out.push_back(info);
    }
    RegCloseKey(key);

    // Friendly names, best effort: a port with none keeps its path, so name is
    // never empty.
    HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return out;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        char friendly[256]{};
        DWORD type = 0;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_FRIENDLYNAME, &type,
                                               reinterpret_cast<PBYTE>(friendly),
                                               sizeof(friendly), nullptr))
            continue;
        const std::string text(friendly);
        for (auto& info : out) {
            // The friendly name carries the port in parentheses: "Prolific
            // USB-to-Serial (COM7)".
            if (text.find("(" + info.path + ")") != std::string::npos) info.name = text;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

}  // namespace spectra::host
```

- [ ] **Step 3: Add the sources and the library to the plugin target**

In `host/CMakeLists.txt`, inside `add_library(spectra-obs MODULE ...)`, next to the other real seams:

```cmake
        src/real_serial_port.cpp
        src/real_serial_port.h            # Q_OBJECT: needs AUTOMOC
```

and in the same block, next to `src/tcp_capability.cpp`:

```cmake
        src/serial_capability.cpp
```

Then link SetupAPI: `host/CMakeLists.txt:197` is the call to edit, appending `setupapi` to the list that today ends with `${AVFORMAT_LIBRARY}`.

- [ ] **Step 4: Wire it in `plugin_main.cpp`**

Add the include next to the other real seams:

```cpp
#include "real_serial_port.h"
```

Add the global next to `g_process_factory` (around line 91):

```cpp
spectra::host::RealSerialPortFactory g_serial_factory;
```

And register it in the capability block, after the `process` line:

```cpp
        caps.add("serial",
                 std::make_unique<spectra::host::SerialCapability>(&g_serial_factory, sink));
```

with `#include <spectra_host/serial_capability.h>` alongside the other capability includes.

- [ ] **Step 5: Build the plugin target**

Run (from the repo root, `<repo>` spelled out absolutely):
```
"C:\Program Files\CMake\bin\cmake.exe" -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: PASS, `host/build-plugin/RelWithDebInfo/spectra-obs.dll` produced.

- [ ] **Step 6: Re-run the host tests**

Run:
```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```
Expected: PASS — the plugin-target edits must not have disturbed the pure target.

- [ ] **Step 7: Commit**

```bash
git add host/src/real_serial_port.h host/src/real_serial_port.cpp host/CMakeLists.txt host/src/plugin_main.cpp
git commit -m "feat(capabilities): Win32 serial port seam with its own reader thread"
```

---

### Task 6: Fixture, probe, and the negative check

**Files:**
- Modify: `host/tools/dev_server.py` (capability allow-list and a `serial` branch)
- Modify: `host/tools/fixtures/plugins/probe-plugin/main.mjs`
- Create: `tools/debug/probe_serial.py`

**Interfaces:**
- Consumes: the capability surface from Tasks 1-4, as seen from JS.
- Produces: `window.__probeSerial` state on the fixture, and a probe that reports PASS/FAIL per check.

- [ ] **Step 1: Teach the fake server the capability**

In `host/tools/dev_server.py`, add `"serial"` to the allow-list around line 95:

```python
    if capability not in ("store", "obs", "midi", "http",
                          "udp", "tcp", "fs", "process", "serial"):
        return {"ok": False, "error": "unknown_capability"}
```

And add the branch after the `process` branch, before the final `unknown_capability` return:

```python
    if capability == "serial":
        if method == "list":
            return {"ok": True,
                    "result": {"ports": [{"path": "COM3", "name": "Fake port (COM3)"}]}}
        if method == "open":
            if not ref or not isinstance(args.get("path"), str):
                return {"ok": False, "error": "bad_args"}
            if not args["path"].upper().startswith("COM"):
                return {"ok": False, "error": "bad_args"}
            def line():
                time.sleep(0.05)
                with LOCK:
                    _cap_event(client, plugin, "serial", ref, {"event": "open"})
                    _cap_event(client, plugin, "serial", ref,
                               {"event": "data", "data": [79, 75, 13]})
            threading.Thread(target=line, daemon=True).start()
            return {"ok": True, "result": None}
        if method == "write":
            if not isinstance(args.get("data"), list):
                return {"ok": False, "error": "bad_args"}
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}
```

- [ ] **Step 2: Add the probe hooks to the fixture plugin**

In `host/tools/fixtures/plugins/probe-plugin/main.mjs`, next to the other `window.__probe5*` hooks:

```js
  window.__probeSerial = { ports: null, events: [], refs: {}, errors: [] };
  window.__probeSerialList = async () => {
    window.__probeSerial.ports = await ctx.capability("serial").list({});
  };
  // Catches, because check 5 calls this hook again after the plugin has been
  // deactivated: an uncaught rejection there would leave the probe with nothing
  // to read and the failure would look like silence.
  window.__probeSerialOpen = async () => {
    const ps = window.__probeSerial;
    try {
      const { ref } = await ctx.capability("serial").open(
        { path: "COM3", baud: 115200 }, (d) => ps.events.push(d));
      ps.refs.serial = ref;
    } catch (e) { ps.errors.push(String(e.message || e)); }
  };
  window.__probeSerialBad = async () => {
    try { await ctx.capability("serial").open({ path: "PhysicalDrive0" }, () => {}); }
    catch (e) { window.__probeSerial.errors.push(String(e.message || e)); }
  };
  window.__probeSerialClose = async () => {
    await ctx.capability("serial").close({ ref: window.__probeSerial.refs.serial });
  };
```

- [ ] **Step 3: Write the probe**

`tools/debug/probe_serial.py`:

```python
# SPDX-License-Identifier: GPL-3.0
# Offline probe of the serial capability's panel round-trip, against the
# dev_server fake.
#
# What this can and cannot prove, said up front. ctx.capability(name) is a
# generic Proxy: it forwards any name and any method. So these checks measure
# that the envelope, the panel-minted ref, the handler routing and the error
# path all work for "serial" -- they do NOT measure a COM port. Nothing here
# touches hardware; that is the deferred live smoke.
#
# It starts its own dev_server: a probe that expects one already running reports
# everything false, which reads exactly like a regression (s85).
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from probe import CHROME, PORT, PROFILE, URL, cdp, ev, send, wait_port

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def call(ws, expr):
    return ev(ws, "(async () => { const m = await import('/app.js');"
                  "  return " + expr + "; })()")


def ps(ws, expr, default=None):
    """Read the fixture's serial namespace, never bare: a missing product must
    list FAILs rather than die on a TypeError (s84)."""
    return ev(ws, "((window.__probeSerial||{})." + expr + ")") or default


def main():
    server = subprocess.Popen(
        [sys.executable, os.path.join(REPO, "host", "tools", "dev_server.py")],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    chrome = subprocess.Popen([
        CHROME, "--headless=new", f"--remote-debugging-port={PORT}",
        "--remote-allow-origins=*", "--user-data-dir=" + PROFILE,
        "--window-size=1400,1400", "--no-first-run", "--no-default-browser-check",
        URL], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    fails = []

    def check(name, got, want):
        ok = got == want
        print(("OK  " if ok else "FAIL") + f" {name}: {got!r} (want {want!r})")
        if not ok:
            fails.append(name)

    try:
        assert wait_port("127.0.0.1", PORT), "no CDP port"
        time.sleep(1.0)
        ws = cdp()
        send(ws, "Runtime.enable")
        send(ws, "Network.enable")
        send(ws, "Network.setCacheDisabled", {"cacheDisabled": True})
        send(ws, "Page.enable")
        send(ws, "Page.reload", {"ignoreCache": True})
        time.sleep(1.5)
        ready = False
        for _ in range(50):
            if ev(ws, "!!document.querySelector('.transport .go')"):
                ready = True
                break
            time.sleep(0.2)
        assert ready, "panel never rendered the transport"

        call(ws, "m.setPluginEnabled('probe-plugin', true)")
        time.sleep(0.5)

        # 1. list comes back through the envelope with both fields.
        ev(ws, "window.__probeSerialList()")
        time.sleep(0.4)
        check("1 serial.list returns ports with a path and a name",
              (ps(ws, "ports", {}) or {}).get("ports"),
              [{"path": "COM3", "name": "Fake port (COM3)"}])

        # 2. open mints a ref panel-side and the events land on that handler.
        ev(ws, "window.__probeSerialOpen()")
        time.sleep(0.6)
        check("2 serial.open returned a panel-minted ref",
              (ps(ws, "refs", {}) or {}).get("serial"), "probe-plugin#1")
        check("2 the open event reached the handler that opened it",
              (ps(ws, "events", []) or [{}])[0], {"event": "open"})
        check("2 the bytes reached the same handler",
              (ps(ws, "events", []) or [{}])[-1],
              {"event": "data", "data": [79, 75, 13]})

        # 3. A refused open reaches the plugin as a thrown error, not a silent
        # resolve. Asserting the exact word, not merely that something threw.
        ev(ws, "window.__probeSerialBad()")
        time.sleep(0.5)
        check("3 a non-COM path throws bad_args in the plugin",
              (ps(ws, "errors", []) or [""])[0], "bad_args")

        # 4. close unregisters the handler: a second open gets a fresh ref and
        # the old one receives nothing more.
        n_before = len(ps(ws, "events", []) or [])
        ev(ws, "window.__probeSerialClose()")
        time.sleep(0.4)
        ev(ws, "window.__probeSerialOpen()")
        time.sleep(0.6)
        check("4 the second open minted a different ref, and it is the exact one",
              (ps(ws, "refs", {}) or {}).get("serial"), "probe-plugin#2")
        check("4 events kept arriving after the reopen",
              len(ps(ws, "events", []) or []) > n_before, True)

        # 5. A deactivated plugin cannot keep using the capability. Asserting the
        # exact message, not merely that something threw: deactivate() does NOT
        # delete these window hooks (the fixture only counts the call), so
        # checking that they vanished would measure the fixture and fail for the
        # wrong reason.
        call(ws, "m.setPluginEnabled('probe-plugin', false)")
        time.sleep(0.5)
        ev(ws, "window.__probeSerialOpen()")
        time.sleep(0.4)
        check("5 a deactivated plugin is refused by its own context",
              (ps(ws, "errors", []) or [""])[-1],
              "capability called after deactivate")

    finally:
        for p in (chrome, server):
            try:
                p.terminate()
            except Exception:
                pass
    print("\nPASS" if not fails else "\nFAILED: " + ", ".join(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
```

- [ ] **Step 4: Run the probe**

Run: `python tools\debug\probe_serial.py`
Expected: PASS, every check green. If `:9333` is busy, another probe is still shutting down — wait and re-run rather than chaining probes in one command.

- [ ] **Step 5: Run the negative check**

**Which path to roll back is the whole question here, and the obvious answer is wrong.** `negcheck.py` defaults to `host/data/ui`, and this plan does not change one line of the panel: the JS half has been unchanged since phase 4. Rolling back `host/data/ui` would leave the probe measuring an identical panel and report a clean pass — a negative check that proves nothing, which is the s85 failure exactly.

Offline, the stand-in for the product is `host/tools/dev_server.py`: it is what plays the host. `host/tools/fixtures/` is the probe's instrument and must **not** be rolled back — that is the s81 trap, and the plugin fixture would take the new hooks away with it.

Run, with the sha of the commit **before Task 6** (the last commit that still has the old `dev_server.py`):

```
python tools\debug\negcheck.py <sha-before-task-6> tools\debug\probe_serial.py host\tools\dev_server.py
```

Expected: checks 1 to 4 FAIL with `unknown_capability`, because the old stand-in does not know the name. Record which fell and which did not in the commit message, and record the honest ceiling with them: **a green probe says the envelope, the ref minting, the handler routing and the error path work for this capability name. It says nothing about `serial_capability.cpp` — that is what the host tests are for — and nothing at all about a COM port.**

- [ ] **Step 6: Commit**

```bash
git add host/tools/dev_server.py host/tools/fixtures/plugins/probe-plugin/main.mjs tools/debug/probe_serial.py
git commit -m "test(probe): offline probe for the serial capability, with the negative check recorded"
```

---

### Task 7: Record the state

**Files:**
- Modify: `state.md`
- Modify: `docs/superpowers/specs/2026-08-08-spectra-serial-capability-design.md` (status line only)

- [ ] **Step 1: Update the spec's front matter**

Change `status:` to `diseño ejecutado s89; smoke en vivo pendiente`.

- [ ] **Step 2: Update `state.md`**

- In the plugin-system TODO entry, mark phase 5b done with the plan path, the task count and the commit range, in the shape the phase 4 and 5 entries use.
- Replace the host baseline with the totals from Task 4 step 4.
- Add a History entry for the session covering: what was built, the twelve-plus-eleven gap review the spec carries, the probe result, and the negative-check outcome from Task 6 step 5.
- Add a **new open TODO** for the deferred live smoke, naming com0com for the round trip and the machine's real `Intel(R) AMT - SOL (COM3)` for `list` and `busy`, and stating plainly that `real_serial_port.cpp` has never executed.

- [ ] **Step 3: Commit**

```bash
git add state.md
git commit -m "docs: record phase 5b -- serial capability built, live smoke deferred"
```

---

## Plan review (s89, before execution)

Nine defects found in this plan by a second pass over it, all fixed above:

| # | Defect | Fixed in |
|---|---|---|
| P1 | The negative check rolled back `host/data/ui`, which this plan never changes — it could only ever pass | Task 6 step 5 |
| P2 | Probe check 5 asserted the fixture deletes its hooks on deactivate; it does not (`main.mjs:103`) | Task 6 steps 2-3 |
| P3 | Port exclusivity compared paths case-sensitively, so `com3` and `COM3` were two rows for one device | Task 2 |
| P4 | `RealSerialPort` must be built on the Qt thread or every event is silently lost; the precondition was unwritten | Task 5 step 1 |
| P5 | "Find the link call" instead of the exact line | Task 5 step 3 |
| P6 | `GUID_DEVCLASS_PORTS` without `initguid.h` can fail at link with a misleading error | Task 5 step 2 |
| P7 | Registry values are not promised null-terminated | Task 5 step 2 |
| P8 | The 64 KB write ceiling was stated without its companion, the 1 MB body limit | Global Constraints |
| P9 | The negative check's sha was named as "before Task 1"; it has to be before Task 6 | Task 6 step 5 |

## Self-Review

**Spec coverage:** Every numbered gap has a home — 1 (Task 1 seam `list`), 2 (Task 2 return split + Task 5 `open_error_name`), 3/7 (Task 5 `write` timeouts, Task 4 mapping), 4/12 (Task 2 validation), 5 (Task 4 `opened` flag), 6 (Task 2 duplicate ref), 8 (Task 5 destructor), 9 (Task 3 release/close_ref tests), 10 (documented in the spec; no code — the queue is phase 5's), 11 (Task 6), 13/14/18 (Task 5), 15 (Task 4 ceiling), 16 (Task 5 steps 3-4), 17 (Task 1 test), 19 (Task 4 closed-after-drop test), 20 (Task 1 `list` fallback), 21/22 (recorded in Task 7).

**Security:** no task touches `plugin_capability_needs_loopback`. `test_bridge_routes.cpp:152` already asserts `serial` is booth-only.

**Type consistency:** `SerialConfig` fields, `SerialEvent::Kind` values and the `{path,name}` shape are identical in the seam header, the fake, the capability, the Win32 factory and the `dev_server` fake. `write` returns `bool` + `std::string& error` in all three implementations, and only the two words `timeout` and `closed` are mapped by the capability.
