# Plugin system phase 5 — new capabilities (`udp`, `tcp`, `fs`, `process`) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give a JS plugin four machine-level capabilities it cannot reach from CEF — raw UDP (with interface selection and multicast), TCP client sockets, the filesystem, and child processes — under the ownership, threading and rate rules the previous phases established.

**Architecture:** Every capability is a pure `Capability` subclass in the test target, handed a seam interface it never constructs. The Qt/Win32 half lives in a `real_*` file that is only compiled into `spectra-obs` and is injected from `plugin_main.cpp`, exactly as `http`/`midi` already are. Anything that touches the network, the disk in bulk, or a child process answers by event instead of blocking the Qt thread. Events stop going out one write per datagram: they land in a pure bounded queue that `BridgeServer` drains on a 20 ms timer, one write and one flush per client per tick.

**Tech Stack:** C++17, nlohmann::json, Catch2 (amalgamated), Qt 6 (`Core`, `Network` — already linked), Win32 Job Objects, ES modules in the panel, Python for the probes.

## Global Constraints

- `spectra-host-tests` links **no Qt and no OBS**. Every file added to that target must compile without them. Qt-touching code goes in a `real_*.cpp` listed only under `if(BUILD_SPECTRA_PLUGIN)`.
- Binary payloads cross the wire as **arrays of integers**, never as strings. `midi_capability.cpp:58` is the precedent.
- No product names in code comments (docs may use them).
- Comments in English; conversation in Spanish; commit messages in English.
- A capability answers **in the call** only if it is bounded in time and memory without touching the network or large disk reads. Synchronous: `fs.list`, `udp.send`, `tcp.write`, `process.kill`. Asynchronous: `tcp.connect`, `fs.read`, `fs.write`, `process.spawn`.
- Resources are owned by the pair **(client, plugin)** and named by a **panel-minted `ref`**. `release(client, plugin)` treats an empty string on an axis as "every value of that axis" (`capability_registry.h:52-55`).
- `plugin_capability_needs_loopback` (`bridge_routes.cpp:127-133`) **already** names `udp` and `tcp` as LAN-reachable and leaves `fs` and `process` booth-only, because it is an allow-list. **This phase does not touch that function.** Task 15 only adds tests pinning the behaviour.
- A `TEST_CASE` name must contain **no comma**: Catch2 reads it as a filter separator and answers "No test cases matched" for each half (s86).
- Build commands (CMake is not on the session PATH):
  - Tests: `cmake -S host -B host/build && cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
  - Plugin: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs` (configure line in `state.md` → Build → Plugin OBS).
- Baseline before this phase: host **1526 assertions in 376 test cases**; core 916/246; UI 220 tests in 29 files.

## Decisions this plan closes

The spec (`docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`) left six items marked `[PENDIENTE]` or "se decide al planificar la fase 5". They are decided here and the spec is updated in Task 16.

| Open item | Decision |
|---|---|
| Rate of `plugin_event` | Bounded queue per (client, ref) drained on a 20 ms tick: one queued invoke, one write, one flush per client per tick. Dropping only on genuine overflow, oldest first, reported as a normal `plugin_event` on the same ref with `payload.dropped` — **not** a new event type, because `onEvent` (`app.js:975`) routes one type to the plugin host and logs everything else |
| Whether a plugin can know it is in the booth | `ctx.local`, a boolean, from the panel's own `IS_LOCAL`. The capability catalogue stays unexposed |
| Child processes when the panel leaves | Killed with the rest of the client's resources, plus a Win32 Job Object with `KILL_ON_JOB_CLOSE` so a crashed OBS does not leave orphans |
| `udp` interface and multicast | `iface` on send and listen; `join`/`leave` for multicast groups |
| Error vocabulary | `busy`, `not_found`, `denied`, `timeout`, `too_large`, `closed` added next to the four that exist |
| Size limits | Request over 1 MB answers `413` with `{"ok":false,"error":"too_large"}` instead of `400 bad request`; `fs.read` refuses over 4 MB with `too_large` and delivers what it accepts in 64 KB chunks. A byte costs ~4 characters as a JSON integer, so the effective `fs.write` ceiling is ~250 KB of real bytes — stated rather than discovered |
| `udp` port exclusivity | A unicast bind is exclusive and the second asker gets `busy`; a bind that names a multicast group is shared, because several receivers on one port is how sACN works and refusing it would break the case multicast was added for |

## File Structure

**New, in the test target (pure, no Qt):**

| File | Responsibility |
|---|---|
| `host/include/spectra_host/plugin_event_queue.h` + `src/plugin_event_queue.cpp` | Bounded per-ref queue, batching by client, drop accounting |
| `host/include/spectra_host/async_runner.h` | The `Async` alias: hand a job to a background worker |
| `host/include/spectra_host/udp_socket.h` | `UdpSocket` + `UdpSocketFactory` seams |
| `host/include/spectra_host/udp_capability.h` + `src/udp_capability.cpp` | `send`, `listen`, `join`, `leave` |
| `host/include/spectra_host/tcp_connection.h` | `TcpConnection` + `TcpConnectionFactory` seams |
| `host/include/spectra_host/tcp_capability.h` + `src/tcp_capability.cpp` | `connect`, `write` |
| `host/include/spectra_host/fs_capability.h` + `src/fs_capability.cpp` | `list`, `read`, `write` |
| `host/include/spectra_host/child_process.h` | `ChildProcess` + `ChildProcessFactory` seams |
| `host/include/spectra_host/process_capability.h` + `src/process_capability.cpp` | `spawn`, `write`, `kill` |
| `host/tests/fake_udp_socket.h`, `fake_tcp_connection.h`, `fake_child_process.h` | Test doubles, same shape as `fake_http_sender.h` |
| `host/tests/test_plugin_event_queue.cpp`, `test_udp_capability.cpp`, `test_tcp_capability.cpp`, `test_fs_capability.cpp`, `test_process_capability.cpp` | Their tests |

**New, plugin target only (Qt/Win32):**

| File | Responsibility |
|---|---|
| `host/src/real_udp_socket.h` + `.cpp` | `QUdpSocket`, bind, multicast join/leave, `readyRead` |
| `host/src/real_tcp_connection.h` + `.cpp` | `QTcpSocket` with async connect and streamed reads |
| `host/src/real_child_process.h` + `.cpp` | `QProcess` plus the Job Object |

**Modified:**

| File | Change |
|---|---|
| `host/include/spectra_host/capability_registry.h` | Six new error constants |
| `host/src/bridge_server.h` + `.cpp` | Queue + flush timer; `push_plugin_event` enqueues; `413 too_large` |
| `host/src/plugin_main.cpp` | Register the four capabilities with their real seams |
| `host/CMakeLists.txt` | Source lists for both targets |
| `host/data/ui/plugin_api.js` | `ctx.local` |
| `host/data/ui/app.js` | Pass `local: IS_LOCAL` into `createPluginHost` |
| `host/tools/dev_server.py` | Fake the four new capabilities |
| `host/tests/test_bridge_routes.cpp` | Pin the loopback gate for the four names |

**New tooling:** `tools/debug/probe_phase5.py` (offline), `tools/debug/smoke_phase5.py` (live, real endpoints).

---

### Task 1: Error vocabulary and a legible over-size answer

**Files:**
- Modify: `host/include/spectra_host/capability_registry.h:36-39`
- Modify: `host/src/bridge_server.cpp:139-143`
- Test: `host/tests/test_capability_registry.cpp`

