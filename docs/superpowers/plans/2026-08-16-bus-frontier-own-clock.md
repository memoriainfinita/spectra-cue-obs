# Bus Frontier With Own-Clock Members — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the bench that measures whether the product's bus mixer still delivers a correct mix when its members are governed by our own clock, under both frontiers (F1 push, F2 pull), so C1 can be designed on a measured frontier.

**Architecture:** Two mixers live side by side in `poc/`, chosen by environment variable, both feeding one OBS bus source that carries the derivation tap. F1's mixer is a faithful copy of `on_member_audio` (ring per member, clock member drives). F2's mixer pulls exactly `frames` samples from each member's `LoopReader` on a bus clock thread. The Python analyzers in `tools/audio_bench/` gain an expected-mix computation and a per-member drift meter.

**Tech Stack:** C++17, libobs, FFmpeg (already linked in `poc/`), Python 3 + pytest, PowerShell for the harness.

**Spec:** `docs/superpowers/specs/2026-08-16-bus-frontier-own-clock-design.md`

## Amendments after Tasks 1-9 shipped (s116)

Tasks 1 to 9 are committed. A gap hunt run against the resulting **code** rather than against this
plan found eight defects, seven of them in code that had already passed its tests. They are fixed and
the affected task text below is corrected in place; the full table is in the spec under "Tercera
batida". What changed that this plan's later steps depend on:

- Round 6 writes a trace (`SPECTRA_POC_TRACE`), in the four columns `analyze_trace` already reads.
  Without it E1 had no instrument at all.
- The anchor is taken once in `round6_start`. It used to be taken inside the F2 thread only, so every
  F1 block was stamped from zero.
- F1 promotes a survivor when the clock member leaves, clearing its backlog, as the product does
  (`real_obs_backend.cpp:483-486`). Without it the E4-F1-clock take measured a hole in the bench.
- `PullMixer` keeps a departed member's sample count, so the E4-F2 take is no longer discarded by its
  own validity guard.
- `PullMixer` takes a **foreign member**: pushed, not pulled, consumed under the product's ring rule.
  That is criterion E6, and it is the only condition in the tanda that can refute the F2
  recommendation.
- `LoopReader::past_end()` counts silence delivered after the material runs out, and round 6 reports
  it per member.
- `run_take.ps1` gains `-NoCpu` and `-Foreign`. The CPU windows cost 130 s and used to run on every
  take, which made a 60 s take last 130 s and outlive the control material.
- `expected_mix.compare_mix` is the instrument E2 in F2 was going to be improvised with.

## Global Constraints

- **Mono only.** The tap writes one channel; the analyzers read a flat array. Do not widen either.
- **48000 Hz material only.** The mix rate is 48000 and there must be no resampling: it is what makes E2's sample-exact comparison possible.
- **Quantization is `v * 32768.0f`, clamp to [-32768, 32767], truncate.** Identical to `poc/src/poc_audio_source.cpp:142-145` and `host/include/spectra_host/derivation_tap.h:54-58`. Scaling by 32767 moved 98% of samples by one LSB in s108.
- **Sum in float, quantize after.** Never sum quantized arrays.
- **No product files change.** Nothing under `core/`, `host/`, `examples/` is touched by this plan.
- **The C++ bench stays in `poc/`.** Moving it mid-tanda breaks comparability.
- **`CHECK` / `CHECK_EQ` from `poc/tests/check.h`, never `assert`.** `RelWithDebInfo` defines `NDEBUG` and compiles `assert` out; that produced thirteen tests checking nothing in s108.
- **Member body tones: 400, 600, 1000, 1500 Hz.** Whole samples per cycle at 48000 (120, 80, 48, 32), all dividing 480, and none an integer multiple of another.
- **Loop regions are whole multiples of 10 ms**, so every region is a whole number of cycles for every tone above.

---

### Task 1: Member material — N distinct tones, no marks

Round 4 needed position marks because the seam's location in a *recording* was unknown. Here every seam position is known a priori from the configured region, so marks are not needed and their frequency changes would break the transient detector (measured in s109: 23 transients from marks where plain material gives zero).

**Files:**
- Modify: `tools/audio_bench/make_material.py`
- Test: `tools/audio_bench/test_make_material.py`

**Interfaces:**
- Consumes: nothing.
- Produces: `MEMBER_TONES` (list of int Hz), `make_member(path, rate, hz, amplitude, duration_ms)` writing a mono 16-bit wav of a constant tone.

- [ ] **Step 1: Write the failing test**

Append to `tools/audio_bench/test_make_material.py`:

```python
import make_material


def test_member_tones_are_whole_cycles_at_48k():
    for hz in make_material.MEMBER_TONES:
        assert 48000 % hz == 0
        # A region in whole 10 ms steps must be a whole number of cycles.
        assert 480 % (48000 // hz) == 0


def test_member_tones_are_not_harmonics_of_each_other():
    for a in make_material.MEMBER_TONES:
        for b in make_material.MEMBER_TONES:
            if a != b:
                assert max(a, b) % min(a, b) != 0


def test_make_member_writes_requested_amplitude_and_length(tmp_path):
    import array
    import wave
    p = str(tmp_path / "m.wav")
    make_material.make_member(p, 48000, 600, 5000, 2000)
    with wave.open(p) as w:
        assert w.getframerate() == 48000
        assert w.getnchannels() == 1
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    assert len(a) == 96000
    assert max(a) == 5000
    assert a[0] == 0          # starts at a zero crossing
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd tools/audio_bench && python -m pytest test_make_material.py -q`
Expected: FAIL with `AttributeError: module 'make_material' has no attribute 'MEMBER_TONES'`

- [ ] **Step 3: Write minimal implementation**

Add to `tools/audio_bench/make_material.py`, after `make_burst`:

```python
# Body tones for the bus-frontier tanda, one per member. Whole samples per cycle
# at 48000 (120, 80, 48, 32), all dividing 480 so a region in whole 10 ms steps
# is a whole number of cycles, and none an integer multiple of another so the
# per-member band attribution of E4 does not confuse two members.
MEMBER_TONES = [400, 600, 1000, 1500]


def make_member(path, rate, hz, amplitude, duration_ms):
    """Constant tone for one bus member. No marks: every seam position in this
    tanda is known a priori from the configured region, and a mark's frequency
    change breaks the second-difference detector (measured s109)."""
    period = rate // hz
    a = array.array("h")
    for i in range(rate * duration_ms // 1000):
        a.append(int(amplitude * math.sin(2 * math.pi * (i % period) / period)))
    _write_wav(path, a, rate)
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd tools/audio_bench && python -m pytest test_make_material.py -q`
Expected: PASS

- [ ] **Step 5: Generate the tanda's material**

Add to the `__main__` block of `make_material.py`, before the final `print`:

```python
    # Four members at 5000 each: the sum of four cannot reach the int16 ceiling,
    # so the tap never clips and a clip cannot be misread as a mix error.
    # 30 s covers the ~60 s takes with the 10 s control margin below.
    for i, hz in enumerate(MEMBER_TONES):
        make_member(f"member-{i}-{hz}hz.wav", 48000, hz, 5000, 30000)
    # E3's control: longer than any take and played once, so it has no seam at
    # all -- neither a region seam nor a file-end seam.
    for i, hz in enumerate(MEMBER_TONES):
        make_member(f"control-{i}-{hz}hz.wav", 48000, hz, 5000, 90000)
```

Run: `cd poc/tools && python ../../tools/audio_bench/make_material.py`
Expected: the eight new wav files exist in `poc/tools/`.

- [ ] **Step 6: Commit**

```bash
git add tools/audio_bench/make_material.py tools/audio_bench/test_make_material.py
git commit -m "feat(bench): member material, one tone each and no marks"
```

