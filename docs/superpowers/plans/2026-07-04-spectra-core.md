# spectra-core Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build spectra-core, the pure C++ cue engine library (domain model, sequencer, fades, undo/redo, show file persistence, event bus) fully testable without OBS.

**Architecture:** Static library `spectra-core` under `core/`, no OBS/Qt dependencies. All timing flows through an injected `Clock`; tests drive the engine deterministically with a simulated clock. Cue-types are plugins registered against an abstract contract; the core never knows what audio or video are.

**Tech Stack:** C++17, CMake >= 3.28, Catch2 v3 (vendored amalgamated), nlohmann/json v3.11.3 (vendored single header).

## Global Constraints

- License: GPL-3.0 for everything, spectra-core included (spec §8). Every source file starts with `// SPDX-License-Identifier: GPL-3.0`
- Code, comments, commit messages: English
- The core compiles alone, without OBS and without Qt (spec §2)
- All time comes from the injected clock, never the system clock directly (spec §1)
- "The show never stops because of an error": no uncaught exception may take down the engine (spec §5)
- Show file schema carries `format_version` with forward migrations from day one (spec §3)
- Everything under `core/`; the existing `poc/` directory is untouched
- Build/test commands (PowerShell, from repo root):
  - Configure: `cmake -S core -B core/build`
  - Build: `cmake --build core/build --config Debug`
  - Test: `core\build\Debug\spectra-core-tests.exe` (add `"[tag]"` to filter)

---

### Task 1: Project scaffold

**Files:**
- Create: `core/CMakeLists.txt`
- Create: `core/third_party/catch2/catch_amalgamated.hpp` (downloaded)
- Create: `core/third_party/catch2/catch_amalgamated.cpp` (downloaded)
- Create: `core/third_party/nlohmann/json.hpp` (downloaded)
- Create: `core/tests/test_scaffold.cpp`
- Create: `LICENSE` (GPL-3.0 text, repo root — only if absent)
- Create: `core/.gitignore`

**Interfaces:**
- Consumes: nothing
- Produces: build system every later task adds sources to; test runner `spectra-core-tests.exe`

- [ ] **Step 1: Vendor third-party files**

```powershell
New-Item -ItemType Directory -Force core/third_party/catch2, core/third_party/nlohmann, core/include/spectra, core/src, core/tests
curl.exe -L -o core/third_party/catch2/catch_amalgamated.hpp https://raw.githubusercontent.com/catchorg/Catch2/v3.7.1/extras/catch_amalgamated.hpp
curl.exe -L -o core/third_party/catch2/catch_amalgamated.cpp https://raw.githubusercontent.com/catchorg/Catch2/v3.7.1/extras/catch_amalgamated.cpp
curl.exe -L -o core/third_party/nlohmann/json.hpp https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp
if (-not (Test-Path LICENSE)) { curl.exe -L -o LICENSE https://www.gnu.org/licenses/gpl-3.0.txt }
```

Expected: four files downloaded (catch_amalgamated.hpp ~500 KB, json.hpp ~900 KB).

- [ ] **Step 2: Write CMakeLists and .gitignore**

`core/CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.28)
project(spectra-core VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Library sources are appended by later tasks.
set(SPECTRA_CORE_SOURCES "")

# Header-only until the first .cpp lands; INTERFACE would force a later edit,
# so use STATIC with a placeholder translation unit from task 2 onward.
add_library(spectra-core INTERFACE)
target_include_directories(spectra-core INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)
target_compile_features(spectra-core INTERFACE cxx_std_17)

enable_testing()
add_executable(spectra-core-tests
  third_party/catch2/catch_amalgamated.cpp
  tests/test_scaffold.cpp
)
target_link_libraries(spectra-core-tests PRIVATE spectra-core)
target_include_directories(spectra-core-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
add_test(NAME spectra-core-tests COMMAND spectra-core-tests)
```

Note for task 2: when the first `.cpp` file appears, change `add_library(spectra-core INTERFACE)` to `add_library(spectra-core STATIC <sources>)` and `INTERFACE` to `PUBLIC` in the two target commands. Task 2 shows the exact final form.

`core/.gitignore`:

```
build/
```

- [ ] **Step 3: Write the scaffold test**

`core/tests/test_scaffold.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

TEST_CASE("toolchain compiles and json parses", "[scaffold]") {
    auto j = nlohmann::json::parse(R"({"format_version": 1})");
    REQUIRE(j["format_version"].get<int>() == 1);
}
```

- [ ] **Step 4: Configure, build, run**

```powershell
cmake -S core -B core/build
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed (1 assertion in 1 test case)`.

- [ ] **Step 5: Commit**

```powershell
git add core/CMakeLists.txt core/.gitignore core/third_party core/tests/test_scaffold.cpp LICENSE
git commit -m "feat(core): scaffold spectra-core with Catch2 and nlohmann/json"
```

---

### Task 2: CueNumber — decimal orderable cue numbers

**Files:**
- Create: `core/include/spectra/cue_number.h`
- Create: `core/src/cue_number.cpp`
- Create: `core/tests/test_cue_number.cpp`
- Modify: `core/CMakeLists.txt` (library becomes STATIC)

**Interfaces:**
- Consumes: nothing
- Produces: `spectra::CueNumber` with `static std::optional<CueNumber> parse(const std::string&)`, `std::string str() const`, comparison operators (`==`, `!=`, `<`, `<=`, `>`, `>=`), `static std::optional<CueNumber> between(const CueNumber& a, const CueNumber& b)` (a < result < b), and free function `std::vector<CueNumber> renumber(std::size_t count, std::int64_t start, std::int64_t step)`. Used by `Cue` (task 6) and renumber command (task 15).

- [ ] **Step 1: Write the failing tests**

`core/tests/test_cue_number.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/cue_number.h>

using spectra::CueNumber;

TEST_CASE("parses and normalizes decimal numbers", "[cue_number]") {
    REQUIRE(CueNumber::parse("1").has_value());
    REQUIRE(CueNumber::parse("1.5")->str() == "1.5");
    REQUIRE(CueNumber::parse("2.10")->str() == "2.1");   // trailing zeros dropped
    REQUIRE(CueNumber::parse("007")->str() == "7");
    REQUIRE_FALSE(CueNumber::parse("").has_value());
    REQUIRE_FALSE(CueNumber::parse("1.").has_value());
    REQUIRE_FALSE(CueNumber::parse("a").has_value());
    REQUIRE_FALSE(CueNumber::parse("-1").has_value());
    REQUIRE_FALSE(CueNumber::parse("1.2.3").has_value());
}

TEST_CASE("orders as decimal fractions, not as strings", "[cue_number]") {
    auto n = [](const char* s) { return *CueNumber::parse(s); };
    REQUIRE(n("1.5") < n("1.75"));
    REQUIRE(n("1.75") < n("2"));
    REQUIRE(n("2.9") < n("2.95"));
    REQUIRE(n("2.1") == n("2.10"));
    REQUIRE(n("10") > n("9"));      // numeric, not lexicographic
}

TEST_CASE("between finds an intermediate number", "[cue_number]") {
    auto n = [](const char* s) { return *CueNumber::parse(s); };
    auto mid = CueNumber::between(n("1"), n("2"));
    REQUIRE(mid.has_value());
    REQUIRE(n("1") < *mid);
    REQUIRE(*mid < n("2"));

    auto tight = CueNumber::between(n("1.1"), n("1.2"));
    REQUIRE(tight.has_value());
    REQUIRE(n("1.1") < *tight);
    REQUIRE(*tight < n("1.2"));

    REQUIRE_FALSE(CueNumber::between(n("2"), n("2")).has_value());
    REQUIRE_FALSE(CueNumber::between(n("3"), n("2")).has_value());
}

TEST_CASE("renumber generates an evenly spaced sequence", "[cue_number]") {
    auto seq = spectra::renumber(3, 10, 10);
    REQUIRE(seq.size() == 3);
    REQUIRE(seq[0].str() == "10");
    REQUIRE(seq[1].str() == "20");
    REQUIRE(seq[2].str() == "30");
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/cue_number.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/cue_number.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace spectra {

// Decimal orderable cue number ("1", "1.5", "2.75").
// Stored normalized: integer part + fraction digits without trailing zeros,
// so 2.10 == 2.1 and comparison is numeric.
class CueNumber {
public:
    CueNumber() = default;
    static std::optional<CueNumber> parse(const std::string& text);
    std::string str() const;

    // Strictly-between number for inserting cues; nullopt when a >= b.
    static std::optional<CueNumber> between(const CueNumber& a, const CueNumber& b);

    bool operator==(const CueNumber& o) const { return integer_ == o.integer_ && fraction_ == o.fraction_; }
    bool operator!=(const CueNumber& o) const { return !(*this == o); }
    bool operator<(const CueNumber& o) const;
    bool operator>(const CueNumber& o) const { return o < *this; }
    bool operator<=(const CueNumber& o) const { return !(o < *this); }
    bool operator>=(const CueNumber& o) const { return !(*this < o); }

private:
    std::int64_t integer_{0};
    std::string fraction_;  // decimal digits, no trailing zeros
};

std::vector<CueNumber> renumber(std::size_t count, std::int64_t start, std::int64_t step);

}  // namespace spectra
```

`core/src/cue_number.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/cue_number.h>

#include <algorithm>
#include <cctype>

namespace spectra {

std::optional<CueNumber> CueNumber::parse(const std::string& text) {
    if (text.empty()) return std::nullopt;
    auto dot = text.find('.');
    std::string int_part = text.substr(0, dot);
    std::string frac_part = dot == std::string::npos ? "" : text.substr(dot + 1);
    if (int_part.empty()) return std::nullopt;
    if (dot != std::string::npos && frac_part.empty()) return std::nullopt;
    auto all_digits = [](const std::string& s) {
        return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
    };
    if (!all_digits(int_part) || !all_digits(frac_part)) return std::nullopt;

    CueNumber n;
    try {
        n.integer_ = std::stoll(int_part);
    } catch (...) {
        return std::nullopt;
    }
    while (!frac_part.empty() && frac_part.back() == '0') frac_part.pop_back();
    n.fraction_ = frac_part;
    return n;
}

std::string CueNumber::str() const {
    std::string s = std::to_string(integer_);
    if (!fraction_.empty()) s += "." + fraction_;
    return s;
}

bool CueNumber::operator<(const CueNumber& o) const {
    if (integer_ != o.integer_) return integer_ < o.integer_;
    // Pad fractions to equal width, compare as digit strings.
    std::string a = fraction_, b = o.fraction_;
    size_t w = std::max(a.size(), b.size());
    a.resize(w, '0');
    b.resize(w, '0');
    return a < b;
}

std::optional<CueNumber> CueNumber::between(const CueNumber& a, const CueNumber& b) {
    if (!(a < b)) return std::nullopt;
    // Whole number strictly between the integer parts, if there is one.
    if (b.integer_ - a.integer_ >= 2) {
        CueNumber m;
        m.integer_ = a.integer_ + 1;
        return m;
    }
    // Work on the fraction as an integer over 10^w.
    std::string fa = a.fraction_, fb = b.fraction_;
    size_t w = std::max(fa.size(), fb.size());
    fa.resize(w, '0');
    fb.resize(w, '0');
    long long va = w == 0 ? 0 : std::stoll(fa);
    long long vb;
    long long scale = 1;
    for (size_t i = 0; i < w; ++i) scale *= 10;
    if (b.integer_ > a.integer_) {
        vb = scale;  // b acts as a.integer_ + 1.0
    } else {
        vb = w == 0 ? 0 : std::stoll(fb);
    }
    if (vb - va < 2) {  // no room: add one digit of precision
        va *= 10;
        vb *= 10;
        scale *= 10;
        ++w;
    }
    long long mid = va + (vb - va) / 2;
    std::string digits = std::to_string(mid);
    if (digits.size() < w) digits.insert(0, w - digits.size(), '0');
    CueNumber m;
    m.integer_ = a.integer_;
    m.fraction_ = digits;
    while (!m.fraction_.empty() && m.fraction_.back() == '0') m.fraction_.pop_back();
    return m;
}

std::vector<CueNumber> renumber(std::size_t count, std::int64_t start, std::int64_t step) {
    std::vector<CueNumber> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto n = CueNumber::parse(std::to_string(start + static_cast<std::int64_t>(i) * step));
        out.push_back(*n);
    }
    return out;
}

}  // namespace spectra
```

- [ ] **Step 4: Switch the library to STATIC and add the test file**

`core/CMakeLists.txt` — replace the `add_library`/`target_*` block and the test executable sources with:

```cmake
add_library(spectra-core STATIC
  src/cue_number.cpp
)
target_include_directories(spectra-core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)
target_compile_features(spectra-core PUBLIC cxx_std_17)

enable_testing()
add_executable(spectra-core-tests
  third_party/catch2/catch_amalgamated.cpp
  tests/test_scaffold.cpp
  tests/test_cue_number.cpp
)
```

(The `target_link_libraries`, `target_include_directories` for tests, and `add_test` lines stay as in task 1.)

- [ ] **Step 5: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[cue_number]"
```

Expected: `All tests passed`.

- [ ] **Step 6: Commit**

```powershell
git add core/include/spectra/cue_number.h core/src/cue_number.cpp core/tests/test_cue_number.cpp core/CMakeLists.txt
git commit -m "feat(core): CueNumber decimal orderable numbers with between and renumber"
```

---

**CMake convention for every task below:** each new `tests/test_*.cpp` is appended to the `add_executable(spectra-core-tests ...)` source list and each new `src/*.cpp` to the `add_library(spectra-core STATIC ...)` source list in `core/CMakeLists.txt`, then included in the task's commit. This is part of every implementation step and is not repeated per task.

---

### Task 3: Injected clock and Timeline scheduler

**Files:**
- Create: `core/include/spectra/clock.h`
- Create: `core/include/spectra/timeline.h`
- Create: `core/src/timeline.cpp`
- Create: `core/tests/simulated_clock.h`
- Create: `core/tests/test_timeline.cpp`

**Interfaces:**
- Consumes: nothing
- Produces:
  - `spectra::Ms` = `std::chrono::milliseconds` (the time unit for the whole core)
  - `spectra::Clock` abstract: `virtual Ms now() const = 0`; `spectra::SteadyClock` real implementation
  - `spectra::Timeline`: `explicit Timeline(Clock&)`, `std::uint64_t schedule_in(Ms delay, std::function<void()> fn, std::uint64_t owner = 0)`, `void cancel(std::uint64_t id)`, `void tick()`, `void pause()`, `void resume()`, `bool paused() const`, `void suspend(std::uint64_t owner)` (freezes that owner's pending entries, storing their remaining delay), `void resume_owner(std::uint64_t owner)` (reschedules them with the remaining delay), `Ms now() const` (engine time = clock time minus accumulated pause). The Engine (task 7+) schedules every wait and timed action through Timeline tagged with the live instance's serial as owner; global pause (task 12) is `Timeline::pause`, per-cue pause is `suspend` per instance
  - Test helper `SimulatedClock` with `void advance(Ms)`

- [ ] **Step 1: Write the failing tests**

`core/tests/simulated_clock.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/clock.h>

class SimulatedClock : public spectra::Clock {
public:
    spectra::Ms now() const override { return t_; }
    void advance(spectra::Ms d) { t_ += d; }

private:
    spectra::Ms t_{0};
};
```

`core/tests/test_timeline.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/timeline.h>
#include "simulated_clock.h"

using namespace std::chrono_literals;
using spectra::Timeline;

TEST_CASE("runs actions when their time arrives, in order", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    std::vector<int> ran;
    tl.schedule_in(100ms, [&] { ran.push_back(1); });
    tl.schedule_in(50ms, [&] { ran.push_back(2); });

    tl.tick();
    REQUIRE(ran.empty());

    clock.advance(60ms);
    tl.tick();
    REQUIRE(ran == std::vector<int>{2});

    clock.advance(40ms);
    tl.tick();
    REQUIRE(ran == std::vector<int>{2, 1});
}

TEST_CASE("same due time runs in scheduling order", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    std::vector<int> ran;
    tl.schedule_in(10ms, [&] { ran.push_back(1); });
    tl.schedule_in(10ms, [&] { ran.push_back(2); });
    clock.advance(10ms);
    tl.tick();
    REQUIRE(ran == std::vector<int>{1, 2});
}

TEST_CASE("cancel prevents execution", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool ran = false;
    auto id = tl.schedule_in(10ms, [&] { ran = true; });
    tl.cancel(id);
    clock.advance(20ms);
    tl.tick();
    REQUIRE_FALSE(ran);
}

TEST_CASE("pause freezes engine time and pending delays", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool ran = false;
    tl.schedule_in(100ms, [&] { ran = true; });

    clock.advance(50ms);
    tl.tick();
    tl.pause();
    clock.advance(500ms);  // wall time passes, engine time does not
    tl.tick();
    REQUIRE_FALSE(ran);
    REQUIRE(tl.now() == 50ms);

    tl.resume();
    clock.advance(49ms);
    tl.tick();
    REQUIRE_FALSE(ran);
    clock.advance(1ms);
    tl.tick();
    REQUIRE(ran);
}

TEST_CASE("action scheduled from inside an action runs relative to now", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool second = false;
    tl.schedule_in(10ms, [&] { tl.schedule_in(10ms, [&] { second = true; }); });
    clock.advance(10ms);
    tl.tick();
    REQUIRE_FALSE(second);
    clock.advance(10ms);
    tl.tick();
    REQUIRE(second);
}

TEST_CASE("suspend freezes only that owner's entries", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool mine = false, other = false;
    tl.schedule_in(100ms, [&] { mine = true; }, /*owner=*/7);
    tl.schedule_in(100ms, [&] { other = true; }, /*owner=*/8);

    clock.advance(60ms);
    tl.tick();
    tl.suspend(7);
    clock.advance(40ms);
    tl.tick();
    REQUIRE_FALSE(mine);   // frozen with 40ms remaining
    REQUIRE(other);        // owner 8 untouched

    tl.resume_owner(7);
    clock.advance(39ms);
    tl.tick();
    REQUIRE_FALSE(mine);
    clock.advance(1ms);
    tl.tick();
    REQUIRE(mine);
}