**Interfaces:**
- Produces: `kErrBusy`, `kErrNotFound`, `kErrDenied`, `kErrTimeout`, `kErrTooLarge`, `kErrClosed` — string constants every later task uses instead of inventing its own.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_capability_registry.cpp`:

```cpp
TEST_CASE("the shared error vocabulary is one set of spellings and not per capability") {
    // Four capabilities could each invent "busy"/"BUSY"/"in_use". A plugin
    // switching on the string needs one spelling, decided once.
    REQUIRE(std::string(kErrBusy) == "busy");
    REQUIRE(std::string(kErrNotFound) == "not_found");
    REQUIRE(std::string(kErrDenied) == "denied");
    REQUIRE(std::string(kErrTimeout) == "timeout");
    REQUIRE(std::string(kErrTooLarge) == "too_large");
    REQUIRE(std::string(kErrClosed) == "closed");
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "the shared error vocabulary is one set of spellings and not per capability"`
Expected: compile error, `kErrBusy` undeclared.

- [ ] **Step 3: Add the constants**

In `host/include/spectra_host/capability_registry.h`, after `kErrBadArgs` (line 39):

```cpp
// Shared failure modes of the machine-level capabilities. A plugin reacts
// differently to "the port is taken" than to "the path is not there", so the
// spelling is decided once here instead of per capability.
inline constexpr const char* kErrBusy = "busy";            // exclusive resource already owned
inline constexpr const char* kErrNotFound = "not_found";   // path, port or ref does not exist
inline constexpr const char* kErrDenied = "denied";        // the OS refused
inline constexpr const char* kErrTimeout = "timeout";
inline constexpr const char* kErrTooLarge = "too_large";   // over a documented ceiling
inline constexpr const char* kErrClosed = "closed";        // the ref was valid and is not any more

// Every capability that carries a payload decodes the same thing the same way,
// so it is written once. Bytes cross as integers (midi_capability.cpp:58 set
// the precedent); anything outside a byte is a bug in the plugin worth naming
// rather than silently masking to 8 bits.
template <typename Byte>
bool bytes_from_json(const nlohmann::json& j, std::vector<Byte>& out) {
    if (!j.is_array()) return false;
    out.clear();
    out.reserve(j.size());
    for (const auto& v : j) {
        if (!v.is_number_integer()) return false;
        const long long n = v.get<long long>();
        if (n < 0 || n > 255) return false;
        out.push_back(static_cast<Byte>(n));
    }
    return true;
}

// And the reverse, for everything that hands bytes back.
inline nlohmann::json bytes_to_json(const unsigned char* data, std::size_t n) {
    nlohmann::json out = nlohmann::json::array();
    for (std::size_t i = 0; i < n; ++i) out.push_back(static_cast<int>(data[i]));
    return out;
}
```

Add `#include <cstddef>` and `#include <vector>` to that header if they are not already there — check the existing include block first.

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "the shared error vocabulary is one set of spellings and not per capability"`
Expected: PASS.

- [ ] **Step 5: Make an over-size request answer legibly**

In `host/src/bridge_server.cpp`, replace the body of the `too_large || bad` branch (lines 139-143) with:

```cpp
    if (st == S::too_large) {
        // 400 "bad request" told a plugin its fs.write was malformed when it was
        // merely over the 1 MB buffer ceiling (bridge_http.h:23). postCmd parses
        // the body whatever the status, so the panel now sees a capability error.
        sock->write(QByteArray::fromStdString(http_response(
            413, "application/json", "{\"ok\":false,\"error\":\"too_large\"}")));
        sock->disconnectFromHost();
        return;
    }
    if (st == S::bad) {
        sock->write(QByteArray::fromStdString(http_response(
            400, "application/json", "{\"ok\":false,\"error\":\"bad request\"}")));
        sock->disconnectFromHost();
        return;
    }
```

Note for the reviewer: `bridge_server.cpp` is **not** in `spectra-host-tests` (see `host/CMakeLists.txt:17-95`), so this half has no unit test by construction. It is verified in the live smoke, Task 15, check 14.

- [ ] **Step 6: Build the plugin target to prove it still compiles**

Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: build succeeds.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/capability_registry.h host/src/bridge_server.cpp host/tests/test_capability_registry.cpp
git commit -m "feat(capabilities): one error vocabulary for every capability, and an over-size request that says so"
```

---

### Task 2: `PluginEventQueue` — the pure half of the rate policy

**Files:**
- Create: `host/include/spectra_host/plugin_event_queue.h`
- Create: `host/src/plugin_event_queue.cpp`
- Create: `host/tests/test_plugin_event_queue.cpp`
- Modify: `host/CMakeLists.txt` (test target sources)

**Interfaces:**
- Consumes: nothing.
- Produces: `PluginEventQueue{std::size_t depth = 256}`, `void push(const std::string& client, nlohmann::json payload)`, `std::vector<PluginEventQueue::Batch> drain()` where `struct Batch { std::string client; std::vector<nlohmann::json> events; }`. Task 3 is its only caller.

- [ ] **Step 1: Write the failing tests**

Create `host/tests/test_plugin_event_queue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/plugin_event_queue.h>

#include <algorithm>

using namespace spectra::host;

namespace {
nlohmann::json ev(const std::string& ref, int n) {
    return nlohmann::json{{"type", "plugin_event"},
                          {"plugin", "p"},
                          {"capability", "udp"},
                          {"ref", ref},
                          {"payload", {{"n", n}}}};
}
}  // namespace

TEST_CASE("events for one client come out in arrival order in a single batch") {
    PluginEventQueue q;
    q.push("cli1", ev("p#1", 1));
    q.push("cli1", ev("p#1", 2));
    q.push("cli1", ev("p#2", 3));

    auto batches = q.drain();
    REQUIRE(batches.size() == 1);
    REQUIRE(batches[0].client == "cli1");
    REQUIRE(batches[0].events.size() == 3);
    REQUIRE(batches[0].events[0]["payload"]["n"] == 1);
    REQUIRE(batches[0].events[1]["payload"]["n"] == 2);
    REQUIRE(batches[0].events[2]["payload"]["n"] == 3);
}

TEST_CASE("two panels get one batch each and never see each other traffic") {
    PluginEventQueue q;
    q.push("cli1", ev("a#1", 1));
    q.push("cli2", ev("b#1", 2));

    auto batches = q.drain();
    REQUIRE(batches.size() == 2);
    for (const auto& b : batches) {
        REQUIRE(b.events.size() == 1);
        if (b.client == "cli1") REQUIRE(b.events[0]["payload"]["n"] == 1);
        else REQUIRE(b.events[0]["payload"]["n"] == 2);
    }
}

TEST_CASE("draining twice does not hand the same event out again") {
    PluginEventQueue q;
    q.push("cli1", ev("p#1", 1));
    REQUIRE(q.drain().size() == 1);
    REQUIRE(q.drain().empty());
}

TEST_CASE("overflow drops the oldest of that ref and nothing of any other") {
    // Depth is per (client, ref) on purpose: a plugin flooding one socket must
    // not cost another plugin -- or its own second socket -- a single event.
    PluginEventQueue q(3);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));
    q.push("cli1", ev("p#2", 99));

    auto batches = q.drain();
    REQUIRE(batches.size() == 1);
    const auto& evs = batches[0].events;
    // 3 kept for p#1 (the newest three), 1 for p#2, 1 drop notice.
    REQUIRE(evs.size() == 5);
    REQUIRE(evs[0]["payload"]["n"] == 3);
    REQUIRE(evs[1]["payload"]["n"] == 4);
    REQUIRE(evs[2]["payload"]["n"] == 5);
    REQUIRE(evs[3]["payload"]["n"] == 99);
}

TEST_CASE("a drop is reported to the plugin instead of vanishing") {
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));

    auto batches = q.drain();
    const auto& evs = batches[0].events;
    const nlohmann::json& last = evs.back();
    // A plugin_event and NOT a type of its own. onEvent (app.js:975) routes
    // exactly one type to the plugin host and appendLog's everything else, so a
    // new type would land in the Log with a repaint per event -- which is the
    // flood this whole queue exists to prevent, arriving by the back door.
    REQUIRE(last["type"] == "plugin_event");
    REQUIRE(last["plugin"] == "p");
    REQUIRE(last["capability"] == "udp");
    REQUIRE(last["ref"] == "p#1");
    REQUIRE(last["payload"]["dropped"] == 3);
}

TEST_CASE("the drop notice goes to the ref that overflowed so a plugin can tell which stream lost data") {
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));
    q.push("cli1", ev("p#2", 1));

    auto batches = q.drain();
    const auto& evs = batches[0].events;
    const nlohmann::json& last = evs.back();
    REQUIRE(last["ref"] == "p#1");
    // p#2 never overflowed, so it gets no notice at all.
    REQUIRE(std::count_if(evs.begin(), evs.end(), [](const nlohmann::json& e) {
                return e["payload"].contains("dropped");
            }) == 1);
}

TEST_CASE("the drop counter resets once reported so the next batch is honest") {
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));
    q.drain();
    q.push("cli1", ev("p#1", 6));

    auto batches = q.drain();
    REQUIRE(batches[0].events.size() == 1);
    REQUIRE(batches[0].events[0]["type"] == "plugin_event");
}

TEST_CASE("an event with no ref is queued and never dropped") {
    // plugins_changed-style pushes and one-shot replies carry no ref; bucketing
    // them together under the empty key must not make them evict each other.
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) {
        nlohmann::json j = ev("", i);
        j.erase("ref");
        q.push("cli1", j);
    }
    auto batches = q.drain();
    REQUIRE(batches[0].events.size() == 5);
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/plugin_event_queue.h` not found.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/plugin_event_queue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// Where plugin events wait between the thread that produced them and the Qt
// thread that writes them. Before this, every datagram was its own queued
// invoke plus its own write and flush; a lighting stream at Art-Net rates made
// that the busiest thing on the GUI thread. Batching costs one tick of latency
// and loses nothing.
//
// Dropping is the last resort, not the mechanism: it only happens when a ref
// has more than `depth` events still unwritten, which means the socket to that
// panel is not draining. The oldest go first -- in a stream of messages the
// newest is the one still worth having -- and the plugin is told how many.
class PluginEventQueue {
public:
    struct Batch {
        std::string client;
        std::vector<nlohmann::json> events;
    };

    explicit PluginEventQueue(std::size_t depth = 256) : depth_(depth) {}

    // Thread-safe: capabilities push from their own I/O threads.
    void push(const std::string& client, nlohmann::json payload);
    // Everything pending, grouped by client, in arrival order. Clears the queue
    // and appends, per ref that overflowed since the last drain, one ordinary
    // plugin_event carrying payload.dropped.
    std::vector<Batch> drain();
    bool empty() const;

private:
    struct Bucket {
        std::vector<nlohmann::json> events;
        std::size_t dropped{0};
        std::string plugin;       // remembered for the drop notice
        std::string capability;
    };
    struct ClientQueue {
        std::vector<std::string> order;            // refs in first-arrival order
        std::map<std::string, Bucket> buckets;     // by ref ("" = unrefed)
        std::vector<nlohmann::json> unrefed;
    };

    std::size_t depth_;
    std::map<std::string, ClientQueue> clients_;
    mutable std::mutex mutex_;
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the implementation**

Create `host/src/plugin_event_queue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/plugin_event_queue.h>

#include <algorithm>

namespace spectra::host {

void PluginEventQueue::push(const std::string& client, nlohmann::json payload) {
    std::lock_guard<std::mutex> lock(mutex_);
    ClientQueue& q = clients_[client];

    const std::string ref =
        payload.contains("ref") && payload["ref"].is_string() ? payload["ref"].get<std::string>() : "";
    if (ref.empty()) {
        // No ref means nothing addresses it and nothing can evict it: a reply
        // or a lifecycle notice is not a stream and has no newer version.
        q.unrefed.push_back(std::move(payload));
        return;
    }

    if (q.buckets.find(ref) == q.buckets.end()) q.order.push_back(ref);
    Bucket& b = q.buckets[ref];
    if (b.plugin.empty() && payload.contains("plugin") && payload["plugin"].is_string())
        b.plugin = payload["plugin"].get<std::string>();
    if (b.capability.empty() && payload.contains("capability") && payload["capability"].is_string())
        b.capability = payload["capability"].get<std::string>();

    b.events.push_back(std::move(payload));
    while (b.events.size() > depth_) {
        b.events.erase(b.events.begin());
        ++b.dropped;
    }
}

std::vector<PluginEventQueue::Batch> PluginEventQueue::drain() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Batch> out;
    for (auto& entry : clients_) {
        ClientQueue& q = entry.second;
        Batch batch;
        batch.client = entry.first;
        for (const std::string& ref : q.order) {
            Bucket& b = q.buckets[ref];
            for (auto& e : b.events) batch.events.push_back(std::move(e));
            b.events.clear();
        }
        for (auto& e : q.unrefed) batch.events.push_back(std::move(e));
        q.unrefed.clear();
        // Drop notices last: they describe the batch that just went out, and a
        // plugin reading them wants the surviving events first.
        for (const std::string& ref : q.order) {
            Bucket& b = q.buckets[ref];
            if (b.dropped == 0) continue;
            // Same envelope as any other event on this ref: the panel routes by
            // type and a second type would be logged instead of delivered.
            batch.events.push_back(nlohmann::json{{"type", "plugin_event"},
                                                  {"plugin", b.plugin},
                                                  {"capability", b.capability},
                                                  {"ref", ref},
                                                  {"payload", {{"dropped", b.dropped}}}});
            b.dropped = 0;
        }
        if (!batch.events.empty()) out.push_back(std::move(batch));
    }
    return out;
}

bool PluginEventQueue::empty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& entry : clients_) {
        if (!entry.second.unrefed.empty()) return false;
        for (const auto& b : entry.second.buckets)
            if (!b.second.events.empty() || b.second.dropped > 0) return false;
    }
    return true;
}

}  // namespace spectra::host
```

- [ ] **Step 5: Add both files to the test target**

In `host/CMakeLists.txt`, after `src/capability_registry.cpp` in the `spectra-host-tests` source list (line 22), add:

```cmake
    src/plugin_event_queue.cpp
```

and after `tests/test_capability_registry.cpp` (line 93), add:

```cmake
    tests/test_plugin_event_queue.cpp
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: all pass; total test cases up by 8.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/plugin_event_queue.h host/src/plugin_event_queue.cpp host/tests/test_plugin_event_queue.cpp host/CMakeLists.txt
git commit -m "feat(bridge): batch plugin events in a bounded queue instead of one write per datagram"
```

---

### Task 3: Drive the queue from `BridgeServer`

**Files:**
- Modify: `host/src/bridge_server.h` (members)
- Modify: `host/src/bridge_server.cpp:532-545` (`push_plugin_event`), `start()`
- Modify: `host/CMakeLists.txt` (plugin target sources)

**Interfaces:**
- Consumes: `PluginEventQueue::push`, `PluginEventQueue::drain` from Task 2.
- Produces: `BridgeServer::push_plugin_event(const std::string& client_id, const nlohmann::json& payload)` — unchanged signature, so no capability written against it changes. Every later task calls it through the `EventSink` lambda in `plugin_main.cpp`.

- [ ] **Step 1: Add the members**

In `host/src/bridge_server.h`, alongside the existing private members, add:

```cpp
    // Plugin events are batched: see plugin_event_queue.h for why. The timer is
    // single-shot and rearmed only while there is something waiting, so an idle
    // panel costs no wakeups at all.
    static constexpr int kPluginFlushMs = 20;
    PluginEventQueue plugin_events_;
    QTimer* plugin_flush_timer_{nullptr};
    std::atomic<bool> plugin_flush_armed_{false};
    void flush_plugin_events();
```

and at the top of the file add the includes `#include <atomic>`, `#include <QTimer>` and `#include <spectra_host/plugin_event_queue.h>`.

- [ ] **Step 2: Create the timer in `start()`**

In `BridgeServer::start()`, before the `return` that reports success, add:

```cpp
    if (!plugin_flush_timer_) {
        plugin_flush_timer_ = new QTimer(this);
        plugin_flush_timer_->setSingleShot(true);
        plugin_flush_timer_->setInterval(kPluginFlushMs);
        connect(plugin_flush_timer_, &QTimer::timeout, this,
                &BridgeServer::flush_plugin_events);
    }
```

- [ ] **Step 3: Rewrite `push_plugin_event` and add the flush**

Replace `BridgeServer::push_plugin_event` (`bridge_server.cpp:532-545`) with:

```cpp
void BridgeServer::push_plugin_event(const std::string& client_id, const nlohmann::json& payload) {
    if (client_id.empty()) return;
    plugin_events_.push(client_id, payload);
    // One hop per burst, not per event. exchange() means a thousand datagrams
    // arriving inside a single tick post exactly one invoke between them.
    if (plugin_flush_armed_.exchange(true)) return;
    QMetaObject::invokeMethod(this, [this] {
        if (plugin_flush_timer_) plugin_flush_timer_->start();
        else flush_plugin_events();
    }, Qt::QueuedConnection);
}

// Qt thread only: called by the flush timer.
void BridgeServer::flush_plugin_events() {
    plugin_flush_armed_.store(false);
    for (const auto& batch : plugin_events_.drain()) {
        std::string frames;
        for (const auto& ev : batch.events)
            frames += sse_frame_json(dump_for_wire(ev), next_event_id_++);
        // One write and one flush for the whole batch: the per-event pair was
        // the cost that made a high-rate listener expensive on this thread.
        write_to(batch.client, frames);
    }
    // Anything that arrived while draining rearms us; without this a burst that
    // straddles the tick would sit until the next push woke the timer.
    //
    // The timer is checked BEFORE the exchange on purpose: with the operands the
    // other way round, a null timer would leave the flag latched at true and
    // every later push would short-circuit, so nothing would ever be delivered
    // again.
    if (plugin_flush_timer_ && !plugin_events_.empty() && !plugin_flush_armed_.exchange(true))
        plugin_flush_timer_->start();
}
```

- [ ] **Step 4: Add the source to the plugin target**

In `host/CMakeLists.txt`, in the `spectra-obs` source list after `src/capability_registry.cpp`, add:

```cmake
        src/plugin_event_queue.cpp
```

- [ ] **Step 5: Build both targets**

Run: `cmake --build host/build --config Debug` and `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: both succeed. `host\build\Debug\spectra-host-tests.exe` still passes in full.

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_server.h host/src/bridge_server.cpp host/CMakeLists.txt
git commit -m "feat(bridge): drain plugin events on a tick so a high-rate listener costs one write per client"
```

---

### Task 4: `ctx.local`

**Files:**
- Modify: `host/data/ui/plugin_api.js:62-120`
- Modify: `host/data/ui/app.js:50-57`
- Test: `host/data/ui/plugin_api.test.mjs` (create if absent — check first)

**Interfaces:**
- Produces: `ctx.local` — a boolean on the plugin context, `true` when the panel was opened from the booth machine.

- [ ] **Step 1: Check whether the test file exists**

Run: `ls host/data/ui/plugin_api.test.mjs`
If it does not exist, create it with the SPDX header and the imports the test below needs.

- [ ] **Step 2: Write the failing test**

Append to `host/data/ui/plugin_api.test.mjs`:

```js
test("ctx.local tells a plugin whether the machine capabilities are reachable", () => {
  // fs, process and serial are booth-only (bridge_routes.cpp). Without this a
  // plugin could only find out by calling and reading a 403, which means every
  // plugin has to fail once to learn where it is running.
  const deps = {
    registry: createRegistry(),
    postCmd: async () => ({ ok: true }),
    getState: () => ({ show: {} }),
    notice: () => {},
    onError: () => {},
    local: true,
  };
  const { ctx } = createContext("p", deps);
  assert.equal(ctx.local, true);

  const { ctx: remote } = createContext("p", { ...deps, local: false });
  assert.equal(remote.local, false);

  const { ctx: unset } = createContext("p", { ...deps, local: undefined });
  assert.equal(unset.local, false);   // absent means "assume not the booth"
});
```

- [ ] **Step 3: Run test to verify it fails**

Run: `cd host/data/ui && node --test plugin_api.test.mjs`
Expected: FAIL — `ctx.local` is `undefined`, so the first assertion reports `undefined !== true`.

- [ ] **Step 4: Add the property**

In `host/data/ui/plugin_api.js`, in the `createContext` destructuring (line 22), add `local` :

```js
  const { registry, postCmd, getState, notice, onError, local } = deps;
```

and in the `ctx` object, right after `id: pluginId,` (line 63):

```js
    // True when the panel is served from the booth machine. fs and process are
    // loopback-only at the bridge, so from a tablet those calls answer "local
    // only" -- a plugin that checks this can degrade on purpose instead of
    // learning where it is by failing. Deliberately NOT the list of capability
    // names: what exists is a question the manifest answers later.
    local: local === true,
```

- [ ] **Step 5: Run test to verify it passes**

Run: `cd host/data/ui && node --test plugin_api.test.mjs`
Expected: PASS.

- [ ] **Step 6: Feed it from the panel — moving the declaration first**

`IS_LOCAL` is declared at `app.js:76` (`const IS_LOCAL = ["127.0.0.1", "localhost"].includes(location.hostname);`) and the `createPluginHost({...})` call is at line 50. Both run at module evaluation, and a `const` read before its declaration is a **ReferenceError**, not `undefined` — the panel would not boot at all.

So do it in this order:

1. Cut the `IS_LOCAL` line and its two-line comment from line 75-76 and paste them **above** the `const pluginHost = createPluginHost({` line.
2. Then add to that call's object:

```js
  local: IS_LOCAL,
```

3. Confirm nothing else read `IS_LOCAL` between the old and new positions: run `grep -n "IS_LOCAL" host/data/ui/app.js` and check every hit is now below the declaration.

- [ ] **Step 7: Run the full UI suite**

Run: `cd host/data/ui && node --test *.test.mjs`
Expected: all pass.

- [ ] **Step 8: Commit**

```bash
git add host/data/ui/plugin_api.js host/data/ui/app.js host/data/ui/plugin_api.test.mjs
git commit -m "feat(plugins): let a plugin ask whether it is running in the booth"
```

---

### Task 5: The `Async` seam

**Files:**
- Create: `host/include/spectra_host/async_runner.h`

**Interfaces:**
- Produces: `using Async = std::function<void(std::function<void()>)>;` in `spectra::host`. Tasks 6 and 11 take one in their constructor. In tests it runs the job inline or stores it for manual pumping; in `plugin_main.cpp` it hands the job to `QThreadPool`.

- [ ] **Step 1: Write the header**

Create `host/include/spectra_host/async_runner.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>

namespace spectra::host {

// Run this off the calling thread. Capability dispatch happens on the Qt thread
// (bridge_server.cpp:258), so anything that reads a file or waits on an OS
// handle has to leave that thread or it freezes the whole interface for as long
// as it takes. The job owns everything it touches; nothing is handed back
// except through the capability's event sink, which is thread-safe by contract.
using Async = std::function<void(std::function<void()>)>;

}  // namespace spectra::host
```

- [ ] **Step 2: Commit**

```bash
git add host/include/spectra_host/async_runner.h
git commit -m "feat(capabilities): name the seam that keeps blocking work off the Qt thread"
```

---

### Task 6: `fs` capability

**Files:**
- Create: `host/include/spectra_host/fs_capability.h`
- Create: `host/src/fs_capability.cpp`
- Create: `host/tests/test_fs_capability.cpp`
- Modify: `host/CMakeLists.txt` (both targets)

**Interfaces:**
- Consumes: `Async` (Task 5); `kErrTooLarge`/`kErrNotFound`/`kErrDenied` (Task 1); `Capability`, `CapabilityCall`, `CapabilityResult` (`capability_registry.h`).
- Produces: `class FsCapability : public Capability` with `FsCapability(Async async, EventSink sink)` where `using EventSink = std::function<void(const std::string& client, const nlohmann::json& payload)>` — the same alias shape `HttpCapability` and `MidiCapability` already use. Task 13 registers it under the name `"fs"`.

Method contract:

| Method | Sync? | Args | Answer |
|---|---|---|---|
| `list` | yes | `{path}` | `result: {entries:[{name, dir, size}]}` |
| `read` | no | `{path}` + handler | events `{path, seq, data:[ints]}` per 64 KB chunk, then `{path, eof:true, total}`; or `{path, error}` |
| `write` | no | `{path, data:[ints], append?}` + handler | event `{path, written}` or `{path, error}` |

**Why `read` is chunked, and what it costs on the way in.** A byte becomes up to four characters as a JSON integer plus its comma, so the wire is roughly four times the file. Two consequences the first draft of this plan had wrong:

- A 4 MB read delivered as one event is a ~16 MB SSE frame written and flushed on the Qt thread in one go. Chunking at 64 KB turns it into 64 events the batching queue already handles, none of them large, and `seq` lets a plugin notice a gap if its stream ever did overflow (`payload.dropped` on the same ref).
- In the other direction the ceiling is not `kMaxReadBytes` at all: it is the 1 MB request buffer (`bridge_http.h:23`) divided by that same factor, so **`fs.write` tops out near 250 KB of real bytes** and a bigger one answers `too_large` from Task 1. That is a product limit worth stating rather than discovering; chunked writes are the same shape as chunked reads and are left for the phase that needs them.

- [ ] **Step 1: Write the failing tests**

Create `host/tests/test_fs_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fs_capability.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;

namespace {

// Runs the job when told to, so a test can assert that dispatch returned
// BEFORE any disk work happened -- which is the whole point of the seam.
struct ManualAsync {
    std::vector<std::function<void()>> jobs;
    Async runner() { return [this](std::function<void()> j) { jobs.push_back(std::move(j)); }; }
    void run_all() {
        auto pending = std::move(jobs);
        jobs.clear();
        for (auto& j : pending) j();
    }
};

std::filesystem::path temp_dir(const std::string& name) {
    auto p = std::filesystem::temp_directory_path() / ("spectra-fs-" + name);
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p;
}

CapabilityCall fs_call(const std::string& method, nlohmann::json args, const std::string& ref = "p#1") {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "p";
    c.capability = "fs";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}

}  // namespace

TEST_CASE("fs list answers in the call because a directory listing is bounded") {
    auto dir = temp_dir("list");
    std::ofstream(dir / "a.txt") << "hi";
    std::filesystem::create_directories(dir / "sub");

    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call("list", {{"path", dir.string()}}));
    REQUIRE(r.ok);
    REQUIRE(r.result["entries"].size() == 2);
    REQUIRE(async.jobs.empty());   // no worker needed
}

TEST_CASE("fs list on a path that is not there says not_found and not bad_args") {
    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call("list", {{"path", (std::filesystem::temp_directory_path() / "spectra-nope-xyz").string()}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("fs read returns before touching the disk and delivers on the ref") {
    auto dir = temp_dir("read");
    std::ofstream(dir / "b.bin", std::ios::binary) << "AB";

    ManualAsync async;
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string& c, const nlohmann::json& p) {
        pushed.push_back({c, p});
    });

    auto r = cap.call(fs_call("read", {{"path", (dir / "b.bin").string()}}));
    REQUIRE(r.ok);
    REQUIRE(pushed.empty());          // nothing read yet: the answer is async
    REQUIRE(async.jobs.size() == 1);

    async.run_all();
    REQUIRE(pushed.size() == 2);      // one chunk, then the end marker
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["ref"] == "p#1");
    REQUIRE(pushed[0].second["capability"] == "fs");
    REQUIRE(pushed[0].second["payload"]["seq"] == 0);
    // Bytes as integers, the same shape midi uses. A string would have to pick
    // an encoding, and file bytes have none.
    REQUIRE(pushed[0].second["payload"]["data"] == nlohmann::json::array({65, 66}));
    REQUIRE(pushed[1].second["payload"]["eof"] == true);
    REQUIRE(pushed[1].second["payload"]["total"] == 2);
}

TEST_CASE("a file bigger than one chunk arrives as several numbered chunks and one end marker") {
    // Without the sequence number a plugin cannot tell a complete file from one
    // that lost a chunk to an overflowing stream -- it would just write a
    // shorter file and never know.
    auto dir = temp_dir("chunks");
    {
        std::ofstream f(dir / "m.bin", std::ios::binary);
        std::vector<char> chunk(FsCapability::kChunkBytes, 'z');
        f.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        f.write(chunk.data(), 10);
    }

    ManualAsync async;
    std::vector<nlohmann::json> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(fs_call("read", {{"path", (dir / "m.bin").string()}})).ok);
    async.run_all();

    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[0]["payload"]["seq"] == 0);
    REQUIRE(pushed[0]["payload"]["data"].size() == FsCapability::kChunkBytes);
    REQUIRE(pushed[1]["payload"]["seq"] == 1);
    REQUIRE(pushed[1]["payload"]["data"].size() == 10);
    REQUIRE(pushed[2]["payload"]["eof"] == true);
    REQUIRE(pushed[2]["payload"]["total"] == FsCapability::kChunkBytes + 10);
}

TEST_CASE("fs read of a file over the ceiling says too_large instead of loading it") {
    auto dir = temp_dir("big");
    {
        std::ofstream f(dir / "big.bin", std::ios::binary);
        std::vector<char> chunk(1024 * 1024, 'x');
        for (int i = 0; i < 5; ++i) f.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    }

    ManualAsync async;
    std::vector<nlohmann::json> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(fs_call("read", {{"path", (dir / "big.bin").string()}})).ok);
    async.run_all();
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["error"] == std::string(kErrTooLarge));
    REQUIRE_FALSE(pushed[0]["payload"].contains("data"));
}

TEST_CASE("fs write puts the bytes on disk and reports how many") {
    auto dir = temp_dir("write");
    ManualAsync async;
    std::vector<nlohmann::json> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    auto path = (dir / "out.bin").string();
    REQUIRE(cap.call(fs_call("write", {{"path", path}, {"data", {104, 105}}})).ok);
    async.run_all();

    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["written"] == 2);
    std::ifstream f(path, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    REQUIRE(content == "hi");
}

TEST_CASE("fs write refuses a byte outside 0-255 rather than truncating it") {
    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call("write", {{"path", "x"}, {"data", {104, 999}}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBadArgs));
}

TEST_CASE("an fs result for a panel that already left is dropped") {
    auto dir = temp_dir("gone");
    std::ofstream(dir / "c.bin", std::ios::binary) << "Z";

    ManualAsync async;
    int pushes = 0;
    FsCapability cap(async.runner(), [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(fs_call("read", {{"path", (dir / "c.bin").string()}})).ok);
    cap.release("cli1", "");
    async.run_all();
    REQUIRE(pushes == 0);
}

TEST_CASE("fs refuses a call with no path or an unknown method") {
    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(fs_call("list", nlohmann::json::object())).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(fs_call("delete", {{"path", "x"}})).error == std::string(kErrUnknownMethod));
    auto no_ref = fs_call("read", {{"path", "x"}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));   // the answer would have nowhere to go
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/fs_capability.h` not found.

- [ ] **Step 3: Write the header**

Create `host/include/spectra_host/fs_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/async_runner.h>
#include <spectra_host/capability_registry.h>

namespace spectra::host {

// The filesystem for plugins: no folder restriction, by decision (trust model
// is the enabled switch and safe mode, not a permission dialog). The bridge
// keeps this booth-only, which is a limit on who may ask, not on what a plugin
// may do.
//
// list is synchronous because a directory read is bounded; read and write are
// not, so they answer on the ref.
class FsCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    // A read that loads the file, escapes it to JSON and writes it out would do
    // all three on whichever thread it landed on; 4 MB is the point past which
    // that stops being a capability and becomes a stall.
    static constexpr std::size_t kMaxReadBytes = 4u * 1024u * 1024u;
    // And even under the ceiling it goes out in pieces: a byte costs up to four
    // characters as a JSON integer, so one event for a whole file is a frame
    // four times its size written and flushed in a single go.
    static constexpr std::size_t kChunkBytes = 64u * 1024u;

    FsCapability(Async async, EventSink sink)
        : async_(std::move(async)), sink_(std::move(sink)) {}
    ~FsCapability() override;
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct InFlight {
        std::string client;
        std::string plugin;
        std::string ref;
    };
    // Split in two because a read now delivers more than once: consuming the
    // flight on the first chunk would make every chunk after it look like a
    // reply for a panel that had left, and the file would silently truncate.
    bool alive(const InFlight& f);        // does not consume
    bool finish(const InFlight& f);       // consumes; the last word on this ref
    void deliver(const InFlight& f, nlohmann::json payload);

    Async async_;
    EventSink sink_;
    std::vector<InFlight> flights_;
    std::mutex mutex_;
};

}  // namespace spectra::host
```

- [ ] **Step 4: Write the implementation**

Create `host/src/fs_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/fs_capability.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace spectra::host {

CapabilityResult FsCapability::call(const CapabilityCall& c) {
    if (c.method != "list" && c.method != "read" && c.method != "write")
        return CapabilityResult::bad(kErrUnknownMethod);
    if (!c.args.contains("path") || !c.args["path"].is_string() ||
        c.args["path"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);
    const std::string path = c.args["path"].get<std::string>();

    if (c.method == "list") {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return CapabilityResult::bad(kErrNotFound);
        // Listing a file is a mistake in the plugin, not a refusal by the OS,
        // and answering "denied" would send it looking for a permission problem
        // that is not there.
        if (!std::filesystem::is_directory(path, ec)) return CapabilityResult::bad(kErrBadArgs);
        std::filesystem::directory_iterator it(path, ec);
        if (ec) return CapabilityResult::bad(kErrDenied);
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& e : it) {
            std::error_code sec;
            const bool dir = e.is_directory(sec);
            entries.push_back({{"name", e.path().filename().string()},
                               {"dir", dir},
                               {"size", dir ? 0 : static_cast<long long>(e.file_size(sec))}});
        }
        return CapabilityResult::good(nlohmann::json{{"entries", std::move(entries)}});
    }

    // Everything below is asynchronous, so it needs somewhere to answer.
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);

    std::vector<char> payload;
    bool append = false;
    if (c.method == "write") {
        if (!c.args.contains("data") || !bytes_from_json(c.args["data"], payload))
            return CapabilityResult::bad(kErrBadArgs);
        if (c.args.contains("append")) {
            if (!c.args["append"].is_boolean()) return CapabilityResult::bad(kErrBadArgs);
            append = c.args["append"].get<bool>();
        }
    }

    const InFlight flight{c.client, c.plugin, c.ref};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        flights_.push_back(flight);
    }

    if (c.method == "read") {
        async_([this, flight, path] {
            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrNotFound}});
                return;
            }
            const auto size = std::filesystem::file_size(path, ec);
            if (ec) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrDenied}});
                return;
            }
            if (size > kMaxReadBytes) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrTooLarge}});
                return;
            }
            std::ifstream f(path, std::ios::binary);
            if (!f) {
                if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrDenied}});
                return;
            }
            std::vector<char> buf(kChunkBytes);
            long long seq = 0;
            long long total = 0;
            while (f) {
                f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
                const std::streamsize got = f.gcount();
                if (got <= 0) break;
                // Checked between chunks, not only at the start: a panel can
                // leave halfway through a big file and the rest of the read is
                // then work nobody is waiting for.
                if (!alive(flight)) return;
                nlohmann::json data =
                    bytes_to_json(reinterpret_cast<const unsigned char*>(buf.data()),
                                  static_cast<std::size_t>(got));
                deliver(flight, {{"path", path}, {"seq", seq++}, {"data", std::move(data)}});
                total += got;
            }
            if (finish(flight))
                deliver(flight, {{"path", path}, {"eof", true}, {"total", total}});
        });
        return CapabilityResult::good();
    }

    async_([this, flight, path, payload, append] {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
        std::ofstream f(path, std::ios::binary |
                                  (append ? std::ios::app : std::ios::trunc));
        if (!f) {
            if (finish(flight)) deliver(flight, {{"path", path}, {"error", kErrDenied}});
            return;
        }
        if (!payload.empty()) f.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        f.flush();
        const bool bad = !f;
        if (!finish(flight)) return;
        if (bad) deliver(flight, {{"path", path}, {"error", kErrDenied}});
        else deliver(flight, {{"path", path}, {"written", static_cast<long long>(payload.size())}});
    });
    return CapabilityResult::good();
}

// The ownership check is the caller's now: a read delivers many times and only
// the last of them may consume the flight.
void FsCapability::deliver(const InFlight& f, nlohmann::json payload) {
    if (!sink_) return;
    sink_(f.client, nlohmann::json{{"type", "plugin_event"},
                                   {"plugin", f.plugin},
                                   {"capability", "fs"},
                                   {"ref", f.ref},
                                   {"payload", std::move(payload)}});
}

bool FsCapability::alive(const InFlight& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::any_of(flights_.begin(), flights_.end(), [&](const InFlight& x) {
        return x.client == f.client && x.plugin == f.plugin && x.ref == f.ref;
    });
}

bool FsCapability::finish(const InFlight& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(flights_.begin(), flights_.end(), [&](const InFlight& x) {
        return x.client == f.client && x.plugin == f.plugin && x.ref == f.ref;
    });
    if (it == flights_.end()) return false;
    flights_.erase(it);
    return true;
}

// Anything still queued on the worker pool will find no flight and deliver
// nothing. The pool itself is drained by the module before the bridge goes
// away (plugin_main.cpp); this is the half that does not depend on that order.
FsCapability::~FsCapability() {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.clear();
}

void FsCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return (client.empty() || f.client == client) &&
                                             (plugin.empty() || f.plugin == plugin);
                                  }),
                   flights_.end());
}

void FsCapability::close_ref(const std::string& client, const std::string& plugin,
                             const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    flights_.erase(std::remove_if(flights_.begin(), flights_.end(),
                                  [&](const InFlight& f) {
                                      return f.client == client && f.plugin == plugin &&
                                             f.ref == ref;
                                  }),
                   flights_.end());
}

}  // namespace spectra::host
```

- [ ] **Step 5: Add to both targets**

In `host/CMakeLists.txt`, add `src/fs_capability.cpp` to the `spectra-host-tests` source list (after `src/http_capability.cpp`) and to the `spectra-obs` list (same place). Add `tests/test_fs_capability.cpp` to the test list.

- [ ] **Step 6: Run tests to verify they pass**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: all pass; 10 new test cases.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/fs_capability.h host/src/fs_capability.cpp host/tests/test_fs_capability.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): fs read/write/list for plugins, with the blocking half off the Qt thread"
```

---

### Task 7: `udp` seam and capability

**Files:**
- Create: `host/include/spectra_host/udp_socket.h`
- Create: `host/include/spectra_host/udp_capability.h`
- Create: `host/src/udp_capability.cpp`
- Create: `host/tests/fake_udp_socket.h`
- Create: `host/tests/test_udp_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: `Capability`, error constants, `EventSink` shape.
- Produces:
  - `struct UdpEndpoint { std::string host; int port{0}; };`
  - `class UdpSocket` with `virtual bool bind(int port, const std::string& iface, std::string& error)`, `virtual bool send(const std::string& host, int port, const std::vector<unsigned char>& data, std::string& error)`, `virtual bool join(const std::string& group, const std::string& iface, std::string& error)`, `virtual bool leave(const std::string& group, std::string& error)`, `virtual void set_broadcast(bool on)`, `virtual void on_datagram(std::function<void(const UdpEndpoint&, const std::vector<unsigned char>&)>)`.
  - `class UdpSocketFactory` with `virtual std::unique_ptr<UdpSocket> create() = 0;`
  - `class UdpCapability : public Capability` with `UdpCapability(UdpSocketFactory* factory, EventSink sink)`.

Method contract:

| Method | Sync? | Args | Answer |
|---|---|---|---|
| `send` | yes | `{host, port, data:[ints], iface?, broadcast?}` | `ok` |
| `listen` | yes (bind is bounded) | `{port, iface?, group?}` + handler | `result: {port}`; events `{host, port, data:[ints]}` |
| `join` | yes | `{ref, group, iface?}` | `ok` |
| `leave` | yes | `{ref, group}` | `ok` |

- [ ] **Step 1: Write the seam header**

Create `host/include/spectra_host/udp_socket.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct UdpEndpoint {
    std::string host;
    int port{0};
};

// One UDP socket. Not the one OSC uses: RealOscSender builds a QUdpSocket on
// the stack per send and never binds, so it cannot receive, and its send path
// resolves a named show destination a plugin does not have. This is a socket a
// plugin owns by ref for as long as it wants it.
class UdpSocket {
public:
    virtual ~UdpSocket() = default;
    // iface empty means the default route. A booth with a separate lighting NIC
    // needs to say which one, or a broadcast leaves by whichever the OS picked.
    virtual bool bind(int port, const std::string& iface, std::string& error) = 0;
    virtual bool send(const std::string& host, int port,
                      const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual bool join(const std::string& group, const std::string& iface,
                      std::string& error) = 0;
    virtual bool leave(const std::string& group, std::string& error) = 0;
    virtual void set_broadcast(bool on) = 0;
    using Receiver =
        std::function<void(const UdpEndpoint& from, const std::vector<unsigned char>& data)>;
    virtual void on_datagram(Receiver r) = 0;
};

class UdpSocketFactory {
public:
    virtual ~UdpSocketFactory() = default;
    virtual std::unique_ptr<UdpSocket> create() = 0;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the fake**

Create `host/tests/fake_udp_socket.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/udp_socket.h>

namespace spectra::host {

struct FakeUdpState {
    struct Sent {
        std::string host;
        int port;
        std::vector<unsigned char> data;
    };
    std::vector<Sent> sent;
    std::vector<int> bound_ports;
    std::vector<std::string> joined;
    std::vector<std::string> ifaces;
    bool broadcast{false};
    // Set to make the next bind fail, the way a port already taken by another
    // process would.
    std::string bind_error;
    UdpSocket::Receiver receiver;
};

class FakeUdpSocket : public UdpSocket {
public:
    explicit FakeUdpSocket(FakeUdpState* st) : st_(st) {}
    bool bind(int port, const std::string& iface, std::string& error) override {
        if (!st_->bind_error.empty()) { error = st_->bind_error; return false; }
        st_->bound_ports.push_back(port);
        st_->ifaces.push_back(iface);
        return true;
    }
    bool send(const std::string& host, int port, const std::vector<unsigned char>& data,
              std::string& error) override {
        (void)error;
        st_->sent.push_back({host, port, data});
        return true;
    }
    bool join(const std::string& group, const std::string& iface, std::string& error) override {
        (void)iface;
        (void)error;
        st_->joined.push_back(group);
        return true;
    }
    bool leave(const std::string& group, std::string& error) override {
        (void)error;
        st_->joined.erase(std::remove(st_->joined.begin(), st_->joined.end(), group),
                          st_->joined.end());
        return true;
    }
    void set_broadcast(bool on) override { st_->broadcast = on; }
    void on_datagram(Receiver r) override { st_->receiver = std::move(r); }

private:
    FakeUdpState* st_;
};

class FakeUdpSocketFactory : public UdpSocketFactory {
public:
    explicit FakeUdpSocketFactory(FakeUdpState* st) : st_(st) {}
    std::unique_ptr<UdpSocket> create() override {
        ++created;
        return std::make_unique<FakeUdpSocket>(st_);
    }
    int created{0};

private:
    FakeUdpState* st_;
};

}  // namespace spectra::host
```

- [ ] **Step 3: Write the failing tests**

Create `host/tests/test_udp_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/udp_capability.h>

#include "fake_udp_socket.h"

using namespace spectra::host;

namespace {
CapabilityCall udp_call(const std::string& method, nlohmann::json args,
                        const std::string& ref = "p#1", const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "udp";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("udp send puts the bytes on the wire without opening a named resource") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    auto r = cap.call(udp_call("send", {{"host", "10.0.0.5"}, {"port", 6454},
                                        {"data", {0, 1, 255}}}, ""));
    REQUIRE(r.ok);
    REQUIRE(st.sent.size() == 1);
    REQUIRE(st.sent[0].host == "10.0.0.5");
    REQUIRE(st.sent[0].port == 6454);
    REQUIRE(st.sent[0].data == std::vector<unsigned char>{0, 1, 255});
}

TEST_CASE("udp send asks for broadcast explicitly and names the interface") {
    // A booth with a lighting NIC has more than one route; leaving it to the OS
    // sends the show's Art-Net out of whichever it liked.
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("send", {{"host", "255.255.255.255"}, {"port", 6454},
                                       {"data", {1}}, {"broadcast", true},
                                       {"iface", "192.168.20.4"}}, "")).ok);
    REQUIRE(st.broadcast);
    REQUIRE(st.ifaces.size() == 1);
    REQUIRE(st.ifaces[0] == "192.168.20.4");
}