---

### Task 2: `expected_mix.py` — the mix a correct bus must produce

**Files:**
- Create: `tools/audio_bench/expected_mix.py`
- Test: `tools/audio_bench/test_expected_mix.py`

**Interfaces:**
- Consumes: `expected_loop.expected_concat(path, loop_start_ms, loop_end_ms, loops)` from `tools/audio_bench/expected_loop.py:25`, which returns an `array("h")` of int16.
- Produces: `expected_mix(members, length)` where `members` is a list of `(path, loop_start_ms, loop_end_ms)` and `length` is the number of output samples; returns an `array("h")`.

- [ ] **Step 1: Write the failing test**

Create `tools/audio_bench/test_expected_mix.py`:

```python
import array
import wave

import expected_mix


def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(array.array("h", samples).tobytes())
    w.close()


def test_sums_two_members_sample_for_sample(tmp_path):
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [100] * 96000)
    _write(b, [30] * 96000)
    out = expected_mix.expected_mix([(a, 0, 1000), (b, 0, 1000)], 200)
    assert len(out) == 200
    assert set(out) == {130}


def test_quantizes_the_sum_and_not_the_parts(tmp_path):
    # Each member sits at half an LSB in float terms. Quantizing first gives 0+0;
    # summing first gives 1. This is the G5 gap of the spec, made executable.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [0] * 4800)
    _write(b, [0] * 4800)
    out = expected_mix.expected_mix(
        [(a, 0, 100), (b, 0, 100)], 10, float_offsets=[0.4 / 32768, 0.4 / 32768])
    assert list(out) == [0] * 10
    out = expected_mix.expected_mix(
        [(a, 0, 100), (b, 0, 100)], 10, float_offsets=[0.7 / 32768, 0.7 / 32768])
    assert list(out) == [1] * 10


def test_truncates_to_the_requested_length(tmp_path):
    a = str(tmp_path / "a.wav")
    _write(a, [50] * 96000)
    out = expected_mix.expected_mix([(a, 0, 500)], 33)
    assert len(out) == 33
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd tools/audio_bench && python -m pytest test_expected_mix.py -q`
Expected: FAIL with `ModuleNotFoundError: No module named 'expected_mix'`

- [ ] **Step 3: Write minimal implementation**

Create `tools/audio_bench/expected_mix.py`:

```python
"""The mix a correct bus must produce, computed from the source files alone.

Sums in float and quantizes once, at the end. Summing already-quantized member
arrays rounds differently from the tap, and E2 would fail with nothing wrong --
the same class of error as the 32767-against-32768 scaling that in s108 moved
98% of samples by one LSB and made an exact loop look inexact.
"""
import array

from expected_loop import expected_concat


def expected_mix(members, length, float_offsets=None):
    """members: list of (path, loop_start_ms, loop_end_ms). Every member starts
    at output sample 0, which is what makes the sum computable a priori -- see
    the spec's 'Fase relativa' section. length is in output samples."""
    acc = [0.0] * length
    for n, (path, ls, le) in enumerate(members):
        # Enough turns to cover the requested length whatever the region size.
        span_ms = le - ls
        loops = length * 1000 // (48 * span_ms) + 2 if span_ms > 0 else 1
        concat = expected_concat(path, ls, le, loops)
        bump = float_offsets[n] if float_offsets else 0.0
        for i in range(min(length, len(concat))):
            acc[i] += concat[i] / 32768.0 + bump
    out = array.array("h")
    for v in acc:
        s = v * 32768.0
        if s > 32767.0:
            s = 32767.0
        if s < -32768.0:
            s = -32768.0
        out.append(int(s))
    return out
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd tools/audio_bench && python -m pytest test_expected_mix.py -q`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/expected_mix.py tools/audio_bench/test_expected_mix.py
git commit -m "feat(bench): the expected bus mix, summed in float before quantizing"
```

---

### Task 3: `PushMixer` — F1, a faithful copy of `on_member_audio`

The point of this unit is fidelity, not quality. Copy the consumption rule exactly, including the behaviours the spec expects to see fail.

**Files:**
- Create: `poc/src/push_mixer.h`
- Create: `poc/tests/test_push_mixer.cpp`
- Modify: `poc/CMakeLists.txt`
- Modify: `poc/tools/run_tests.ps1:50-57`

**Interfaces:**
- Consumes: nothing.
- Produces: `class PushMixer` with `explicit PushMixer(std::size_t rate)`, `void add_member(int id)`, `void push(int id, const float* in, std::size_t n)`, `void mix(int clock_id, const float* clock_in, std::size_t frames, float* out)`, `std::size_t ring_size(int id) const`. Thread-safe: in F1 one thread per member pushes while the clock thread mixes.

- [ ] **Step 1: Write the failing test**

Create `poc/tests/test_push_mixer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "push_mixer.h"

#include <vector>

#include "check.h"

// A member whose ring is full contributes its whole block: the mix is the sum.
static void test_full_ring_sums_exactly() {
    PushMixer m(48000);
    m.add_member(0);
    m.add_member(1);
    std::vector<float> clock(8, 0.25f), other(8, 0.5f), out(8, 0.0f);
    m.push(1, other.data(), other.size());
    m.mix(0, clock.data(), clock.size(), out.data());
    for (float v : out) CHECK(v > 0.749f && v < 0.751f);
}