TEST_CASE("cancel also reaches suspended entries", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool ran = false;
    auto id = tl.schedule_in(50ms, [&] { ran = true; }, 7);
    tl.suspend(7);
    tl.cancel(id);
    tl.resume_owner(7);
    clock.advance(100ms);
    tl.tick();
    REQUIRE_FALSE(ran);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/timeline.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/clock.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <chrono>

namespace spectra {

using Ms = std::chrono::milliseconds;

class Clock {
public:
    virtual ~Clock() = default;
    virtual Ms now() const = 0;
};

class SteadyClock : public Clock {
public:
    Ms now() const override {
        return std::chrono::duration_cast<Ms>(std::chrono::steady_clock::now().time_since_epoch());
    }
};

}  // namespace spectra
```

`core/include/spectra/timeline.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <utility>

#include <spectra/clock.h>

namespace spectra {

// Deterministic scheduler over an injected clock. All engine timing
// (pre/post-waits, timeline group offsets, panic fade end) goes through here.
// Engine time (now()) stops while paused; wall clock keeps running.
class Timeline {
public:
    explicit Timeline(Clock& clock) : clock_(clock) {}

    // owner tags the entry (the Engine uses the live instance serial);
    // owner 0 = untagged, cannot be suspended.
    std::uint64_t schedule_in(Ms delay, std::function<void()> fn, std::uint64_t owner = 0);
    void cancel(std::uint64_t id);
    void tick();  // runs every action due at engine time now()

    void pause();   // global: freezes engine time itself
    void resume();
    bool paused() const { return paused_; }

    void suspend(std::uint64_t owner);       // per-owner: park entries, keep remaining
    void resume_owner(std::uint64_t owner);  // reschedule parked entries

    Ms now() const;  // engine time = wall time - accumulated paused time

private:
    struct Entry {
        std::function<void()> fn;
        std::uint64_t owner;
    };
    struct Suspended {
        std::uint64_t id;
        std::uint64_t owner;
        Ms remaining;
        std::function<void()> fn;
    };
    Clock& clock_;
    // key: (due engine time, sequence) -> stable order for equal times
    std::map<std::pair<Ms, std::uint64_t>, Entry> queue_;
    std::vector<Suspended> suspended_;
    std::uint64_t next_id_{1};
    bool paused_{false};
    Ms paused_accum_{0};
    Ms pause_started_{0};
};

}  // namespace spectra
```

`core/src/timeline.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/timeline.h>

#include <vector>

namespace spectra {

Ms Timeline::now() const {
    if (paused_) return pause_started_ - paused_accum_;
    return clock_.now() - paused_accum_;
}

std::uint64_t Timeline::schedule_in(Ms delay, std::function<void()> fn, std::uint64_t owner) {
    std::uint64_t id = next_id_++;
    queue_.emplace(std::make_pair(now() + delay, id), Entry{std::move(fn), owner});
    return id;
}

void Timeline::cancel(std::uint64_t id) {
    for (auto it = queue_.begin(); it != queue_.end(); ++it) {
        if (it->first.second == id) {
            queue_.erase(it);
            return;
        }
    }
    for (auto it = suspended_.begin(); it != suspended_.end(); ++it) {
        if (it->id == id) {
            suspended_.erase(it);
            return;
        }
    }
}

void Timeline::tick() {
    if (paused_) return;
    // Re-read the queue each iteration: actions may schedule or cancel.
    while (!queue_.empty()) {
        auto it = queue_.begin();
        if (it->first.first > now()) break;
        auto fn = std::move(it->second.fn);
        queue_.erase(it);
        fn();
    }
}

void Timeline::suspend(std::uint64_t owner) {
    if (owner == 0) return;
    for (auto it = queue_.begin(); it != queue_.end();) {
        if (it->second.owner == owner) {
            Ms remaining = it->first.first - now();
            if (remaining < Ms{0}) remaining = Ms{0};
            suspended_.push_back({it->first.second, owner, remaining, std::move(it->second.fn)});
            it = queue_.erase(it);
        } else {
            ++it;
        }
    }
}

void Timeline::resume_owner(std::uint64_t owner) {
    for (auto it = suspended_.begin(); it != suspended_.end();) {
        if (it->owner == owner) {
            queue_.emplace(std::make_pair(now() + it->remaining, it->id),
                           Entry{std::move(it->fn), owner});
            it = suspended_.erase(it);
        } else {
            ++it;
        }
    }
}

void Timeline::pause() {
    if (paused_) return;
    pause_started_ = clock_.now();
    paused_ = true;
}

void Timeline::resume() {
    if (!paused_) return;
    paused_accum_ += clock_.now() - pause_started_;
    paused_ = false;
}

}  // namespace spectra
```

- [ ] **Step 4: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[timeline]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/clock.h core/include/spectra/timeline.h core/src/timeline.cpp core/tests/simulated_clock.h core/tests/test_timeline.cpp core/CMakeLists.txt
git commit -m "feat(core): injected Clock and pausable Timeline scheduler"
```

---

### Task 4: Outgoing event bus

**Files:**
- Create: `core/include/spectra/events.h`
- Create: `core/tests/test_events.cpp`

**Interfaces:**
- Consumes: `spectra::Ms` (task 3)
- Produces:
  - `spectra::EventType` enum: `cue_started, cue_stopped, cue_finished, cue_progress, cue_broken, cue_error, cue_paused, cue_resumed, playhead_moved, transport_paused, transport_resumed, panic, show_edited, show_loaded`
  - `spectra::Event` struct: `EventType type; std::string cue_id; std::string list_id; double progress; Ms position; std::string message; Ms time;`
  - `spectra::EventBus`: `std::uint64_t subscribe(std::function<void(const Event&)>)`, `void unsubscribe(std::uint64_t)`, `void emit(const Event&)`. A listener that throws must not break emission to other listeners (robustness rule). Thread-safe: subscribe/unsubscribe may come from any thread while the engine thread emits (`emit` snapshots the listener list under a mutex, then calls outside the lock — an unsubscribed listener may still receive one in-flight event). A listener may subscribe/unsubscribe from inside a callback without deadlock. The Engine emits every state change through this bus; the OBS bridge (plan 3) subscribes here

- [ ] **Step 1: Write the failing tests**

`core/tests/test_events.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/events.h>

using spectra::Event;
using spectra::EventBus;
using spectra::EventType;

TEST_CASE("delivers events to all subscribers in order", "[events]") {
    EventBus bus;
    std::vector<std::string> got;
    bus.subscribe([&](const Event& e) { got.push_back("a:" + e.cue_id); });
    bus.subscribe([&](const Event& e) { got.push_back("b:" + e.cue_id); });

    Event e;
    e.type = EventType::cue_started;
    e.cue_id = "c1";
    bus.emit(e);

    REQUIRE(got == std::vector<std::string>{"a:c1", "b:c1"});
}

TEST_CASE("unsubscribe stops delivery", "[events]") {
    EventBus bus;
    int count = 0;
    auto id = bus.subscribe([&](const Event&) { ++count; });
    bus.emit(Event{});
    bus.unsubscribe(id);
    bus.emit(Event{});
    REQUIRE(count == 1);
}

TEST_CASE("a throwing listener does not break the others", "[events]") {
    EventBus bus;
    bool second_ran = false;
    bus.subscribe([](const Event&) { throw std::runtime_error("boom"); });
    bus.subscribe([&](const Event&) { second_ran = true; });
    REQUIRE_NOTHROW(bus.emit(Event{}));
    REQUIRE(second_ran);
}

TEST_CASE("subscribing from inside a listener neither deadlocks nor crashes", "[events]") {
    EventBus bus;
    int late = 0;
    bus.subscribe([&](const Event&) {
        bus.subscribe([&](const Event&) { ++late; });
    });
    REQUIRE_NOTHROW(bus.emit(Event{}));  // late listener sees the NEXT emit
    bus.emit(Event{});
    REQUIRE(late >= 1);
}

TEST_CASE("concurrent subscribe while emitting does not crash", "[events]") {
    EventBus bus;
    std::atomic<bool> stop{false};
    std::thread subscriber([&] {
        while (!stop) {
            auto id = bus.subscribe([](const Event&) {});
            bus.unsubscribe(id);
        }
    });
    for (int i = 0; i < 1000; ++i) bus.emit(Event{});
    stop = true;
    subscriber.join();
    SUCCEED();
}
```

(add `#include <atomic>` and `#include <thread>` to the test file)

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/events.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/events.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <spectra/clock.h>

namespace spectra {

enum class EventType {
    cue_started,
    cue_stopped,
    cue_finished,
    cue_progress,
    cue_broken,
    cue_error,
    cue_paused,
    cue_resumed,
    playhead_moved,
    transport_paused,
    transport_resumed,
    panic,
    show_edited,
    show_loaded,
};

struct Event {
    EventType type{EventType::cue_started};
    std::string cue_id;
    std::string list_id;
    double progress{0.0};
    Ms position{0};  // media position for cue_progress
    std::string message;
    Ms time{0};
};

// Thread-safe: the engine thread emits while the bridge subscribes from
// its own thread. emit() snapshots the listeners under the lock and calls
// them outside it, so a listener may subscribe/unsubscribe reentrantly;
// an unsubscribed listener may still see one in-flight event.
class EventBus {
public:
    std::uint64_t subscribe(std::function<void(const Event&)> listener) {
        std::lock_guard<std::mutex> lock(mutex_);
        listeners_.emplace(next_id_, std::move(listener));
        return next_id_++;
    }
    void unsubscribe(std::uint64_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        listeners_.erase(id);
    }
    void emit(const Event& e) {
        std::vector<std::function<void(const Event&)>> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot.reserve(listeners_.size());
            for (auto& [id, fn] : listeners_) snapshot.push_back(fn);
        }
        for (auto& fn : snapshot) {
            try {
                fn(e);
            } catch (...) {
                // The show never stops because of an error: a broken
                // listener must not break emission to the rest.
            }
        }
    }

private:
    std::mutex mutex_;
    std::map<std::uint64_t, std::function<void(const Event&)>> listeners_;
    std::uint64_t next_id_{1};
};

}  // namespace spectra
```

- [ ] **Step 4: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[events]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/events.h core/tests/test_events.cpp core/CMakeLists.txt
git commit -m "feat(core): outgoing EventBus with listener isolation"
```

---

### Task 5: Cue-type contract and registry

**Files:**
- Create: `core/include/spectra/curve.h`
- Create: `core/include/spectra/cue_type.h`
- Create: `core/tests/fake_cue_type.h`
- Create: `core/tests/test_cue_type.cpp`

**Interfaces:**
- Consumes: `Ms` (task 3)
- Produces (the plugin API — plan 2's media cue-types and third-party cue-types implement exactly this):
  - `spectra::Curve`: `enum class Shape { linear, ease_in, ease_out, s_curve, custom }; Shape shape; std::vector<std::pair<double,double>> points;` plus free function `double curve_value(const Curve&, double t)` (t in [0,1], returns [0,1] progress along the curve)
  - `spectra::PropertySpec { std::string key, label, kind; nlohmann::json extra; }` — kind is one of `"number" | "bool" | "string" | "enum" | "file" | "matrix"`
  - `spectra::PropertyDescriptor { int schema_version; std::vector<PropertySpec> properties; std::optional<std::string> default_fade_param; }` — the UI generates the inspector from this (spec §2); `default_fade_param` is the parameter panic and plain fade-outs act on
  - `spectra::CueTypeCallbacks { std::function<void()> on_finished; std::function<void(double, Ms)> on_progress; std::function<void(const std::string&)> on_error; }`
  - `spectra::CueInstance` abstract: `bool start()`, `void stop()`, `void pause()`, `void resume()`, `void fade_to(const std::string& param, double value, const Curve&, Ms duration)`, `std::optional<Ms> duration() const` (effective duration reported by the cue-type — rate, play count, slices; `nullopt` = indefinite)
  - `spectra::CueType` abstract: `std::string id() const`, `PropertyDescriptor descriptor() const`, `bool validate(const Cue&) const`, `std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks)`, `virtual std::optional<Ms> duration_of(const Cue&) const { return std::nullopt; }` (effective duration for display — rate, play count, slices applied — without loading media; the UI's list and timeline views need it for idle cues) — `create_instance` is the contract's `load`; the spec's `preview` verb is implemented by the Engine (start out of sequence, task 12), not by the cue-type
  - `spectra::CueTypeRegistry`: `bool register_type(std::shared_ptr<CueType>)` (false on duplicate id), `CueType* find(const std::string& id) const`
  - Test double `FakeCueType`/`FakeInstance` (records calls, exposes callbacks so tests can simulate media finishing) — used by every engine test from task 7 on

- [ ] **Step 1: Write the failing tests**

`core/tests/fake_cue_type.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>
#include <string>
#include <vector>

#include <spectra/cue.h>
#include <spectra/cue_type.h>

// Test double. Instances record every contract call; tests drive
// callbacks by hand to simulate media finishing, progress or errors.
struct FadeCall {
    std::string param;
    double value;
    spectra::Ms duration;
};

class FakeInstance : public spectra::CueInstance {
public:
    FakeInstance(spectra::CueTypeCallbacks cb, std::optional<spectra::Ms> dur)
        : callbacks(std::move(cb)), dur_(dur) {}

    bool start() override { ++starts; return start_result; }
    void stop() override { ++stops; }
    void pause() override { ++pauses; }
    void resume() override { ++resumes; }
    void fade_to(const std::string& param, double value, const spectra::Curve&, spectra::Ms d) override {
        fades.push_back({param, value, d});
    }
    std::optional<spectra::Ms> duration() const override { return dur_; }

    void finish() { callbacks.on_finished(); }
    void fail(const std::string& msg) { callbacks.on_error(msg); }

    spectra::CueTypeCallbacks callbacks;
    int starts{0}, stops{0}, pauses{0}, resumes{0};
    bool start_result{true};
    std::vector<FadeCall> fades;

private:
    std::optional<spectra::Ms> dur_;
};

class FakeCueType : public spectra::CueType {
public:
    std::string id() const override { return "fake"; }
    spectra::PropertyDescriptor descriptor() const override {
        spectra::PropertyDescriptor d;
        d.schema_version = 1;
        d.properties = {{"volume", "Volume", "number", {}}};
        d.default_fade_param = "volume";
        return d;
    }
    bool validate(const spectra::Cue& cue) const override { return valid; }
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return instance_duration;
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks cb) override {
        if (throw_on_create) throw std::runtime_error("create failed");
        auto inst = std::make_unique<FakeInstance>(std::move(cb), instance_duration);
        inst->start_result = start_result;
        last = inst.get();
        created.push_back(inst.get());
        return inst;
    }

    bool valid{true};
    bool throw_on_create{false};
    bool start_result{true};
    std::optional<spectra::Ms> instance_duration{spectra::Ms{1000}};
    FakeInstance* last{nullptr};
    std::vector<FakeInstance*> created;
};
```

(Note: `fake_cue_type.h` includes `spectra/cue.h`, created in task 6. For this task's test only the registry and curve parts are exercised; add a minimal forward declaration test that does not need `Cue` yet — the full fake compiles from task 6 onward. To keep task 5 self-contained, `validate` and `create_instance` take `const Cue&` which task 5 declares as a forward reference.)

`core/tests/test_cue_type.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/cue_type.h>
#include <spectra/curve.h>

using namespace spectra;

namespace {
class MinimalType : public CueType {
public:
    explicit MinimalType(std::string id) : id_(std::move(id)) {}
    std::string id() const override { return id_; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
private:
    std::string id_;
};
}  // namespace

TEST_CASE("registry stores types and rejects duplicate ids", "[cue_type]") {
    CueTypeRegistry reg;
    REQUIRE(reg.register_type(std::make_shared<MinimalType>("audio")));
    REQUIRE_FALSE(reg.register_type(std::make_shared<MinimalType>("audio")));
    REQUIRE(reg.find("audio") != nullptr);
    REQUIRE(reg.find("audio")->id() == "audio");
    REQUIRE(reg.find("missing") == nullptr);
}

TEST_CASE("linear curve is identity", "[cue_type]") {
    Curve c;  // default linear
    REQUIRE(curve_value(c, 0.0) == Catch::Approx(0.0));
    REQUIRE(curve_value(c, 0.5) == Catch::Approx(0.5));
    REQUIRE(curve_value(c, 1.0) == Catch::Approx(1.0));
}

TEST_CASE("ease curves are monotonic and hit the endpoints", "[cue_type]") {
    for (auto shape : {Curve::Shape::ease_in, Curve::Shape::ease_out, Curve::Shape::s_curve}) {
        Curve c;
        c.shape = shape;
        REQUIRE(curve_value(c, 0.0) == Catch::Approx(0.0));
        REQUIRE(curve_value(c, 1.0) == Catch::Approx(1.0));
        double prev = 0.0;
        for (double t = 0.1; t <= 1.0; t += 0.1) {
            double v = curve_value(c, t);
            REQUIRE(v >= prev);
            prev = v;
        }
    }
}

TEST_CASE("custom curve interpolates its control points", "[cue_type]") {
    Curve c;
    c.shape = Curve::Shape::custom;
    c.points = {{0.0, 0.0}, {0.5, 1.0}, {1.0, 1.0}};  // fast attack, hold
    REQUIRE(curve_value(c, 0.25) == Catch::Approx(0.5));
    REQUIRE(curve_value(c, 0.75) == Catch::Approx(1.0));
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — headers not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/curve.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <utility>
#include <vector>

namespace spectra {

// Fade curve. curve_value maps normalized time t [0,1] to normalized
// progress [0,1]. Custom curves are editable control points (spec §1b).
struct Curve {
    enum class Shape { linear, ease_in, ease_out, s_curve, custom };
    Shape shape{Shape::linear};
    std::vector<std::pair<double, double>> points;  // (t, value), sorted by t; custom only
};

double curve_value(const Curve& c, double t);

}  // namespace spectra
```

`core/src/curve.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/curve.h>

#include <algorithm>

namespace spectra {

double curve_value(const Curve& c, double t) {
    t = std::clamp(t, 0.0, 1.0);
    switch (c.shape) {
    case Curve::Shape::linear:
        return t;
    case Curve::Shape::ease_in:
        return t * t;
    case Curve::Shape::ease_out:
        return 1.0 - (1.0 - t) * (1.0 - t);
    case Curve::Shape::s_curve:
        return t * t * (3.0 - 2.0 * t);  // smoothstep
    case Curve::Shape::custom: {
        if (c.points.empty()) return t;
        if (t <= c.points.front().first) return c.points.front().second;
        for (size_t i = 1; i < c.points.size(); ++i) {
            if (t <= c.points[i].first) {
                auto [t0, v0] = c.points[i - 1];
                auto [t1, v1] = c.points[i];
                if (t1 == t0) return v1;
                double f = (t - t0) / (t1 - t0);
                return v0 + f * (v1 - v0);
            }
        }
        return c.points.back().second;
    }
    }
    return t;
}

}  // namespace spectra
```

`core/include/spectra/cue_type.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/clock.h>
#include <spectra/curve.h>

namespace spectra {

class Cue;  // defined in spectra/cue.h (task 6)

// One inspector field, declared by the cue-type. The UI renders it;
// the core never interprets `key` (spec §2: property descriptor).
struct PropertySpec {
    std::string key;
    std::string label;
    std::string kind;  // "number" | "bool" | "string" | "enum" | "file" | "matrix"
    nlohmann::json extra;  // kind-specific: min/max, enum values, file filters...
};

struct PropertyDescriptor {
    int schema_version{1};  // versioned like the show file (spec §2)
    std::vector<PropertySpec> properties;
    // Parameter panic fades and plain fade-out act on, if any.
    std::optional<std::string> default_fade_param;
};

// plugin -> core callbacks (spec §1): without on_finished,
// "trigger after end" cannot work.
struct CueTypeCallbacks {
    std::function<void()> on_finished;
    std::function<void(double progress, Ms position)> on_progress;
    std::function<void(const std::string& message)> on_error;
};

// One live playback of a cue. The core may hold several per cue
// (retrigger policy "new instance").
class CueInstance {
public:
    virtual ~CueInstance() = default;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual void pause() = 0;   // the cue-type decides how to pause its media
    virtual void resume() = 0;
    virtual void fade_to(const std::string& param, double value, const Curve& curve, Ms duration) = 0;
    // Effective duration (rate, play count, slices applied) reported by the
    // cue-type; nullopt = indefinite / unknown (spec §1).
    virtual std::optional<Ms> duration() const = 0;
};

// core -> plugin contract (spec §1): load/start/stop/pause/resume/fade_to.
// `create_instance` is `load`. `preview` is an Engine verb (out-of-sequence
// start), not a cue-type method.
class CueType {
public:
    virtual ~CueType() = default;
    virtual std::string id() const = 0;
    virtual PropertyDescriptor descriptor() const = 0;
    // Target/params check at load and arm time; false marks the cue broken.
    virtual bool validate(const Cue& cue) const = 0;
    // Effective duration for display (rate, play count, slices applied),
    // computed without loading media. nullopt = unknown / indefinite.
    virtual std::optional<Ms> duration_of(const Cue& cue) const { return std::nullopt; }
    virtual std::unique_ptr<CueInstance> create_instance(const Cue& cue, CueTypeCallbacks callbacks) = 0;
};

// Own and third-party cue-types register through the same API (spec §2).
class CueTypeRegistry {
public:
    bool register_type(std::shared_ptr<CueType> type) {
        if (!type) return false;
        auto [it, inserted] = types_.emplace(type->id(), std::move(type));
        return inserted;
    }
    CueType* find(const std::string& id) const {
        auto it = types_.find(id);
        return it == types_.end() ? nullptr : it->second.get();
    }

private:
    std::map<std::string, std::shared_ptr<CueType>> types_;
};

}  // namespace spectra
```

- [ ] **Step 4: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[cue_type]"
```

Expected: `All tests passed`. (`fake_cue_type.h` is committed now but first compiled by task 7's tests, after `Cue` exists.)

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/curve.h core/src/curve.cpp core/include/spectra/cue_type.h core/tests/fake_cue_type.h core/tests/test_cue_type.cpp core/CMakeLists.txt
git commit -m "feat(core): cue-type contract, registry, curves and property descriptor"
```

---

### Task 6: Cue data model

**Files:**
- Create: `core/include/spectra/cue.h`
- Create: `core/tests/test_cue.cpp`

**Interfaces:**
- Consumes: `CueNumber` (task 2), `Ms` (task 3), `Curve` (task 5)
- Produces (used by every later task):
  - `spectra::NextAction` enum: `do_nothing, trigger_after_postwait, trigger_after_end, select_after_postwait, select_after_end`
  - `spectra::RetriggerPolicy` enum: `restart, new_instance, ignore`
  - `spectra::CueState` enum: `idle, pre_waiting, running, post_waiting, done`
  - `spectra::GroupMode` enum: `none, timeline, start_first_enter, start_first_exit, playlist`
  - `spectra::FadeSpec { Ms duration{0}; Curve curve; }`
  - `spectra::Cue` struct (fields below) with `static Cue make(const std::string& number, const std::string& type)` generating a unique `id`
  - `std::string spectra::new_id()` — unique id generator: random 64-bit session seed + monotonic counter (`cue-<seed>-<n>`), so ids minted now never collide with ids loaded from a show saved by an earlier session

- [ ] **Step 1: Write the failing tests**

`core/tests/test_cue.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/cue.h>

using namespace spectra;
using namespace std::chrono_literals;

TEST_CASE("make creates a cue with unique id and sane defaults", "[cue]") {
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    REQUIRE_FALSE(a.id.empty());
    REQUIRE(a.id != b.id);
    REQUIRE(a.id.rfind("cue-", 0) == 0);
    REQUIRE(a.id.size() > 20);  // session seed embedded: no cross-session collisions
    REQUIRE(a.number.str() == "1");
    REQUIRE(a.type == "fake");
    REQUIRE(a.pre_wait == 0ms);
    REQUIRE(a.post_wait == 0ms);
    REQUIRE_FALSE(a.duration_override.has_value());
    REQUIRE(a.next_action == NextAction::do_nothing);
    REQUIRE(a.retrigger == RetriggerPolicy::restart);
    REQUIRE(a.armed);
    REQUIRE(a.group_mode == GroupMode::none);
    REQUIRE(a.children.empty());
    REQUIRE(a.target.empty());
    REQUIRE_FALSE(a.fade_in.has_value());
    REQUIRE_FALSE(a.fade_out.has_value());
}

TEST_CASE("groups hold children recursively", "[cue]") {
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    Cue child = Cue::make("1.1", "fake");
    Cue inner = Cue::make("1.2", "group");
    inner.group_mode = GroupMode::playlist;
    inner.children.push_back(Cue::make("1.2.1", "fake"));
    g.children.push_back(child);
    g.children.push_back(inner);
    REQUIRE(g.children.size() == 2);
    REQUIRE(g.children[1].children.size() == 1);
}

TEST_CASE("params carry an opaque cue-type section", "[cue]") {
    Cue c = Cue::make("1", "fake");
    c.params["volume"] = 0.8;
    c.params["matrix"] = nlohmann::json::array();
    REQUIRE(c.params["volume"].get<double>() == Catch::Approx(0.8));
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/cue.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/cue.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/clock.h>
#include <spectra/cue_number.h>
#include <spectra/curve.h>

namespace spectra {

// Next action, 5 values from LiSP; replaces QLab auto-continue/follow (spec §1).
enum class NextAction {
    do_nothing,
    trigger_after_postwait,
    trigger_after_end,
    select_after_postwait,
    select_after_end,
};

// What firing an already-playing cue does (spec §1).
enum class RetriggerPolicy { restart, new_instance, ignore };

// Runtime state of one live instance (spec §1). `broken` is not an
// instance state: it is a per-cue validation flag owned by the Engine.
enum class CueState { idle, pre_waiting, running, post_waiting, done };

// QLab v5 group modes; timeline is a first-class requirement (spec §1).
enum class GroupMode { none, timeline, start_first_enter, start_first_exit, playlist };

struct FadeSpec {
    Ms duration{0};
    Curve curve;
};

// Unique across sessions: a show saved by one process and reopened by
// another must never collide with ids minted later. A random 64-bit
// session seed plus a monotonic counter makes that collision negligible.
inline std::string new_id() {
    static const std::uint64_t session_seed = [] {
        std::random_device rd;
        return (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
    }();
    static std::atomic<std::uint64_t> counter{1};
    char buf[40];
    std::snprintf(buf, sizeof buf, "cue-%016llx-%llx",
                  static_cast<unsigned long long>(session_seed),
                  static_cast<unsigned long long>(counter.fetch_add(1)));
    return buf;
}

// The universal primitive. Pure data: no behavior, no OBS, no locks.
// Live instances snapshot a copy at trigger time, so edits during
// execution apply on the next start (spec §1, edición durante ejecución).
struct Cue {
    std::string id;                 // unique, stable across renumbering
    CueNumber number;               // unique per show, orderable
    std::string name;
    std::string notes;
    std::uint32_t color{0};        // 0xRRGGBB
    std::string type;               // cue-type id; "group" reserved for groups
    std::string target;             // cue id, or resource the cue-type interprets
    Ms pre_wait{0};
    std::optional<Ms> duration_override;  // own duration; else from target/cue-type
    Ms post_wait{0};
    NextAction next_action{NextAction::do_nothing};
    RetriggerPolicy retrigger{RetriggerPolicy::restart};
    bool armed{true};
    std::optional<FadeSpec> fade_in;
    std::optional<FadeSpec> fade_out;
    GroupMode group_mode{GroupMode::none};
    std::vector<Cue> children;      // groups only, recursive
    nlohmann::json params;          // opaque cue-type section (spec §3)

    static Cue make(const std::string& number, const std::string& type) {
        Cue c;
        c.id = new_id();
        if (auto n = CueNumber::parse(number)) c.number = *n;
        c.type = type;
        c.params = nlohmann::json::object();
        return c;
    }
};

}  // namespace spectra
```

- [ ] **Step 4: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[cue]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/cue.h core/tests/test_cue.cpp core/CMakeLists.txt
git commit -m "feat(core): Cue data model with next actions, retrigger policy and groups"
```

---

### Task 7: Engine with live instances and retrigger policies

**Files:**
- Create: `core/include/spectra/show.h`
- Create: `core/include/spectra/engine.h`
- Create: `core/src/show.cpp`
- Create: `core/src/engine.cpp`
- Create: `core/tests/test_engine_instances.cpp`

**Interfaces:**
- Consumes: `Cue` (task 6), `CueTypeRegistry`/`CueInstance` (task 5), `Timeline`/`Clock` (task 3), `EventBus` (task 4), `FakeCueType` (task 5)
- Produces:
  - `spectra::CartSlot { int page, row, col; std::string cue_id; }`
  - `spectra::CueList { std::string id, name; std::vector<Cue> cues; std::string playhead_cue_id; std::vector<CartSlot> cart_layout; }`
  - `spectra::Show { int format_version{1}; std::string name; std::vector<CueList> lists; std::string active_list_id; }` with `Cue* find_cue(const std::string& id)` (recursive through groups), `CueList* find_list(const std::string& id)`, `CueList* active_list()`, `CueList* list_of(const std::string& cue_id)`
  - `spectra::Engine`: `Engine(Clock&, CueTypeRegistry&, EventBus&)`, `Show& show()`, `Timeline& timeline()`, `void tick()`, `void trigger(const std::string& cue_id)`, `void stop(const std::string&)`, `void pause(const std::string&)`, `void resume(const std::string&)`, `void fade_to(const std::string& cue_id, const std::string& param, double value, const Curve&, Ms duration)`, `std::size_t live_count(const std::string&) const`, `std::vector<CueState> live_states(const std::string&) const`
  - The Engine constructor creates a default empty `CueList` named `"Main"` and makes it active
  - Internal `Engine::Live` struct (cue snapshot + `std::unique_ptr<CueInstance>` + `CueState` + serial); later tasks extend it. Control operations act on **all** live instances of a cue (spec §1)

- [ ] **Step 1: Write the failing tests**

`core/tests/test_engine_instances.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};

    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }

    Cue& add_cue(const char* number) {
        Cue c = Cue::make(number, "fake");
        engine.show().active_list()->cues.push_back(c);
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d = Ms{0}) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("trigger creates and starts an instance", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    f.engine.trigger(c.id);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.fake->last->starts == 1);
    REQUIRE(f.engine.live_count(c.id) == 1);
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::running});
}