TEST_CASE("udp listen binds and hands each datagram to the ref that opened it") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    UdpCapability cap(&factory, [&pushed](const std::string& c, const nlohmann::json& p) {
        pushed.push_back({c, p});
    });

    auto r = cap.call(udp_call("listen", {{"port", 5568}}));
    REQUIRE(r.ok);
    REQUIRE(r.result["port"] == 5568);
    REQUIRE(st.bound_ports == std::vector<int>{5568});
    REQUIRE(st.receiver);

    st.receiver(UdpEndpoint{"10.0.0.9", 1234}, std::vector<unsigned char>{7, 8});
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["ref"] == "p#1");
    REQUIRE(pushed[0].second["capability"] == "udp");
    REQUIRE(pushed[0].second["payload"]["host"] == "10.0.0.9");
    REQUIRE(pushed[0].second["payload"]["port"] == 1234);
    REQUIRE(pushed[0].second["payload"]["data"] == nlohmann::json::array({7, 8}));
}

TEST_CASE("a second listener on a port the host already gave out is told busy") {
    // A bound UDP port has exactly one owner in the OS. Two panels running the
    // same plugin both ask; the model allows two owners and the system does not.
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli1")).ok);
    auto r = cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli2"));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBusy));
}

TEST_CASE("two listeners on one multicast port are allowed because that is how sACN is received") {
    // The exclusivity rule must not refuse the case multicast was added for.
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}, {"group", "239.255.0.1"}},
                              "p#1", "cli1")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}, {"group", "239.255.0.2"}},
                              "p#1", "cli2")).ok);
    // A unicast bind on that same port is still refused.
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#2", "cli3")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#3", "cli3")).error ==
            std::string(kErrBusy));
}