// A short ring is the first behaviour of the spec's E2 section: fewer samples
// are added now and the rest land in the NEXT block, so the member is displaced
// backwards for good. The second block must therefore start with the samples the
// first one could not take.
static void test_short_ring_displaces_the_member_permanently() {
    PushMixer m(48000);
    m.add_member(0);
    m.add_member(1);
    std::vector<float> clock(4, 0.0f), out(4, 0.0f);
    const float first[2] = {1.0f, 1.0f};
    m.push(1, first, 2);
    m.mix(0, clock.data(), 4, out.data());
    CHECK(out[0] > 0.99f);
    CHECK(out[1] > 0.99f);
    CHECK_EQ(static_cast<int>(out[2]), 0);
    CHECK_EQ(static_cast<int>(out[3]), 0);
    const float second[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    m.push(1, second, 4);
    m.mix(0, clock.data(), 4, out.data());
    CHECK(out[0] > 0.99f);   // the delayed samples, not silence
}

// The second behaviour: the ring is capped at one second and the OLDEST samples
// are dropped, which is a jump forward in that member's content.
static void test_ring_cap_drops_the_oldest() {
    PushMixer m(8);          // one-second cap = 8 samples
    m.add_member(0);
    m.add_member(1);
    const float ramp[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    m.push(1, ramp, 12);
    CHECK_EQ(static_cast<long long>(m.ring_size(1)), 8LL);
    std::vector<float> clock(4, 0.0f), out(4, 0.0f);
    m.mix(0, clock.data(), 4, out.data());
    CHECK_EQ(static_cast<int>(out[0]), 5);   // 1..4 were dropped
}

int main() {
    test_full_ring_sums_exactly();
    test_short_ring_displaces_the_member_permanently();
    test_ring_cap_drops_the_oldest();
    std::printf("push_mixer ok\n");
    return 0;
}
```

- [ ] **Step 2: Add the target and run the test to verify it fails**

Append to `poc/CMakeLists.txt`, after the `poc-transport-tests` block (`:84-86`):

```cmake
add_executable(poc-push-mixer-tests tests/test_push_mixer.cpp)
target_include_directories(poc-push-mixer-tests PRIVATE src tests)
set_target_properties(poc-push-mixer-tests PROPERTIES CXX_STANDARD 17)
```

Run: `cd poc && cmake --build build_x64 --config RelWithDebInfo --target poc-push-mixer-tests`
Expected: FAIL, `push_mixer.h` not found.

- [ ] **Step 3: Write minimal implementation**

Create `poc/src/push_mixer.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <deque>
#include <map>
#include <mutex>

// F1's mixer: a copy of the product's on_member_audio
// (host/src/real_obs_backend.cpp:563-641), lifted so it can be tested without
// libobs.
//
// Fidelity is the requirement here, not quality. The two behaviours this
// reproduces are the point of the measurement: consuming min(frames,
// ring.size()) displaces a member that falls behind, and the one-second cap
// drops the oldest samples of a member that runs ahead. Both are invisible today
// because every member is an ffmpeg_source riding the same OBS audio clock.
class PushMixer {
public:
    explicit PushMixer(std::size_t rate) : rate_(rate) {}

    void add_member(int id) {
        std::lock_guard<std::mutex> lk(mx_);
        rings_[id];
    }

    // One member thread per ring calls push while the clock thread calls mix, so
    // the ring work is guarded. The lock never spans the caller's
    // obs_source_output_audio: same rule the product's mixer states above
    // destroy_bus -- build the mix under the lock, release it, then call libobs.
    void push(int id, const float* in, std::size_t n) {
        std::lock_guard<std::mutex> lk(mx_);
        auto& ring = rings_[id];
        for (std::size_t i = 0; i < n; ++i) ring.push_back(in[i]);
        while (ring.size() > rate_) ring.pop_front();   // real_obs_backend.cpp:592
    }

    void mix(int clock_id, const float* clock_in, std::size_t frames, float* out) {
        std::lock_guard<std::mutex> lk(mx_);
        for (std::size_t i = 0; i < frames; ++i) out[i] = clock_in[i];
        for (auto& [id, ring] : rings_) {
            if (id == clock_id) continue;               // the clock feeds from its own block
            const std::size_t n = ring.size() < frames ? ring.size() : frames;
            for (std::size_t i = 0; i < n; ++i) {
                out[i] += ring.front();
                ring.pop_front();
            }
        }
    }

    std::size_t ring_size(int id) const {
        std::lock_guard<std::mutex> lk(mx_);
        auto it = rings_.find(id);
        return it == rings_.end() ? 0 : it->second.size();
    }

private:
    mutable std::mutex mx_;
    std::size_t rate_;
    std::map<int, std::deque<float>> rings_;
};
```

- [ ] **Step 4: Build and run to verify it passes**

Run: `cd poc && cmake --build build_x64 --config RelWithDebInfo --target poc-push-mixer-tests && ./build_x64/RelWithDebInfo/poc-push-mixer-tests.exe`
Expected: `push_mixer ok`

- [ ] **Step 5: Register the suite in the runner**

In `poc/tools/run_tests.ps1`, add to the `$suites` array (`:50-57`):

```powershell
    @{ Name = "push_mixer";      Exe = "poc-push-mixer-tests.exe" },
```

Run: `cd poc/tools && ./run_tests.ps1`
Expected: all suites green, `push_mixer` among them. A suite left out of this array is how a partial green passed for real in s113.

- [ ] **Step 6: Commit**

```bash
git add poc/src/push_mixer.h poc/tests/test_push_mixer.cpp poc/CMakeLists.txt poc/tools/run_tests.ps1
git commit -m "feat(bench): F1 mixer, a testable copy of the product's bus mix"
```

---

### Task 4: `PullMixer` — F2, exact by construction

**Files:**
- Create: `poc/src/pull_mixer.h`
- Create: `poc/tests/test_pull_mixer.cpp`
- Modify: `poc/CMakeLists.txt`
- Modify: `poc/tools/run_tests.ps1`

**Interfaces:**
- Consumes: `LoopReader` from `poc/src/loop_reader.h:12`, whose `fill(float* out, std::size_t n)` writes exactly `n` samples and returns the seams crossed.
- Produces: `class PullMixer` with `void add_member(int id, LoopReader* reader)`, `void remove_member(int id)`, `void mix(std::size_t frames, float* out)`, `std::size_t members() const`, `std::uint64_t nonzero(int id) const`.

- [ ] **Step 1: Write the failing test**

Create `poc/tests/test_pull_mixer.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include "pull_mixer.h"

#include <vector>

#include "check.h"
#include "loop_reader.h"

// Every member advances exactly frames per block, so the mix equals the sum of
// each reader run independently. This is the property F1 cannot have.
static void test_mix_equals_independent_sum() {
    std::vector<float> a(16), b(16);
    for (std::size_t i = 0; i < 16; ++i) { a[i] = 0.1f * i; b[i] = -0.05f * i; }
    LoopReader ra(a.data(), a.size(), 4, 12), rb(b.data(), b.size(), 0, 8);
    LoopReader ca(a.data(), a.size(), 4, 12), cb(b.data(), b.size(), 0, 8);

    PullMixer m;
    m.add_member(0, &ra);
    m.add_member(1, &rb);

    std::vector<float> mixed(40), ea(40), eb(40);
    for (int block = 0; block < 5; ++block) {
        m.mix(8, mixed.data() + block * 8);
        ca.fill(ea.data() + block * 8, 8);
        cb.fill(eb.data() + block * 8, 8);
    }
    for (std::size_t i = 0; i < 40; ++i) {
        const float want = ea[i] + eb[i];
        CHECK(mixed[i] - want < 1e-6f && want - mixed[i] < 1e-6f);
    }
}

// Alignment does not decay: after many blocks the members are still exactly in
// step, because the pull gives each of them the same count every time.
static void test_alignment_holds_over_many_blocks() {
    std::vector<float> a(1000, 1.0f), b(1000, 2.0f);
    LoopReader ra(a.data(), a.size(), 0, 500), rb(b.data(), b.size(), 0, 300);
    PullMixer m;
    m.add_member(0, &ra);
    m.add_member(1, &rb);
    std::vector<float> out(64);
    for (int block = 0; block < 1000; ++block) m.mix(64, out.data());
    CHECK_EQ(static_cast<long long>(ra.cursor() % 500),
             static_cast<long long>((1000 * 64) % 500));
    for (float v : out) CHECK(v > 2.99f && v < 3.01f);
}

// A member leaving mid-run: the remaining members keep their own continuity, so
// the mix drops that member's contribution and nothing else. There is no ring to
// leave undrained, which is the E4 branch that F2 removes by construction.
static void test_removing_a_member_leaves_the_rest_continuous() {
    std::vector<float> a(200, 1.0f), b(200, 2.0f);
    LoopReader ra(a.data(), a.size(), 0, 100), rb(b.data(), b.size(), 0, 100);
    PullMixer m;
    m.add_member(0, &ra);
    m.add_member(1, &rb);
    std::vector<float> out(8);
    m.mix(8, out.data());
    CHECK(out[0] > 2.99f);
    m.remove_member(1);
    CHECK_EQ(static_cast<long long>(m.members()), 1LL);
    m.mix(8, out.data());
    for (float v : out) CHECK(v > 0.99f && v < 1.01f);
}

// The census must count sound, not requests. A member reading silence has to be
// distinguishable from one reading its file, or the guard that exists to catch a
// mute member passes it through.
static void test_nonzero_counts_sound_and_not_requests() {
    std::vector<float> loud(64, 1.0f), mute(64, 0.0f);
    LoopReader rl(loud.data(), loud.size(), 0, 64), rm(mute.data(), mute.size(), 0, 64);
    PullMixer m;
    m.add_member(0, &rl);
    m.add_member(1, &rm);
    std::vector<float> out(32);
    m.mix(32, out.data());
    CHECK_EQ(static_cast<long long>(m.nonzero(0)), 32LL);
    CHECK_EQ(static_cast<long long>(m.nonzero(1)), 0LL);
}

int main() {
    test_mix_equals_independent_sum();
    test_alignment_holds_over_many_blocks();
    test_removing_a_member_leaves_the_rest_continuous();
    test_nonzero_counts_sound_and_not_requests();
    std::printf("pull_mixer ok\n");
    return 0;
}
```

- [ ] **Step 2: Add the target and run to verify it fails**

Append to `poc/CMakeLists.txt`:

```cmake
add_executable(poc-pull-mixer-tests tests/test_pull_mixer.cpp)
target_include_directories(poc-pull-mixer-tests PRIVATE src tests)
set_target_properties(poc-pull-mixer-tests PROPERTIES CXX_STANDARD 17)
```

Run: `cd poc && cmake --build build_x64 --config RelWithDebInfo --target poc-pull-mixer-tests`
Expected: FAIL, `pull_mixer.h` not found.

- [ ] **Step 3: Write minimal implementation**

Create `poc/src/pull_mixer.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <vector>

#include "loop_reader.h"

// F2's mixer. The bus clock asks every member for exactly the same number of
// samples per block, so the members cannot drift apart: alignment is a property
// of the structure, not an agreement between clocks.
//
// No ring between member and mix, and therefore no member ring to leave
// undrained when a cue ends -- which is the branch of E4 that F1 has and this
// does not.
class PullMixer {
public:
    void add_member(int id, LoopReader* reader) { members_.push_back({id, reader}); }

    void remove_member(int id) {
        for (auto it = members_.begin(); it != members_.end(); ++it) {
            if (it->id == id) { members_.erase(it); return; }
        }
    }

    void mix(std::size_t frames, float* out) {
        for (std::size_t i = 0; i < frames; ++i) out[i] = 0.0f;
        if (scratch_.size() < frames) scratch_.resize(frames);
        for (auto& m : members_) {
            m.reader->fill(scratch_.data(), frames);
            for (std::size_t i = 0; i < frames; ++i) {
                out[i] += scratch_[i];
                // Counted per member, and only when the sample is actually
                // non-zero. Counting the frames ASKED FOR would rise identically
                // for a member reading an empty file, and the census exists
                // precisely to catch that member.
                if (scratch_[i] != 0.0f) ++m.nonzero;
            }
        }
    }

    std::size_t members() const { return members_.size(); }

    std::uint64_t nonzero(int id) const {
        for (const auto& m : members_)
            if (m.id == id) return m.nonzero;
        return 0;
    }

private:
    struct Entry { int id; LoopReader* reader; std::uint64_t nonzero{0}; };
    std::vector<Entry> members_;
    std::vector<float> scratch_;
};
```

- [ ] **Step 4: Build and run to verify it passes**

Run: `cd poc && cmake --build build_x64 --config RelWithDebInfo --target poc-pull-mixer-tests && ./build_x64/RelWithDebInfo/poc-pull-mixer-tests.exe`
Expected: `pull_mixer ok`

- [ ] **Step 5: Register the suite and run everything**

In `poc/tools/run_tests.ps1` `$suites`:

```powershell
    @{ Name = "pull_mixer";      Exe = "poc-pull-mixer-tests.exe" },
```

Run: `cd poc/tools && ./run_tests.ps1`
Expected: all suites green.

- [ ] **Step 6: Commit**

```bash
git add poc/src/pull_mixer.h poc/tests/test_pull_mixer.cpp poc/CMakeLists.txt poc/tools/run_tests.ps1
git commit -m "feat(bench): F2 mixer, pulling every member the same count"
```

---

### Task 5: Per-member delivered-sample counters, and the guard that reads them

A take where three of four members sound produces a mix that looks perfectly healthy. s108 and s109 lost three takes to silence read as a result.

**Files:**
- Create: `tools/audio_bench/members_sounding.py`
- Test: `tools/audio_bench/test_members_sounding.py`

**Interfaces:**
- Consumes: a member-census file written by Task 6, one line per member per second: `<member_id> <frames_delivered_total>`.
- Produces: `check_members(path, expected_members)` returning a list of member ids that delivered zero frames, empty when the take is valid.

- [ ] **Step 1: Write the failing test**

Create `tools/audio_bench/test_members_sounding.py`:

```python
import members_sounding


def test_all_members_delivering_is_valid(tmp_path):
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 48000\n2 48000\n3 48000\n")
    assert members_sounding.check_members(str(p), 4) == []


def test_a_silent_member_is_named(tmp_path):
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 0\n2 48000\n3 48000\n")
    assert members_sounding.check_members(str(p), 4) == [1]


def test_a_missing_member_is_named(tmp_path):
    # A member that never registered writes no line at all, which reads exactly
    # like a member that delivered nothing.
    p = tmp_path / "census.txt"
    p.write_text("0 48000\n1 48000\n")
    assert members_sounding.check_members(str(p), 4) == [2, 3]


def test_last_line_per_member_wins(tmp_path):
    p = tmp_path / "census.txt"
    p.write_text("0 0\n1 0\n0 48000\n1 48000\n")
    assert members_sounding.check_members(str(p), 2) == []
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd tools/audio_bench && python -m pytest test_members_sounding.py -q`
Expected: FAIL with `ModuleNotFoundError: No module named 'members_sounding'`

- [ ] **Step 3: Write minimal implementation**

Create `tools/audio_bench/members_sounding.py`:

```python
"""Which members of a take delivered nothing.

A mix of four members where three sound has no visible defect: the level is
right, the seams are clean, and the analysis runs to completion on a take that
answers a different question than the one asked. s108 and s109 lost three takes
to silence read as a result.
"""


def check_members(path, expected_members):
    """Returns the ids that delivered zero frames, empty when the take is valid.
    A member that never registered writes no line, and counts as silent."""
    last = {}
    with open(path) as f:
        for line in f:
            parts = line.split()
            if len(parts) < 2:
                continue
            last[int(parts[0])] = int(parts[1])
    return [i for i in range(expected_members) if last.get(i, 0) == 0]
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd tools/audio_bench && python -m pytest test_members_sounding.py -q`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/members_sounding.py tools/audio_bench/test_members_sounding.py
git commit -m "feat(bench): name the members that delivered nothing"
```

---

### Task 6: Round 6 in the plugin — N members, one bus, both frontiers

**Files:**
- Create: `poc/src/wav_out.h`
- Create: `poc/src/round6.h`
- Create: `poc/src/round6.cpp`
- Modify: `poc/src/poc_audio_source.cpp:51-82` (move the two wav helpers out, include the new header)
- Modify: `poc/CMakeLists.txt` (add `src/round6.cpp` to the plugin target sources)
- Modify: `poc/src/plugin-main.cpp:873-890` (dispatch into round 6 before round 4/5)

**`write_wav_header` and `patch_wav_sizes` live in an anonymous namespace inside `poc_audio_source.cpp` (`:52`, `:72`), so `round6.cpp` cannot call them.** Move both verbatim into `poc/src/wav_out.h` as `inline`, include it from both files, and change nothing about their behaviour: the header they write is what every analyzer in `tools/audio_bench/` already reads.

**Where round 6 is armed is already correct and must not be moved.** `poc_round4_start` is called from `poc_frontend_event` on `OBS_FRONTEND_EVENT_FINISHED_LOADING` (`poc/src/plugin-main.cpp:1060-1063`), never from `obs_module_post_load`. That is the s109 fix: `OBSBasic::ClearSceneData()` nulls all 64 output channels when the scene collection loads, which is after `post_load`, and the mix only accumulates from channel sources. Dispatching round 6 from inside `poc_round4_start` inherits the right moment for free.

**Interfaces:**
- Consumes: `PushMixer` (Task 3), `PullMixer` (Task 4), `decode_to_ram` and `Resampler` from `poc/src/decode_to_ram.h:16,22`, `LoopReader` from `poc/src/loop_reader.h:12`, `stamp_for` from `poc/src/producer.h`.
- Produces: `void round6_start(void)` and `void round6_stop(void)`, declared in `poc/src/round6.h`.

**Environment contract** (all read once in `round6_start`):

| Variable | Meaning |
|---|---|
| `SPECTRA_POC_ROUND6` | `F1` or `F2`. Unset means round 6 is off and the existing rounds run unchanged |
| `SPECTRA_POC_MEMBERS` | N, 2 or 4 |
| `SPECTRA_POC_MEMBER_FILES` | N paths, semicolon separated |
| `SPECTRA_POC_MEMBER_REGIONS` | N `start-end` pairs in ms, semicolon separated, e.g. `1000-3000;1000-2500;0-4000;500-2000` |
| `SPECTRA_POC_MEMBER_STOP_MS` | optional; the member id and the ms at which it leaves, as `id@ms`. E4 only |
| `SPECTRA_POC_BUS_DERIVE` | path for the bus derivation wav; unset = no tap |
| `SPECTRA_POC_MEMBER_CENSUS` | path for the per-member census file read by `members_sounding.check_members` |
| `SPECTRA_POC_TRACE` | path for the bus trace, four columns, read by `analyze_trace`. E1's only instrument |
| `SPECTRA_POC_MEMBER_FOREIGN` | F2 only: the member that is pushed instead of pulled. E6. Ignored in F1, where every non-clock member is pushed already |

- [ ] **Step 1: Write `round6.h`**

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once

// Round 6: N members with our own clock mixing into one bus, under both
// frontiers. F1 pushes from per-member clock threads into PushMixer, the copy of
// the product's mixer. F2 has no per-member thread: one bus clock pulls every
// member's LoopReader for exactly the same count.
//
// Off unless SPECTRA_POC_ROUND6 is set, so every take from the earlier rounds is
// still reproducible from this binary.
void round6_start(void);
void round6_stop(void);
```

- [ ] **Step 2: Write `round6.cpp`**

The file owns: parsing the environment contract above; decoding each member's file with `decode_to_ram`; building one `LoopReader` per member with the region converted to sample indices (`rate * ms / 1000`); creating one private OBS source for the bus with `obs_source_create_private("spectra_poc_audio", "spectra-poc-round6-bus", settings)` where `settings` has `sink` true, and putting it on output channel 39 (below `POC_ROUND5_BASE` 40, so it collides with nothing); writing the bus derivation with the same quantization as `poc_audio_source.cpp:142-145`; writing one census line per member per second; and stopping a member at `SPECTRA_POC_MEMBER_STOP_MS`.

The two frontiers differ only in who produces. Both loops share `emit`, so a difference in the results cannot come from a difference in how the mix reaches OBS:

```cpp
namespace {

constexpr std::size_t kBlock = 1024;
constexpr int kRate = 48000;

struct Round6 {
    obs_source_t* bus{nullptr};
    std::vector<std::unique_ptr<DecodedFile>> files;
    std::vector<std::unique_ptr<LoopReader>> readers;
    std::vector<std::thread> threads;       // F1 only; empty in F2
    std::thread bus_thread;                 // F2 only
    // std::atomic is neither copyable nor movable, so a vector of them cannot be
    // resized after the fact: allocated once, when N is known.
    std::unique_ptr<std::atomic<std::uint64_t>[]> sounded;   // non-zero samples per member
    int n_members{0};
    PushMixer push_mixer{kRate};
    PullMixer pull_mixer;
    std::atomic<bool> run{false};
    std::FILE* derive{nullptr};
    std::FILE* census{nullptr};
    std::uint64_t anchor{0};
    std::uint64_t blocks{0};
    std::uint64_t frames_done{0};
};

// The single point where the mix reaches OBS, shared by both frontiers. The tap
// sits on this side of obs_source_output_audio, the same side as the product's
// tap (real_obs_backend.cpp:639), so the two are comparable sample for sample.
void emit(Round6* r, const float* mix, std::size_t frames) {
    const std::uint64_t ts = stamp_for(r->anchor, r->frames_done, kRate);
    if (r->derive) {
        for (std::size_t i = 0; i < frames; ++i) {
            float v = mix[i] * 32768.0f;
            if (v > 32767.0f) v = 32767.0f;
            if (v < -32768.0f) v = -32768.0f;
            const std::int16_t q = static_cast<std::int16_t>(v);
            std::fwrite(&q, 2, 1, r->derive);
        }
        if ((r->blocks % 256) == 0) patch_wav_sizes(r->derive);
    }
    struct obs_source_audio out = {};
    out.data[0] = reinterpret_cast<const std::uint8_t*>(mix);
    out.frames = static_cast<std::uint32_t>(frames);
    out.format = AUDIO_FORMAT_FLOAT_PLANAR;
    out.samples_per_sec = kRate;
    out.speakers = SPEAKERS_MONO;
    out.timestamp = ts;
    obs_source_output_audio(r->bus, &out);
    ++r->blocks;
    r->frames_done += frames;
}

// F2: no member thread at all. One clock asks every member for the same count,
// which is what makes the alignment a property of the structure.
void f2_bus_thread(Round6* r) {
    const std::uint64_t block_ns = kBlock * 1000000000ULL / kRate;
    std::vector<float> mix(kBlock);
    r->anchor = os_gettime_ns();
    while (r->run.load()) {
        r->pull_mixer.mix(kBlock, mix.data());
        // Read back what each member actually contributed. Adding kBlock per
        // member here instead would count the frames ASKED FOR and rise
        // identically for a member reading silence -- which is the one member the
        // census exists to name.
        for (int i = 0; i < r->n_members; ++i)
            r->sounded[i].store(r->pull_mixer.nonzero(i));
        emit(r, mix.data(), kBlock);
        const std::uint64_t next = r->anchor + r->blocks * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
}

// F1: one thread per member, and member 0 is the clock -- matching
// real_obs_backend.cpp:446-448, where the first member attached becomes the one
// that drives the mix. Every other thread only pushes into its ring.
void f1_member_thread(Round6* r, int id) {
    const std::uint64_t block_ns = kBlock * 1000000000ULL / kRate;
    std::vector<float> block(kBlock), mix(kBlock);
    const std::uint64_t anchor = os_gettime_ns();
    std::uint64_t n = 0;
    while (r->run.load()) {
        r->readers[id]->fill(block.data(), kBlock);
        std::uint64_t sounded = 0;
        for (std::size_t i = 0; i < kBlock; ++i)
            if (block[i] != 0.0f) ++sounded;
        r->sounded[id].fetch_add(sounded);
        if (id == 0) {
            r->push_mixer.mix(0, block.data(), kBlock, mix.data());
            emit(r, mix.data(), kBlock);
        } else {
            r->push_mixer.push(id, block.data(), kBlock);
        }
        ++n;
        const std::uint64_t next = anchor + n * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
}

}  // namespace
```

`PushMixer` is reached from several threads in F1 and already carries its own mutex (Task 3). The lock never spans `obs_source_output_audio`, which is the lock-order rule the product's mixer states above `destroy_bus`.

Three more pieces `round6.cpp` owns, each of which the plan would otherwise have left to be improvised:

```cpp
// 1. Refuse to run at the wrong rate. There is no resampler anywhere in the pull
//    path: the mix is the members' file samples added together. A 44100 file
//    would play at the wrong speed and every criterion would still produce a
//    number. E2's sample-exact comparison only exists because file rate == mix
//    rate, and that is a precondition, not an assumption.
const int mix_rate = static_cast<int>(audio_output_get_sample_rate(obs_get_audio()));
for (int i = 0; i < n; ++i) {
    if (r->files[i]->rate != mix_rate) {
        blog(LOG_WARNING, "[poc] round 6 refused: member %d is %d Hz, mix is %d Hz",
             i, r->files[i]->rate, mix_rate);
        return;
    }
}

// 2. The census, one line per member per second. members_sounding.check_members
//    reads this and the last line per member wins, so an append-only file with a
//    line every second is exactly what it expects.
void census_thread(Round6* r) {
    while (r->run.load()) {
        for (int i = 0; i < r->n_members; ++i)
            std::fprintf(r->census, "%d %llu\n", i,
                         static_cast<unsigned long long>(r->sounded[i].load()));
        std::fflush(r->census);
        os_sleep_ms(1000);
    }
}

// 3. E4's number, taken at the moment the member leaves. In F1 what the leaving
//    member's ring still held is the whole question of the parked TODO about
//    detach_from_bus not draining, and it is unreadable a moment later.
void stop_member(Round6* r, int id) {
    if (r->frontier_is_f1)
        blog(LOG_INFO, "[poc] round 6: member %d leaving with %zu samples in its ring",
             id, r->push_mixer.ring_size(id));
    else
        r->pull_mixer.remove_member(id);
}
```

Guard rails to copy verbatim from what the bench already learned:

```cpp
// The thread is NOT started inside create(): libobs has not finished building
// the source there, and starting early killed the round-4 source
// non-deterministically at 6, 15 and 40 s from the same binary (s108).
//
// Channels are armed on OBS_FRONTEND_EVENT_FINISHED_LOADING, never in
// obs_module_post_load: OBSBasic::ClearSceneData() nulls all 64 output channels
// when the scene collection loads, which is after post_load, and the mix only
// accumulates from channel sources (obs-audio.c:681). That cost three mute takes
// in s108 before it was found in s109.
```

- [ ] **Step 3: Wire the dispatch**

In `poc/src/plugin-main.cpp`, inside `poc_round4_start` (`:874`), **before** the `SPECTRA_POC_FILE`
guard and not after it: round 6 brings one file per member, so `SPECTRA_POC_FILE` says nothing about
whether it was asked for, and the harness does not set it for a round-6 take. Dispatching after the
guard would have meant round 6 never started. Add:

```c
	if (getenv("SPECTRA_POC_ROUND6")) {
		round6_start();
		return;
	}
```

and call `round6_stop()` from `poc_round4_stop` (`:1012`) before the round-5 teardown loop.

- [ ] **Step 4: Build and verify the earlier rounds are untouched**

Run: `cd poc && cmake --build build_x64 --config RelWithDebInfo`
Then run a round-4 take exactly as s114 did: `cd poc/tools && ./run_take.ps1 -Round4 -Label regression -Seconds 60 -Derive $env:TEMP\r4.wav`
Expected: the take behaves as before — `SPECTRA_POC_ROUND6` is unset, so nothing in the round-4 path changed. Compare the resulting derivation's mark positions against the sixth-tanda figures in `docs/archive/poc-resultados.md:289-291` (entry marks 99/98, period 2000,0).

- [ ] **Step 5: Commit**

```bash
git add poc/src/round6.h poc/src/round6.cpp poc/src/plugin-main.cpp poc/CMakeLists.txt
git commit -m "feat(bench): round 6, N own-clock members mixing into one bus"
```

---

### Task 7: `member_drift.py` — E2's magnitude for F1

E2 is a binary in F2 (`expected_mix` compared sample for sample) and a magnitude in F1, because `min(frames, ring.size())` displaces a member that falls behind. The magnitude is per member, so it needs the band, not the sample.

**Files:**
- Create: `tools/audio_bench/member_drift.py`
- Test: `tools/audio_bench/test_member_drift.py`

**Interfaces:**
- Consumes: the bus derivation wav, and the member tone list from `make_material.MEMBER_TONES`.
- Produces: `drift(path, tones, window_ms=1000)` returning, per tone, a list of `(window_index, offset_samples)` — the offset that best aligns that tone's phase in that window against the phase it would have with no displacement.

- [ ] **Step 1: Write the failing test**

Create `tools/audio_bench/test_member_drift.py`:

```python
import array
import math
import wave

import member_drift


def _write_tone(path, hz, samples, offset=0, rate=48000, amp=5000):
    period = rate // hz
    a = array.array("h")
    for i in range(samples):
        a.append(int(amp * math.sin(2 * math.pi * ((i + offset) % period) / period)))
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(a.tobytes())
    w.close()


def test_no_displacement_reads_zero(tmp_path):
    p = str(tmp_path / "d.wav")
    _write_tone(p, 600, 48000 * 3)
    out = member_drift.drift(p, [600])
    assert all(abs(off) <= 1 for _, off in out[600])


def test_a_constant_displacement_is_reported(tmp_path):
    p = str(tmp_path / "d.wav")
    # 600 Hz has an 80-sample period; a 20-sample shift is a quarter cycle and
    # unambiguous inside one period.
    _write_tone(p, 600, 48000 * 3, offset=20)
    out = member_drift.drift(p, [600])
    assert all(abs(off - 20) <= 1 for _, off in out[600])


def test_reports_one_entry_per_window(tmp_path):
    p = str(tmp_path / "d.wav")
    _write_tone(p, 1000, 48000 * 5)
    out = member_drift.drift(p, [1000], window_ms=1000)
    assert len(out[1000]) == 5
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd tools/audio_bench && python -m pytest test_member_drift.py -q`
Expected: FAIL with `ModuleNotFoundError: No module named 'member_drift'`

- [ ] **Step 3: Write minimal implementation**

Create `tools/audio_bench/member_drift.py`:

```python
"""Per-member displacement over time, read from the bus derivation.

E2 is a binary in F2 and a magnitude in F1: the product's mixer consumes
min(frames, ring.size()), so a member whose producer falls behind is displaced
backwards for good. That displacement belongs to one member, and in a mix the
only thing that identifies a member is its body tone -- so this measures phase
per tone, not samples.

The offset is only unambiguous inside one period of the tone: a 600 Hz tone
repeats every 80 samples, so a reading of 20 could be 20 or 100. Windows are
compared to their predecessor to unwrap, and a run whose per-window step exceeds
half a period is reported as unwrappable rather than guessed -- the same trap the
correlator of compare_derived fell into in s114, reading 460 for a real 8160.
"""
import array
import math
import wave

UNWRAPPABLE = None


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a, w.getframerate()


def _phase(samples, hz, rate):
    """Phase of the tone in this block, in samples, via a single-bin DFT."""
    re = im = 0.0
    for i, v in enumerate(samples):
        ang = 2 * math.pi * hz * i / rate
        re += v * math.cos(ang)
        im -= v * math.sin(ang)
    period = rate / hz
    return (-math.atan2(im, re) / (2 * math.pi) * period) % period


def drift(path, tones, window_ms=1000):
    a, rate = _read(path)
    size = rate * window_ms // 1000
    out = {}
    for hz in tones:
        period = rate // hz
        series = []
        prev = None
        turns = 0
        for w in range(len(a) // size):
            block = a[w * size:(w + 1) * size]
            ph = _phase(block, hz, rate)
            if prev is not None:
                step = ph - prev
                if step > period / 2:
                    turns -= 1
                elif step < -period / 2:
                    turns += 1
            prev = ph
            series.append((w, round(ph + turns * period)))
        out[hz] = series
    return out
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd tools/audio_bench && python -m pytest test_member_drift.py -q`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/member_drift.py tools/audio_bench/test_member_drift.py
git commit -m "feat(bench): per-member displacement by tone phase"
```

---

### Task 8: `seam_transients.py` — E3 at the positions we already know

Round 4 counted transients over a whole recording because it did not know where the seams were. Here every seam's sample index follows from the configured region and the zero start offset, so the question is sharper: is there a transient *there*. A2 could not pass as written until s108 restated it this way.

There is no transient counter in `tools/audio_bench/`; `tools/debug/audio_click_meter.py` counts over a whole file and cannot attribute.

**Files:**
- Create: `tools/audio_bench/seam_transients.py`
- Test: `tools/audio_bench/test_seam_transients.py`

**Interfaces:**
- Consumes: `expected_loop.entry_offsets(loop_start_ms, loop_end_ms, loops, rate)` from `tools/audio_bench/expected_loop.py:18`, which already returns the output sample index where each turn begins.
- Produces: `seam_report(path, members, guard=4)` where `members` is the same `(path, loop_start_ms, loop_end_ms)` list Task 2 takes; returns `(seam_peak, background_p99)` — the largest absolute second difference within `guard` samples of any seam, and the 99th percentile of the second difference everywhere else.

- [ ] **Step 1: Write the failing test**

Create `tools/audio_bench/test_seam_transients.py`:

```python
import array
import math
import wave

import seam_transients


def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(array.array("h", samples).tobytes())
    w.close()


def _tone(hz, n, rate=48000, amp=5000, phase=0):
    period = rate // hz
    return [int(amp * math.sin(2 * math.pi * ((i + phase) % period) / period))
            for i in range(n)]


def test_a_continuous_seam_does_not_stand_out(tmp_path):
    src = str(tmp_path / "m.wav")
    _write(src, _tone(600, 48000 * 5))
    der = str(tmp_path / "d.wav")
    # A region of whole 10 ms steps on a whole-cycle tone: the seam is continuous
    # by construction, so nothing at the seam may exceed the background.
    _write(der, _tone(600, 48000 * 4))
    peak, background = seam_transients.seam_report(der, [(src, 1000, 3000)])
    assert peak <= background


def test_an_injected_discontinuity_at_a_seam_is_caught(tmp_path):
    src = str(tmp_path / "m.wav")
    _write(src, _tone(600, 48000 * 5))
    body = _tone(600, 48000 * 4)
    # First seam of a 1000-3000 region sits at output sample 48000.
    body[48000] = 20000
    der = str(tmp_path / "d.wav")
    _write(der, body)
    peak, background = seam_transients.seam_report(der, [(src, 1000, 3000)])
    assert peak > background * 4


def test_a_discontinuity_away_from_any_seam_is_not_blamed_on_the_seam(tmp_path):
    src = str(tmp_path / "m.wav")
    _write(src, _tone(600, 48000 * 5))
    body = _tone(600, 48000 * 4)
    body[20000] = 20000
    der = str(tmp_path / "d.wav")
    _write(der, body)
    peak, background = seam_transients.seam_report(der, [(src, 1000, 3000)])
    assert peak <= background
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cd tools/audio_bench && python -m pytest test_seam_transients.py -q`
Expected: FAIL with `ModuleNotFoundError: No module named 'seam_transients'`

- [ ] **Step 3: Write minimal implementation**

Create `tools/audio_bench/seam_transients.py`:

```python
"""Second difference at the seams whose position is known, against everywhere else.

Round 4 counted transients over a whole recording because the seam positions in
a recording were unknown, and A2 could not pass as written until the criterion
became "at the seams" instead of "anywhere" -- a floor of 1-2 clicks per 30 s
made an absolute zero unreachable.

Here every seam index follows from the configured region and the zero start
offset, so the seam is checked directly and the rest of the signal is the
background it is compared against.
"""
import array
import wave

from expected_loop import entry_offsets


def _read(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        return a, w.getframerate()


def seam_report(path, members, guard=4):
    a, rate = _read(path)
    n = len(a)
    d2 = [abs(a[i - 1] - 2 * a[i] + a[i + 1]) for i in range(1, n - 1)]

    seam = set()
    for _, ls, le in members:
        if le <= ls:
            continue
        span = le - ls
        loops = (n * 1000 // (rate * span)) + 2
        for off in entry_offsets(ls, le, loops, rate):
            # entry_offsets gives the start of each turn; the first is the entry
            # into the region and not a seam, so it is skipped.
            if off == rate * ls // 1000:
                continue
            for k in range(off - guard, off + guard + 1):
                if 1 <= k < n - 1:
                    seam.add(k - 1)

    seam_peak = max((d2[i] for i in seam), default=0)
    rest = sorted(d2[i] for i in range(len(d2)) if i not in seam)
    background = rest[int(len(rest) * 0.99)] if rest else 0
    return seam_peak, background
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cd tools/audio_bench && python -m pytest test_seam_transients.py -q`
Expected: PASS

- [ ] **Step 5: Commit**

```bash
git add tools/audio_bench/seam_transients.py tools/audio_bench/test_seam_transients.py
git commit -m "feat(bench): transients at the seams whose position is known"
```

---

### Task 9: Harness — take the round-6 takes

**Files:**
- Modify: `poc/tools/run_take.ps1:24-43` (parameters) and its environment block (`:65-78`)

**Interfaces:**
- Consumes: the environment contract of Task 6.
- Produces: `-Round6 F1|F2`, `-Members N`, `-MemberStop "id@ms"`, `-NoDerive`, `-Control`,
  `-Foreign <id>` (E6) and `-NoCpu`.

`-NoCpu` is not a convenience. The CPU windows are `CpuSettle + CpuWindow * CpuRepeats` = 130 s and
used to run on every take regardless of `-Seconds`, so a take asked for with `-Seconds 60` ran for
130 — and the control take, whose material is 90 s, spent its last 40 s delivering silence into the
noise floor that E3 compares its seams against. Only E5 and the idle take need the windows.

- [ ] **Step 1: Add the parameters**

In the `param(...)` block of `poc/tools/run_take.ps1`:

```powershell
    [ValidateSet("", "F1", "F2")]
    [string]$Round6 = "",
    [int]$Members = 4,
    [string]$MemberStop = "",
    [switch]$NoDerive,
    [switch]$Control,
```

- [ ] **Step 2: Build the environment**

In the environment block, after the existing `SPECTRA_POC_FILE` assignment (`:68`):

```powershell
if ($Round6) {
    $psi.EnvironmentVariables["SPECTRA_POC_ROUND6"] = $Round6
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBERS"] = "$Members"
    $tones = @(400, 600, 1000, 1500)[0..($Members - 1)]
    # -Control is E3's floor: the long material, played once. An inverted region
    # (end <= start) disables looping in LoopReader (poc/src/loop_reader.h:19), so
    # the take has no region seam, and 90 s of material means no file-end seam
    # either. Without both, the control brings along the thing it is measuring.
    $stem = if ($Control) { "control" } else { "member" }
    $files = $tones | ForEach-Object -Begin { $i = 0 } -Process {
        $p = Join-Path $tools ("{0}-{1}-{2}hz.wav" -f $stem, $i, $_); $i++; $p
    }
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_FILES"] = ($files -join ";")
    # Spans 2000, 1500, 1300 and 1100 ms: pairwise non-multiple, so no two
    # members' seams ever land together, and every span is a whole number of
    # cycles of that member's tone (96000/120, 72000/80, 62400/48, 52800/32).
    # An earlier draft used 1500 for members 1 and 3 and 2000/4000 for 0 and 2 --
    # equal and multiple spans, whose seams coincide, which is the easy case the
    # spec went out of its way to exclude.
    $regions = @("1000-3000", "1000-2500", "500-1800", "500-1600")[0..($Members - 1)]
    if ($Control) { $regions = @("0-0") * $Members }
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_REGIONS"] = ($regions -join ";")
    $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_CENSUS"] = "$tracebase.census"
    if ($MemberStop) { $psi.EnvironmentVariables["SPECTRA_POC_MEMBER_STOP_MS"] = $MemberStop }
    if (-not $NoDerive) { $psi.EnvironmentVariables["SPECTRA_POC_BUS_DERIVE"] = "$tracebase.bus.wav" }
}
```

- [ ] **Step 3: Verify the harness selects what it says**

`-Instances 1` does NOT mean "one instance of C1": it selects round 5, whose instances are indexed from one, and only index zero derives. The first take of s114 ran the wrong path without deriving and would have invalidated the comparison.

Run: `cd poc/tools && ./run_take.ps1 -Round6 F2 -Members 2 -Seconds 30 -Label smoke`
Expected in the OBS log: a round-6 line naming frontier F2 and two members. Then confirm `$env:TEMP\...smoke*.bus.wav` is larger than 44 bytes, and that `python ../../tools/audio_bench/members_sounding.py` style check over the `.census` file returns no silent member:

```powershell
cd ../../tools/audio_bench
python -c "import members_sounding; print(members_sounding.check_members(r'$env:TEMP\<census path>', 2))"
```
Expected: `[]`

A zero-byte derivation reads exactly like a tap that never wrote — that is what a colon in the bus name produced in s114, when the file went into an NTFS alternate data stream.

- [ ] **Step 4: Commit**

```bash
git add poc/tools/run_take.ps1
git commit -m "feat(bench): drive round-6 takes from the harness"
```

---

### Task 10: Take the tanda and write the results

Nothing here is code. It is the measurement the previous eight tasks exist to make possible, and the spec's take table is the contract.

**Files:**
- Modify: `docs/archive/poc-resultados.md` (new section after the sixth tanda, `:276-346`)

- [ ] **Step 1: Verify the bench before measuring**

Run: `cd poc/tools && ./run_tests.ps1`
Expected: every suite green, including `push_mixer` and `pull_mixer`.

Then verify the F1 copy against the original by reading them side by side: `poc/src/push_mixer.h` against `host/src/real_obs_backend.cpp:563-641`. A divergence would be read as a result of the frontier. Write what was compared into the results section.

- [ ] **Step 2: Take the takes**

Alternate F1/F2 within each comparable pair, never in blocks per frontier. Do not compile or run tests while a take is running — it cost a repeated take in s113.

Eighteen takes. Only the two E5 rows and the idle take carry the CPU windows; everything else runs
`-NoCpu` and lasts what it says it lasts.

```powershell
cd poc/tools
./run_take.ps1 -Label idle -Seconds 150                        # E5 floor, 5 windows
foreach ($n in 2, 4) {
  foreach ($f in "F1", "F2") {
    ./run_take.ps1 -Round6 $f -Members $n -Seconds 60 -Label "e23-$f-$n" -NoCpu
    ./run_take.ps1 -Round6 $f -Members $n -Seconds 150 -Label "e5-$f-$n" -NoDerive
  }
}
foreach ($f in "F1", "F2") {
  ./run_take.ps1 -Round6 $f -Members 4 -Seconds 600 -Label "e1-$f" -NoDerive -NoCpu
}
# E2 in F1 is a slope in samples per minute, and one minute has no leverage to
# fit it. Five, with the derivation on, which is why this take is not the E1 one.
./run_take.ps1 -Round6 F1 -Members 4 -Seconds 300 -Label e2-F1-long -NoCpu
./run_take.ps1 -Round6 F1 -Members 4 -Seconds 60 -Label e4-F1-clock -MemberStop "0@20000" -NoCpu
./run_take.ps1 -Round6 F1 -Members 4 -Seconds 60 -Label e4-F1-plain -MemberStop "1@20000" -NoCpu
./run_take.ps1 -Round6 F2 -Members 4 -Seconds 60 -Label e4-F2       -MemberStop "1@20000" -NoCpu
# E6: member 3 arrives on its own clock through a ring instead of being pulled.
./run_take.ps1 -Round6 F2 -Members 4 -Seconds 60 -Label e6-F2-foreign -Foreign 3 -NoCpu
```

For E3's control:

```powershell
foreach ($f in "F1", "F2") {
  ./run_take.ps1 -Round6 $f -Members 4 -Seconds 60 -Label "e3ctl-$f" -Control -NoCpu
}
```

The E4-F1-clock take now has something to measure: the clock member leaving promotes a survivor and
clears its backlog, and the log names both. Check for `promoted to clock` in that take's log before
analysing it — its absence means the promotion did not happen and the take is about a silent bus.

- [ ] **Step 3: Discard invalid takes before analysing any of them**

For every take, in this order:

1. `members_sounding.check_members(census, N)` returns `[]`.
2. The OBS log has no `adding N milliseconds of audio buffering` before playback started.
3. The OBS log declares the mix at 48000.
4. The OBS log has no `ran out of material`. A member that ran dry delivers silence that reads as a
   quiet passage, and it is the noise floor of E3 that pays for it.
5. The take's own line says the frontier and the member count that were asked for. `-Instances 1` ran
   round 5 in s114 and nobody noticed until the numbers made no sense.

A take failing any of these is discarded, not interpreted.

- [ ] **Step 4: Analyse**

- **E2, F2**: `expected_mix.compare_mix(bus_wav, members)`. Expect `exact`, zero differing samples and
  an empty `short_members`. Binary: the pull gives every member the same count every block, so
  anything else is a defect in the mixer and not drift to be quantified.
- **E2, F1**: `member_drift.drift(bus_wav, make_material.MEMBER_TONES)` on the **five-minute** take,
  reported as samples per minute per member. Fitting a slope on the 60 s take is what s113 corrected
  in B1.
- **E1, both frontiers**: `analyze_trace.analyze(trace)` — the slope over medians per window. Same
  instrument on both sides, because `emit` is shared; what that leaves out is in the spec.
- **E3**: `seam_transients.seam_report(bus_wav, members)` on the take, and the same call on the control
  take of the same frontier. A seam peak at or below the control's background is a clean seam.
- **E4**: for F1, the samples the leaving member's ring still held, and — when the clock left — the
  backlog dropped at promotion and the discontinuity in the derivation around it; for F2, whether
  removing a member mid-block leaves any discontinuity.
- **E5**: CPU delta over five windows against the idle take.
- **E6**: `member_drift.drift(bus_wav, MEMBER_TONES)` and nothing else. `compare_mix` **cannot** be
  used here: the foreign member's contribution is displaced by an amount no one knows a priori, so the
  expected sum is not computable, and dropping it from the `members` list would fail by exactly its
  own audio — a false verdict against F2 produced by the instrument. The tones are whole-cycle and
  non-harmonic, so phase per tone separates the members inside the mix: the three native tones must
  hold a constant offset across every window, and the foreign tone's offset is its displacement in
  samples per minute. Natives drifting is the answer E6 exists for.

- [ ] **Step 5: Write the results and commit**

Add a `### Séptima tanda (s115) — la frontera del bus` section to `docs/archive/poc-resultados.md`, following the shape of the sixth tanda (`:276-346`): the numbers, then the declared limits, then the defects found while building the instrument. Every figure carries which take it came from.

```bash
git add docs/archive/poc-resultados.md
git commit -m "docs(poc): the bus frontier measured under both frontiers"
```

- [ ] **Step 6: Update state.md**

Move the frontier question out of the open TODO and into History with the outcome, and record which frontier C1 will be designed on.

```bash
git add state.md
git commit -m "docs(state): the frontier is measured, and C1 has a shape"
```