TEST_CASE("finish moves to done and the instance is reaped on tick", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    f.engine.trigger(c.id);
    f.fake->last->finish();
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::done});
    f.step();
    REQUIRE(f.engine.live_count(c.id) == 0);
}

TEST_CASE("retrigger restart stops the previous instance", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::restart;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    REQUIRE(f.fake->created.size() == 2);
    REQUIRE(f.fake->created[0]->stops == 1);
    f.step();
    REQUIRE(f.engine.live_count(c.id) == 1);
}

TEST_CASE("retrigger new_instance keeps multiple live instances", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::new_instance;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    REQUIRE(f.engine.live_count(c.id) == 2);

    // control ops act on ALL live instances
    f.engine.pause(c.id);
    REQUIRE(f.fake->created[0]->pauses == 1);
    REQUIRE(f.fake->created[1]->pauses == 1);
    f.engine.stop(c.id);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[1]->stops == 1);
    f.step();
    REQUIRE(f.engine.live_count(c.id) == 0);
}

TEST_CASE("retrigger ignore does nothing while an instance is live", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::ignore;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    REQUIRE(f.fake->created.size() == 1);
}

TEST_CASE("fade_to reaches every live instance", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::new_instance;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    f.engine.fade_to(c.id, "volume", 0.2, Curve{}, 500ms);
    REQUIRE(f.fake->created[0]->fades.size() == 1);
    REQUIRE(f.fake->created[1]->fades.size() == 1);
    REQUIRE(f.fake->created[0]->fades[0].value == Catch::Approx(0.2));
}

TEST_CASE("events are emitted for start, finish and stop", "[engine]") {
    Fixture f;
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    Cue& c = f.add_cue("1");
    f.engine.trigger(c.id);
    f.fake->last->finish();
    REQUIRE(types == std::vector<EventType>{EventType::cue_started, EventType::cue_finished});
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/engine.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/show.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <vector>

#include <spectra/cue.h>

namespace spectra {

// Cart layout: where each cue's button sits in the grid (spec §3, §4).
struct CartSlot {
    int page{0};
    int row{0};
    int col{0};
    std::string cue_id;
};

struct CueList {
    std::string id;
    std::string name;
    std::vector<Cue> cues;
    std::string playhead_cue_id;  // empty = no cue standing by
    std::vector<CartSlot> cart_layout;
};

// Pure data. Execution state (playhead aside) lives in the Engine and
// never persists: a show always opens cold (spec §3).
struct Show {
    int format_version{1};
    std::string name;
    std::vector<CueList> lists;
    std::string active_list_id;

    Cue* find_cue(const std::string& id);
    const Cue* find_cue(const std::string& id) const;
    CueList* find_list(const std::string& id);
    CueList* active_list();
    CueList* list_of(const std::string& cue_id);
};

}  // namespace spectra
```

`core/src/show.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/show.h>

namespace spectra {
namespace {

Cue* find_in(std::vector<Cue>& cues, const std::string& id) {
    for (auto& c : cues) {
        if (c.id == id) return &c;
        if (Cue* hit = find_in(c.children, id)) return hit;
    }
    return nullptr;
}

}  // namespace

Cue* Show::find_cue(const std::string& id) {
    for (auto& l : lists)
        if (Cue* hit = find_in(l.cues, id)) return hit;
    return nullptr;
}

const Cue* Show::find_cue(const std::string& id) const {
    return const_cast<Show*>(this)->find_cue(id);
}

CueList* Show::find_list(const std::string& id) {
    for (auto& l : lists)
        if (l.id == id) return &l;
    return nullptr;
}

CueList* Show::active_list() { return find_list(active_list_id); }

CueList* Show::list_of(const std::string& cue_id) {
    for (auto& l : lists)
        if (find_in(l.cues, cue_id)) return &l;
    return nullptr;
}

}  // namespace spectra
```

`core/include/spectra/engine.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <spectra/clock.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>
#include <spectra/events.h>
#include <spectra/show.h>
#include <spectra/timeline.h>

namespace spectra {

class Engine {
public:
    Engine(Clock& clock, CueTypeRegistry& registry, EventBus& bus);

    Show& show() { return show_; }
    Timeline& timeline() { return timeline_; }

    // Advance scheduled work and reap finished instances. The engine
    // thread (task 18) calls this in its loop; tests call it directly.
    void tick();

    void trigger(const std::string& cue_id);
    void stop(const std::string& cue_id);
    void pause(const std::string& cue_id);
    void resume(const std::string& cue_id);
    void fade_to(const std::string& cue_id, const std::string& param, double value,
                 const Curve& curve, Ms duration);

    std::size_t live_count(const std::string& cue_id) const;
    std::vector<CueState> live_states(const std::string& cue_id) const;

private:
    struct Live {
        std::uint64_t serial{0};
        std::string cue_id;
        Cue snapshot;                        // edits apply on next start (spec §1)
        std::unique_ptr<CueInstance> media;  // null while pre-waiting, and for groups
        CueState state{CueState::idle};
        bool finished{false};       // media (or duration) ended
        bool postwait_done{true};   // task 9 manages the post-wait timer
        bool preview{false};        // task 12: no next action, no playhead
    };
    using LivePtr = std::shared_ptr<Live>;

    LivePtr start_instance(const Cue& cue);
    void begin(const LivePtr& live);           // actual start (after pre-wait)
    void on_media_finished(std::uint64_t serial);
    void finish_if_complete(const LivePtr& live);
    void stop_now(const LivePtr& live);
    LivePtr by_serial(std::uint64_t serial) const;
    std::vector<LivePtr> live_of(const std::string& cue_id) const;
    void emit(EventType type, const std::string& cue_id, const std::string& msg = "");
    void reap();

    Clock& clock_;
    CueTypeRegistry& registry_;
    EventBus& bus_;
    Timeline timeline_;
    Show show_;
    std::vector<LivePtr> live_;
    std::uint64_t next_serial_{1};
};

}  // namespace spectra
```

`core/src/engine.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/engine.h>

#include <algorithm>

namespace spectra {

Engine::Engine(Clock& clock, CueTypeRegistry& registry, EventBus& bus)
    : clock_(clock), registry_(registry), bus_(bus), timeline_(clock) {
    CueList main;
    main.id = new_id();
    main.name = "Main";
    show_.lists.push_back(main);
    show_.active_list_id = show_.lists.front().id;
}

void Engine::tick() {
    timeline_.tick();
    reap();
}

void Engine::trigger(const std::string& cue_id) {
    Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    if (live_count(cue_id) > 0) {
        switch (cue->retrigger) {
        case RetriggerPolicy::ignore:
            return;
        case RetriggerPolicy::restart:
            stop(cue_id);
            break;
        case RetriggerPolicy::new_instance:
            break;
        }
    }
    start_instance(*cue);
}

Engine::LivePtr Engine::start_instance(const Cue& cue) {
    auto live = std::make_shared<Live>();
    live->serial = next_serial_++;
    live->cue_id = cue.id;
    live->snapshot = cue;  // instances never see later edits
    live_.push_back(live);
    begin(live);  // task 9 schedules this behind pre-wait instead
    return live;
}

void Engine::begin(const LivePtr& live) {
    const Cue& cue = live->snapshot;
    live->state = CueState::running;

    if (cue.armed) {
        if (CueType* type = registry_.find(cue.type)) {
            CueTypeCallbacks cb;
            std::uint64_t serial = live->serial;
            cb.on_finished = [this, serial] { on_media_finished(serial); };
            cb.on_progress = [this, serial](double p, Ms) {
                if (auto l = by_serial(serial)) {
                    Event e;
                    e.type = EventType::cue_progress;
                    e.cue_id = l->cue_id;
                    e.progress = p;
                    e.time = timeline_.now();
                    bus_.emit(e);
                }
            };
            cb.on_error = [this, serial](const std::string& m) {
                if (auto l = by_serial(serial)) emit(EventType::cue_error, l->cue_id, m);
            };
            live->media = type->create_instance(cue, std::move(cb));
            if (live->media) live->media->start();
        }
    }
    emit(EventType::cue_started, live->cue_id);

    if (!live->media) {
        // Disarmed cue or no media: nothing plays, the cue ends at once.
        live->finished = true;
        finish_if_complete(live);
    }
}

void Engine::on_media_finished(std::uint64_t serial) {
    if (auto live = by_serial(serial)) {
        if (live->finished) return;  // idempotent
        live->finished = true;
        emit(EventType::cue_finished, live->cue_id);
        finish_if_complete(live);
    }
}

void Engine::finish_if_complete(const LivePtr& live) {
    if (live->finished && live->postwait_done) {
        live->state = CueState::done;
    } else if (live->finished) {
        live->state = CueState::post_waiting;
    }
}

void Engine::stop_now(const LivePtr& live) {
    if (live->state == CueState::done) return;
    if (live->media) live->media->stop();
    live->finished = true;
    live->postwait_done = true;
    live->state = CueState::done;
    emit(EventType::cue_stopped, live->cue_id);
}

void Engine::stop(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) stop_now(live);
}

void Engine::pause(const std::string& cue_id) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->pause();
}

void Engine::resume(const std::string& cue_id) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->resume();
}

void Engine::fade_to(const std::string& cue_id, const std::string& param, double value,
                     const Curve& curve, Ms duration) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->fade_to(param, value, curve, duration);
}

std::size_t Engine::live_count(const std::string& cue_id) const {
    return live_of(cue_id).size();
}

std::vector<CueState> Engine::live_states(const std::string& cue_id) const {
    std::vector<CueState> out;
    for (auto& live : live_of(cue_id)) out.push_back(live->state);
    return out;
}

Engine::LivePtr Engine::by_serial(std::uint64_t serial) const {
    for (auto& l : live_)
        if (l->serial == serial) return l;
    return nullptr;
}

std::vector<Engine::LivePtr> Engine::live_of(const std::string& cue_id) const {
    std::vector<LivePtr> out;
    for (auto& l : live_)
        if (l->cue_id == cue_id) out.push_back(l);
    return out;
}

void Engine::emit(EventType type, const std::string& cue_id, const std::string& msg) {
    Event e;
    e.type = type;
    e.cue_id = cue_id;
    e.message = msg;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::reap() {
    live_.erase(std::remove_if(live_.begin(), live_.end(),
                               [](const LivePtr& l) { return l->state == CueState::done; }),
                live_.end());
}

}  // namespace spectra
```

- [ ] **Step 4: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[engine]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/show.h core/src/show.cpp core/include/spectra/engine.h core/src/engine.cpp core/tests/test_engine_instances.cpp core/CMakeLists.txt
git commit -m "feat(core): Engine with live instances, retrigger policies and control ops"
```

---

### Task 8: Cue lists, playhead and GO

**Files:**
- Create: `core/include/spectra/sequence.h`
- Create: `core/src/sequence.cpp`
- Create: `core/tests/test_go.cpp`
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: `Show`/`CueList` (task 7), `Engine` (task 7)
- Produces:
  - `std::string spectra::next_in_sequence(const CueList& list, const std::string& cue_id)` — id of the cue after `cue_id` in list order; from the last child of a group it walks up to the group's next sibling; empty string when there is no next. Groups count as a single step at their level (their children are entered only by group semantics, task 10)
  - `Engine::go()` — triggers the active list's playhead cue, then advances the playhead to `next_in_sequence` and emits `playhead_moved`
  - `Engine::select(const std::string& cue_id)` — sets the playhead of the list containing the cue; emits `playhead_moved`
  - `Engine::set_active_list(const std::string& list_id)` — GO operates on the active list (spec §1)
  - New lists: callers push into `show().lists`; playhead defaults to the first cue when a list gains its first cue via `select`

- [ ] **Step 1: Write the failing tests**

`core/tests/test_go.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/sequence.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
};
}  // namespace

TEST_CASE("next_in_sequence walks siblings and out of groups", "[go]") {
    CueList list;
    list.cues.push_back(Cue::make("1", "fake"));
    Cue g = Cue::make("2", "group");
    g.group_mode = GroupMode::playlist;
    g.children.push_back(Cue::make("2.1", "fake"));
    g.children.push_back(Cue::make("2.2", "fake"));
    list.cues.push_back(g);
    list.cues.push_back(Cue::make("3", "fake"));

    REQUIRE(next_in_sequence(list, list.cues[0].id) == list.cues[1].id);
    REQUIRE(next_in_sequence(list, list.cues[1].id) == list.cues[2].id);          // group -> sibling
    REQUIRE(next_in_sequence(list, list.cues[1].children[0].id) == list.cues[1].children[1].id);
    REQUIRE(next_in_sequence(list, list.cues[1].children[1].id) == list.cues[2].id);  // walks up
    REQUIRE(next_in_sequence(list, list.cues[2].id).empty());
}

TEST_CASE("GO fires the playhead cue and advances the playhead", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.select(a.id);

    f.engine.go();
    REQUIRE(f.engine.live_count(a.id) == 1);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);

    f.engine.go();
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id.empty());  // end of list

    f.engine.go();  // no playhead: no-op, no crash
    REQUIRE(f.fake->created.size() == 2);
}

TEST_CASE("select moves the playhead and emits playhead_moved", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    std::vector<std::string> moved;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::playhead_moved) moved.push_back(e.cue_id);
    });
    f.engine.select(b.id);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);
    REQUIRE(moved == std::vector<std::string>{b.id});
    (void)a;
}

TEST_CASE("GO operates on the active list only", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    CueList second;
    second.id = new_id();
    second.name = "B";
    Cue b = Cue::make("1", "fake");
    second.cues.push_back(b);
    second.playhead_cue_id = b.id;
    f.engine.show().lists.push_back(second);

    f.engine.select(a.id);
    f.engine.set_active_list(second.id);
    f.engine.go();
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE(f.engine.live_count(a.id) == 0);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/sequence.h` not found, `go`/`select`/`set_active_list` missing.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/sequence.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>

#include <spectra/show.h>

namespace spectra {

// Next cue in list order after `cue_id`. From the last child of a group
// it walks up to the group's next sibling. Empty string = end of list.
// A group is one step at its own level; entering it is group-mode logic.
std::string next_in_sequence(const CueList& list, const std::string& cue_id);

}  // namespace spectra
```

`core/src/sequence.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/sequence.h>

namespace spectra {
namespace {

// Depth-first search; on match returns the id of the next sibling, or
// signals the caller (via `climb`) to use the parent's next sibling.
bool find_next(const std::vector<Cue>& cues, const std::string& id,
               std::string& out, bool& climb) {
    for (size_t i = 0; i < cues.size(); ++i) {
        if (cues[i].id == id) {
            if (i + 1 < cues.size()) {
                out = cues[i + 1].id;
            } else {
                climb = true;  // last at this level: parent decides
            }
            return true;
        }
        if (find_next(cues[i].children, id, out, climb)) {
            if (climb) {
                climb = false;
                if (i + 1 < cues.size())
                    out = cues[i + 1].id;
                else
                    climb = true;
            }
            return true;
        }
    }
    return false;
}

}  // namespace

std::string next_in_sequence(const CueList& list, const std::string& cue_id) {
    std::string out;
    bool climb = false;
    find_next(list.cues, cue_id, out, climb);
    return out;
}

}  // namespace spectra
```

`core/include/spectra/engine.h` — add to the public section:

```cpp
    void go();                                  // GO on the active list
    void select(const std::string& cue_id);     // move that list's playhead
    void set_active_list(const std::string& list_id);