TEST_CASE("a bind the operating system refuses is reported as busy and not as ok") {
    FakeUdpState st;
    st.bind_error = "address in use";
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    auto r = cap.call(udp_call("listen", {{"port", 5568}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBusy));
}

TEST_CASE("udp joins a multicast group on the socket the ref names") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}})).ok);
    REQUIRE(cap.call(udp_call("join", {{"ref", "p#1"}, {"group", "239.255.0.1"}}, "")).ok);
    REQUIRE(st.joined == std::vector<std::string>{"239.255.0.1"});
    REQUIRE(cap.call(udp_call("leave", {{"ref", "p#1"}, {"group", "239.255.0.1"}}, "")).ok);
    REQUIRE(st.joined.empty());
}

TEST_CASE("joining a group on a ref that was never opened says not_found") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(udp_call("join", {{"ref", "p#7"}, {"group", "239.255.0.1"}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("closing a listener frees the port for the next asker") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli1")).ok);
    cap.close_ref("cli1", "p", "p#1");
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli2")).ok);
}

TEST_CASE("a panel leaving closes its listeners and leaves another panel alone") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5569}}, "p#1", "cli2")).ok);
    cap.release("cli1", "");
    // cli1's port is free again; cli2's is still taken.
    REQUIRE(cap.call(udp_call("listen", {{"port", 5568}}, "p#2", "cli3")).ok);
    REQUIRE(cap.call(udp_call("listen", {{"port", 5569}}, "p#2", "cli3")).error ==
            std::string(kErrBusy));
}

TEST_CASE("udp refuses bad arguments and unknown methods") {
    FakeUdpState st;
    FakeUdpSocketFactory factory(&st);
    UdpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(udp_call("send", {{"port", 1}, {"data", {1}}}, "")).error ==
            std::string(kErrBadArgs));                                    // no host
    REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"data", {1}}}, "")).error ==
            std::string(kErrBadArgs));                                    // no port
    REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"port", 70000}, {"data", {1}}}, "")).error ==
            std::string(kErrBadArgs));                                    // port out of range
    REQUIRE(cap.call(udp_call("send", {{"host", "h"}, {"port", 1}, {"data", {300}}}, "")).error ==
            std::string(kErrBadArgs));                                    // not a byte
    auto no_ref = udp_call("listen", {{"port", 5568}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));          // nowhere to deliver
    REQUIRE(cap.call(udp_call("broadcast", {{"host", "h"}}, "")).error ==
            std::string(kErrUnknownMethod));
}
```

- [ ] **Step 4: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/udp_capability.h` not found.

- [ ] **Step 5: Write the capability header**

Create `host/include/spectra_host/udp_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/udp_socket.h>

namespace spectra::host {

// Raw UDP for plugins: the primitive under Art-Net, sACN and every one-way show
// protocol, so a new protocol is a plugin rather than a cue type in the core.
//
// Reachable from the LAN by the bridge's allow-list, deliberately: it is remote
// control, and the consequence is written down -- anyone on the network holding
// the token can make this machine emit arbitrary datagrams anywhere.
class UdpCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    UdpCapability(UdpSocketFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Listener {
        std::string client;
        std::string plugin;
        std::string ref;
        int port{0};
        std::string iface;
        std::string group;   // non-empty means a shared multicast bind
        std::unique_ptr<UdpSocket> sock;
    };
    // Sending needs a socket too, but not a named one. Kept per interface so a
    // plugin blasting the default route does not reopen a socket per datagram.
    struct Sender {
        std::string iface;
        bool broadcast{false};
        std::unique_ptr<UdpSocket> sock;
    };

    CapabilityResult do_send(const CapabilityCall& c);
    CapabilityResult do_listen(const CapabilityCall& c);
    CapabilityResult do_group(const CapabilityCall& c, bool join);
    UdpSocket* sender_for(const std::string& iface, bool broadcast, std::string& error);

    UdpSocketFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Listener>> listeners_;
    std::vector<Sender> senders_;
    std::mutex mutex_;
};

}  // namespace spectra::host
```

- [ ] **Step 6: Write the implementation**

Create `host/src/udp_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/udp_capability.h>

#include <algorithm>

namespace spectra::host {
namespace {

bool port_from_json(const nlohmann::json& args, const char* key, int& out) {
    if (!args.contains(key) || !args[key].is_number_integer()) return false;
    const long long p = args[key].get<long long>();
    if (p < 1 || p > 65535) return false;
    out = static_cast<int>(p);
    return true;
}

std::string opt_string(const nlohmann::json& args, const char* key) {
    if (!args.contains(key) || !args[key].is_string()) return {};
    return args[key].get<std::string>();
}

}  // namespace

CapabilityResult UdpCapability::call(const CapabilityCall& c) {
    if (c.method == "send") return do_send(c);
    if (c.method == "listen") return do_listen(c);
    if (c.method == "join") return do_group(c, true);
    if (c.method == "leave") return do_group(c, false);
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult UdpCapability::do_send(const CapabilityCall& c) {
    const std::string host = opt_string(c.args, "host");
    if (host.empty()) return CapabilityResult::bad(kErrBadArgs);
    int port = 0;
    if (!port_from_json(c.args, "port", port)) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);
    bool broadcast = false;
    if (c.args.contains("broadcast")) {
        if (!c.args["broadcast"].is_boolean()) return CapabilityResult::bad(kErrBadArgs);
        broadcast = c.args["broadcast"].get<bool>();
    }
    const std::string iface = opt_string(c.args, "iface");

    std::lock_guard<std::mutex> lock(mutex_);
    std::string error;
    UdpSocket* sock = sender_for(iface, broadcast, error);
    if (!sock) return CapabilityResult::bad(error.empty() ? kErrDenied : kErrBusy);
    if (!sock->send(host, port, data, error)) return CapabilityResult::bad(kErrDenied);
    return CapabilityResult::good();
}

// Always bound, on an ephemeral port when no interface was named. Binding to a
// specific local address is what picks the route on a machine with a separate
// lighting NIC; binding to nothing at all still creates the descriptor, which
// set_broadcast needs to exist before it can set an option on it.
//
// Send sockets are not owned by (client, plugin): nothing addresses them, they
// are not handed out as refs, and there is at most one per interface. release()
// deliberately leaves them alone.
UdpSocket* UdpCapability::sender_for(const std::string& iface, bool broadcast,
                                     std::string& error) {
    auto it = std::find_if(senders_.begin(), senders_.end(),
                           [&](const Sender& s) { return s.iface == iface; });
    if (it == senders_.end()) {
        Sender s;
        s.iface = iface;
        s.sock = factory_->create();
        if (!s.sock) return nullptr;
        if (!s.sock->bind(0, iface, error)) return nullptr;
        senders_.push_back(std::move(s));
        it = std::prev(senders_.end());
    }
    if (it->broadcast != broadcast) {
        it->sock->set_broadcast(broadcast);
        it->broadcast = broadcast;
    }
    return it->sock.get();
}

CapabilityResult UdpCapability::do_listen(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    int port = 0;
    if (!port_from_json(c.args, "port", port)) return CapabilityResult::bad(kErrBadArgs);
    const std::string iface = opt_string(c.args, "iface");
    const std::string group = opt_string(c.args, "group");

    std::lock_guard<std::mutex> lock(mutex_);
    // Checked here as well as by the OS: two panels running the same plugin ask
    // for the same port, and "busy" naming the conflict beats a bind error that
    // depends on the platform's reuse rules.
    //
    // Multicast is the exception, and it is the case that put multicast in this
    // capability at all: several receivers on one port is how sACN is normally
    // consumed, and the socket is bound with ShareAddress for exactly that. So
    // exclusivity applies to a unicast bind only -- without this carve-out the
    // rule would refuse the use case it was added to serve.
    if (group.empty()) {
        const bool taken = std::any_of(listeners_.begin(), listeners_.end(),
                                       [&](const std::unique_ptr<Listener>& l) {
                                           return l->port == port && l->iface == iface &&
                                                  l->group.empty();
                                       });
        if (taken) return CapabilityResult::bad(kErrBusy);
    }

    auto listener = std::make_unique<Listener>();
    listener->client = c.client;
    listener->plugin = c.plugin;
    listener->ref = c.ref;
    listener->port = port;
    listener->iface = iface;
    listener->group = group;
    listener->sock = factory_->create();
    if (!listener->sock) return CapabilityResult::bad(kErrDenied);

    std::string error;
    if (!listener->sock->bind(port, iface, error)) return CapabilityResult::bad(kErrBusy);
    if (!group.empty() && !listener->sock->join(group, iface, error))
        return CapabilityResult::bad(kErrDenied);

    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    EventSink sink = sink_;
    listener->sock->on_datagram([sink, client, plugin, ref](const UdpEndpoint& from,
                                                            const std::vector<unsigned char>& data) {
        if (!sink) return;
        nlohmann::json bytes = bytes_to_json(data.data(), data.size());
        sink(client, nlohmann::json{{"type", "plugin_event"},
                                    {"plugin", plugin},
                                    {"capability", "udp"},
                                    {"ref", ref},
                                    {"payload", {{"host", from.host},
                                                 {"port", from.port},
                                                 {"data", std::move(bytes)}}}});
    });
    listeners_.push_back(std::move(listener));
    return CapabilityResult::good(nlohmann::json{{"port", port}});
}

CapabilityResult UdpCapability::do_group(const CapabilityCall& c, bool join) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    const std::string group = opt_string(c.args, "group");
    if (ref.empty() || group.empty()) return CapabilityResult::bad(kErrBadArgs);
    const std::string iface = opt_string(c.args, "iface");

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(listeners_.begin(), listeners_.end(),
                           [&](const std::unique_ptr<Listener>& l) {
                               return l->client == c.client && l->plugin == c.plugin &&
                                      l->ref == ref;
                           });
    if (it == listeners_.end()) return CapabilityResult::bad(kErrNotFound);
    std::string error;
    const bool ok = join ? (*it)->sock->join(group, iface.empty() ? (*it)->iface : iface, error)
                         : (*it)->sock->leave(group, error);
    if (!ok) return CapabilityResult::bad(kErrDenied);
    return CapabilityResult::good();
}

void UdpCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const std::unique_ptr<Listener>& l) {
                                        return (client.empty() || l->client == client) &&
                                               (plugin.empty() || l->plugin == plugin);
                                    }),
                     listeners_.end());
}

void UdpCapability::close_ref(const std::string& client, const std::string& plugin,
                              const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const std::unique_ptr<Listener>& l) {
                                        return l->client == client && l->plugin == plugin &&
                                               l->ref == ref;
                                    }),
                     listeners_.end());
}

}  // namespace spectra::host
```

- [ ] **Step 7: Add to both targets**

In `host/CMakeLists.txt`, add `src/udp_capability.cpp` to both source lists and `tests/test_udp_capability.cpp` to the test list.

- [ ] **Step 8: Run tests to verify they pass**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: all pass; 11 new test cases.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/udp_socket.h host/include/spectra_host/udp_capability.h host/src/udp_capability.cpp host/tests/fake_udp_socket.h host/tests/test_udp_capability.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): raw udp for plugins with interface selection and multicast groups"
```

---

### Task 8: `RealUdpSocket` and its wiring

**Files:**
- Create: `host/src/real_udp_socket.h`
- Create: `host/src/real_udp_socket.cpp`
- Modify: `host/src/plugin_main.cpp:262-292`
- Modify: `host/CMakeLists.txt` (plugin target only)

**Interfaces:**
- Consumes: `UdpSocket`, `UdpSocketFactory` (Task 7); `BridgeServer::push_plugin_event` through the existing `sink` lambda (`plugin_main.cpp:267-269`).
- Produces: `RealUdpSocketFactory` — a `UdpSocketFactory` creating `QUdpSocket`-backed sockets on the Qt thread.

- [ ] **Step 1: Write the header**

Create `host/src/real_udp_socket.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>

#include <QHostAddress>
#include <QObject>
#include <QUdpSocket>

#include <spectra_host/udp_socket.h>

namespace spectra::host {

// The Qt half of the udp capability. Lives on the Qt thread, which is where
// capability dispatch already runs, so readyRead arrives on the same loop that
// serves the bridge and no extra thread is introduced. Delivery is handed to
// the sink, which hops to the queue.
class RealUdpSocket : public QObject, public UdpSocket {
    Q_OBJECT
public:
    RealUdpSocket();
    ~RealUdpSocket() override;
    bool bind(int port, const std::string& iface, std::string& error) override;
    bool send(const std::string& host, int port, const std::vector<unsigned char>& data,
              std::string& error) override;
    bool join(const std::string& group, const std::string& iface, std::string& error) override;
    bool leave(const std::string& group, std::string& error) override;
    void set_broadcast(bool on) override;
    void on_datagram(Receiver r) override;

private:
    void drain();

    QUdpSocket sock_;
    Receiver receiver_;
};

class RealUdpSocketFactory : public UdpSocketFactory {
public:
    std::unique_ptr<UdpSocket> create() override;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the implementation**

Create `host/src/real_udp_socket.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_udp_socket.h"

#include <QNetworkDatagram>
#include <QNetworkInterface>

#ifdef _WIN32
#include <winsock2.h>
#endif

namespace spectra::host {

RealUdpSocket::RealUdpSocket() {
    connect(&sock_, &QUdpSocket::readyRead, this, &RealUdpSocket::drain);
}

RealUdpSocket::~RealUdpSocket() = default;

bool RealUdpSocket::bind(int port, const std::string& iface, std::string& error) {
    QHostAddress addr = iface.empty() ? QHostAddress(QHostAddress::AnyIPv4)
                                      : QHostAddress(QString::fromStdString(iface));
    if (!iface.empty() && addr.isNull()) {
        error = "bad interface address";
        return false;
    }
    // ShareAddress is what lets several receivers sit on a multicast port, which
    // is how sACN is normally consumed. Exclusive ownership of a unicast port is
    // still enforced by the capability's own table.
    if (!sock_.bind(addr, static_cast<quint16>(port),
                    QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

bool RealUdpSocket::send(const std::string& host, int port,
                         const std::vector<unsigned char>& data, std::string& error) {
    QHostAddress addr(QString::fromStdString(host));
    if (addr.isNull()) {
        error = "bad host address";
        return false;
    }
    const qint64 n = sock_.writeDatagram(reinterpret_cast<const char*>(data.data()),
                                         static_cast<qint64>(data.size()), addr,
                                         static_cast<quint16>(port));
    if (n < 0) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

bool RealUdpSocket::join(const std::string& group, const std::string& iface,
                         std::string& error) {
    QHostAddress g(QString::fromStdString(group));
    if (g.isNull()) {
        error = "bad group address";
        return false;
    }
    bool ok = false;
    if (iface.empty()) {
        ok = sock_.joinMulticastGroup(g);
    } else {
        // Named by local address, the same way bind names it: a booth operator
        // knows the lighting NIC by its address, not by its adapter index.
        for (const QNetworkInterface& ni : QNetworkInterface::allInterfaces()) {
            for (const QNetworkAddressEntry& e : ni.addressEntries()) {
                if (e.ip().toString() == QString::fromStdString(iface)) {
                    ok = sock_.joinMulticastGroup(g, ni);
                    break;
                }
            }
            if (ok) break;
        }
    }
    if (!ok) error = sock_.errorString().toStdString();
    return ok;
}

bool RealUdpSocket::leave(const std::string& group, std::string& error) {
    QHostAddress g(QString::fromStdString(group));
    if (g.isNull()) {
        error = "bad group address";
        return false;
    }
    if (!sock_.leaveMulticastGroup(g)) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

void RealUdpSocket::set_broadcast(bool on) {
    // SO_BROADCAST has no Qt enum and Qt does not set it for you: without it a
    // writeDatagram to 255.255.255.255 fails with WSAEACCES on Windows, which
    // is the whole Art-Net case failing quietly.
    //
    // The descriptor has to exist for setsockopt to have anything to act on,
    // which is why the capability binds every sender socket, port 0 when no
    // interface was named.
    const qintptr fd = sock_.socketDescriptor();
    if (fd == -1) return;
    const int flag = on ? 1 : 0;
    ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_BROADCAST,
                 reinterpret_cast<const char*>(&flag), sizeof(flag));
}

void RealUdpSocket::on_datagram(Receiver r) { receiver_ = std::move(r); }

void RealUdpSocket::drain() {
    while (sock_.hasPendingDatagrams()) {
        QNetworkDatagram dg = sock_.receiveDatagram();
        if (!receiver_) continue;
        const QByteArray& bytes = dg.data();
        std::vector<unsigned char> data(bytes.begin(), bytes.end());
        receiver_(UdpEndpoint{dg.senderAddress().toString().toStdString(),
                              static_cast<int>(dg.senderPort())},
                  data);
    }
}

std::unique_ptr<UdpSocket> RealUdpSocketFactory::create() {
    return std::make_unique<RealUdpSocket>();
}

}  // namespace spectra::host
```

- [ ] **Step 3: Register it**

In `host/src/plugin_main.cpp`, in the anonymous-namespace globals near `g_midi_cap` (line 77), add:

```cpp
spectra::host::RealUdpSocketFactory g_udp_factory;
```

and add `#include "real_udp_socket.h"` with the other local includes. Then inside the capability block, after the `http` line (line 291):

```cpp
        caps.add("udp", std::make_unique<spectra::host::UdpCapability>(&g_udp_factory, sink));
```

with `#include <spectra_host/udp_capability.h>` next to the other capability headers (lines 33-36).

- [ ] **Step 4: Add the sources to the plugin target**

In `host/CMakeLists.txt`, in the `spectra-obs` list, add `src/real_udp_socket.cpp` next to the other `real_*` entries and `src/real_udp_socket.h` in the AUTOMOC-needing group (it has `Q_OBJECT`), following how `src/bridge_server.h` is listed with its comment.

- [ ] **Step 5: Build the plugin**

Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: build succeeds. Nothing here is unit-testable; it is verified in Task 15, checks 1-4.

- [ ] **Step 6: Commit**

```bash
git add host/src/real_udp_socket.h host/src/real_udp_socket.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): wire the real udp socket into the plugin host"
```

---

### Task 9: `tcp` seam and capability

**Files:**
- Create: `host/include/spectra_host/tcp_connection.h`
- Create: `host/include/spectra_host/tcp_capability.h`
- Create: `host/src/tcp_capability.cpp`
- Create: `host/tests/fake_tcp_connection.h`
- Create: `host/tests/test_tcp_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces:
  - `struct TcpEvent { enum class Kind { connected, data, closed }; Kind kind{Kind::connected}; std::vector<unsigned char> data; std::string error; };`
  - `class TcpConnection` with `virtual void connect_to(const std::string& host, int port) = 0;`, `virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;`, `virtual void on_event(std::function<void(const TcpEvent&)>) = 0;`
  - `class TcpConnectionFactory` with `virtual std::unique_ptr<TcpConnection> create() = 0;`
  - `class TcpCapability : public Capability` with `TcpCapability(TcpConnectionFactory* factory, EventSink sink)`.

Method contract:

| Method | Sync? | Args | Answer |
|---|---|---|---|
| `connect` | no | `{host, port}` + handler | events `{event:"connected"}`, `{event:"data", data:[ints]}`, `{event:"closed", error}` |
| `write` | yes | `{ref, data:[ints]}` | `ok` (queued to the socket) |

- [ ] **Step 1: Write the seam header**

Create `host/include/spectra_host/tcp_connection.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct TcpEvent {
    enum class Kind { connected, data, closed };
    Kind kind{Kind::connected};
    std::vector<unsigned char> data;   // kind == data
    std::string error;                 // kind == closed, empty for a clean close
};

// One outbound TCP connection. connect_to returns immediately: name resolution
// plus a handshake on the Qt thread is exactly the freeze this phase exists to
// avoid, so the answer comes back as an event like every other slow thing here.
class TcpConnection {
public:
    virtual ~TcpConnection() = default;
    virtual void connect_to(const std::string& host, int port) = 0;
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual void on_event(std::function<void(const TcpEvent&)> h) = 0;
};

class TcpConnectionFactory {
public:
    virtual ~TcpConnectionFactory() = default;
    virtual std::unique_ptr<TcpConnection> create() = 0;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the fake**

Create `host/tests/fake_tcp_connection.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/tcp_connection.h>

namespace spectra::host {

struct FakeTcpState {
    struct Attempt {
        std::string host;
        int port;
    };
    std::vector<Attempt> attempts;
    std::vector<std::vector<unsigned char>> writes;
    std::vector<std::function<void(const TcpEvent&)>> handlers;
    bool write_fails{false};

    // Drives the connection the way the socket would.
    void fire(std::size_t idx, const TcpEvent& e) {
        if (idx < handlers.size() && handlers[idx]) handlers[idx](e);
    }
};

class FakeTcpConnection : public TcpConnection {
public:
    FakeTcpConnection(FakeTcpState* st, std::size_t idx) : st_(st), idx_(idx) {}
    void connect_to(const std::string& host, int port) override {
        st_->attempts.push_back({host, port});
    }
    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        if (st_->write_fails) { error = "closed"; return false; }
        st_->writes.push_back(data);
        return true;
    }
    void on_event(std::function<void(const TcpEvent&)> h) override {
        if (st_->handlers.size() <= idx_) st_->handlers.resize(idx_ + 1);
        st_->handlers[idx_] = std::move(h);
    }

private:
    FakeTcpState* st_;
    std::size_t idx_;
};

class FakeTcpConnectionFactory : public TcpConnectionFactory {
public:
    explicit FakeTcpConnectionFactory(FakeTcpState* st) : st_(st) {}
    std::unique_ptr<TcpConnection> create() override {
        return std::make_unique<FakeTcpConnection>(st_, next_++);
    }

private:
    FakeTcpState* st_;
    std::size_t next_{0};
};

}  // namespace spectra::host
```

- [ ] **Step 3: Write the failing tests**

Create `host/tests/test_tcp_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/tcp_capability.h>

#include "fake_tcp_connection.h"

using namespace spectra::host;

namespace {
CapabilityCall tcp_call(const std::string& method, nlohmann::json args,
                        const std::string& ref = "p#1", const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "tcp";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("tcp connect returns a handle at once instead of waiting on the handshake") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    TcpCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    auto r = cap.call(tcp_call("connect", {{"host", "127.0.0.1"}, {"port", 7000}}));
    REQUIRE(r.ok);
    REQUIRE(st.attempts.size() == 1);
    REQUIRE(st.attempts[0].host == "127.0.0.1");
    REQUIRE(st.attempts[0].port == 7000);
    REQUIRE(pushed.empty());   // nothing has happened on the wire yet
}

TEST_CASE("the three things a socket does all arrive on the ref that opened it") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    TcpCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}})).ok);

    st.fire(0, TcpEvent{TcpEvent::Kind::connected, {}, ""});
    st.fire(0, TcpEvent{TcpEvent::Kind::data, {65, 66}, ""});
    st.fire(0, TcpEvent{TcpEvent::Kind::closed, {}, "Connection reset"});

    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[0]["ref"] == "p#1");
    REQUIRE(pushed[0]["capability"] == "tcp");
    REQUIRE(pushed[0]["payload"]["event"] == "connected");
    REQUIRE(pushed[1]["payload"]["event"] == "data");
    REQUIRE(pushed[1]["payload"]["data"] == nlohmann::json::array({65, 66}));
    REQUIRE(pushed[2]["payload"]["event"] == "closed");
    REQUIRE(pushed[2]["payload"]["error"] == "Connection reset");
}

TEST_CASE("tcp write is synchronous because handing bytes to a socket is bounded") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}})).ok);

    REQUIRE(cap.call(tcp_call("write", {{"ref", "p#1"}, {"data", {1, 2, 3}}}, "")).ok);
    REQUIRE(st.writes.size() == 1);
    REQUIRE(st.writes[0] == std::vector<unsigned char>{1, 2, 3});
}

TEST_CASE("writing to a ref that was never opened says not_found") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(tcp_call("write", {{"ref", "p#9"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("writing to a socket the other end dropped says closed and not denied") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}})).ok);
    st.write_fails = true;

    auto r = cap.call(tcp_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrClosed));
}

TEST_CASE("a panel leaving drops its connections and stops their events") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    int pushes = 0;
    TcpCapability cap(&factory, [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    st.fire(0, TcpEvent{TcpEvent::Kind::data, {1}, ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("closing one connection leaves the other panel connection alive") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    std::vector<std::string> clients;
    TcpCapability cap(&factory, [&clients](const std::string& c, const nlohmann::json&) {
        clients.push_back(c);
    });
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 1}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 2}}, "p#1", "cli2")).ok);

    cap.close_ref("cli1", "p", "p#1");
    st.fire(0, TcpEvent{TcpEvent::Kind::data, {1}, ""});
    st.fire(1, TcpEvent{TcpEvent::Kind::data, {2}, ""});
    REQUIRE(clients == std::vector<std::string>{"cli2"});
}

TEST_CASE("tcp refuses bad arguments and unknown methods") {
    FakeTcpState st;
    FakeTcpConnectionFactory factory(&st);
    TcpCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(tcp_call("connect", {{"port", 1}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(tcp_call("connect", {{"host", "h"}, {"port", 0}})).error ==
            std::string(kErrBadArgs));
    auto no_ref = tcp_call("connect", {{"host", "h"}, {"port", 1}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(tcp_call("listen", {{"port", 1}})).error == std::string(kErrUnknownMethod));
}
```

- [ ] **Step 4: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/tcp_capability.h` not found.

- [ ] **Step 5: Write the capability header**

Create `host/include/spectra_host/tcp_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/tcp_connection.h>

namespace spectra::host {

// Outbound TCP for plugins: projectors, media servers and every piece of show
// gear that speaks a line protocol over a socket. Client only -- listening for
// inbound connections would put a server on the booth machine that outlives
// nothing and is owned by a panel, which is not a thing this system should make
// easy.
class TcpCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    TcpCapability(TcpConnectionFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Conn {
        std::string client;
        std::string plugin;
        std::string ref;
        std::unique_ptr<TcpConnection> sock;
    };

    CapabilityResult do_connect(const CapabilityCall& c);
    CapabilityResult do_write(const CapabilityCall& c);

    TcpConnectionFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Conn>> conns_;
    std::mutex mutex_;
};

}  // namespace spectra::host
```

- [ ] **Step 6: Write the implementation**

Create `host/src/tcp_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/tcp_capability.h>

#include <algorithm>

namespace spectra::host {
namespace {

const char* kind_name(TcpEvent::Kind k) {
    switch (k) {
        case TcpEvent::Kind::connected: return "connected";
        case TcpEvent::Kind::data: return "data";
        case TcpEvent::Kind::closed: return "closed";
    }
    return "closed";
}

}  // namespace

CapabilityResult TcpCapability::call(const CapabilityCall& c) {
    if (c.method == "connect") return do_connect(c);
    if (c.method == "write") return do_write(c);
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult TcpCapability::do_connect(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("host") || !c.args["host"].is_string() ||
        c.args["host"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("port") || !c.args["port"].is_number_integer())
        return CapabilityResult::bad(kErrBadArgs);
    const long long port = c.args["port"].get<long long>();
    if (port < 1 || port > 65535) return CapabilityResult::bad(kErrBadArgs);

    auto conn = std::make_unique<Conn>();
    conn->client = c.client;
    conn->plugin = c.plugin;
    conn->ref = c.ref;
    conn->sock = factory_->create();
    if (!conn->sock) return CapabilityResult::bad(kErrDenied);

    // Captured by value so the handler stays valid if the Conn is destroyed
    // between the socket firing and this running; the alive check below is what
    // stops a dead panel being written to.
    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    conn->sock->on_event([this, client, plugin, ref](const TcpEvent& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const bool alive = std::any_of(conns_.begin(), conns_.end(),
                                           [&](const std::unique_ptr<Conn>& x) {
                                               return x->client == client && x->plugin == plugin &&
                                                      x->ref == ref;
                                           });
            if (!alive) return;
        }
        if (!sink_) return;
        nlohmann::json payload{{"event", kind_name(e.kind)}};
        if (e.kind == TcpEvent::Kind::data)
            payload["data"] = bytes_to_json(e.data.data(), e.data.size());
        if (e.kind == TcpEvent::Kind::closed) payload["error"] = e.error;
        sink_(client, nlohmann::json{{"type", "plugin_event"},
                                     {"plugin", plugin},
                                     {"capability", "tcp"},
                                     {"ref", ref},
                                     {"payload", std::move(payload)}});
    });

    TcpConnection* sock = conn->sock.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        conns_.push_back(std::move(conn));
    }
    // After registration: a connection that fails instantly would otherwise fire
    // into a table that does not know it yet and be dropped as "not alive".
    sock->connect_to(c.args["host"].get<std::string>(), static_cast<int>(port));
    return CapabilityResult::good();
}

CapabilityResult TcpCapability::do_write(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(conns_.begin(), conns_.end(), [&](const std::unique_ptr<Conn>& x) {
        return x->client == c.client && x->plugin == c.plugin && x->ref == ref;
    });
    if (it == conns_.end()) return CapabilityResult::bad(kErrNotFound);
    std::string error;
    if (!(*it)->sock->write(data, error)) return CapabilityResult::bad(kErrClosed);
    return CapabilityResult::good();
}

void TcpCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    conns_.erase(std::remove_if(conns_.begin(), conns_.end(),
                                [&](const std::unique_ptr<Conn>& x) {
                                    return (client.empty() || x->client == client) &&
                                           (plugin.empty() || x->plugin == plugin);
                                }),
                 conns_.end());
}

void TcpCapability::close_ref(const std::string& client, const std::string& plugin,
                              const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    conns_.erase(std::remove_if(conns_.begin(), conns_.end(),
                                [&](const std::unique_ptr<Conn>& x) {
                                    return x->client == client && x->plugin == plugin &&
                                           x->ref == ref;
                                }),
                 conns_.end());
}

}  // namespace spectra::host
```

- [ ] **Step 7: Add to both targets**

`src/tcp_capability.cpp` to both source lists; `tests/test_tcp_capability.cpp` to the test list.

- [ ] **Step 8: Run tests to verify they pass**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: all pass; 8 new test cases.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/tcp_connection.h host/include/spectra_host/tcp_capability.h host/src/tcp_capability.cpp host/tests/fake_tcp_connection.h host/tests/test_tcp_capability.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): outbound tcp for plugins with the handshake off the call"
```

---

### Task 10: `RealTcpConnection` and its wiring

**Files:**
- Create: `host/src/real_tcp_connection.h`
- Create: `host/src/real_tcp_connection.cpp`
- Modify: `host/src/plugin_main.cpp`
- Modify: `host/CMakeLists.txt` (plugin target only)

**Interfaces:**
- Consumes: `TcpConnection`, `TcpConnectionFactory` (Task 9).
- Produces: `RealTcpConnectionFactory`.

- [ ] **Step 1: Write the header**

Create `host/src/real_tcp_connection.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>

#include <QObject>
#include <QTcpSocket>

#include <spectra_host/tcp_connection.h>

namespace spectra::host {

// QTcpSocket is already asynchronous: connectToHost returns at once and the
// outcome arrives as a signal. That is exactly the shape the seam asks for, so
// there is no worker thread here -- the Qt event loop is the worker.
class RealTcpConnection : public QObject, public TcpConnection {
    Q_OBJECT
public:
    RealTcpConnection();
    ~RealTcpConnection() override;
    void connect_to(const std::string& host, int port) override;
    bool write(const std::vector<unsigned char>& data, std::string& error) override;
    void on_event(std::function<void(const TcpEvent&)> h) override;

private:
    void emit_event(const TcpEvent& e);
    void emit_closed(const std::string& error);

    QTcpSocket sock_;
    std::function<void(const TcpEvent&)> handler_;
    bool closed_{false};   // a reset socket signals twice; the plugin hears once
};

class RealTcpConnectionFactory : public TcpConnectionFactory {
public:
    std::unique_ptr<TcpConnection> create() override;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the implementation**

Create `host/src/real_tcp_connection.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_tcp_connection.h"

namespace spectra::host {

RealTcpConnection::RealTcpConnection() {
    connect(&sock_, &QTcpSocket::connected, this, [this] {
        emit_event(TcpEvent{TcpEvent::Kind::connected, {}, ""});
    });
    connect(&sock_, &QTcpSocket::readyRead, this, [this] {
        const QByteArray bytes = sock_.readAll();
        if (bytes.isEmpty()) return;
        TcpEvent e;
        e.kind = TcpEvent::Kind::data;
        e.data.assign(bytes.begin(), bytes.end());
        emit_event(e);
    });
    connect(&sock_, &QTcpSocket::disconnected, this, [this] {
        emit_closed("");
    });
    connect(&sock_, &QAbstractSocket::errorOccurred, this,
            [this](QAbstractSocket::SocketError) {
                // A refused connection never reaches disconnected, so without
                // this a plugin waiting on connect would wait forever.
                emit_closed(sock_.errorString().toStdString());
            });
}

// A connection that was up and is then reset fires BOTH errorOccurred and
// disconnected, so the naive version handed the plugin two closes for one
// socket and any state machine reading them saw a close it never opened.
void RealTcpConnection::emit_closed(const std::string& error) {
    if (closed_) return;
    closed_ = true;
    emit_event(TcpEvent{TcpEvent::Kind::closed, {}, error});
}

RealTcpConnection::~RealTcpConnection() {
    handler_ = nullptr;   // the capability is going away; do not call back into it
    sock_.abort();
}

void RealTcpConnection::connect_to(const std::string& host, int port) {
    sock_.connectToHost(QString::fromStdString(host), static_cast<quint16>(port));
}

bool RealTcpConnection::write(const std::vector<unsigned char>& data, std::string& error) {
    if (sock_.state() != QAbstractSocket::ConnectedState) {
        error = "not connected";
        return false;
    }
    const qint64 n = sock_.write(reinterpret_cast<const char*>(data.data()),
                                 static_cast<qint64>(data.size()));
    if (n < 0) {
        error = sock_.errorString().toStdString();
        return false;
    }
    return true;
}

void RealTcpConnection::on_event(std::function<void(const TcpEvent&)> h) {
    handler_ = std::move(h);
}

void RealTcpConnection::emit_event(const TcpEvent& e) {
    if (handler_) handler_(e);
}

std::unique_ptr<TcpConnection> RealTcpConnectionFactory::create() {
    return std::make_unique<RealTcpConnection>();
}

}  // namespace spectra::host
```

- [ ] **Step 3: Register it**

In `host/src/plugin_main.cpp`, add `#include "real_tcp_connection.h"` and `#include <spectra_host/tcp_capability.h>`, a global `spectra::host::RealTcpConnectionFactory g_tcp_factory;` beside `g_udp_factory`, and inside the capability block:

```cpp
        caps.add("tcp", std::make_unique<spectra::host::TcpCapability>(&g_tcp_factory, sink));
```

- [ ] **Step 4: Add the sources to the plugin target**

Add `src/real_tcp_connection.cpp` and `src/real_tcp_connection.h` (Q_OBJECT, needs AUTOMOC) to the `spectra-obs` list.

- [ ] **Step 5: Build the plugin**

Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: build succeeds. Verified live in Task 15, checks 5-7.

- [ ] **Step 6: Commit**

```bash
git add host/src/real_tcp_connection.h host/src/real_tcp_connection.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): wire the real tcp connection into the plugin host"
```

---

### Task 11: `process` seam and capability

**Files:**
- Create: `host/include/spectra_host/child_process.h`
- Create: `host/include/spectra_host/process_capability.h`
- Create: `host/src/process_capability.cpp`
- Create: `host/tests/fake_child_process.h`
- Create: `host/tests/test_process_capability.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Produces:
  - `struct ProcessEvent { enum class Kind { started, stdout_data, stderr_data, exited }; Kind kind{Kind::started}; long long pid{0}; int code{0}; std::vector<unsigned char> data; std::string error; };`
  - `class ChildProcess` with `virtual void start(const std::string& program, const std::vector<std::string>& args, const std::string& cwd) = 0;`, `virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;`, `virtual void kill() = 0;`, `virtual void on_event(std::function<void(const ProcessEvent&)>) = 0;`
  - `class ChildProcessFactory` with `virtual std::unique_ptr<ChildProcess> create() = 0;`
  - `class ProcessCapability : public Capability` with `ProcessCapability(ChildProcessFactory* factory, EventSink sink)`.

Method contract:

| Method | Sync? | Args | Answer |
|---|---|---|---|
| `spawn` | no | `{program, args:[strings], cwd?}` + handler | events `{event:"started", pid}`, `{event:"stdout", data:[ints]}`, `{event:"stderr", data:[ints]}`, `{event:"exited", code}` |
| `write` | yes | `{ref, data:[ints]}` | `ok` |
| `kill` | yes | `{ref}` | `ok` |

- [ ] **Step 1: Write the seam header**

Create `host/include/spectra_host/child_process.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct ProcessEvent {
    enum class Kind { started, stdout_data, stderr_data, exited };
    Kind kind{Kind::started};
    long long pid{0};                  // kind == started
    int code{0};                       // kind == exited
    std::vector<unsigned char> data;   // kind == stdout_data / stderr_data
    std::string error;                 // set when the process could not start
};

// A child process the plugin owns. Everything after start() is an event: a
// spawn that resolves a program name and creates a process is not bounded work
// and must not sit on the Qt thread.
class ChildProcess {
public:
    virtual ~ChildProcess() = default;
    virtual void start(const std::string& program, const std::vector<std::string>& args,
                       const std::string& cwd) = 0;
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual void kill() = 0;
    virtual void on_event(std::function<void(const ProcessEvent&)> h) = 0;
};

class ChildProcessFactory {
public:
    virtual ~ChildProcessFactory() = default;
    virtual std::unique_ptr<ChildProcess> create() = 0;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the fake**

Create `host/tests/fake_child_process.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/child_process.h>

namespace spectra::host {

struct FakeProcessState {
    struct Launch {
        std::string program;
        std::vector<std::string> args;
        std::string cwd;
    };
    std::vector<Launch> launches;
    std::vector<std::vector<unsigned char>> writes;
    int kills{0};
    std::vector<std::function<void(const ProcessEvent&)>> handlers;

    void fire(std::size_t idx, const ProcessEvent& e) {
        if (idx < handlers.size() && handlers[idx]) handlers[idx](e);
    }
};

class FakeChildProcess : public ChildProcess {
public:
    FakeChildProcess(FakeProcessState* st, std::size_t idx) : st_(st), idx_(idx) {}
    void start(const std::string& program, const std::vector<std::string>& args,
               const std::string& cwd) override {
        st_->launches.push_back({program, args, cwd});
    }
    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        (void)error;
        st_->writes.push_back(data);
        return true;
    }
    void kill() override { ++st_->kills; }
    void on_event(std::function<void(const ProcessEvent&)> h) override {
        if (st_->handlers.size() <= idx_) st_->handlers.resize(idx_ + 1);
        st_->handlers[idx_] = std::move(h);
    }

private:
    FakeProcessState* st_;
    std::size_t idx_;
};

class FakeChildProcessFactory : public ChildProcessFactory {
public:
    explicit FakeChildProcessFactory(FakeProcessState* st) : st_(st) {}
    std::unique_ptr<ChildProcess> create() override {
        return std::make_unique<FakeChildProcess>(st_, next_++);
    }

private:
    FakeProcessState* st_;
    std::size_t next_{0};
};

}  // namespace spectra::host
```

- [ ] **Step 3: Write the failing tests**

Create `host/tests/test_process_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/process_capability.h>

#include "fake_child_process.h"

using namespace spectra::host;

namespace {
CapabilityCall proc_call(const std::string& method, nlohmann::json args,
                         const std::string& ref = "p#1", const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "process";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("spawn starts the program with its arguments and answers on the ref") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    ProcessCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    auto r = cap.call(proc_call("spawn", {{"program", "ffmpeg"},
                                          {"args", {"-version"}},
                                          {"cwd", "C:/tmp"}}));
    REQUIRE(r.ok);
    REQUIRE(st.launches.size() == 1);
    REQUIRE(st.launches[0].program == "ffmpeg");
    REQUIRE(st.launches[0].args == std::vector<std::string>{"-version"});
    REQUIRE(st.launches[0].cwd == "C:/tmp");
    REQUIRE(pushed.empty());   // nothing has run yet
}

TEST_CASE("the four things a child does arrive as named events") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    ProcessCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}})).ok);

    ProcessEvent started;
    started.kind = ProcessEvent::Kind::started;
    started.pid = 4242;
    st.fire(0, started);

    ProcessEvent out;
    out.kind = ProcessEvent::Kind::stdout_data;
    out.data = {104, 105};
    st.fire(0, out);

    ProcessEvent err;
    err.kind = ProcessEvent::Kind::stderr_data;
    err.data = {33};
    st.fire(0, err);

    ProcessEvent done;
    done.kind = ProcessEvent::Kind::exited;
    done.code = 3;
    st.fire(0, done);

    REQUIRE(pushed.size() == 4);
    REQUIRE(pushed[0]["payload"]["event"] == "started");
    REQUIRE(pushed[0]["payload"]["pid"] == 4242);
    REQUIRE(pushed[1]["payload"]["event"] == "stdout");
    // Bytes, not a string: a child's output has whatever encoding it feels like
    // and decoding it here would be guessing on the plugin's behalf.
    REQUIRE(pushed[1]["payload"]["data"] == nlohmann::json::array({104, 105}));
    REQUIRE(pushed[2]["payload"]["event"] == "stderr");
    REQUIRE(pushed[3]["payload"]["event"] == "exited");
    REQUIRE(pushed[3]["payload"]["code"] == 3);
}

TEST_CASE("write feeds the child standard input and kill ends it") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}})).ok);

    REQUIRE(cap.call(proc_call("write", {{"ref", "p#1"}, {"data", {113}}}, "")).ok);
    REQUIRE(st.writes.size() == 1);
    REQUIRE(st.writes[0] == std::vector<unsigned char>{113});

    REQUIRE(cap.call(proc_call("kill", {{"ref", "p#1"}}, "")).ok);
    REQUIRE(st.kills == 1);
}

TEST_CASE("killing a ref that was never spawned says not_found") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(proc_call("kill", {{"ref", "p#9"}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("a panel leaving kills the children it started") {
    // The decision, written down: a process is treated like every other resource
    // this pair owns. Anything that has to outlive the panel is declared, not
    // spawned.
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    REQUIRE(st.kills == 1);
}

TEST_CASE("disabling a plugin kills its children in every panel") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli2")).ok);

    cap.release("", "p");
    REQUIRE(st.kills == 2);
}

TEST_CASE("an event from a child whose owner already left is not delivered") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    int pushes = 0;
    ProcessCapability cap(&factory, [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    ProcessEvent done;
    done.kind = ProcessEvent::Kind::exited;
    st.fire(0, done);
    REQUIRE(pushes == 0);
}

TEST_CASE("process refuses bad arguments and unknown methods") {
    FakeProcessState st;
    FakeChildProcessFactory factory(&st);
    ProcessCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(proc_call("spawn", nlohmann::json::object())).error ==
            std::string(kErrBadArgs));                                       // no program
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}, {"args", "a b"}})).error ==
            std::string(kErrBadArgs));                                       // args must be a list
    REQUIRE(cap.call(proc_call("spawn", {{"program", "x"}, {"args", {1}}})).error ==
            std::string(kErrBadArgs));                                       // of strings
    auto no_ref = proc_call("spawn", {{"program", "x"}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(proc_call("signal", {{"ref", "p#1"}}, "")).error ==
            std::string(kErrUnknownMethod));
}
```

- [ ] **Step 4: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: FAIL — `spectra_host/process_capability.h` not found.

- [ ] **Step 5: Write the capability header**

Create `host/include/spectra_host/process_capability.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/child_process.h>

namespace spectra::host {

// Child processes for plugins. No folder or program restriction, by the same
// trust decision as fs; the bridge keeps it booth-only, so the limit is on who
// may ask, not on what may be run.
//
// A child dies with its owner, like every other resource here. That is a
// heavier act than closing a socket and it is deliberate: a process nobody can
// see, address or stop is worse than one that ends when the panel that started
// it goes away. Whatever must survive the panel is declared, not spawned.
class ProcessCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    ProcessCapability(ChildProcessFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Child {
        std::string client;
        std::string plugin;
        std::string ref;
        std::unique_ptr<ChildProcess> proc;
    };

    CapabilityResult do_spawn(const CapabilityCall& c);
    CapabilityResult do_write(const CapabilityCall& c);
    CapabilityResult do_kill(const CapabilityCall& c);
    // Removes the matching children under the lock and kills them outside it.
    std::vector<std::unique_ptr<Child>> take(const std::function<bool(const Child&)>& match);

    ChildProcessFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Child>> children_;
    std::mutex mutex_;
};

}  // namespace spectra::host
```

- [ ] **Step 6: Write the implementation**

Create `host/src/process_capability.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/process_capability.h>

#include <algorithm>

namespace spectra::host {
namespace {

const char* kind_name(ProcessEvent::Kind k) {
    switch (k) {
        case ProcessEvent::Kind::started: return "started";
        case ProcessEvent::Kind::stdout_data: return "stdout";
        case ProcessEvent::Kind::stderr_data: return "stderr";
        case ProcessEvent::Kind::exited: return "exited";
    }
    return "exited";
}

}  // namespace

CapabilityResult ProcessCapability::call(const CapabilityCall& c) {
    if (c.method == "spawn") return do_spawn(c);
    if (c.method == "write") return do_write(c);
    if (c.method == "kill") return do_kill(c);
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult ProcessCapability::do_spawn(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("program") || !c.args["program"].is_string() ||
        c.args["program"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);

    std::vector<std::string> args;
    if (c.args.contains("args")) {
        if (!c.args["args"].is_array()) return CapabilityResult::bad(kErrBadArgs);
        for (const auto& v : c.args["args"]) {
            if (!v.is_string()) return CapabilityResult::bad(kErrBadArgs);
            args.push_back(v.get<std::string>());
        }
    }
    std::string cwd;
    if (c.args.contains("cwd")) {
        if (!c.args["cwd"].is_string()) return CapabilityResult::bad(kErrBadArgs);
        cwd = c.args["cwd"].get<std::string>();
    }

    auto child = std::make_unique<Child>();
    child->client = c.client;
    child->plugin = c.plugin;
    child->ref = c.ref;
    child->proc = factory_->create();
    if (!child->proc) return CapabilityResult::bad(kErrDenied);

    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    child->proc->on_event([this, client, plugin, ref](const ProcessEvent& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const bool alive = std::any_of(children_.begin(), children_.end(),
                                           [&](const std::unique_ptr<Child>& x) {
                                               return x->client == client && x->plugin == plugin &&
                                                      x->ref == ref;
                                           });
            if (!alive) return;
        }
        if (!sink_) return;
        nlohmann::json payload{{"event", kind_name(e.kind)}};
        if (e.kind == ProcessEvent::Kind::started) payload["pid"] = e.pid;
        if (e.kind == ProcessEvent::Kind::exited) payload["code"] = e.code;
        if (e.kind == ProcessEvent::Kind::stdout_data ||
            e.kind == ProcessEvent::Kind::stderr_data)
            payload["data"] = bytes_to_json(e.data.data(), e.data.size());
        if (!e.error.empty()) payload["error"] = e.error;
        sink_(client, nlohmann::json{{"type", "plugin_event"},
                                     {"plugin", plugin},
                                     {"capability", "process"},
                                     {"ref", ref},
                                     {"payload", std::move(payload)}});
    });

    ChildProcess* proc = child->proc.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        children_.push_back(std::move(child));
    }
    // After registration, same reason as tcp: a program that does not exist
    // fails immediately and the event must land in a table that knows the ref.
    proc->start(c.args["program"].get<std::string>(), args, cwd);
    return CapabilityResult::good();
}

CapabilityResult ProcessCapability::do_write(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(children_.begin(), children_.end(), [&](const std::unique_ptr<Child>& x) {
        return x->client == c.client && x->plugin == c.plugin && x->ref == ref;
    });
    if (it == children_.end()) return CapabilityResult::bad(kErrNotFound);
    std::string error;
    if (!(*it)->proc->write(data, error)) return CapabilityResult::bad(kErrClosed);
    return CapabilityResult::good();
}

CapabilityResult ProcessCapability::do_kill(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(children_.begin(), children_.end(), [&](const std::unique_ptr<Child>& x) {
        return x->client == c.client && x->plugin == c.plugin && x->ref == ref;
    });
    if (it == children_.end()) return CapabilityResult::bad(kErrNotFound);
    (*it)->proc->kill();
    return CapabilityResult::good();
}

// Taken out of the table under the lock, then killed and destroyed outside it.
// Killing a child makes the OS and Qt call back into this object, and the
// handler takes the same mutex -- doing that while still holding it is a
// deadlock waiting for a platform where the signal is synchronous.
std::vector<std::unique_ptr<ProcessCapability::Child>> ProcessCapability::take(
    const std::function<bool(const Child&)>& match) {
    std::vector<std::unique_ptr<Child>> taken;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = children_.begin(); it != children_.end();) {
            if (match(**it)) {
                taken.push_back(std::move(*it));
                it = children_.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& child : taken) child->proc->kill();
    return taken;
}

void ProcessCapability::release(const std::string& client, const std::string& plugin) {
    take([&](const Child& x) {
        return (client.empty() || x.client == client) &&
               (plugin.empty() || x.plugin == plugin);
    });
}

void ProcessCapability::close_ref(const std::string& client, const std::string& plugin,
                                  const std::string& ref) {
    take([&](const Child& x) {
        return x.client == client && x.plugin == plugin && x.ref == ref;
    });
}

}  // namespace spectra::host
```

- [ ] **Step 7: Add to both targets**

`src/process_capability.cpp` to both source lists; `tests/test_process_capability.cpp` to the test list.

- [ ] **Step 8: Run tests to verify they pass**

Run: `cmake -S host -B host/build && cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: all pass; 8 new test cases.

- [ ] **Step 9: Commit**

```bash
git add host/include/spectra_host/child_process.h host/include/spectra_host/process_capability.h host/src/process_capability.cpp host/tests/fake_child_process.h host/tests/test_process_capability.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): child processes for plugins, owned and killed with the panel that started them"
```

---

### Task 12: `RealChildProcess`, the Job Object, and the wiring

**Files:**
- Create: `host/src/real_child_process.h`
- Create: `host/src/real_child_process.cpp`
- Modify: `host/src/plugin_main.cpp`
- Modify: `host/CMakeLists.txt` (plugin target only)

**Interfaces:**
- Consumes: `ChildProcess`, `ChildProcessFactory` (Task 11).
- Produces: `RealChildProcessFactory`, plus a process-wide Job Object created on first use.

- [ ] **Step 1: Write the header**

Create `host/src/real_child_process.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>

#include <QObject>
#include <QProcess>

#include <spectra_host/child_process.h>

namespace spectra::host {

// QProcess on the Qt thread: start() returns immediately and everything else
// arrives as a signal, which is the shape the seam wants.
//
// Every child is put in one process-wide job object with KILL_ON_JOB_CLOSE.
// The capability kills children when their owner goes away, but that path needs
// this process to still be running. If the host is terminated -- a crash, or the
// task manager -- the job handle closes with it and the OS ends the children,
// which is the only thing that can. Without it a plugin that spawned a long
// running tool would leave it behind with nothing able to address it.
//
// Known limit, stated rather than papered over: the child is assigned to the
// job from the started handler, so a process that spawns its own children and
// exits inside that window leaves grandchildren outside the job. Closing it
// needs CREATE_SUSPENDED and a hand-rolled launch instead of QProcess, which is
// a bigger change than the risk warrants today.
class RealChildProcess : public QObject, public ChildProcess {
    Q_OBJECT
public:
    RealChildProcess();
    ~RealChildProcess() override;
    void start(const std::string& program, const std::vector<std::string>& args,
               const std::string& cwd) override;
    bool write(const std::vector<unsigned char>& data, std::string& error) override;
    void kill() override;
    void on_event(std::function<void(const ProcessEvent&)> h) override;

private:
    void emit_event(const ProcessEvent& e);