```

`core/src/engine.cpp` — add (include `<spectra/sequence.h>`):

```cpp
void Engine::go() {
    CueList* list = show_.active_list();
    if (!list || list->playhead_cue_id.empty()) return;
    std::string fired = list->playhead_cue_id;
    list->playhead_cue_id = next_in_sequence(*list, fired);
    {
        Event e;
        e.type = EventType::playhead_moved;
        e.cue_id = list->playhead_cue_id;
        e.list_id = list->id;
        e.time = timeline_.now();
        bus_.emit(e);
    }
    trigger(fired);
}

void Engine::select(const std::string& cue_id) {
    CueList* list = show_.list_of(cue_id);
    if (!list) return;
    list->playhead_cue_id = cue_id;
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = cue_id;
    e.list_id = list->id;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::set_active_list(const std::string& list_id) {
    if (show_.find_list(list_id)) show_.active_list_id = list_id;
}
```

- [ ] **Step 4: Run tests to verify they pass**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[go]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/sequence.h core/src/sequence.cpp core/tests/test_go.cpp core/include/spectra/engine.h core/src/engine.cpp core/CMakeLists.txt
git commit -m "feat(core): cue lists with playhead, GO and active list"
```

---

### Task 9: Sequencer — waits, next actions, full state machine

**Files:**
- Create: `core/tests/test_sequencer.cpp`
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: everything from tasks 7-8
- Produces (behavioral contract later tasks rely on):
  - `trigger` respects `pre_wait` (state `pre_waiting`, media created only when the wait elapses)
  - Post-wait clock starts when the cue starts running (after pre-wait); `trigger_after_postwait`/`select_after_postwait` fire then, even while the cue is still running
  - `trigger_after_end`/`select_after_end` fire when the cue finishes (media `on_finished` or `duration_override` elapsing, whichever first)
  - "Next" = `next_in_sequence` in the cue's own list
  - State machine: `idle → pre_waiting → running → post_waiting → done`; `done` requires media finished **and** post-wait elapsed
  - A manually stopped instance fires no next actions
  - Disarmed cues play no media but their waits and next actions chain normally
  - Engine-internal helpers later tasks call: `void begin(const LivePtr&)`, `void handle_finished(const LivePtr&)`, `void postwait_elapsed(std::uint64_t serial)`, `std::string next_after(const std::string& cue_id)`, `LivePtr start_instance(const Cue&, std::uint64_t parent_serial = 0)`

- [ ] **Step 1: Write the failing tests**

`core/tests/test_sequencer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("pre-wait delays the actual start", "[sequencer]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.pre_wait = 100ms;
    f.engine.trigger(c.id);
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::pre_waiting});
    REQUIRE(f.fake->created.empty());
    f.step(99ms);
    REQUIRE(f.fake->created.empty());
    f.step(1ms);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::running});
}

TEST_CASE("trigger_after_postwait fires the next cue while this one still runs", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 200ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    f.step(199ms);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.step(1ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE(f.engine.live_states(a.id) == std::vector<CueState>{CueState::running});
}

TEST_CASE("trigger_after_end fires the next cue when media finishes", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.engine.trigger(a.id);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("select actions move the playhead without firing", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::select_after_end;
    f.engine.select(a.id);
    f.engine.go();  // playhead advances to b by GO itself
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);
}

TEST_CASE("duration_override stops media and counts as end", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.duration_override = 500ms;
    a.next_action = NextAction::trigger_after_end;
    f.engine.trigger(a.id);
    f.step(500ms);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("post_waiting state between end and post-wait", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.duration_override = 100ms;
    a.post_wait = 300ms;
    f.engine.trigger(a.id);
    f.step(100ms);
    REQUIRE(f.engine.live_states(a.id) == std::vector<CueState>{CueState::post_waiting});
    f.step(200ms);
    REQUIRE(f.engine.live_count(a.id) == 0);  // done and reaped
}

TEST_CASE("disarmed cue plays nothing but chains", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.armed = false;
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    REQUIRE(f.fake->created.empty());
    f.step(100ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("a stopped cue fires no next actions", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    f.step(200ms);
    REQUIRE(f.engine.live_count(b.id) == 0);
}

TEST_CASE("stop during pre-wait cancels the start", "[sequencer]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.pre_wait = 100ms;
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    f.step(200ms);
    REQUIRE(f.fake->created.empty());
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[sequencer]"
```

Expected: compiles, several FAILs (pre-wait ignored, next actions missing).

- [ ] **Step 3: Rework the engine internals**

`core/include/spectra/engine.h` — extend `Live` and the private section:

```cpp
    struct Live {
        std::uint64_t serial{0};
        std::string cue_id;
        Cue snapshot;
        std::unique_ptr<CueInstance> media;
        CueState state{CueState::idle};
        bool finished{false};
        bool postwait_done{true};
        bool preview{false};
        std::uint64_t parent_serial{0};  // group instance that started this
        int children_pending{0};         // group bookkeeping (task 10)
        std::size_t playlist_index{0};   // group bookkeeping (task 10)
    };
```

```cpp
    LivePtr start_instance(const Cue& cue, std::uint64_t parent_serial = 0);
    void handle_finished(const LivePtr& live);
    void postwait_elapsed(std::uint64_t serial);
    std::string next_after(const std::string& cue_id);
```

`core/src/engine.cpp` — replace `start_instance`, `begin`, `on_media_finished` and add the new helpers:

```cpp
Engine::LivePtr Engine::start_instance(const Cue& cue, std::uint64_t parent_serial) {
    auto live = std::make_shared<Live>();
    live->serial = next_serial_++;
    live->cue_id = cue.id;
    live->snapshot = cue;
    live->parent_serial = parent_serial;
    live_.push_back(live);

    if (cue.pre_wait > Ms{0}) {
        live->state = CueState::pre_waiting;
        std::uint64_t serial = live->serial;
        timeline_.schedule_in(cue.pre_wait, [this, serial] {
            if (auto l = by_serial(serial))
                if (l->state == CueState::pre_waiting) begin(l);
        }, serial);  // owner tag: per-cue pause suspends this timer
    } else {
        begin(live);
    }
    return live;
}

void Engine::begin(const LivePtr& live) {
    const Cue& cue = live->snapshot;
    std::uint64_t serial = live->serial;
    live->state = CueState::running;
    emit(EventType::cue_started, live->cue_id);

    // Post-wait clock starts when the cue starts (spec §1).
    live->postwait_done = false;
    if (cue.post_wait > Ms{0})
        timeline_.schedule_in(cue.post_wait, [this, serial] { postwait_elapsed(serial); },
                              serial);

    if (cue.group_mode != GroupMode::none) {
        begin_group(live);  // task 10; until then groups end immediately
    } else if (cue.armed) {
        if (CueType* type = registry_.find(cue.type)) {
            CueTypeCallbacks cb;
            cb.on_finished = [this, serial] {
                if (auto l = by_serial(serial)) handle_finished(l);
            };
            cb.on_progress = [this, serial](double p, Ms position) {
                if (auto l = by_serial(serial)) {
                    Event e;
                    e.type = EventType::cue_progress;
                    e.cue_id = l->cue_id;
                    e.progress = p;
                    e.position = position;
                    e.time = timeline_.now();
                    bus_.emit(e);
                }
            };
            cb.on_error = [this, serial](const std::string& m) {
                if (auto l = by_serial(serial)) emit(EventType::cue_error, l->cue_id, m);
            };
            live->media = type->create_instance(cue, std::move(cb));
            if (live->media) live->media->start();
        }
        if (live->media && cue.duration_override) {
            timeline_.schedule_in(*cue.duration_override, [this, serial] {
                if (auto l = by_serial(serial)) {
                    if (l->finished || l->state == CueState::done) return;
                    if (l->media) l->media->stop();
                    handle_finished(l);
                }
            }, serial);
        }
    }

    if (!live->media && cue.group_mode == GroupMode::none) {
        // Disarmed or typeless: nothing plays, the cue ends at once.
        handle_finished(live);
    }
    if (cue.post_wait == Ms{0}) postwait_elapsed(serial);
}

void Engine::handle_finished(const LivePtr& live) {
    if (live->finished || live->state == CueState::done) return;
    live->finished = true;
    emit(EventType::cue_finished, live->cue_id);
    if (!live->preview) {
        const Cue& cue = live->snapshot;
        if (cue.next_action == NextAction::trigger_after_end) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) trigger(next);
        } else if (cue.next_action == NextAction::select_after_end) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) select(next);
        }
    }
    finish_if_complete(live);
}

void Engine::postwait_elapsed(std::uint64_t serial) {
    auto live = by_serial(serial);
    if (!live || live->state == CueState::done) return;
    live->postwait_done = true;
    if (!live->preview) {
        const Cue& cue = live->snapshot;
        if (cue.next_action == NextAction::trigger_after_postwait) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) trigger(next);
        } else if (cue.next_action == NextAction::select_after_postwait) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) select(next);
        }
    }
    finish_if_complete(live);
}

std::string Engine::next_after(const std::string& cue_id) {
    CueList* list = show_.list_of(cue_id);
    return list ? next_in_sequence(*list, cue_id) : std::string{};
}
```

Delete `on_media_finished` (replaced by `handle_finished`). Until task 10 lands, add a stub so this task compiles:

```cpp
void Engine::begin_group(const LivePtr& live) {
    handle_finished(live);  // task 10 replaces this stub
}
```

and declare `void begin_group(const LivePtr& live);` in the private section of `engine.h`.

`finish_if_complete` stays as written in task 7. Update `stop_now` so a stopped instance can never fire next actions later (`postwait_done` and `finished` already true before any timer fires — the guards in `postwait_elapsed`/`handle_finished` check `state == done`).

- [ ] **Step 4: Run all tests to verify they pass (including tasks 7-8 regressions)**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_sequencer.cpp core/CMakeLists.txt
git commit -m "feat(core): sequencer with pre/post-waits, next actions and state machine"
```

---

### Task 10: Group cues — the four modes

**Files:**
- Create: `core/tests/test_groups.cpp`
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: sequencer internals (task 9): `begin_group` stub, `Live::parent_serial/children_pending/playlist_index`, `handle_finished`
- Produces:
  - `GroupMode::timeline`: all children start together; each child's `pre_wait` is its offset; the group finishes when every child is done
  - `GroupMode::playlist`: children run sequentially, each fired when the previous is done; group finishes after the last
  - `GroupMode::start_first_enter`: fires the first child and moves the playhead to the second child (sequencing continues inside the group via GO/next actions); group finishes when the fired child is done
  - `GroupMode::start_first_exit`: fires the first child; the playhead (already advanced past the group by `go()`) is untouched; group finishes when the fired child is done
  - Stopping a group stops its running children; pausing/resuming a group cascades to children
  - `std::optional<Ms> Engine::cue_duration(const std::string& cue_id) const` — effective duration for display: `duration_override` if set, else `CueType::duration_of`; groups derive it from their children (timeline = max of `pre_wait + duration`, playlist = sum, enter/exit = first child) and **ignore their own `duration_override` by design**. `nullopt` when any needed piece is unknown. This is what the list view and the timeline editor read (spec §1: duration own or inherited; §4)
  - Internal: `void child_done(std::uint64_t group_serial)` called whenever an instance with `parent_serial` reaches `done`

- [ ] **Step 1: Write the failing tests**

`core/tests/test_groups.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }

    // Builds group "1" with children "1.1", "1.2" and appends cue "2" after it.
    Cue* build_group(GroupMode mode, Ms child2_prewait = Ms{0}) {
        Cue g = Cue::make("1", "group");
        g.group_mode = mode;
        g.children.push_back(Cue::make("1.1", "fake"));
        Cue c2 = Cue::make("1.2", "fake");
        c2.pre_wait = child2_prewait;
        g.children.push_back(c2);
        auto* list = engine.show().active_list();
        list->cues.push_back(g);
        list->cues.push_back(Cue::make("2", "fake"));
        return &list->cues[0];
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("timeline group starts children at their offsets", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::timeline, 100ms);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);  // child 1.1 at offset 0
    f.step(100ms);
    REQUIRE(f.fake->created.size() == 2);  // child 1.2 at offset 100

    // group is done only when every child is done
    f.fake->created[0]->finish();
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->id) == 1);
    f.fake->created[1]->finish();
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->id) == 0);
}

TEST_CASE("playlist group runs children sequentially", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::playlist);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);
    f.fake->created[0]->finish();
    f.step(0ms);
    REQUIRE(f.fake->created.size() == 2);
    f.fake->created[1]->finish();
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->id) == 0);
}

TEST_CASE("start_first_enter fires first child and selects the second", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::start_first_enter);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == g->children[1].id);
}

TEST_CASE("start_first_exit fires first child and leaves the playhead alone", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::start_first_exit);
    auto* list = f.engine.show().active_list();
    f.engine.select(g->id);
    f.engine.go();  // fires group, playhead moves past it to cue "2"
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(list->playhead_cue_id == list->cues[1].id);
}

TEST_CASE("group chains via its own next action when it finishes", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::playlist);
    g->next_action = NextAction::trigger_after_end;
    f.engine.trigger(g->id);
    f.fake->created[0]->finish();
    f.step(0ms);
    f.fake->created[1]->finish();
    f.step(0ms);
    // cue "2" fired by the group's trigger_after_end
    auto* list = f.engine.show().active_list();
    REQUIRE(f.engine.live_count(list->cues[1].id) == 1);
}

TEST_CASE("stopping a group stops its running children", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::timeline);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 2);
    f.engine.stop(g->id);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[1]->stops == 1);
}

TEST_CASE("pausing a group cascades to children", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::timeline);
    f.engine.trigger(g->id);
    f.engine.pause(g->id);
    REQUIRE(f.fake->created[0]->pauses == 1);
    f.engine.resume(g->id);
    REQUIRE(f.fake->created[0]->resumes == 1);
}

TEST_CASE("empty group finishes immediately", "[groups]") {
    Fixture f;
    Cue g = Cue::make("9", "group");
    g.group_mode = GroupMode::timeline;
    f.engine.show().active_list()->cues.push_back(g);
    f.engine.trigger(g.id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(g.id) == 0);
}