    QProcess proc_;
    std::function<void(const ProcessEvent&)> handler_;
};

class RealChildProcessFactory : public ChildProcessFactory {
public:
    std::unique_ptr<ChildProcess> create() override;
};

}  // namespace spectra::host
```

- [ ] **Step 2: Write the implementation**

Create `host/src/real_child_process.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "real_child_process.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace spectra::host {
namespace {

#ifdef _WIN32
// One job for the whole module, created on first spawn. Never closed by hand:
// the handle dying with the process is exactly the mechanism being relied on.
HANDLE job_handle() {
    static HANDLE job = [] {
        HANDLE h = CreateJobObjectW(nullptr, nullptr);
        if (!h) return HANDLE(nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(h, JobObjectExtendedLimitInformation, &info, sizeof(info));
        return h;
    }();
    return job;
}

void adopt(qint64 pid) {
    HANDLE job = job_handle();
    if (!job || pid <= 0) return;
    HANDLE proc = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                              static_cast<DWORD>(pid));
    if (!proc) return;
    AssignProcessToJobObject(job, proc);
    CloseHandle(proc);
}
#else
void adopt(qint64) {}
#endif

}  // namespace

RealChildProcess::RealChildProcess() {
    connect(&proc_, &QProcess::started, this, [this] {
        adopt(proc_.processId());
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::started;
        e.pid = static_cast<long long>(proc_.processId());
        emit_event(e);
    });
    connect(&proc_, &QProcess::readyReadStandardOutput, this, [this] {
        const QByteArray bytes = proc_.readAllStandardOutput();
        if (bytes.isEmpty()) return;
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::stdout_data;
        e.data.assign(bytes.begin(), bytes.end());
        emit_event(e);
    });
    connect(&proc_, &QProcess::readyReadStandardError, this, [this] {
        const QByteArray bytes = proc_.readAllStandardError();
        if (bytes.isEmpty()) return;
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::stderr_data;
        e.data.assign(bytes.begin(), bytes.end());
        emit_event(e);
    });
    connect(&proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::exited;
        e.code = code;
        emit_event(e);
    });
    connect(&proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        // A program that does not exist never reaches finished, so a plugin
        // waiting on the exit event would wait forever.
        if (err != QProcess::FailedToStart) return;
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::exited;
        e.code = -1;
        e.error = proc_.errorString().toStdString();
        emit_event(e);
    });
}

RealChildProcess::~RealChildProcess() {
    handler_ = nullptr;
    if (proc_.state() != QProcess::NotRunning) {
        proc_.kill();
        proc_.waitForFinished(2000);
    }
}

void RealChildProcess::start(const std::string& program, const std::vector<std::string>& args,
                             const std::string& cwd) {
    QStringList qargs;
    for (const auto& a : args) qargs << QString::fromStdString(a);
    if (!cwd.empty()) proc_.setWorkingDirectory(QString::fromStdString(cwd));
    proc_.start(QString::fromStdString(program), qargs);
}

bool RealChildProcess::write(const std::vector<unsigned char>& data, std::string& error) {
    if (proc_.state() != QProcess::Running) {
        error = "not running";
        return false;
    }
    const qint64 n = proc_.write(reinterpret_cast<const char*>(data.data()),
                                 static_cast<qint64>(data.size()));
    if (n < 0) {
        error = proc_.errorString().toStdString();
        return false;
    }
    return true;
}

void RealChildProcess::kill() {
    if (proc_.state() != QProcess::NotRunning) proc_.kill();
}

void RealChildProcess::on_event(std::function<void(const ProcessEvent&)> h) {
    handler_ = std::move(h);
}

void RealChildProcess::emit_event(const ProcessEvent& e) {
    if (handler_) handler_(e);
}

std::unique_ptr<ChildProcess> RealChildProcessFactory::create() {
    return std::make_unique<RealChildProcess>();
}

}  // namespace spectra::host
```

- [ ] **Step 3: Register both remaining capabilities**

In `host/src/plugin_main.cpp`, add `#include "real_child_process.h"`, `#include <spectra_host/fs_capability.h>`, `#include <spectra_host/process_capability.h>`, a global `spectra::host::RealChildProcessFactory g_process_factory;`, and inside the capability block:

```cpp
        // Blocking work goes to the global pool, never to the thread that just
        // took the HTTP request: dispatch runs on the Qt thread.
        auto async = [](std::function<void()> job) {
            QThreadPool::globalInstance()->start(new spectra::host::FunctionRunnable(std::move(job)));
        };
        caps.add("fs", std::make_unique<spectra::host::FsCapability>(async, sink));
        caps.add("process",
                 std::make_unique<spectra::host::ProcessCapability>(&g_process_factory, sink));
```

with `#include <QThreadPool>` and `#include <QRunnable>`, plus this adapter **in the file's anonymous namespace** alongside the other file-local globals — so it is written unqualified in the lambda above, `new FunctionRunnable(...)`, not `spectra::host::FunctionRunnable`:

```cpp
// QThreadPool takes a QRunnable, not a std::function.
class FunctionRunnable : public QRunnable {
public:
    explicit FunctionRunnable(std::function<void()> fn) : fn_(std::move(fn)) {
        setAutoDelete(true);
    }
    void run() override { fn_(); }

private:
    std::function<void()> fn_;
};
```

- [ ] **Step 3b: Drain the pool before the bridge goes away**

In `obs_module_unload` (or wherever `g_bridge` is torn down — grep for `g_bridge.reset` / `delete g_bridge`), **before** that teardown:

```cpp
    // An fs job still on the pool holds a pointer to a capability the registry
    // is about to destroy. The capability's destructor drops its flights so a
    // racing job delivers nothing, and this makes the race not happen at all.
    QThreadPool::globalInstance()->waitForDone();
```

It blocks for at most one file read, which is bounded by `kMaxReadBytes`.

- [ ] **Step 4: Add the sources to the plugin target**

Add `src/real_child_process.cpp` and `src/real_child_process.h` (Q_OBJECT), plus `src/fs_capability.cpp` and `src/process_capability.cpp` if Tasks 6 and 11 did not already add them to the `spectra-obs` list. Verify by grepping the file for each name.

- [ ] **Step 5: Build the plugin**

Run: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: build succeeds. Verified live in Task 15, checks 8-13.

- [ ] **Step 6: Commit**

```bash
git add host/src/real_child_process.h host/src/real_child_process.cpp host/src/plugin_main.cpp host/CMakeLists.txt
git commit -m "feat(capabilities): real child processes in a job object so a crashed host leaves no orphans"
```

---

### Task 13: Teach `dev_server` the four new capabilities

**Files:**
- Modify: `host/tools/dev_server.py:83-166`

**Interfaces:**
- Consumes: the RPC envelope shape from `_plugin_call`.
- Produces: `udp`, `tcp`, `fs`, `process` answering in the offline harness, so the panel probe in Task 14 exercises the same JS paths as the real bridge.

- [ ] **Step 1: Extend the accepted set**

In `host/tools/dev_server.py`, change the guard at line 95:

```python
    if capability not in ("store", "obs", "midi", "http", "udp", "tcp", "fs", "process"):
        return {"ok": False, "error": "unknown_capability"}
```

- [ ] **Step 2: Add the four fakes**

After the `http` block (line 150-165), before the final `return`, add:

```python
    # Faked, not implemented: the probe measures the panel half -- that a ref is
    # minted before the call, that events reach the handler that opened them and
    # that close unregisters it. Real sockets and real processes are the live
    # smoke's job, and a probe that opened them would be testing the OS.
    if capability == "udp":
        if method == "send":
            if not isinstance(args.get("data"), list):
                return {"ok": False, "error": "bad_args"}
            return {"ok": True, "result": None}
        if method == "listen":
            port = args.get("port")
            if not isinstance(port, int):
                return {"ok": False, "error": "bad_args"}
            # One datagram back, so the probe can assert the handler ran with
            # the bytes it was given rather than merely that no error came out.
            _cap_event(client, plugin, "udp", ref,
                       {"host": "127.0.0.1", "port": 55555, "data": [1, 2, 3]})
            return {"ok": True, "result": {"port": port}}
        if method in ("join", "leave"):
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "tcp":
        if method == "connect":
            _cap_event(client, plugin, "tcp", ref, {"event": "connected"})
            _cap_event(client, plugin, "tcp", ref, {"event": "data", "data": [79, 75]})
            return {"ok": True, "result": None}
        if method == "write":
            if not isinstance(args.get("data"), list):
                return {"ok": False, "error": "bad_args"}
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "fs":
        if method == "list":
            return {"ok": True, "result": {"entries": [{"name": "a.txt", "dir": False, "size": 2}]}}
        if method == "read":
            _cap_event(client, plugin, "fs", ref,
                       {"path": args.get("path", ""), "data": [104, 105]})
            return {"ok": True, "result": None}
        if method == "write":
            data = args.get("data")
            if not isinstance(data, list):
                return {"ok": False, "error": "bad_args"}
            _cap_event(client, plugin, "fs", ref,
                       {"path": args.get("path", ""), "written": len(data)})
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}

    if capability == "process":
        if method == "spawn":
            if not isinstance(args.get("program"), str) or not args.get("program"):
                return {"ok": False, "error": "bad_args"}
            _cap_event(client, plugin, "process", ref, {"event": "started", "pid": 4242})
            _cap_event(client, plugin, "process", ref, {"event": "stdout", "data": [104, 105]})
            _cap_event(client, plugin, "process", ref, {"event": "exited", "code": 0})
            return {"ok": True, "result": None}
        if method in ("write", "kill"):
            return {"ok": True, "result": None}
        return {"ok": False, "error": "unknown_method"}
```

- [ ] **Step 3: Verify the server still starts**