TEST_CASE("cue_duration: override, cue-type report, group derivation", "[groups]") {
    Fixture f;  // FakeCueType reports duration_of = 1000ms
    Cue* g = f.build_group(GroupMode::timeline, 100ms);
    auto* list = f.engine.show().active_list();

    REQUIRE(f.engine.cue_duration(list->cues[1].id) == Ms{1000});  // plain cue

    Cue& plain = list->cues[1];
    plain.duration_override = Ms{500};
    REQUIRE(f.engine.cue_duration(plain.id) == Ms{500});  // override wins

    // timeline group: max(offset + duration) = 100 + 1000
    REQUIRE(f.engine.cue_duration(g->id) == Ms{1100});

    // playlist group: sum(offset + duration) = (0+1000) + (100+1000)
    g->group_mode = GroupMode::playlist;
    REQUIRE(f.engine.cue_duration(g->id) == Ms{2100});

    // a group's own duration_override is ignored by design
    g->group_mode = GroupMode::timeline;
    g->duration_override = Ms{1};
    REQUIRE(f.engine.cue_duration(g->id) == Ms{1100});

    // unknown cue-type -> unknown duration
    Cue alien = Cue::make("9", "no-such-type");
    list->cues.push_back(alien);
    REQUIRE_FALSE(f.engine.cue_duration(alien.id).has_value());
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[groups]"
```

Expected: FAILs (stub finishes groups immediately; no cascade).

- [ ] **Step 3: Implement group semantics**

`core/include/spectra/engine.h` — add to the private section:

```cpp
    void child_done(std::uint64_t group_serial);
    void mark_done(const LivePtr& live);
    std::vector<LivePtr> children_of(std::uint64_t group_serial) const;
```

`core/src/engine.cpp` — replace the `begin_group` stub and `finish_if_complete`/`stop_now`, add helpers:

```cpp
void Engine::begin_group(const LivePtr& live) {
    const Cue& g = live->snapshot;
    if (g.children.empty()) {
        handle_finished(live);
        return;
    }
    switch (g.group_mode) {
    case GroupMode::timeline:
        // All children start together; each child's pre-wait is its offset.
        live->children_pending = static_cast<int>(g.children.size());
        for (const Cue& child : g.children) start_instance(child, live->serial);
        break;
    case GroupMode::playlist:
        live->playlist_index = 0;
        start_instance(g.children[0], live->serial);
        break;
    case GroupMode::start_first_enter:
        start_instance(g.children[0], live->serial);
        if (g.children.size() > 1 && !live->preview) select(g.children[1].id);
        break;
    case GroupMode::start_first_exit:
    case GroupMode::none:
        start_instance(g.children[0], live->serial);
        break;
    }
}

void Engine::child_done(std::uint64_t group_serial) {
    auto group = by_serial(group_serial);
    if (!group || group->state == CueState::done || group->finished) return;
    const Cue& g = group->snapshot;
    switch (g.group_mode) {
    case GroupMode::timeline:
        if (--group->children_pending <= 0) handle_finished(group);
        break;
    case GroupMode::playlist:
        ++group->playlist_index;
        if (group->playlist_index < g.children.size())
            start_instance(g.children[group->playlist_index], group->serial);
        else
            handle_finished(group);
        break;
    case GroupMode::start_first_enter:
    case GroupMode::start_first_exit:
    case GroupMode::none:
        handle_finished(group);
        break;
    }
}

void Engine::mark_done(const LivePtr& live) {
    if (live->state == CueState::done) return;
    live->state = CueState::done;
    if (live->parent_serial) child_done(live->parent_serial);
}

void Engine::finish_if_complete(const LivePtr& live) {
    if (live->finished && live->postwait_done)
        mark_done(live);
    else if (live->finished)
        live->state = CueState::post_waiting;
}

void Engine::stop_now(const LivePtr& live) {
    if (live->state == CueState::done) return;
    for (auto& child : children_of(live->serial)) stop_now(child);
    if (live->media) live->media->stop();
    live->finished = true;
    live->postwait_done = true;
    emit(EventType::cue_stopped, live->cue_id);
    mark_done(live);
}

std::vector<Engine::LivePtr> Engine::children_of(std::uint64_t group_serial) const {
    std::vector<LivePtr> out;
    for (auto& l : live_)
        if (l->parent_serial == group_serial && l->state != CueState::done) out.push_back(l);
    return out;
}

std::optional<Ms> Engine::cue_duration(const std::string& cue_id) const {
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return std::nullopt;
    return duration_of_cue(*cue);
}

std::optional<Ms> Engine::duration_of_cue(const Cue& cue) const {
    if (cue.group_mode != GroupMode::none) {
        // Groups derive duration from children; their own override is ignored.
        if (cue.children.empty()) return Ms{0};
        switch (cue.group_mode) {
        case GroupMode::timeline: {
            Ms longest{0};
            for (const Cue& ch : cue.children) {
                auto d = duration_of_cue(ch);
                if (!d) return std::nullopt;
                Ms end = ch.pre_wait + *d;
                if (end > longest) longest = end;
            }
            return longest;
        }
        case GroupMode::playlist: {
            Ms sum{0};
            for (const Cue& ch : cue.children) {
                auto d = duration_of_cue(ch);
                if (!d) return std::nullopt;
                sum += ch.pre_wait + *d;
            }
            return sum;
        }
        case GroupMode::start_first_enter:
        case GroupMode::start_first_exit:
        case GroupMode::none:
            return duration_of_cue(cue.children.front());
        }
    }
    if (cue.duration_override) return cue.duration_override;
    if (CueType* type = registry_.find(cue.type)) return type->duration_of(cue);
    return std::nullopt;
}
```

Public declaration in `engine.h`: `std::optional<Ms> cue_duration(const std::string& cue_id) const;` — private: `std::optional<Ms> duration_of_cue(const Cue& cue) const;` (add `#include <optional>`).

Update `pause`/`resume` to cascade:

```cpp
void Engine::pause(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) pause_live(live);
}

void Engine::resume(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) resume_live(live);
}
```

with private helpers (declare both in `engine.h`):

```cpp
void Engine::pause_live(const LivePtr& live) {
    if (live->media) live->media->pause();
    for (auto& child : children_of(live->serial)) pause_live(child);
}

void Engine::resume_live(const LivePtr& live) {
    if (live->media) live->media->resume();
    for (auto& child : children_of(live->serial)) resume_live(child);
}
```

Note on `stop_now`: `mark_done` is now the only place that sets `state = done`, and it fires `child_done` exactly once per instance. When a group is stopped, its children are stopped first; each child's `mark_done` calls `child_done`, but the group's `finished` flag is not yet set — the guard `group->finished` plus the walk order (children stopped before the group's own flags are set) means playlist groups must not fire the next child while stopping. To guarantee that, set the group's flags **before** cascading:

```cpp
void Engine::stop_now(const LivePtr& live) {
    if (live->state == CueState::done) return;
    live->finished = true;      // set first: child_done must see a finished group
    live->postwait_done = true;
    for (auto& child : children_of(live->serial)) stop_now(child);
    if (live->media) live->media->stop();
    emit(EventType::cue_stopped, live->cue_id);
    mark_done(live);
}
```

Use this final version.

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_groups.cpp core/CMakeLists.txt
git commit -m "feat(core): group cues with timeline, playlist, enter and exit modes"
```

---

### Task 11: Fades — fade cues and fade-out on stop

**Files:**
- Create: `core/tests/test_fades.cpp`
- Modify: `core/include/spectra/curve.h`, `core/src/curve.cpp` (JSON round-trip)
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: `curve_value` (task 5), engine internals (tasks 9-10)
- Produces:
  - `nlohmann::json spectra::curve_to_json(const Curve&)` and `spectra::Curve spectra::curve_from_json(const nlohmann::json&)` (shape as string, points as array of `[t, v]`; also used by show_io in task 16)
  - Built-in cue-type id `"fade"`, handled by the Engine (like groups — no `CueType` registration). A fade cue's `target` is another cue; its `params`: `{"param": string (empty = target type's default_fade_param), "to": double, "stop_target": bool, "curve": <curve json>}`; fade duration = the fade cue's `duration_override` (0 = instant set)
  - On start, the fade cue calls `fade_to` on **every** live instance of the target and finishes after its duration; with `stop_target` it then stops the target. With no live target instance it finishes immediately
  - `Engine::stop` on a cue whose snapshot has `fade_out` set: ramps the type's `default_fade_param` to 0 over `fade_out->duration`, then stops. A second stop during the ramp stops immediately. (`fade_in` is executed by the cue-type itself, which receives the full snapshot — spec §1)
  - Retrigger `restart` uses a hard stop (`Engine::hard_stop`, private): the old instance is cut immediately, never left fading while the new one starts

- [ ] **Step 1: Write the failing tests**

`core/tests/test_fades.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number, const char* type = "fake") {
        engine.show().active_list()->cues.push_back(Cue::make(number, type));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("curve json round-trip", "[fades]") {
    Curve c;
    c.shape = Curve::Shape::custom;
    c.points = {{0.0, 0.0}, {0.5, 1.0}, {1.0, 1.0}};
    Curve back = curve_from_json(curve_to_json(c));
    REQUIRE(back.shape == Curve::Shape::custom);
    REQUIRE(back.points == c.points);
    REQUIRE(curve_from_json(curve_to_json(Curve{})).shape == Curve::Shape::linear);
}

TEST_CASE("fade cue fades every live instance of its target", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.retrigger = RetriggerPolicy::new_instance;
    Cue& fd = f.add_cue("2", "fade");
    fd.target = a.id;
    fd.duration_override = 400ms;
    fd.params = {{"param", "volume"}, {"to", 0.1}, {"stop_target", false}};

    f.engine.trigger(a.id);
    f.engine.trigger(a.id);
    f.engine.trigger(fd.id);

    for (auto* inst : f.fake->created) {
        REQUIRE(inst->fades.size() == 1);
        REQUIRE(inst->fades[0].param == "volume");
        REQUIRE(inst->fades[0].value == Catch::Approx(0.1));
        REQUIRE(inst->fades[0].duration == 400ms);
    }
    REQUIRE(f.engine.live_count(fd.id) == 1);  // fade cue runs for its duration
    f.step(400ms);
    REQUIRE(f.engine.live_count(fd.id) == 0);
    REQUIRE(f.engine.live_count(a.id) == 2);   // stop_target false
}

TEST_CASE("fade cue with empty param uses the target type default", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& fd = f.add_cue("2", "fade");
    fd.target = a.id;
    fd.duration_override = 100ms;
    fd.params = {{"param", ""}, {"to", 0.0}};
    f.engine.trigger(a.id);
    f.engine.trigger(fd.id);
    REQUIRE(f.fake->created[0]->fades[0].param == "volume");  // FakeCueType default_fade_param
}

TEST_CASE("stop_target stops the target when the fade ends", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& fd = f.add_cue("2", "fade");
    fd.target = a.id;
    fd.duration_override = 200ms;
    fd.params = {{"param", "volume"}, {"to", 0.0}, {"stop_target", true}};
    f.engine.trigger(a.id);
    f.engine.trigger(fd.id);
    f.step(200ms);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.live_count(a.id) == 0);
}

TEST_CASE("fade cue with no live target finishes immediately", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& fd = f.add_cue("2", "fade");
    fd.target = a.id;
    fd.duration_override = 200ms;
    fd.params = {{"param", "volume"}, {"to", 0.0}};
    f.engine.trigger(fd.id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(fd.id) == 0);
}

TEST_CASE("stop with fade_out ramps then stops", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.fade_out = FadeSpec{300ms, Curve{}};
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    REQUIRE(f.fake->created[0]->stops == 0);  // still ramping
    REQUIRE(f.fake->created[0]->fades.size() == 1);
    REQUIRE(f.fake->created[0]->fades[0].value == Catch::Approx(0.0));
    f.step(300ms);
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("second stop during fade-out stops immediately", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.fade_out = FadeSpec{300ms, Curve{}};
    f.engine.trigger(a.id);
    f.engine.stop(a.id);
    f.engine.stop(a.id);
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("retrigger restart hard-cuts, ignoring fade_out", "[fades]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.fade_out = FadeSpec{300ms, Curve{}};
    a.retrigger = RetriggerPolicy::restart;
    f.engine.trigger(a.id);
    f.engine.trigger(a.id);  // restart: old instance cut immediately, no ramp
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[0]->fades.empty());
    f.step(0ms);
    REQUIRE(f.engine.live_count(a.id) == 1);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `curve_to_json` missing; then fade behavior FAILs.

- [ ] **Step 3: Implement**

`core/include/spectra/curve.h` — add:

```cpp
#include <nlohmann/json.hpp>

namespace spectra {
nlohmann::json curve_to_json(const Curve& c);
Curve curve_from_json(const nlohmann::json& j);
}
```

`core/src/curve.cpp` — add:

```cpp
nlohmann::json curve_to_json(const Curve& c) {
    static const char* names[] = {"linear", "ease_in", "ease_out", "s_curve", "custom"};
    nlohmann::json j;
    j["shape"] = names[static_cast<int>(c.shape)];
    j["points"] = nlohmann::json::array();
    for (auto& [t, v] : c.points) j["points"].push_back({t, v});
    return j;
}

Curve curve_from_json(const nlohmann::json& j) {
    Curve c;
    std::string shape = j.value("shape", "linear");
    if (shape == "ease_in") c.shape = Curve::Shape::ease_in;
    else if (shape == "ease_out") c.shape = Curve::Shape::ease_out;
    else if (shape == "s_curve") c.shape = Curve::Shape::s_curve;
    else if (shape == "custom") c.shape = Curve::Shape::custom;
    for (auto& p : j.value("points", nlohmann::json::array()))
        c.points.emplace_back(p.at(0).get<double>(), p.at(1).get<double>());
    return c;
}
```

`core/include/spectra/engine.h` — add to `Live`: `bool fading_out{false};` and to the private section:

```cpp
    void begin_fade(const LivePtr& live);
    std::string default_fade_param_of(const std::string& cue_id) const;
```

`core/src/engine.cpp`:

In `begin`, route the built-in type before the media path:

```cpp
    if (cue.group_mode != GroupMode::none) {
        begin_group(live);
    } else if (cue.type == "fade") {
        begin_fade(live);
    } else if (cue.armed) {
```

Add:

```cpp
void Engine::begin_fade(const LivePtr& live) {
    const Cue& cue = live->snapshot;
    Ms duration = cue.duration_override.value_or(Ms{0});
    std::string param = cue.params.value("param", "");
    if (param.empty()) param = default_fade_param_of(cue.target);
    double to = cue.params.value("to", 0.0);
    bool stop_target = cue.params.value("stop_target", false);
    Curve curve = cue.params.contains("curve") ? curve_from_json(cue.params["curve"]) : Curve{};

    auto targets = live_of(cue.target);
    bool any = false;
    for (auto& t : targets) {
        if (t->media && !param.empty()) {
            t->media->fade_to(param, to, curve, duration);
            any = true;
        }
    }
    if (!any) {
        handle_finished(live);
        return;
    }
    std::uint64_t serial = live->serial;
    std::string target_id = cue.target;
    timeline_.schedule_in(duration, [this, serial, target_id, stop_target] {
        if (auto l = by_serial(serial)) {
            if (l->state == CueState::done) return;
            if (stop_target) stop(target_id);
            handle_finished(l);
        }
    }, serial);
}

std::string Engine::default_fade_param_of(const std::string& cue_id) const {
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return {};
    CueType* type = registry_.find(cue->type);
    if (!type) return {};
    return type->descriptor().default_fade_param.value_or("");
}
```

Replace `Engine::stop` to honor `fade_out`:

```cpp
void Engine::stop(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) {
        if (live->fading_out || live->state == CueState::done) {
            stop_now(live);  // second stop: cut immediately
            continue;
        }
        const Cue& cue = live->snapshot;
        std::string param = default_fade_param_of(cue.id);
        if (cue.fade_out && cue.fade_out->duration > Ms{0} && live->media &&
            live->state == CueState::running && !param.empty()) {
            live->fading_out = true;
            live->media->fade_to(param, 0.0, cue.fade_out->curve, cue.fade_out->duration);
            std::uint64_t serial = live->serial;
            timeline_.schedule_in(cue.fade_out->duration, [this, serial] {
                if (auto l = by_serial(serial)) stop_now(l);
            }, serial);
        } else {
            stop_now(live);
        }
    }
}
```

Add a hard stop (used by retrigger `restart`; declare `void hard_stop(const std::string& cue_id);` in the private section):

```cpp
void Engine::hard_stop(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) stop_now(live);
}
```

and in `Engine::trigger` change the restart branch:

```cpp
        case RetriggerPolicy::restart:
            hard_stop(cue_id);  // restart cuts, it never waits for fade_out
            break;
```

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/curve.h core/src/curve.cpp core/include/spectra/engine.h core/src/engine.cpp core/tests/test_fades.cpp core/CMakeLists.txt
git commit -m "feat(core): fade cues, curve json round-trip and fade-out on stop"
```

---

### Task 12: Global transport — panic, global pause, preview

**Files:**
- Create: `core/tests/test_transport.cpp`
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: engine internals (tasks 9-11), `Timeline::pause/resume/suspend/resume_owner` (task 3)
- Produces:
  - `spectra::TriggerMode { sequence, direct }` (in `engine.h`) and `Engine::trigger(const std::string& cue_id, TriggerMode mode = TriggerMode::sequence)` — `direct` is the cart's firing mode (spec §4: no playhead, no next actions): it honors the retrigger policy but the instance runs out of sequence
  - `Engine::preview(const std::string& cue_id)` — audition: bypasses retrigger policy, out of sequence, no next actions, no playhead; groups previewed propagate the flag to children
  - `Engine::panic()` — stop-all: every live instance with media and a `default_fade_param` fades to 0 over the panic fade and stops when it ends; the rest stop immediately. Emits `EventType::panic`. A **second panic while the first is still fading hard-cuts everything**
  - `Engine::set_panic_fade(Ms)` / `Ms panic_fade() const` — default 500 ms; 0 = hard cut (an app setting the host will feed in, spec §3)
  - Per-cue pause: `Engine::pause(cue_id)` / `resume(cue_id)` now freeze the instance's own pending waits too (`Timeline::suspend` by serial) besides pausing the media, cascade into group children, and emit `cue_paused`/`cue_resumed`; `bool Engine::is_paused(const std::string& cue_id) const` reports it (true if any live instance of the cue is paused)
  - `Engine::pause_all()` / `Engine::resume_all()` — freezes the Timeline globally (all waits, offsets and scheduled fades stop counting) and pauses/resumes every live media instance; emits `transport_paused`/`transport_resumed`
  - `start_instance` gains a `bool out_of_sequence = false` parameter (sets `Live::preview`); `begin_group` passes `live->preview` down to children

- [ ] **Step 1: Write the failing tests**

`core/tests/test_transport.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("preview fires no next action and leaves the playhead", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.engine.select(a.id);
    f.engine.preview(a.id);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);
}

TEST_CASE("panic fades every live instance then stops it", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.set_panic_fade(250ms);
    f.engine.trigger(a.id);
    f.engine.trigger(b.id);

    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.panic();

    REQUIRE(types.front() == EventType::panic);
    REQUIRE(f.fake->created[0]->fades.size() == 1);
    REQUIRE(f.fake->created[0]->fades[0].value == Catch::Approx(0.0));
    REQUIRE(f.fake->created[0]->stops == 0);
    f.step(250ms);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[1]->stops == 1);
    REQUIRE(f.engine.live_count(a.id) == 0);
    REQUIRE(f.engine.live_count(b.id) == 0);
}

TEST_CASE("panic with zero fade cuts immediately", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.set_panic_fade(0ms);
    f.engine.trigger(a.id);
    f.engine.panic();
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("global pause freezes waits and pauses media", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);

    f.engine.pause_all();
    REQUIRE(f.fake->created[0]->pauses == 1);
    f.step(1000ms);  // wall time passes; engine time is frozen
    REQUIRE(f.engine.live_count(b.id) == 0);

    f.engine.resume_all();
    REQUIRE(f.fake->created[0]->resumes == 1);
    f.step(100ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("pause and resume emit transport events", "[transport]") {
    Fixture f;
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.pause_all();
    f.engine.resume_all();
    REQUIRE(types == std::vector<EventType>{EventType::transport_paused,
                                            EventType::transport_resumed});
}

TEST_CASE("direct trigger (cart) fires no next action, keeps retrigger policy", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    a.retrigger = RetriggerPolicy::ignore;
    f.engine.select(a.id);

    f.engine.trigger(a.id, TriggerMode::direct);
    f.engine.trigger(a.id, TriggerMode::direct);        // ignore policy applies
    REQUIRE(f.fake->created.size() == 1);
    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);            // no next action
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);  // no playhead move
}

TEST_CASE("per-cue pause freezes that instance's waits", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.engine.trigger(a.id);
    f.step(50ms);

    f.engine.pause(a.id);
    REQUIRE(f.engine.is_paused(a.id));
    REQUIRE(f.fake->created[0]->pauses == 1);
    f.step(500ms);                                      // wall time passes
    REQUIRE(f.engine.live_count(b.id) == 0);            // post-wait frozen at 50ms left

    f.engine.resume(a.id);
    REQUIRE_FALSE(f.engine.is_paused(a.id));
    f.step(49ms);
    REQUIRE(f.engine.live_count(b.id) == 0);
    f.step(1ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("per-cue pause during pre-wait freezes the start", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.pre_wait = 100ms;
    f.engine.trigger(a.id);
    f.engine.pause(a.id);
    f.step(500ms);
    REQUIRE(f.fake->created.empty());
    f.engine.resume(a.id);
    f.step(100ms);
    REQUIRE(f.fake->created.size() == 1);
}

TEST_CASE("per-cue pause emits cue events", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    f.engine.pause(a.id);
    f.engine.resume(a.id);
    REQUIRE(types == std::vector<EventType>{EventType::cue_paused, EventType::cue_resumed});
}

TEST_CASE("second panic during the panic fade hard-cuts", "[transport]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.set_panic_fade(500ms);
    f.engine.trigger(a.id);
    f.engine.panic();
    REQUIRE(f.fake->created[0]->stops == 0);  // fading
    f.step(100ms);
    f.engine.panic();                         // second panic: cut now
    REQUIRE(f.fake->created[0]->stops == 1);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `preview`, `panic`, `set_panic_fade`, `pause_all`, `resume_all` missing.

- [ ] **Step 3: Implement**

`core/include/spectra/engine.h` — at namespace scope, just before `class Engine`:

```cpp
// How a cue is fired. `direct` is the cart's mode (spec §4): retrigger
// policy applies, but no next actions and no playhead movement.
enum class TriggerMode { sequence, direct };
```

and in the public section (the task 7 `trigger` declaration gains the `mode` parameter):

```cpp
    void trigger(const std::string& cue_id, TriggerMode mode = TriggerMode::sequence);
    void preview(const std::string& cue_id);  // audition, out of sequence (spec §1)
    void panic();                             // stop-all with panic fade (spec §1)
    void set_panic_fade(Ms fade) { panic_fade_ = fade; }
    Ms panic_fade() const { return panic_fade_; }
    void pause_all();
    void resume_all();
    bool is_paused(const std::string& cue_id) const;
```

Private: change the declaration to `LivePtr start_instance(const Cue& cue, std::uint64_t parent_serial = 0, bool out_of_sequence = false);`, add `Ms panic_fade_{500};` and `Ms panic_until_{0};`, and add `bool paused{false};` to `Live`.

`core/src/engine.cpp`:

```cpp
void Engine::trigger(const std::string& cue_id, TriggerMode mode) {
    Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    if (live_count(cue_id) > 0) {
        switch (cue->retrigger) {
        case RetriggerPolicy::ignore:
            return;
        case RetriggerPolicy::restart:
            hard_stop(cue_id);  // restart cuts, it never waits for fade_out
            break;
        case RetriggerPolicy::new_instance:
            break;
        }
    }
    start_instance(*cue, 0, /*out_of_sequence=*/mode == TriggerMode::direct);
}

void Engine::preview(const std::string& cue_id) {
    Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    start_instance(*cue, 0, /*out_of_sequence=*/true);
}

void Engine::panic() {
    emit(EventType::panic, "");
    if (timeline_.now() < panic_until_) {
        // Second panic while the first is still fading: hard cut.
        panic_until_ = Ms{0};
        auto snapshot = live_;
        for (auto& live : snapshot) stop_now(live);
        return;
    }
    // Snapshot: stopping mutates live_.
    auto snapshot = live_;
    bool any_fading = false;
    for (auto& live : snapshot) {
        if (live->state == CueState::done) continue;
        std::string param = default_fade_param_of(live->cue_id);
        if (panic_fade_ > Ms{0} && live->media && !param.empty() &&
            live->state == CueState::running) {
            live->fading_out = true;
            live->media->fade_to(param, 0.0, Curve{}, panic_fade_);
            any_fading = true;
            std::uint64_t serial = live->serial;
            timeline_.schedule_in(panic_fade_, [this, serial] {
                if (auto l = by_serial(serial)) stop_now(l);
            }, serial);
        } else {
            stop_now(live);
        }
    }
    if (any_fading) panic_until_ = timeline_.now() + panic_fade_;
}

void Engine::pause_all() {
    timeline_.pause();
    for (auto& live : live_)
        if (live->parent_serial == 0) pause_live(live);
    emit(EventType::transport_paused, "");
}

void Engine::resume_all() {
    for (auto& live : live_)
        if (live->parent_serial == 0) resume_live(live);
    timeline_.resume();
    emit(EventType::transport_resumed, "");
}

bool Engine::is_paused(const std::string& cue_id) const {
    for (auto& live : live_of(cue_id))
        if (live->paused) return true;
    return false;
}
```

Rework the per-cue pause path (replaces task 10's versions; the instance's own timers freeze via the owner tag):

```cpp
void Engine::pause(const std::string& cue_id) {
    bool any = false;
    for (auto& live : live_of(cue_id)) {
        if (!live->paused && live->state != CueState::done) any = true;
        pause_live(live);
    }
    if (any) emit(EventType::cue_paused, cue_id);
}

void Engine::resume(const std::string& cue_id) {
    bool any = false;
    for (auto& live : live_of(cue_id)) {
        if (live->paused) any = true;
        resume_live(live);
    }
    if (any) emit(EventType::cue_resumed, cue_id);
}

void Engine::pause_live(const LivePtr& live) {
    if (live->paused || live->state == CueState::done) return;
    live->paused = true;
    timeline_.suspend(live->serial);  // pre/post-wait, override end, fades freeze
    if (live->media) live->media->pause();
    for (auto& child : children_of(live->serial)) pause_live(child);
}

void Engine::resume_live(const LivePtr& live) {
    if (!live->paused) return;
    live->paused = false;
    timeline_.resume_owner(live->serial);
    if (live->media) live->media->resume();
    for (auto& child : children_of(live->serial)) resume_live(child);
}
```

In `start_instance`, set `live->preview = out_of_sequence;` right after `live->parent_serial = parent_serial;`. In `begin_group`, pass the flag down: every `start_instance(child, live->serial)` becomes `start_instance(child, live->serial, live->preview)`.

Notes:
- `panic()` scheduling its stops on the Timeline means a global pause during a panic fade also freezes the pending hard-stop — consistent with "pause freezes the sequencer clock" (spec §1).
- `resume_all` resumes owners **before** un-pausing the global clock so nothing fires mid-restore; entries rescheduled by `resume_owner` keep their remaining delay relative to the frozen `now()`.
- The earlier task 7 test "retrigger new_instance keeps multiple live instances" asserts `pauses == 1` on both instances after `pause(cue_id)`; that behavior is unchanged — pause now additionally freezes their timers and flags them paused.

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_transport.cpp core/CMakeLists.txt
git commit -m "feat(core): panic with fade, global pause and preview"
```

---

### Task 13: Robustness — error isolation, validation, logging

**Files:**
- Create: `core/include/spectra/log.h`
- Create: `core/tests/test_robustness.cpp`
- Modify: `core/include/spectra/events.h` (type-name helper)
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: engine internals, `FakeCueType::throw_on_create` / `start_result` / `valid` (task 5)
- Produces:
  - A cue-type throwing in `create_instance`/`start`, or `start()` returning false, marks the cue `broken`, emits `cue_broken` + `cue_error`, and the instance still runs its waits and next actions — the sequence continues (spec §5)
  - `Engine::is_broken(const std::string& cue_id) const`, `Engine::validate_all()` — marks broken: unknown cue-type, `CueType::validate` false, fade cue whose target id does not resolve; re-validation clears `broken` when the cause is gone. Called by the host at load and arm time (spec §5)
  - `const char* spectra::event_type_name(EventType)` in `events.h` (covers every enum value, including `cue_paused`, `cue_resumed`, `show_loaded`)
  - `spectra::Logger { using Sink = std::function<void(const std::string&)>; explicit Logger(Sink); void log(Ms time, const std::string& msg); }` — writes `[<ms>ms] <msg>`; `Engine::set_logger(Logger*)` makes the engine log every emitted event, timestamped with engine time — a failed show must be reconstructible from the log (spec §5)
  - Snapshot for UI resync (spec §5: a reconnecting UI asks for the full state): `spectra::LiveInfo { std::string cue_id; CueState state; bool paused; }`, `spectra::EngineSnapshot { std::vector<LiveInfo> live; std::vector<std::pair<std::string, std::string>> playheads; /* list_id, cue_id */ std::string active_list_id; std::vector<std::string> broken; bool transport_paused; }` and `EngineSnapshot Engine::snapshot() const` — everything the bridge needs to rebuild a view, in one call

- [ ] **Step 1: Write the failing tests**

`core/tests/test_robustness.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/log.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number, const char* type = "fake") {
        engine.show().active_list()->cues.push_back(Cue::make(number, type));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("a throwing cue-type breaks the cue but not the show", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_postwait;
    f.fake->throw_on_create = true;

    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });

    REQUIRE_NOTHROW(f.engine.trigger(a.id));
    REQUIRE(f.engine.is_broken(a.id));
    REQUIRE(std::count(types.begin(), types.end(), EventType::cue_broken) == 1);

    // the chain still continues
    f.fake->throw_on_create = false;
    f.step(100ms);
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("start returning false breaks the cue, sequence continues", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    a.next_action = NextAction::trigger_after_end;
    f.fake->start_result = false;
    f.fake->instance_duration = Ms{0};
    f.engine.trigger(a.id);
    REQUIRE(f.engine.is_broken(a.id));
    REQUIRE(f.engine.live_count(b.id) == 1);  // trigger_after_end fired on immediate end
}

TEST_CASE("validate_all marks and clears broken cues", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& u = f.add_cue("2", "no-such-type");
    Cue& fd = f.add_cue("3", "fade");
    fd.target = "missing-cue-id";

    f.fake->valid = false;
    f.engine.validate_all();
    REQUIRE(f.engine.is_broken(a.id));
    REQUIRE(f.engine.is_broken(u.id));
    REQUIRE(f.engine.is_broken(fd.id));

    f.fake->valid = true;
    fd.target = a.id;
    f.engine.validate_all();
    REQUIRE_FALSE(f.engine.is_broken(a.id));
    REQUIRE(f.engine.is_broken(u.id));  // type still missing
    REQUIRE_FALSE(f.engine.is_broken(fd.id));
}

TEST_CASE("snapshot reflects live instances, playheads and broken cues", "[robustness]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& u = f.add_cue("2", "no-such-type");
    f.engine.select(a.id);
    f.engine.validate_all();
    f.engine.trigger(a.id);
    f.engine.pause(a.id);

    EngineSnapshot snap = f.engine.snapshot();
    REQUIRE(snap.live.size() == 1);
    REQUIRE(snap.live[0].cue_id == a.id);
    REQUIRE(snap.live[0].state == CueState::running);
    REQUIRE(snap.live[0].paused);
    REQUIRE(snap.active_list_id == f.engine.show().active_list_id);
    REQUIRE(snap.playheads.size() == 1);
    REQUIRE(snap.playheads[0].second == a.id);
    REQUIRE(snap.broken == std::vector<std::string>{u.id});
    REQUIRE_FALSE(snap.transport_paused);
    f.engine.pause_all();
    REQUIRE(f.engine.snapshot().transport_paused);
}

TEST_CASE("engine logs timestamped events", "[robustness]") {
    Fixture f;
    std::vector<std::string> lines;
    Logger logger([&](const std::string& l) { lines.push_back(l); });
    f.engine.set_logger(&logger);

    Cue& a = f.add_cue("1");
    f.step(123ms);
    f.engine.trigger(a.id);

    REQUIRE_FALSE(lines.empty());
    REQUIRE(lines[0].find("[123ms]") == 0);
    REQUIRE(lines[0].find("cue_started") != std::string::npos);
    REQUIRE(lines[0].find(a.id) != std::string::npos);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `is_broken`, `validate_all`, `Logger` missing; the throwing test would crash without the try/catch.

- [ ] **Step 3: Implement**

`core/include/spectra/log.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <string>

#include <spectra/clock.h>

namespace spectra {

// Execution log with engine timestamps. The host decides the sink
// (file, OBS log...). Reconstructing a failed show from these lines
// must be possible (spec §5).
class Logger {
public:
    using Sink = std::function<void(const std::string& line)>;
    explicit Logger(Sink sink) : sink_(std::move(sink)) {}
    void log(Ms time, const std::string& msg) {
        if (sink_) sink_("[" + std::to_string(time.count()) + "ms] " + msg);
    }

private:
    Sink sink_;
};

}  // namespace spectra
```

`core/include/spectra/events.h` — add:

```cpp
inline const char* event_type_name(EventType t) {
    switch (t) {
    case EventType::cue_started: return "cue_started";
    case EventType::cue_stopped: return "cue_stopped";
    case EventType::cue_finished: return "cue_finished";
    case EventType::cue_progress: return "cue_progress";
    case EventType::cue_broken: return "cue_broken";
    case EventType::cue_error: return "cue_error";
    case EventType::cue_paused: return "cue_paused";
    case EventType::cue_resumed: return "cue_resumed";
    case EventType::playhead_moved: return "playhead_moved";
    case EventType::transport_paused: return "transport_paused";
    case EventType::transport_resumed: return "transport_resumed";
    case EventType::panic: return "panic";
    case EventType::show_edited: return "show_edited";
    case EventType::show_loaded: return "show_loaded";
    }
    return "unknown";
}
```

`core/include/spectra/engine.h` — at namespace scope before `class Engine`:

```cpp
struct LiveInfo {
    std::string cue_id;
    CueState state;
    bool paused;
};

// Full engine state for a reconnecting UI (spec §5).
struct EngineSnapshot {
    std::vector<LiveInfo> live;
    std::vector<std::pair<std::string, std::string>> playheads;  // list_id, cue_id
    std::string active_list_id;
    std::vector<std::string> broken;
    bool transport_paused{false};
};
```

public section:

```cpp
    bool is_broken(const std::string& cue_id) const { return broken_.count(cue_id) > 0; }
    void validate_all();
    void set_logger(Logger* logger) { logger_ = logger; }
    EngineSnapshot snapshot() const;
```

`core/src/engine.cpp`:

```cpp
EngineSnapshot Engine::snapshot() const {
    EngineSnapshot snap;
    for (const auto& l : live_)
        if (l->state != CueState::done)
            snap.live.push_back({l->cue_id, l->state, l->paused});
    for (const auto& list : show_.lists)
        snap.playheads.emplace_back(list.id, list.playhead_cue_id);
    snap.active_list_id = show_.active_list_id;
    snap.broken.assign(broken_.begin(), broken_.end());
    snap.transport_paused = timeline_.paused();
    return snap;
}
```

Private: add `void mark_broken(const std::string& cue_id, const std::string& reason);`, members `std::set<std::string> broken_;` and `Logger* logger_{nullptr};` (include `<set>` and `<spectra/log.h>`).

`core/src/engine.cpp`:

Wrap the media path in `begin` (replacing the unguarded `create_instance`/`start` calls):

```cpp
        if (CueType* type = registry_.find(cue.type)) {
            /* ... callbacks cb as before ... */
            bool ok = false;
            try {
                live->media = type->create_instance(cue, std::move(cb));
                if (live->media) ok = live->media->start();
            } catch (const std::exception& ex) {
                mark_broken(live->cue_id, ex.what());
            } catch (...) {
                mark_broken(live->cue_id, "unknown error in cue-type");
            }
            if (!ok && live->media) {
                mark_broken(live->cue_id, "start failed");
                live->media.reset();
            }
        }
```

Add:

```cpp
void Engine::mark_broken(const std::string& cue_id, const std::string& reason) {
    broken_.insert(cue_id);
    emit(EventType::cue_broken, cue_id, reason);
    emit(EventType::cue_error, cue_id, reason);
}

void Engine::validate_all() {
    broken_.clear();
    for (auto& list : show_.lists) {
        std::function<void(const std::vector<Cue>&)> walk = [&](const std::vector<Cue>& cues) {
            for (const Cue& c : cues) {
                if (c.group_mode != GroupMode::none) {
                    walk(c.children);
                    continue;
                }
                if (c.type == "fade") {
                    if (!show_.find_cue(c.target))
                        mark_broken(c.id, "fade target not found");
                    continue;
                }
                CueType* type = registry_.find(c.type);
                if (!type) {
                    mark_broken(c.id, "unknown cue-type: " + c.type);
                } else {
                    bool ok = false;
                    try {
                        ok = type->validate(c);
                    } catch (...) {
                    }
                    if (!ok) mark_broken(c.id, "validation failed");
                }
            }
        };
        walk(list.cues);
    }
}
```

In `Engine::emit`, after `bus_.emit(e)`, add:

```cpp
    if (logger_) {
        std::string line = std::string(event_type_name(type));
        if (!cue_id.empty()) line += " " + cue_id;
        if (!msg.empty()) line += " (" + msg + ")";
        logger_->log(timeline_.now(), line);
    }
```

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/log.h core/include/spectra/events.h core/include/spectra/engine.h core/src/engine.cpp core/tests/test_robustness.cpp core/CMakeLists.txt
git commit -m "feat(core): cue-type error isolation, validation and execution log"
```

---

### Task 14: Edits during execution

**Files:**
- Create: `core/tests/test_live_edit.cpp`
- Modify: `core/include/spectra/show.h`, `core/src/show.cpp` (erase helper)
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: engine internals; `Live::snapshot` (instances copy the cue at trigger time, task 7)
- Produces:
  - `bool Show::erase_cue(const std::string& cue_id)` — removes a cue anywhere in the tree
  - `Engine::update_cue(const Cue& edited)` — replaces the cue with the same `id` in the show and emits `show_edited`; live instances keep their snapshot, so edits apply on the next start (spec §1)
  - `Engine::remove_cue(const std::string& cue_id)` — stops all live instances first, repositions the playhead if it pointed at the removed cue, erases, emits `show_edited` (spec §1)

- [ ] **Step 1: Write the failing tests**

`core/tests/test_live_edit.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("edits apply on the next start, not to live instances", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.trigger(a.id);  // snapshot has next_action = do_nothing

    Cue edited = a;
    edited.next_action = NextAction::trigger_after_end;
    f.engine.update_cue(edited);

    f.fake->created[0]->finish();
    REQUIRE(f.engine.live_count(b.id) == 0);  // old snapshot ruled
    f.step(0ms);

    f.engine.trigger(a.id);  // new start uses the edited cue
    f.fake->created[1]->finish();
    REQUIRE(f.engine.live_count(b.id) == 1);
}

TEST_CASE("update_cue emits show_edited", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    int edited_events = 0;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::show_edited) ++edited_events;
    });
    Cue edited = a;
    edited.name = "renamed";
    f.engine.update_cue(edited);
    REQUIRE(edited_events == 1);
    REQUIRE(f.engine.show().find_cue(a.id)->name == "renamed");
}

TEST_CASE("remove_cue stops instances first and erases", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    std::string id = a.id;
    f.engine.trigger(id);
    f.engine.remove_cue(id);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.show().find_cue(id) == nullptr);
    f.step(0ms);
    REQUIRE(f.engine.live_count(id) == 0);
}

TEST_CASE("removing the playhead cue moves the playhead forward", "[live_edit]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.select(a.id);
    f.engine.remove_cue(a.id);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `update_cue`/`remove_cue`/`erase_cue` missing.

- [ ] **Step 3: Implement**

`core/include/spectra/show.h` — add to `Show`:

```cpp
    bool erase_cue(const std::string& cue_id);
```

`core/src/show.cpp` — add:

```cpp
namespace {
bool erase_in(std::vector<Cue>& cues, const std::string& id) {
    for (auto it = cues.begin(); it != cues.end(); ++it) {
        if (it->id == id) {
            cues.erase(it);
            return true;
        }
        if (erase_in(it->children, id)) return true;
    }
    return false;
}
}  // namespace

bool Show::erase_cue(const std::string& cue_id) {
    for (auto& l : lists)
        if (erase_in(l.cues, cue_id)) return true;
    return false;
}
```

(Place the anonymous namespace next to the existing `find_in` helper.)

`core/include/spectra/engine.h` — public:

```cpp
    void update_cue(const Cue& edited);
    void remove_cue(const std::string& cue_id);
```

`core/src/engine.cpp`:

```cpp
void Engine::update_cue(const Cue& edited) {
    Cue* cue = show_.find_cue(edited.id);
    if (!cue) return;
    *cue = edited;  // live snapshots are copies: next start picks this up
    emit(EventType::show_edited, edited.id);
}

void Engine::remove_cue(const std::string& cue_id) {
    if (!show_.find_cue(cue_id)) return;
    stop(cue_id);  // deleting a cue stops its instances first (spec §1)
    if (CueList* list = show_.list_of(cue_id)) {
        if (list->playhead_cue_id == cue_id)
            list->playhead_cue_id = next_in_sequence(*list, cue_id);
    }
    show_.erase_cue(cue_id);
    emit(EventType::show_edited, cue_id);
}
```

Note: `stop` with a pending fade-out would erase the cue while the ramp still runs; the scheduled `stop_now` works on the `Live` (snapshot-owned), so this is safe — the guard `by_serial` covers a reaped instance.

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/show.h core/src/show.cpp core/include/spectra/engine.h core/src/engine.cpp core/tests/test_live_edit.cpp core/CMakeLists.txt
git commit -m "feat(core): live-safe cue edit and removal"
```

---

### Task 15: Undo/redo — command history

**Files:**
- Create: `core/include/spectra/commands.h`
- Create: `core/src/commands.cpp`
- Create: `core/tests/test_undo.cpp`
- Modify: `core/include/spectra/show.h`, `core/src/show.cpp` (locate/insert/take helpers)
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp`

**Interfaces:**
- Consumes: `Show`, `Engine`, `CueNumber::parse`/`renumber` (task 2)
- Produces:
  - `spectra::CueLocation { std::string list_id; std::string parent_id; std::size_t index; }` (`parent_id` empty = top level of the list)
  - `Show` helpers: `std::optional<CueLocation> locate(const std::string& cue_id) const`, `bool insert_cue(const CueLocation&, Cue)`, `std::optional<Cue> take_cue(const std::string& cue_id)` (remove and return)
  - `spectra::Command` abstract: `void apply(Show&)`, `void revert(Show&)`, `std::string label() const`, `virtual std::vector<std::string> cues_removed_on_apply() const`, `virtual std::vector<std::string> cues_removed_on_revert() const` (both default `{}`) — the Engine stops those instances before applying/reverting
  - Concrete commands: `AddCueCommand(CueLocation, Cue)`, `RemoveCueCommand(std::string cue_id)`, `EditCueCommand(Cue before, Cue after)`, `MoveCueCommand(std::string cue_id, CueLocation to)`, `RenumberCommand(std::string list_id, std::int64_t start, std::int64_t step)` (top-level cues of the list)
  - `MoveCueCommand` index semantics: `to.index` is the insertion index in the destination container **after** the cue has been removed (take-then-insert). Moving `[a,b,c]`'s `a` to index 2 yields `[b,c,a]`. Callers (the bridge's drag-drop handler) convert UI positions to this convention
  - `std::vector<std::string> Show::duplicate_numbers() const` — ids of every cue whose number collides with another cue's in the show (numbers are unique per show, spec §1; the UI highlights these and offers renumbering — duplicates are a warning, not `broken`)
  - `spectra::UndoStack`: `void execute(std::unique_ptr<Command>, Show&)` (clears the redo branch), `bool can_undo() const`, `bool can_redo() const`, `bool undo(Show&)`, `bool redo(Show&)`
  - `Engine::execute_command(std::unique_ptr<Command>)`, `Engine::undo()`, `Engine::redo()`, `UndoStack& Engine::undo_stack()` — all emit `show_edited`. Transport (GO, stop, panic) never touches the history (spec §1: GO is not reversible)

- [ ] **Step 1: Write the failing tests**

`core/tests/test_undo.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    std::string list_id() { return engine.show().active_list_id; }
};
}  // namespace

TEST_CASE("add, undo, redo", "[undo]") {
    Fixture f;
    Cue c = Cue::make("1", "fake");
    std::string id = c.id;
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, c));
    REQUIRE(f.engine.show().find_cue(id) != nullptr);

    REQUIRE(f.engine.undo());
    REQUIRE(f.engine.show().find_cue(id) == nullptr);

    REQUIRE(f.engine.redo());
    REQUIRE(f.engine.show().find_cue(id) != nullptr);
}

TEST_CASE("edit command restores the exact previous cue", "[undo]") {
    Fixture f;
    Cue c = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, c));
    Cue after = c;
    after.name = "renamed";
    after.pre_wait = spectra::Ms{250};
    f.engine.execute_command(std::make_unique<EditCueCommand>(c, after));
    REQUIRE(f.engine.show().find_cue(c.id)->name == "renamed");
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(c.id)->name.empty());
    REQUIRE(f.engine.show().find_cue(c.id)->pre_wait == spectra::Ms{0});
}

TEST_CASE("remove stops live instances and undo restores position", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.trigger(a.id);

    f.engine.execute_command(std::make_unique<RemoveCueCommand>(a.id));
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.show().find_cue(a.id) == nullptr);

    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == a.id);  // back at index 0
}

TEST_CASE("undoing an add stops live instances of the added cue", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.trigger(a.id);
    f.engine.undo();
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("move command relocates and undo puts it back", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(
        std::make_unique<MoveCueCommand>(b.id, CueLocation{f.list_id(), "", 0}));
    REQUIRE(f.engine.show().active_list()->cues[0].id == b.id);
    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == a.id);
}

TEST_CASE("move down: to.index counts positions after removal", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    Cue c = Cue::make("3", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 2}, c));

    // [a,b,c]: move a to index 2 (post-removal) -> [b,c,a]
    f.engine.execute_command(
        std::make_unique<MoveCueCommand>(a.id, CueLocation{f.list_id(), "", 2}));
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues[0].id == b.id);
    REQUIRE(cues[1].id == c.id);
    REQUIRE(cues[2].id == a.id);

    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == a.id);
    REQUIRE(f.engine.show().active_list()->cues[2].id == c.id);
}

TEST_CASE("duplicate_numbers reports colliding cue numbers", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("1", "fake");   // same number, different id
    Cue c = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 2}, c));

    auto dups = f.engine.show().duplicate_numbers();
    REQUIRE(dups.size() == 2);
    REQUIRE(std::count(dups.begin(), dups.end(), a.id) == 1);
    REQUIRE(std::count(dups.begin(), dups.end(), b.id) == 1);
}

TEST_CASE("renumber assigns the sequence and undo restores old numbers", "[undo]") {
    Fixture f;
    Cue a = Cue::make("3.5", "fake");
    Cue b = Cue::make("7", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(std::make_unique<RenumberCommand>(f.list_id(), 10, 10));
    REQUIRE(f.engine.show().find_cue(a.id)->number.str() == "10");
    REQUIRE(f.engine.show().find_cue(b.id)->number.str() == "20");
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(a.id)->number.str() == "3.5");
    REQUIRE(f.engine.show().find_cue(b.id)->number.str() == "7");
}

TEST_CASE("a new command clears the redo branch", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.undo();
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, b));
    REQUIRE_FALSE(f.engine.redo());
}