Run: `python host/tools/dev_server.py --check` if that flag exists; otherwise start it, fetch `http://127.0.0.1:8765/`, and stop it. A syntax error is the failure this step catches.

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py
git commit -m "test(dev-server): fake the four new capabilities so the offline probe still measures the panel"
```

---

### Task 14: Offline probe and its negative check

**Files:**
- Create: `tools/debug/probe_phase5.py`
- Create: `host/data/ui/__probe_phase5/manifest.json` and `main.mjs` — or reuse the fixture folder the phase 4 probe already builds. **Read `tools/debug/probe_phase4.py` first** and follow whatever fixture mechanism it uses rather than inventing a second one.

**Interfaces:**
- Consumes: `dev_server` fakes (Task 13); `ctx.local` (Task 4).
- Produces: a PASS/FAIL list on stdout, one line per check, and a non-zero exit on any FAIL.

**What this probe can and cannot prove, decided before writing it.** The panel-side change in this whole phase is *one property*, `ctx.local`. Everything else is host code, and `ctx.capability(name)` has been a generic Proxy since phase 4 (`plugin_api.js:101-110`) — it forwards any name and any method without knowing they exist. So a probe check like "udp.listen delivers on its ref" would pass against the pre-phase-5 panel the moment the `dev_server` fake answers, because **neither half of that path is new**.

Two consequences, both of which the first draft of this plan got wrong:

- The negative check must retreat `host/tools/dev_server.py` **as well as** `host/data/ui`. Retreating only the UI leaves the new fakes answering an old panel, which is not "the previous code" in any useful sense.
- Only checks 1 and 10 are expected to fail against the old tree. The rest are **regression coverage** — proof that batching events and the new envelope did not break the panel half that phase 4 built — and the plan says so instead of pretending they demonstrate phase 5. Claiming otherwise would be the s86 trap in a new costume: a check that passes for a reason unrelated to the code under test.

The mitigation for the rest is Task 15, not a cleverer probe. What is actually new here lives in sockets, files and processes, and only the live smoke touches those.

- [ ] **Step 1: Read the phase 4 probe**

Run: `cat tools/debug/probe_phase4.py`
Note how it starts its own `dev_server` (mandatory — a probe that expects one already running reports everything false, s85), how it writes its fixture plugin, and how it reaches the panel over CDP on `:9333` with `--window-size 1400,1400`.

- [ ] **Step 2: Write the probe**

Create `tools/debug/probe_phase5.py` following that structure exactly, with these checks. Each one must assert **state only the product can have produced** — never a global the fixture itself defines (the trap that made a phase 4 check pass against old code).

1. `ctx.local` is `true` when the probe drives the panel over `127.0.0.1`.
2. `udp.listen` returns a ref shaped `<pluginId>#<n>` and the handler registered for it receives `data == [1,2,3]`.
3. `udp.send` with a `data` that is not a list rejects, and the rejection reaches the plugin as a thrown error, not as a silent resolve.
4. `udp.close({ref})` unregisters the handler: a second `_cap_event` for that ref reaches nobody. Assert by counting handler calls in the fixture's own counter and then reading it from the page.
5. `tcp.connect` delivers `connected` then `data` **in that order** to the same handler.
6. `fs.list` result comes back on the call, with `entries[0].name == "a.txt"` — the synchronous path.
7. `fs.read` delivers on the ref, not on the call: assert the call resolved with no `data` and that the handler then saw `[104, 105]`.
8. `process.spawn` delivers `started`, `stdout` and `exited` to one handler, and `pid == 4242`.
9. Two plugins listening at once each get only their own events: assert plugin A's counter is 1 and plugin B's is 1 after one event each, not 2 and 0.
10. Deactivating the fixture plugin leaves the registry as it was: compare `pluginRegistry` contribution counts before activate and after deactivate.

- [ ] **Step 3: Run it and see it pass**

Run: `python tools/debug/probe_phase5.py`
Expected: 10/10 PASS.

- [ ] **Step 4: Run the negative check on the checks that can win it**

Run: `python tools/debug/negcheck.py <sha-before-task-4> tools/debug/probe_phase5.py host/data/ui host/tools/dev_server.py`
where `<sha>` is the commit before Task 4. Both paths must be given — see the note above. `negcheck.py` refuses to start if either path has uncommitted changes, because restoring destroys them (s85), so commit first.

Expected: **checks 1 and 10 FAIL** against the old tree — check 1 because `ctx.local` does not exist, check 10 because the old `dev_server` answers `unknown_capability` so nothing registers. Checks 2-9 are expected to pass against it and that is not a defect: they are regression coverage for a panel half that phase 4 already built and this phase must not break.

If check 1 or check 10 **passes** against the old code, that one is measuring the harness and must be rewritten before this task is done.

- [ ] **Step 5: Commit**

```bash
git add tools/debug/probe_phase5.py
git commit -m "test(probe): offline probe for the phase 5 panel half, checks 1 and 10 seen failing against the previous code"
```

---

### Task 15: Live smoke against real endpoints

**Files:**
- Create: `tools/debug/smoke_phase5.py`

**Interfaces:**
- Consumes: everything. This is the only place `real_udp_socket`, `real_tcp_connection`, `real_child_process` and the `413` answer are exercised at all.

The spec is explicit about why this task cannot be skipped or shrunk: the offline probe uses fakes, the `real_*` files are outside the test target, and what has to be proved here **is** the socket, the file and the process. Phase 4 paid this lesson at closing time.

- [ ] **Step 1: Read the phase 4 smoke**

Run: `cat tools/debug/smoke_phase4.py`
Reuse its CDP connection recipe verbatim: OBS relaunched with `--remote-debugging-port=9222`, websocket with `suppress_origin=True`, target found by title, bridge port taken from the target URL, token read from `window.SPECTRA_TOKEN`, reload with `Page.reload{ignoreCache: True}`.

- [ ] **Step 2: Deploy the build and a smoke fixture plugin**

Close OBS, copy `host/build-plugin/RelWithDebInfo/spectra-obs.dll` and the `data/` tree to `%ProgramData%\obs-studio\plugins\spectra-obs\`, and place the smoke fixture plugin under the module config `plugins/` folder. Archive whatever the deploy replaces into `.archive/deploy-backups/2026-08-06-plugins-phase5/` — the project archives, it does not delete.

- [ ] **Step 3: Write the smoke with a real endpoint per capability**

Create `tools/debug/smoke_phase5.py` with these checks. Every network peer, file and process is real and created by the script itself.

| # | Check | Real endpoint |
|---|---|---|
| 1 | `udp.send` reaches a listener | Python `socket.socket(AF_INET, SOCK_DGRAM)` bound in the script; assert the exact bytes |
| 2 | `udp.listen` receives a datagram the script sends | same socket, sending to the plugin's port |
| 3 | A second `listen` on the same port answers `busy` | two refs from the same panel |
| 4 | `udp.join` on a multicast group accepts and `leave` accepts | `239.255.0.1`, port 5568 — assert accepted; a delivered multicast datagram needs a second host and is out of scope, say so in the output |
| 5 | `tcp.connect` to a real listener delivers `connected` | Python `socketserver.TCPServer` in a thread |
| 6 | `tcp.write` arrives at that server byte for byte | assert on the server side |
| 7 | `tcp.connect` to a closed port delivers `closed` with a non-empty error | port 1 |
| 8 | `fs.write` really writes | read the file back with Python, assert content |
| 9 | `fs.read` of that file returns the same bytes as integers | assert the array |
| 9b | `fs.read` of a file larger than one 64 KB chunk arrives as numbered chunks and one `eof`, and reassembling them byte for byte gives the original | script writes a 200 KB file of known content; assert `seq` runs 0,1,2 with no gap and `total` matches |
| 10 | `fs.read` of a file over 4 MB answers `too_large` | script writes the file |
| 11 | `process.spawn` of a program that exits by itself delivers `started`, `stdout` and `exited` with code 0 | `cmd /c echo hi` |
| 12 | `process.spawn` of a program that does not exist delivers `exited` with an error | a made-up name |
| 13 | Closing the panel kills a long-running child | spawn `cmd /c pause`, note the pid from the `started` event, close the panel, wait past the 15 s presence grace **by polling with a ceiling** (never a fixed sleep — a fixed wait measures the clock, s86), then assert the pid is gone with `tasklist` |
| 14 | A `plugin_call` with a payload over 1 MB answers `too_large` and not `bad request` | `fs.write` of a 2 MB array |
| 15 | The batching holds under rate | script sends 500 datagrams as fast as it can to a `udp.listen`. **Do not assert received + dropped == 500**: UDP loses datagrams in the kernel receive buffer before the app ever sees them, so that number measures the network stack. Assert instead: the plugin received `> 0` and `<= 500`; every `payload.dropped` the plugin saw is a positive integer on the right ref; and the panel is still answering — a command round-trip returns while the flood is running. The point of the check is that the UI survives the rate, not that UDP is reliable |
| 16 | The loopback gate is what the allow-list says | from a LAN address: `udp` accepted (200), `fs` refused (403). Reuse the phase 4 smoke's LAN-request helper |
| 17 | Two panels each get only their own events | dock plus a LAN window, one `udp.listen` each on different ports |

- [ ] **Step 4: Run it**

Run: `python tools/debug/smoke_phase5.py`
Expected: 18/18. Any harness-caused failure (a fixed wait, an assertion counting rows in an unrendered tab) is a bug in the smoke, not in the product — fix the smoke and rerun the whole thing, do not annotate around it.

- [ ] **Step 5: Capture protocol-level exceptions during the run**

Run `tools/debug/obs_netlisten.py` alongside the smoke.
Expected: no `Runtime.exceptionThrown`, no crash, no navigation the script did not cause.

- [ ] **Step 6: Commit**

```bash
git add tools/debug/smoke_phase5.py
git commit -m "test(smoke): live phase 5 smoke with a real socket, server, file and child process for each capability"
```

---

### Task 16: Close the spec's open items and record the phase

**Files:**
- Modify: `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`
- Modify: `state.md`

- [ ] **Step 1: Update the execution table**

In the spec's "Estado de ejecución" table, set row 5 to `**HECHA** s88 (<first-sha>…<last-sha>), sonda 10/10 y smoke 18/18`. Use the real shas from `git log`.

- [ ] **Step 2: Replace each `[PENDIENTE]` with what was decided**

Four of them, each in its own section, each stating the decision and where it lives in the code:

- Objeto de contexto → `ctx.local`, `plugin_api.js`.
- Sobre RPC, tasa de `plugin_event` → the queue and the tick, `plugin_event_queue.h` and `BridgeServer::flush_plugin_events`.
- Propiedad de recursos, `reload_plugin` with a live child → `caps_.release("", id)` already kills them (`bridge_server.cpp`), and the Job Object covers a host that dies without unloading.
- Errores y exclusividad → the vocabulary in `capability_registry.h` and the `busy` rule for a bound port.

Also update the Catálogo row for `udp` (built, with `iface` and multicast) and the two open catalogue questions, which are now answered.

Four more things this phase decided that the spec does not yet say, all from the gap hunt:

- The drop notice is a `plugin_event` on the ref, never a new event type — the panel routes one type and logs the rest.
- `fs.read` is chunked; `fs.write` really tops out near 250 KB because a byte costs four characters as JSON.
- A unicast UDP bind is exclusive, a multicast one is shared.
- The Job Object closes the orphan question the spec left `[PENDIENTE]`, with the `started`-window race named as a known limit.

- [ ] **Step 3: Write the session entry in `state.md`**

Add a History entry under a new session heading, and update the "Sistema de plugins" TODO: fase 5 done, remaining 5b and 6. Record the new baselines from the actual test run, not from this plan's estimates.

Follow the project's markdown rules: every statement traceable to something said, read or run in the session; no closing summary; no invented justification.

- [ ] **Step 4: Commit**

```bash
git add docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md state.md
git commit -m "docs: record phase 5 and close the four open items the spec deferred to its plan"
```

---

## Self-Review

**Spec coverage.** Every phase-5 item in the spec maps to a task: `udp` → 7, 8; `tcp` → 9, 10; `fs` → 6; `process` → 11, 12; the synchronous/asynchronous rule → the method tables in 6, 7, 9, 11; binary as integers → the `bytes_from_json` helper in all four; the rate policy → 2, 3; the scope query → 4; the error vocabulary and exclusivity → 1 and the `busy` tests in 7; the size limits → 1 and 6; `dev_server` faking the new capabilities → 13; the negative check → 14; a live smoke with a real endpoint per capability → 15. `serial` is absent by decision (phase 5b). The loopback gate needs no code change; Task 15 check 16 pins it live, and the plan says so rather than leaving it looking forgotten.

**Known gap, stated rather than hidden.** The plan does not add unit tests for the loopback gate in `test_bridge_routes.cpp` even though the File Structure table lists that file. `plugin_capability_needs_loopback` is already covered by the phase 4 tests for `udp`/`tcp`, and `fs`/`process` fall through the allow-list by construction, so a new test would restate the existing one. If the executing engineer disagrees, adding four one-line `REQUIRE`s there is cheap and harmless.

**Placeholder scan.** No "TBD", no "add error handling", no "similar to Task N". Task 14's ten checks are described rather than written as code, deliberately: the fixture mechanism must match `probe_phase4.py`, which the engineer reads in Step 1, and inventing a second mechanism here would be worse than the words. Task 15 is a table for the same reason.

**Type consistency.** `EventSink` has one shape everywhere: `std::function<void(const std::string& client, const nlohmann::json& payload)>`, matching `HttpCapability` and `MidiCapability`. Byte vectors are `std::vector<unsigned char>` in all four new seams, and the JSON conversion both ways is one shared pair in `capability_registry.h` rather than four copies. `Async` is used only by `FsCapability`; `ProcessCapability` does not take one, because `QProcess::start` is already asynchronous — a difference worth noticing when reviewing Task 12's wiring, where only `fs` is handed the pool.

## Gap hunt

Second pass over the finished plan by scenario rather than by line, before any of it was executed. Eleven findings; all fixed above. Recorded because the reasoning is the expensive part and the next phase will want it.

| # | Scenario | What it would have done |
|---|---|---|
| 1 | A `udp.listen` overflows and the queue emits `plugin_dropped` | `onEvent` (`app.js:975`) routes **only** `plugin_event` to the plugin host and `appendLog`s everything else, so the drop notice would have flooded the Log with a repaint per event — the exact failure the batching exists to prevent, entering by the back door. Now a `plugin_event` with `payload.dropped` |
| 2 | A plugin reads a 4 MB file | One ~16 MB SSE frame written and flushed on the Qt thread. Now 64 KB chunks with `seq` and a final `eof`. And the reverse limit was never stated: `fs.write` really tops out near 250 KB because of the same 4× JSON expansion against the 1 MB request buffer |
| 3 | A plugin broadcasts Art-Net | `set_broadcast` set `MulticastLoopbackOption`, which has nothing to do with `SO_BROADCAST`; the send would fail with `WSAEACCES` on Windows. Now a real `setsockopt`, which is why every sender socket is bound |
| 4 | Two receivers on one sACN port | The `busy` rule refused the second — blocking the use case that put multicast in the capability. Exclusivity is now unicast-only |
| 5 | A live TCP connection is reset | `errorOccurred` **and** `disconnected` both fire, so the plugin got two `closed` events for one socket. Now emitted once |
| 6 | OBS unloads while an `fs.read` is on the pool | The job called into a destroyed capability. Now the destructor drops its flights and the module drains the pool first |
| 7 | The chunked read meets the ownership check | `still_wanted` consumed the flight on first delivery, so every chunk after the first looked like a reply for a departed panel and the file truncated silently. Split into a non-consuming `alive` and a consuming `finish` |
| 8 | Task 14's negative check is run | Only `ctx.local` is new in the panel; `ctx.capability` is a generic Proxy from phase 4, so 8 of 10 checks pass against the old code. As written the plan's own rule ("if any check passes, it measures the harness") would have condemned its own probe. Now the expectation is named per check and `dev_server.py` is retreated too |
| 9 | Smoke check 15 floods 500 datagrams | Asserting `received + dropped == 500` measures the kernel receive buffer, not the product. Loosened, with the reason |
| 10 | `flush_plugin_events` re-arms with a null timer | Operand order latched the armed flag at true forever and no event would ever be delivered again. Timer checked first |
| 11 | `release()` kills a child while holding the mutex | The kill calls back into a handler that takes the same non-recursive mutex. Now children are taken out of the table under the lock and killed outside it |

Two things were looked at and deliberately **not** changed: `QThreadPool` is used rather than a dedicated worker thread (the jobs are short and bounded, and the drain at unload closes the only lifetime question), and the Job Object assignment races a child that spawns grandchildren and exits inside the `started` window — written into `real_child_process.h` as a known limit instead of pretending the window is closed.