TEST_CASE("transport does not enter the history", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    REQUIRE(f.engine.undo_stack().can_undo());
    f.engine.undo();
    REQUIRE_FALSE(f.engine.undo_stack().can_undo());
    f.engine.trigger(a.id);
    f.engine.panic();
    REQUIRE_FALSE(f.engine.undo_stack().can_undo());  // GO/panic are not commands
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/commands.h` not found.

- [ ] **Step 3: Implement**

`core/include/spectra/show.h` — add:

```cpp
struct CueLocation {
    std::string list_id;
    std::string parent_id;  // empty = top level of the list
    std::size_t index{0};
};
```

and to `Show`:

```cpp
    std::optional<CueLocation> locate(const std::string& cue_id) const;
    bool insert_cue(const CueLocation& loc, Cue cue);
    std::optional<Cue> take_cue(const std::string& cue_id);
    // Ids of cues whose number collides with another cue's (numbers are
    // unique per show, spec §1). A warning for the UI, not broken.
    std::vector<std::string> duplicate_numbers() const;
```

(add `#include <optional>`)

`core/src/show.cpp` — add:

```cpp
namespace {
bool locate_in(const std::vector<Cue>& cues, const std::string& id,
               const std::string& parent_id, std::string& out_parent, std::size_t& out_index) {
    for (std::size_t i = 0; i < cues.size(); ++i) {
        if (cues[i].id == id) {
            out_parent = parent_id;
            out_index = i;
            return true;
        }
        if (locate_in(cues[i].children, id, cues[i].id, out_parent, out_index)) return true;
    }
    return false;
}
}  // namespace

std::optional<CueLocation> Show::locate(const std::string& cue_id) const {
    for (const auto& l : lists) {
        std::string parent;
        std::size_t index = 0;
        if (locate_in(l.cues, cue_id, "", parent, index))
            return CueLocation{l.id, parent, index};
    }
    return std::nullopt;
}

bool Show::insert_cue(const CueLocation& loc, Cue cue) {
    CueList* list = find_list(loc.list_id);
    if (!list) return false;
    std::vector<Cue>* target = &list->cues;
    if (!loc.parent_id.empty()) {
        Cue* parent = find_cue(loc.parent_id);
        if (!parent) return false;
        target = &parent->children;
    }
    std::size_t index = std::min(loc.index, target->size());
    target->insert(target->begin() + index, std::move(cue));
    return true;
}

std::optional<Cue> Show::take_cue(const std::string& cue_id) {
    auto loc = locate(cue_id);
    if (!loc) return std::nullopt;
    CueList* list = find_list(loc->list_id);
    std::vector<Cue>* source = &list->cues;
    if (!loc->parent_id.empty()) source = &find_cue(loc->parent_id)->children;
    Cue out = std::move((*source)[loc->index]);
    source->erase(source->begin() + loc->index);
    return out;
}

std::vector<std::string> Show::duplicate_numbers() const {
    // number string -> ids carrying it, across every list and group level
    std::map<std::string, std::vector<std::string>> by_number;
    std::function<void(const std::vector<Cue>&)> walk = [&](const std::vector<Cue>& cues) {
        for (const Cue& c : cues) {
            by_number[c.number.str()].push_back(c.id);
            walk(c.children);
        }
    };
    for (const auto& l : lists) walk(l.cues);
    std::vector<std::string> out;
    for (const auto& [number, ids] : by_number)
        if (ids.size() > 1) out.insert(out.end(), ids.begin(), ids.end());
    return out;
}
```

(`show.cpp` gains `#include <functional>` and `#include <map>`.)

`core/include/spectra/commands.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <spectra/show.h>

namespace spectra {

// Every show edit is a reversible command (spec §2). Transport is not.
class Command {
public:
    virtual ~Command() = default;
    virtual void apply(Show& show) = 0;
    virtual void revert(Show& show) = 0;
    virtual std::string label() const = 0;
    // Cues that disappear from the show; the Engine stops their
    // instances before applying/reverting (spec §1).
    virtual std::vector<std::string> cues_removed_on_apply() const { return {}; }
    virtual std::vector<std::string> cues_removed_on_revert() const { return {}; }
};

class AddCueCommand : public Command {
public:
    AddCueCommand(CueLocation loc, Cue cue) : loc_(std::move(loc)), cue_(std::move(cue)) {}
    void apply(Show& show) override { show.insert_cue(loc_, cue_); }
    void revert(Show& show) override { show.take_cue(cue_.id); }
    std::string label() const override { return "Add cue " + cue_.number.str(); }
    std::vector<std::string> cues_removed_on_revert() const override { return {cue_.id}; }

private:
    CueLocation loc_;
    Cue cue_;
};

class RemoveCueCommand : public Command {
public:
    explicit RemoveCueCommand(std::string cue_id) : cue_id_(std::move(cue_id)) {}
    void apply(Show& show) override {
        loc_ = show.locate(cue_id_);
        removed_ = show.take_cue(cue_id_);
    }
    void revert(Show& show) override {
        if (loc_ && removed_) show.insert_cue(*loc_, *removed_);
    }
    std::string label() const override { return "Remove cue"; }
    std::vector<std::string> cues_removed_on_apply() const override { return {cue_id_}; }

private:
    std::string cue_id_;
    std::optional<CueLocation> loc_;
    std::optional<Cue> removed_;
};

class EditCueCommand : public Command {
public:
    EditCueCommand(Cue before, Cue after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (Cue* c = show.find_cue(after_.id)) *c = after_;
    }
    void revert(Show& show) override {
        if (Cue* c = show.find_cue(before_.id)) *c = before_;
    }
    std::string label() const override { return "Edit cue " + after_.number.str(); }

private:
    Cue before_, after_;
};

// to.index is the insertion index AFTER the cue is removed from its
// source (take-then-insert): moving [a,b,c]'s a to index 2 -> [b,c,a].
class MoveCueCommand : public Command {
public:
    MoveCueCommand(std::string cue_id, CueLocation to)
        : cue_id_(std::move(cue_id)), to_(std::move(to)) {}
    void apply(Show& show) override {
        from_ = show.locate(cue_id_);
        if (auto cue = show.take_cue(cue_id_)) show.insert_cue(to_, std::move(*cue));
    }
    void revert(Show& show) override {
        if (!from_) return;
        if (auto cue = show.take_cue(cue_id_)) show.insert_cue(*from_, std::move(*cue));
    }
    std::string label() const override { return "Move cue"; }

private:
    std::string cue_id_;
    CueLocation to_;
    std::optional<CueLocation> from_;
};

// Renumbers the top-level cues of a list: start, start+step, ...
class RenumberCommand : public Command {
public:
    RenumberCommand(std::string list_id, std::int64_t start, std::int64_t step)
        : list_id_(std::move(list_id)), start_(start), step_(step) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Renumber list"; }

private:
    std::string list_id_;
    std::int64_t start_, step_;
    std::vector<CueNumber> old_numbers_;
};

class UndoStack {
public:
    void execute(std::unique_ptr<Command> cmd, Show& show);
    bool can_undo() const { return !done_.empty(); }
    bool can_redo() const { return !undone_.empty(); }
    bool undo(Show& show);
    bool redo(Show& show);
    Command* next_undo() const { return done_.empty() ? nullptr : done_.back().get(); }
    Command* next_redo() const { return undone_.empty() ? nullptr : undone_.back().get(); }

private:
    std::vector<std::unique_ptr<Command>> done_;
    std::vector<std::unique_ptr<Command>> undone_;
};

}  // namespace spectra
```

`core/src/commands.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/commands.h>

#include <spectra/cue_number.h>

namespace spectra {

void RenumberCommand::apply(Show& show) {
    CueList* list = show.find_list(list_id_);
    if (!list) return;
    old_numbers_.clear();
    for (const Cue& c : list->cues) old_numbers_.push_back(c.number);
    auto seq = renumber(list->cues.size(), start_, step_);
    for (std::size_t i = 0; i < list->cues.size(); ++i) list->cues[i].number = seq[i];
}

void RenumberCommand::revert(Show& show) {
    CueList* list = show.find_list(list_id_);
    if (!list) return;
    for (std::size_t i = 0; i < list->cues.size() && i < old_numbers_.size(); ++i)
        list->cues[i].number = old_numbers_[i];
}

void UndoStack::execute(std::unique_ptr<Command> cmd, Show& show) {
    cmd->apply(show);
    done_.push_back(std::move(cmd));
    undone_.clear();  // a new edit kills the redo branch
}

bool UndoStack::undo(Show& show) {
    if (done_.empty()) return false;
    done_.back()->revert(show);
    undone_.push_back(std::move(done_.back()));
    done_.pop_back();
    return true;
}

bool UndoStack::redo(Show& show) {
    if (undone_.empty()) return false;
    undone_.back()->apply(show);
    done_.push_back(std::move(undone_.back()));
    undone_.pop_back();
    return true;
}

}  // namespace spectra
```

`core/include/spectra/engine.h` — public (include `<spectra/commands.h>`):

```cpp
    void execute_command(std::unique_ptr<Command> cmd);
    bool undo();
    bool redo();
    UndoStack& undo_stack() { return undo_stack_; }
```

Private member: `UndoStack undo_stack_;`

`core/src/engine.cpp`:

```cpp
void Engine::execute_command(std::unique_ptr<Command> cmd) {
    if (!cmd) return;
    for (const auto& id : cmd->cues_removed_on_apply()) stop(id);
    undo_stack_.execute(std::move(cmd), show_);
    emit(EventType::show_edited, "");
}

bool Engine::undo() {
    if (Command* cmd = undo_stack_.next_undo())
        for (const auto& id : cmd->cues_removed_on_revert()) stop(id);
    bool ok = undo_stack_.undo(show_);
    if (ok) emit(EventType::show_edited, "");
    return ok;
}

bool Engine::redo() {
    if (Command* cmd = undo_stack_.next_redo())
        for (const auto& id : cmd->cues_removed_on_apply()) stop(id);
    bool ok = undo_stack_.redo(show_);
    if (ok) emit(EventType::show_edited, "");
    return ok;
}
```

Note: `RemoveCueCommand` does not reposition the playhead the way `Engine::remove_cue` (task 14) does; `execute_command` is the bridge's edit path, so fold the playhead fix into `execute_command`'s stop loop:

```cpp
    for (const auto& id : cmd->cues_removed_on_apply()) {
        stop(id);
        if (CueList* list = show_.list_of(id))
            if (list->playhead_cue_id == id)
                list->playhead_cue_id = next_in_sequence(*list, id);
    }
```

Use this version (same pattern in `undo`/`redo` loops).

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/commands.h core/src/commands.cpp core/include/spectra/show.h core/src/show.cpp core/include/spectra/engine.h core/src/engine.cpp core/tests/test_undo.cpp core/CMakeLists.txt
git commit -m "feat(core): undo/redo command history for all show edits"
```

---

### Task 16: Show file — JSON schema, versioning, migrations

**Files:**
- Create: `core/include/spectra/show_io.h`
- Create: `core/src/show_io.cpp`
- Create: `core/tests/test_show_json.cpp`
- Create: `core/tests/test_load_show.cpp`
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp` (`load_show`)

**Interfaces:**
- Consumes: `Show`/`Cue` (tasks 6-7), `curve_to_json`/`curve_from_json` (task 11)
- Produces:
  - `constexpr int spectra::kShowFormatVersion = 1`
  - `nlohmann::json spectra::show_to_json(const Show&)` — serializes lists, cues (all base fields, enums as strings, times as `*_ms` integers), opaque `params` per cue, cart layout, `active_list_id`. **Never** the playhead or running cues: execution state does not persist, a show opens cold (spec §3)
  - `spectra::ShowParseResult { bool ok; Show show; std::string error; }` and `ShowParseResult spectra::show_from_json(nlohmann::json)` — applies migrations (`format_version` older than current is migrated forward step by step; newer than current fails with a readable error), tolerates unknown fields, keeps cues of unknown cue-types intact (their `params` survive; `validate_all` will mark them broken)
  - `Engine::load_show(Show)` — installs a parsed show in the engine: hard-stops every live instance (no fades — a new document starts cold), swaps `show_`, falls back to the first list when `active_list_id` does not resolve, resets the undo history, runs `validate_all()` (broken marks emitted before the first GO, spec §5), emits `show_loaded`. One show open at a time (spec §3): loading replaces the previous one
- File-level save/load lands in task 17

- [ ] **Step 1: Write the failing tests**

`core/tests/test_show_json.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

using namespace spectra;
using namespace std::chrono_literals;

namespace {
Show sample_show() {
    Show s;
    s.name = "demo";
    CueList list;
    list.id = "list-1";
    list.name = "Main";
    Cue a = Cue::make("1", "audio");
    a.name = "intro";
    a.notes = "fade the lights";
    a.color = 0x336699;
    a.target = "C:/media/intro.wav";
    a.pre_wait = 250ms;
    a.duration_override = 5000ms;
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_end;
    a.retrigger = RetriggerPolicy::new_instance;
    a.armed = false;
    a.fade_in = FadeSpec{200ms, Curve{}};
    Curve custom;
    custom.shape = Curve::Shape::custom;
    custom.points = {{0.0, 0.0}, {1.0, 1.0}};
    a.fade_out = FadeSpec{300ms, custom};
    a.params = {{"volume", 0.8}};
    Cue g = Cue::make("2", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("2.1", "video"));
    list.cues.push_back(a);
    list.cues.push_back(g);
    list.playhead_cue_id = a.id;  // must NOT survive serialization
    list.cart_layout.push_back({0, 1, 2, a.id});
    s.lists.push_back(list);
    s.active_list_id = "list-1";
    return s;
}
}  // namespace

TEST_CASE("show json round-trip preserves everything but execution state", "[show_json]") {
    Show s = sample_show();
    auto result = show_from_json(show_to_json(s));
    REQUIRE(result.ok);
    const Show& r = result.show;
    REQUIRE(r.name == "demo");
    REQUIRE(r.active_list_id == "list-1");
    REQUIRE(r.lists.size() == 1);
    REQUIRE(r.lists[0].playhead_cue_id.empty());  // opens cold (spec)

    const Cue& a = r.lists[0].cues[0];
    REQUIRE(a.id == s.lists[0].cues[0].id);
    REQUIRE(a.number.str() == "1");
    REQUIRE(a.name == "intro");
    REQUIRE(a.notes == "fade the lights");
    REQUIRE(a.color == 0x336699);
    REQUIRE(a.type == "audio");
    REQUIRE(a.target == "C:/media/intro.wav");
    REQUIRE(a.pre_wait == 250ms);
    REQUIRE(a.duration_override == 5000ms);
    REQUIRE(a.post_wait == 100ms);
    REQUIRE(a.next_action == NextAction::trigger_after_end);
    REQUIRE(a.retrigger == RetriggerPolicy::new_instance);
    REQUIRE_FALSE(a.armed);
    REQUIRE(a.fade_in->duration == 200ms);
    REQUIRE(a.fade_out->curve.shape == Curve::Shape::custom);
    REQUIRE(a.params["volume"].get<double>() == Catch::Approx(0.8));

    const Cue& g = r.lists[0].cues[1];
    REQUIRE(g.group_mode == GroupMode::timeline);
    REQUIRE(g.children.size() == 1);
    REQUIRE(r.lists[0].cart_layout.size() == 1);
    REQUIRE(r.lists[0].cart_layout[0].col == 2);
}

TEST_CASE("unknown cue-type and unknown fields survive intact", "[show_json]") {
    Show s;
    CueList list;
    list.id = "l";
    Cue alien = Cue::make("1", "dmx-lights");  // no such type registered
    alien.params = {{"universe", 3}, {"channels", {1, 2, 3}}};
    list.cues.push_back(alien);
    s.lists.push_back(list);
    s.active_list_id = "l";

    auto j = show_to_json(s);
    j["lists"][0]["cues"][0]["future_field"] = "ignored";
    j["another_future_field"] = 42;

    auto result = show_from_json(j);
    REQUIRE(result.ok);
    REQUIRE(result.show.lists[0].cues[0].type == "dmx-lights");
    REQUIRE(result.show.lists[0].cues[0].params["universe"].get<int>() == 3);
}

TEST_CASE("newer format_version fails with a readable error", "[show_json]") {
    auto j = show_to_json(Show{});
    j["format_version"] = 999;
    auto result = show_from_json(j);
    REQUIRE_FALSE(result.ok);
    REQUIRE(result.error.find("999") != std::string::npos);
}

TEST_CASE("missing format_version is treated as version 1", "[show_json]") {
    auto j = show_to_json(Show{});
    j.erase("format_version");
    REQUIRE(show_from_json(j).ok);
}

TEST_CASE("malformed cue json fails cleanly, never throws", "[show_json]") {
    nlohmann::json j = {{"format_version", 1}, {"lists", "not-an-array"}};
    ShowParseResult result;
    REQUIRE_NOTHROW(result = show_from_json(j));
    REQUIRE_FALSE(result.ok);
    REQUIRE_FALSE(result.error.empty());
}
```

and, in a second file `core/tests/test_load_show.cpp` (Engine + FakeCueType fixture as in task 13):

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

TEST_CASE("load_show stops the old show, validates and resets undo", "[load_show]") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    Engine engine{clock, registry, bus};

    // old show playing, with an edit in the history
    Cue old_cue = Cue::make("1", "fake");
    engine.execute_command(std::make_unique<AddCueCommand>(
        CueLocation{engine.show().active_list_id, "", 0}, old_cue));
    engine.trigger(old_cue.id);
    REQUIRE(engine.undo_stack().can_undo());

    // incoming show: one valid cue, one of an unknown type, bad active list id
    Show incoming;
    CueList l;
    l.id = "l1";
    l.cues.push_back(Cue::make("1", "fake"));
    Cue alien = Cue::make("2", "no-such-type");
    l.cues.push_back(alien);
    incoming.lists.push_back(l);
    incoming.active_list_id = "does-not-exist";

    std::vector<EventType> types;
    bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    engine.load_show(std::move(incoming));

    REQUIRE(fake->created[0]->stops == 1);                 // old instance cut
    REQUIRE(engine.show().active_list_id == "l1");         // fallback to first list
    REQUIRE(engine.show().find_cue(old_cue.id) == nullptr);
    REQUIRE(engine.is_broken(alien.id));                   // validated on load
    REQUIRE_FALSE(engine.undo_stack().can_undo());         // history reset
    REQUIRE(std::count(types.begin(), types.end(), EventType::show_loaded) == 1);
    engine.tick();
    REQUIRE(engine.live_count(old_cue.id) == 0);           // opens cold
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/show_io.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/show_io.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>

#include <nlohmann/json.hpp>
#include <spectra/show.h>

namespace spectra {

constexpr int kShowFormatVersion = 1;

struct ShowParseResult {
    bool ok{false};
    Show show;
    std::string error;
};

// Execution state (playhead, running cues) is never serialized:
// a show always opens cold (spec §3).
nlohmann::json show_to_json(const Show& show);
ShowParseResult show_from_json(nlohmann::json j);  // migrates old versions forward

}  // namespace spectra
```

`core/src/show_io.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/show_io.h>

#include <spectra/curve.h>

namespace spectra {
namespace {

const char* next_action_name(NextAction a) {
    switch (a) {
    case NextAction::do_nothing: return "do_nothing";
    case NextAction::trigger_after_postwait: return "trigger_after_postwait";
    case NextAction::trigger_after_end: return "trigger_after_end";
    case NextAction::select_after_postwait: return "select_after_postwait";
    case NextAction::select_after_end: return "select_after_end";
    }
    return "do_nothing";
}

NextAction next_action_from(const std::string& s) {
    if (s == "trigger_after_postwait") return NextAction::trigger_after_postwait;
    if (s == "trigger_after_end") return NextAction::trigger_after_end;
    if (s == "select_after_postwait") return NextAction::select_after_postwait;
    if (s == "select_after_end") return NextAction::select_after_end;
    return NextAction::do_nothing;
}

const char* retrigger_name(RetriggerPolicy p) {
    switch (p) {
    case RetriggerPolicy::restart: return "restart";
    case RetriggerPolicy::new_instance: return "new_instance";
    case RetriggerPolicy::ignore: return "ignore";
    }
    return "restart";
}

RetriggerPolicy retrigger_from(const std::string& s) {
    if (s == "new_instance") return RetriggerPolicy::new_instance;
    if (s == "ignore") return RetriggerPolicy::ignore;
    return RetriggerPolicy::restart;
}

const char* group_mode_name(GroupMode m) {
    switch (m) {
    case GroupMode::none: return "none";
    case GroupMode::timeline: return "timeline";
    case GroupMode::start_first_enter: return "start_first_enter";
    case GroupMode::start_first_exit: return "start_first_exit";
    case GroupMode::playlist: return "playlist";
    }
    return "none";
}

GroupMode group_mode_from(const std::string& s) {
    if (s == "timeline") return GroupMode::timeline;
    if (s == "start_first_enter") return GroupMode::start_first_enter;
    if (s == "start_first_exit") return GroupMode::start_first_exit;
    if (s == "playlist") return GroupMode::playlist;
    return GroupMode::none;
}

nlohmann::json fade_to_json(const FadeSpec& f) {
    return {{"duration_ms", f.duration.count()}, {"curve", curve_to_json(f.curve)}};
}

FadeSpec fade_from_json(const nlohmann::json& j) {
    FadeSpec f;
    f.duration = Ms{j.value("duration_ms", 0)};
    if (j.contains("curve")) f.curve = curve_from_json(j["curve"]);
    return f;
}

nlohmann::json cue_to_json(const Cue& c) {
    nlohmann::json j;
    j["id"] = c.id;
    j["number"] = c.number.str();
    j["name"] = c.name;
    j["notes"] = c.notes;
    j["color"] = c.color;
    j["type"] = c.type;
    j["target"] = c.target;
    j["pre_wait_ms"] = c.pre_wait.count();
    if (c.duration_override) j["duration_ms"] = c.duration_override->count();
    j["post_wait_ms"] = c.post_wait.count();
    j["next_action"] = next_action_name(c.next_action);
    j["retrigger"] = retrigger_name(c.retrigger);
    j["armed"] = c.armed;
    if (c.fade_in) j["fade_in"] = fade_to_json(*c.fade_in);
    if (c.fade_out) j["fade_out"] = fade_to_json(*c.fade_out);
    j["group_mode"] = group_mode_name(c.group_mode);
    j["children"] = nlohmann::json::array();
    for (const Cue& child : c.children) j["children"].push_back(cue_to_json(child));
    j["params"] = c.params;
    return j;
}

Cue cue_from_json(const nlohmann::json& j) {
    Cue c;
    c.id = j.value("id", new_id());
    if (auto n = CueNumber::parse(j.value("number", "0"))) c.number = *n;
    c.name = j.value("name", "");
    c.notes = j.value("notes", "");
    c.color = j.value("color", 0u);
    c.type = j.value("type", "");
    c.target = j.value("target", "");
    c.pre_wait = Ms{j.value("pre_wait_ms", 0)};
    if (j.contains("duration_ms")) c.duration_override = Ms{j["duration_ms"].get<int64_t>()};
    c.post_wait = Ms{j.value("post_wait_ms", 0)};
    c.next_action = next_action_from(j.value("next_action", "do_nothing"));
    c.retrigger = retrigger_from(j.value("retrigger", "restart"));
    c.armed = j.value("armed", true);
    if (j.contains("fade_in")) c.fade_in = fade_from_json(j["fade_in"]);
    if (j.contains("fade_out")) c.fade_out = fade_from_json(j["fade_out"]);
    c.group_mode = group_mode_from(j.value("group_mode", "none"));
    for (const auto& child : j.value("children", nlohmann::json::array()))
        c.children.push_back(cue_from_json(child));
    c.params = j.value("params", nlohmann::json::object());
    return c;
}

nlohmann::json migrate(nlohmann::json j) {
    int v = j.value("format_version", 1);
    if (v > kShowFormatVersion)
        throw std::runtime_error("show file format_version " + std::to_string(v) +
                                 " is newer than this build supports (" +
                                 std::to_string(kShowFormatVersion) + ")");
    // Future migrations chain here: while (v < kShowFormatVersion) { ...; ++v; }
    j["format_version"] = kShowFormatVersion;
    return j;
}

}  // namespace

nlohmann::json show_to_json(const Show& show) {
    nlohmann::json j;
    j["format_version"] = kShowFormatVersion;
    j["name"] = show.name;
    j["active_list_id"] = show.active_list_id;
    j["lists"] = nlohmann::json::array();
    for (const CueList& l : show.lists) {
        nlohmann::json jl;
        jl["id"] = l.id;
        jl["name"] = l.name;
        jl["cues"] = nlohmann::json::array();
        for (const Cue& c : l.cues) jl["cues"].push_back(cue_to_json(c));
        jl["cart_layout"] = nlohmann::json::array();
        for (const CartSlot& s : l.cart_layout)
            jl["cart_layout"].push_back(
                {{"page", s.page}, {"row", s.row}, {"col", s.col}, {"cue_id", s.cue_id}});
        j["lists"].push_back(jl);
        // playhead_cue_id intentionally not serialized
    }
    return j;
}

ShowParseResult show_from_json(nlohmann::json j) {
    ShowParseResult result;
    try {
        j = migrate(std::move(j));
        Show s;
        s.format_version = kShowFormatVersion;
        s.name = j.value("name", "");
        s.active_list_id = j.value("active_list_id", "");
        for (const auto& jl : j.value("lists", nlohmann::json::array())) {
            CueList l;
            l.id = jl.value("id", new_id());
            l.name = jl.value("name", "");
            for (const auto& jc : jl.value("cues", nlohmann::json::array()))
                l.cues.push_back(cue_from_json(jc));
            for (const auto& js : jl.value("cart_layout", nlohmann::json::array()))
                l.cart_layout.push_back({js.value("page", 0), js.value("row", 0),
                                         js.value("col", 0), js.value("cue_id", "")});
            s.lists.push_back(std::move(l));
        }
        result.show = std::move(s);
        result.ok = true;
    } catch (const std::exception& ex) {
        result.error = ex.what();
    } catch (...) {
        result.error = "unknown error parsing show json";
    }
    return result;
}

}  // namespace spectra
```

`core/include/spectra/engine.h` — public section:

```cpp
    void load_show(Show show);  // replaces the open show; always opens cold
```

`core/src/engine.cpp`:

```cpp
void Engine::load_show(Show show) {
    // Hard stop, no fades: the old document ends here.
    auto snapshot = live_;
    for (auto& live : snapshot) stop_now(live);
    reap();
    show_ = std::move(show);
    if (!show_.find_list(show_.active_list_id) && !show_.lists.empty())
        show_.active_list_id = show_.lists.front().id;
    undo_stack_ = UndoStack{};
    validate_all();
    emit(EventType::show_loaded, "");
}
```

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[show_json],[load_show]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/show_io.h core/src/show_io.cpp core/tests/test_show_json.cpp core/tests/test_load_show.cpp core/include/spectra/engine.h core/src/engine.cpp core/CMakeLists.txt
git commit -m "feat(core): versioned show file json, migrations and Engine::load_show"
```

---

### Task 17: Robust persistence — atomic save, autosave, backup, recovery

**Files:**
- Create: `core/tests/test_show_files.cpp`
- Modify: `core/include/spectra/show_io.h`, `core/src/show_io.cpp`

**Interfaces:**
- Consumes: `show_to_json`/`show_from_json` (task 16)
- Produces (all in `show_io.h`):
  - `bool spectra::save_show(const Show&, const std::filesystem::path&)` — atomic: writes `<path>.tmp`, rotates the previous file to `<path>.bak`, renames tmp over path, deletes the autosave. A crash mid-save never corrupts the show (spec §3)
  - `spectra::LoadResult { bool ok; Show show; std::string error; }` and `LoadResult spectra::load_show(const std::filesystem::path&)` — missing file or corrupt JSON returns `ok=false` with a message, never throws
  - `std::filesystem::path spectra::autosave_path(const std::filesystem::path& show_path)` — `<path>.autosave`
  - `bool spectra::autosave_show(const Show&, const std::filesystem::path& show_path)` — atomic write of the autosave file
  - `bool spectra::has_newer_autosave(const std::filesystem::path& show_path)` — true when an autosave exists with a later mtime than the show file (the host offers recovery, spec §3)
  - Media portability: on save, an absolute cue `target` lexically inside the show's directory is stored relative; on load, a relative `target` that resolves to an existing file next to the show becomes absolute. Targets that match a cue id are left alone (spec §3)

- [ ] **Step 1: Write the failing tests**

`core/tests/test_show_files.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

#include <filesystem>
#include <fstream>

using namespace spectra;
namespace fs = std::filesystem;

namespace {
struct TempDir {
    fs::path dir;
    TempDir() {
        dir = fs::temp_directory_path() / ("spectra-test-" + new_id());
        fs::create_directories(dir);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

Show one_cue_show(const std::string& name = "s") {
    Show s;
    s.name = name;
    CueList l;
    l.id = "l1";
    l.cues.push_back(Cue::make("1", "audio"));
    s.lists.push_back(l);
    s.active_list_id = "l1";
    return s;
}
}  // namespace

TEST_CASE("save and load round-trip", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    REQUIRE(save_show(one_cue_show("demo"), p));
    auto r = load_show(p);
    REQUIRE(r.ok);
    REQUIRE(r.show.name == "demo");
    REQUIRE(r.show.lists[0].cues.size() == 1);
}

TEST_CASE("saving rotates the previous file to .bak", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    save_show(one_cue_show("first"), p);
    save_show(one_cue_show("second"), p);
    auto bak = load_show(fs::path(p.string() + ".bak"));
    REQUIRE(bak.ok);
    REQUIRE(bak.show.name == "first");
    REQUIRE(load_show(p).show.name == "second");
}

TEST_CASE("a leftover tmp file does not break the next save", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    std::ofstream(p.string() + ".tmp") << "{ crashed mid-write";
    REQUIRE(save_show(one_cue_show(), p));
    REQUIRE(load_show(p).ok);
}

TEST_CASE("corrupt or missing files load with an error, never throw", "[show_files]") {
    TempDir t;
    fs::path bad = t.dir / "bad.spectra";
    std::ofstream(bad) << "this is not json";
    LoadResult r;
    REQUIRE_NOTHROW(r = load_show(bad));
    REQUIRE_FALSE(r.ok);
    REQUIRE_NOTHROW(r = load_show(t.dir / "missing.spectra"));
    REQUIRE_FALSE(r.ok);
    REQUIRE_FALSE(r.error.empty());
}

TEST_CASE("autosave and recovery detection", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    save_show(one_cue_show(), p);
    REQUIRE_FALSE(has_newer_autosave(p));

    REQUIRE(autosave_show(one_cue_show("newer"), p));
    fs::last_write_time(autosave_path(p),
                        fs::last_write_time(p) + std::chrono::seconds(2));
    REQUIRE(has_newer_autosave(p));
    REQUIRE(load_show(autosave_path(p)).show.name == "newer");

    // a successful save clears the autosave
    save_show(one_cue_show(), p);
    REQUIRE_FALSE(fs::exists(autosave_path(p)));
    REQUIRE_FALSE(has_newer_autosave(p));
}

TEST_CASE("media inside the show folder is stored relative and resolved on load", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    fs::create_directories(t.dir / "media");
    std::ofstream(t.dir / "media" / "intro.wav") << "x";

    Show s = one_cue_show();
    s.lists[0].cues[0].target = (t.dir / "media" / "intro.wav").string();
    save_show(s, p);

    // Inspect the stored json directly: the target must be relative.
    auto stored = nlohmann::json::parse(std::ifstream(p));
    REQUIRE(stored["lists"][0]["cues"][0]["target"].get<std::string>() == "media/intro.wav");

    auto r = load_show(p);
    REQUIRE(r.ok);
    REQUIRE(fs::path(r.show.lists[0].cues[0].target).is_absolute());
    REQUIRE(fs::exists(r.show.lists[0].cues[0].target));
}

TEST_CASE("targets that are cue ids are never touched by path logic", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    Show s = one_cue_show();
    Cue fadeCue = Cue::make("2", "fade");
    fadeCue.target = s.lists[0].cues[0].id;
    s.lists[0].cues.push_back(fadeCue);
    save_show(s, p);
    auto r = load_show(p);
    REQUIRE(r.show.lists[0].cues[1].target == s.lists[0].cues[0].id);
}
```

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `save_show`/`load_show` missing.

- [ ] **Step 3: Implement**

`core/include/spectra/show_io.h` — add (`#include <filesystem>`):

```cpp
struct LoadResult {
    bool ok{false};
    Show show;
    std::string error;
};

// Atomic: tmp + rename, previous file rotated to .bak, autosave cleared.
bool save_show(const Show& show, const std::filesystem::path& path);
LoadResult load_show(const std::filesystem::path& path);

std::filesystem::path autosave_path(const std::filesystem::path& show_path);
bool autosave_show(const Show& show, const std::filesystem::path& show_path);
bool has_newer_autosave(const std::filesystem::path& show_path);
```

`core/src/show_io.cpp` — add (`#include <filesystem>`, `#include <fstream>`; `namespace fs = std::filesystem;` inside namespace spectra):

```cpp
namespace {

bool is_path_like(const std::string& target) {
    // Cue ids ("cue-42") never contain separators or drive colons.
    return target.find('/') != std::string::npos ||
           target.find('\\') != std::string::npos ||
           target.find(':') != std::string::npos;
}

void relativize_media(std::vector<Cue>& cues, const fs::path& dir) {
    for (Cue& c : cues) {
        if (is_path_like(c.target)) {
            fs::path t(c.target);
            std::error_code ec;
            if (t.is_absolute()) {
                fs::path rel = fs::relative(t, dir, ec);
                if (!ec && !rel.empty() && rel.native()[0] != '.')
                    c.target = rel.generic_string();
            }
        }
        relativize_media(c.children, dir);
    }
}

void resolve_media(std::vector<Cue>& cues, const fs::path& dir) {
    for (Cue& c : cues) {
        if (is_path_like(c.target)) {
            fs::path t(c.target);
            std::error_code ec;
            if (t.is_relative() && fs::exists(dir / t, ec))
                c.target = (dir / t).lexically_normal().string();
        }
        resolve_media(c.children, dir);
    }
}

bool write_atomic(const nlohmann::json& j, const fs::path& path) {
    fs::path tmp(path.string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << j.dump(2);
        if (!out.good()) return false;
    }
    std::error_code ec;
    if (fs::exists(path, ec)) {
        fs::copy_file(path, fs::path(path.string() + ".bak"),
                      fs::copy_options::overwrite_existing, ec);
        // A failed backup must not block the save.
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

}  // namespace

bool save_show(const Show& show, const fs::path& path) {
    Show copy = show;
    for (auto& l : copy.lists) relativize_media(l.cues, path.parent_path());
    if (!write_atomic(show_to_json(copy), path)) return false;
    std::error_code ec;
    fs::remove(autosave_path(path), ec);  // saved state supersedes the autosave
    return true;
}

LoadResult load_show(const fs::path& path) {
    LoadResult result;
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        result.error = "file not found: " + path.string();
        return result;
    }
    nlohmann::json j = nlohmann::json::parse(std::ifstream(path), nullptr,
                                             /*allow_exceptions=*/false);
    if (j.is_discarded()) {
        result.error = "invalid json: " + path.string();
        return result;
    }
    ShowParseResult parsed = show_from_json(std::move(j));
    if (!parsed.ok) {
        result.error = parsed.error;
        return result;
    }
    result.show = std::move(parsed.show);
    for (auto& l : result.show.lists) resolve_media(l.cues, path.parent_path());
    result.ok = true;
    return result;
}

fs::path autosave_path(const fs::path& show_path) {
    return fs::path(show_path.string() + ".autosave");
}

bool autosave_show(const Show& show, const fs::path& show_path) {
    Show copy = show;
    for (auto& l : copy.lists) relativize_media(l.cues, show_path.parent_path());
    fs::path ap = autosave_path(show_path);
    fs::path tmp(ap.string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << show_to_json(copy).dump(2);
        if (!out.good()) return false;
    }
    std::error_code ec;
    fs::rename(tmp, ap, ec);
    return !ec;
}

bool has_newer_autosave(const fs::path& show_path) {
    std::error_code ec;
    fs::path ap = autosave_path(show_path);
    if (!fs::exists(ap, ec)) return false;
    if (!fs::exists(show_path, ec)) return true;
    return fs::last_write_time(ap, ec) > fs::last_write_time(show_path, ec);
}
```

Note on `relativize_media`: the `rel.native()[0] != '.'` check rejects `..`-prefixed results — only files truly inside the show folder are stored relative (spec §3: "relativa al show file cuando el archivo está en su carpeta").

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "[show_files]"
```

Expected: `All tests passed`.

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/show_io.h core/src/show_io.cpp core/tests/test_show_files.cpp core/CMakeLists.txt
git commit -m "feat(core): atomic save, autosave, backup rotation and crash recovery"
```

---

### Task 18: Engine thread — single command queue

**Files:**
- Create: `core/include/spectra/engine_thread.h`
- Create: `core/src/engine_thread.cpp`
- Create: `core/tests/test_engine_thread.cpp`

**Interfaces:**
- Consumes: `Engine`, `SteadyClock` (task 3)
- Produces (this is what the OBS plugin instantiates in plan 2; the bridge posts every UI command through it — one input queue, no races, spec §5):
  - `spectra::EngineThread`: `EngineThread(CueTypeRegistry&, EventBus&)` (owns a `SteadyClock` and the `Engine`, starts its thread), `~EngineThread()` (stops and joins), `void post(std::function<void(Engine&)> cmd)` (commands run on the engine thread, FIFO), `void stop()`
  - The loop: drain pending commands, `engine.tick()`, wait up to 5 ms on a condition variable (a `post` wakes it immediately)
  - EventBus listeners run on the engine thread — subscribers (the bridge) must hand off to their own thread; document this in the header

- [ ] **Step 1: Write the failing tests**

`core/tests/test_engine_thread.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine_thread.h>

#include <chrono>
#include <future>
#include <thread>

#include "fake_cue_type.h"

using namespace spectra;
using namespace std::chrono_literals;

TEST_CASE("commands run FIFO on the engine thread", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    EngineThread et(registry, bus);

    std::vector<int> order;
    std::promise<void> done;
    for (int i = 0; i < 5; ++i)
        et.post([&order, i](Engine&) { order.push_back(i); });
    et.post([&done](Engine&) { done.set_value(); });
    REQUIRE(done.get_future().wait_for(2s) == std::future_status::ready);
    REQUIRE(order == std::vector<int>{0, 1, 2, 3, 4});
}

TEST_CASE("timed sequencing works with the real clock", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    EngineThread et(registry, bus);

    std::promise<void> chained;
    std::string b_id;
    et.post([&](Engine& e) {
        Cue a = Cue::make("1", "fake");
        a.post_wait = Ms{30};
        a.next_action = NextAction::trigger_after_postwait;
        Cue b = Cue::make("2", "fake");
        b_id = b.id;
        auto* list = e.show().active_list();
        list->cues.push_back(a);
        list->cues.push_back(b);
        e.trigger(a.id);
    });
    bus.subscribe([&](const Event& ev) {
        if (ev.type == EventType::cue_started && ev.cue_id == b_id) chained.set_value();
    });
    REQUIRE(chained.get_future().wait_for(2s) == std::future_status::ready);
}

TEST_CASE("stop is idempotent and the destructor joins cleanly", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    auto et = std::make_unique<EngineThread>(registry, bus);
    et->stop();
    et->stop();
    REQUIRE_NOTHROW(et.reset());
}
```

Note: the subscription in the second test happens after `post`, but the 30 ms post-wait makes the race harmless; the promise is only needed once the chain fires.

- [ ] **Step 2: Run tests to verify they fail**

```powershell
cmake --build core/build --config Debug
```

Expected: FAIL to compile — `spectra/engine_thread.h` not found.

- [ ] **Step 3: Write the implementation**

`core/include/spectra/engine_thread.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

#include <spectra/engine.h>

namespace spectra {

// Runs the Engine on its own thread with the real clock. All access to
// the Engine goes through post(): one input queue, no races (spec §5).
// EventBus listeners fire on this thread — subscribers must hand off
// to their own thread and never block.
class EngineThread {
public:
    EngineThread(CueTypeRegistry& registry, EventBus& bus);
    ~EngineThread();

    void post(std::function<void(Engine&)> cmd);
    void stop();

private:
    void run();

    SteadyClock clock_;
    Engine engine_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void(Engine&)>> queue_;
    bool stopping_{false};
    std::thread thread_;
};

}  // namespace spectra
```

`core/src/engine_thread.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra/engine_thread.h>

namespace spectra {

EngineThread::EngineThread(CueTypeRegistry& registry, EventBus& bus)
    : engine_(clock_, registry, bus), thread_([this] { run(); }) {}

EngineThread::~EngineThread() { stop(); }

void EngineThread::post(std::function<void(Engine&)> cmd) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) return;
        queue_.push_back(std::move(cmd));
    }
    cv_.notify_one();
}

void EngineThread::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            // Already stopping; just make sure the thread is joined.
        }
        stopping_ = true;
    }
    cv_.notify_one();
    if (thread_.joinable()) thread_.join();
}

void EngineThread::run() {
    using namespace std::chrono_literals;
    for (;;) {
        std::deque<std::function<void(Engine&)>> batch;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, 5ms, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            batch.swap(queue_);
        }
        for (auto& cmd : batch) {
            try {
                cmd(engine_);
            } catch (...) {
                // A broken command must not take down the engine (spec §5).
            }
        }
        engine_.tick();
    }
}

}  // namespace spectra
```

- [ ] **Step 4: Run all tests**

```powershell
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: `All tests passed` (full suite, all 18 tasks).

- [ ] **Step 5: Commit**

```powershell
git add core/include/spectra/engine_thread.h core/src/engine_thread.cpp core/tests/test_engine_thread.cpp core/CMakeLists.txt
git commit -m "feat(core): engine thread with single command queue"
```

---

## Out of Scope (later plans)

- Plan 2: OBS host plugin, media cue-types (audio/video/image), output-channel pool, z-order, app settings persisted in the OBS config dir; the **periodic autosave timer** (the core provides `autosave_show`, the host schedules it with the interval from app settings) and the shutdown hook (stop-all + autosave when OBS closes, spec §5)
- Plan 3: bridge (HTTP + event stream + session token) and web UI (list, timeline editor, inspector, cart, transport)
- Plan 4: external control (hotkey/MIDI/OSC triggers, integration cue-types)







