# C1 Audio Engine Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Spectra decodes its own cue audio, mixes it on its own clock, and delivers it to OBS through a sink interface, replacing `ffmpeg_source` on the audio path.

**Architecture:** One global audio clock pulls each active cue voice once per 1024-frame block, applies per-sample gain and envelopes, and routes each block into every bus it sends to. Readers stream from disk through one shared prefetch thread, positioned by sample index. Video cues keep `ffmpeg_source` and enter the clock as pushed foreign members.

**Tech Stack:** C++17, Catch2 (amalgamated, in `core/third_party/catch2`), CMake 3.28, FFmpeg (avformat/avcodec/swresample from obs-deps), libobs, Node `--test` for UI modules.

**Spec:** `docs/superpowers/specs/2026-08-19-c1-audio-engine-design.md`

## Global Constraints

- Every new file starts with `// SPDX-License-Identifier: GPL-3.0`.
- Namespace: `spectra::host`. Time type: `spectra::Ms` (`std::chrono::milliseconds`).
- Block size is `1024` frames, matching `AUDIO_OUTPUT_FRAMES` (`libobs/media-io/audio-io.h:31`).
- Ring format is always mix format: mix rate, mix channels, `float` planar.
- The clock thread never allocates, never takes a mutex, never does I/O, and never calls into the engine or the UI.
- Mixing sums in `float` **without clipping**, matching today's mixer.
- `spectra-host-tests` uses an **explicit source list** — every new `.cpp` and every new `tests/test_*.cpp` must be added to `host/CMakeLists.txt` by hand. So does `spectra-obs`: a file missing from that list compiles nowhere and the plugin ships without it.
- **Run the whole suite, unfiltered, before every commit.** The per-task steps run a filter to keep the loop short, and a filter passes happily while the rest of the suite is on fire.
- **Record the case count at the end of Task 1** and compare against that from then on. The 518 cases and 2507 assertions in `docs/build-notes.md` are the s98 baseline and the suite has grown since; measuring against a stale number cannot detect a case that silently stopped being registered.
- Comments follow the project rule: true, sourced, and adding something the code does not already say. No product names.
- Build commands need CMake on PATH: prefix `C:\Program Files\CMake\bin`.
- A comma inside a Catch2 `TEST_CASE` name breaks the filter — avoid commas in test names.

## Build and test commands

```
cmake -S host -B host/build
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe
```

Filter one case: `./host/build/Debug/spectra-host-tests.exe "name of the case"`

Baseline measured in s119, before Task 1: host **2544 assertions in 529 test cases**. After Task 1:
**2553 assertions in 533 test cases**. That is the reference from here on; the s98 figure of 2507
in 518 was a floor, not a reference.

Each task must leave the suite green and the count higher.

## File Structure

| File | Responsibility |
|---|---|
| `host/include/spectra_host/sample_index.h` | The single ms ↔ sample-index conversion rule, with its rounding declared |
| `host/include/spectra_host/audio_source.h` | Interface: decoded, resampled blocks in mix format, positioned by exact index |
| `host/src/ffmpeg_audio_source.{h,cpp}` | `AudioSource` over FFmpeg: open, decode, resample, exact positioning, gapless skip |
| `host/include/spectra_host/audio_reader.h`, `host/src/audio_reader.cpp` | Ring, priming, resident mode, loop region, in/out, exhausted vs underrun |
| `host/include/spectra_host/cue_voice.h`, `host/src/cue_voice.cpp` | One playing cue: per-sample gain, fades, volume and pan envelopes, auto fade-out |
| `host/include/spectra_host/audio_routing.h`, `host/src/audio_routing.cpp` | Routing table with lock-free publication, send dedup |
| `host/include/spectra_host/bus_sink.h` | Sink interface for one bus |
| `host/include/spectra_host/audio_clock.h`, `host/src/audio_clock.cpp` | The one clock thread: pull, drain foreign, route, emit |
| `host/include/spectra_host/playback.h` | The playback contract audio_cue and video_cue share |
| `host/include/spectra_host/audio_playback.h`, `host/src/audio_playback.cpp` | The contract implemented over a voice and the clock |
| `host/src/obs_source_sink.{h,cpp}` | `BusSink` over `obs_source_output_audio` (plugin target only) |
| `host/src/peaks_service.{h,cpp}` | Peaks computed in the host from an `AudioReader` |
| `host/tests/fake_audio_source.h`, `host/tests/fake_bus_sink.h` | Test doubles |

Modified: `host/CMakeLists.txt`, `host/src/audio_cue.cpp`, `host/src/real_obs_backend.cpp`,
`host/src/plugin_main.cpp`, `host/src/bridge_routes.cpp`, `host/data/ui/waveform_data.js`.

Untouched by design: `host/src/video_cue.cpp`, `core/`.

## A refinement this plan makes to the spec

The spec's piece table gives `AudioReader` both the decoding and the ring. The build says that would
be untestable offline: `spectra-host-tests` links **only `spectra-core`**, and the project links
**only `avformat`** today — not `avcodec`, not `swresample` (`host/CMakeLists.txt:213-218`).

So `AudioReader` is split in two: `AudioSource` (decode and resample, one implementation over
FFmpeg) and `AudioReader` (ring, indices, region, resident mode) over it. Everything except the
FFmpeg shim is testable with a fake, and the FFmpeg shim gets its own tests against real files once
Task 10 adds the libraries to the test target.

---

### Task 1: The ms ↔ index rule

**Files:**
- Create: `host/include/spectra_host/sample_index.h`
- Create: `host/tests/test_sample_index.cpp`
- Modify: `host/CMakeLists.txt` (add the test file to the `spectra-host-tests` source list)

**Interfaces:**
- Consumes: nothing.
- Produces: `spectra::host::samples_from_ms(spectra::Ms, std::uint32_t rate) -> std::int64_t` and
  `spectra::host::ms_from_samples(std::int64_t, std::uint32_t rate) -> spectra::Ms`.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/sample_index.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("sample index converts whole milliseconds exactly") {
    REQUIRE(samples_from_ms(Ms{1000}, 48000) == 48000);
    REQUIRE(samples_from_ms(Ms{1000}, 44100) == 44100);
    REQUIRE(samples_from_ms(Ms{0}, 48000) == 0);
}

TEST_CASE("sample index truncates toward zero on a fractional boundary") {
    // 1 ms at 44100 is 44.1 samples. Truncating keeps the mark inside the
    // requested region instead of one sample past its start.
    REQUIRE(samples_from_ms(Ms{1}, 44100) == 44);
    REQUIRE(samples_from_ms(Ms{3}, 44100) == 132);
}

TEST_CASE("sample index round trips whole milliseconds") {
    REQUIRE(ms_from_samples(48000, 48000) == Ms{1000});
    REQUIRE(ms_from_samples(44100, 44100) == Ms{1000});
    REQUIRE(ms_from_samples(44, 44100) == Ms{0});
}

TEST_CASE("sample index survives a long file without overflow") {
    // Three hours at 48 kHz is past what 32 bits holds.
    REQUIRE(samples_from_ms(Ms{3 * 60 * 60 * 1000}, 48000) == 518400000);
}
```

- [ ] **Step 2: Add the test to the build and run it to verify it fails**

Add `tests/test_sample_index.cpp` to the `add_executable(spectra-host-tests ...)` list in
`host/CMakeLists.txt`, then:

```
cmake --build host/build --config Debug
```

Expected: FAIL to compile, `cannot open source file "spectra_host/sample_index.h"`.

- [ ] **Step 3: Write the minimal implementation**

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>

#include <spectra/clock.h>   // spectra::Ms

namespace spectra::host {

// The one conversion between file milliseconds and sample indices. The reader,
// the peaks service and the duration calculation all go through here: two
// independent roundings drift by a sample, which is invisible until measured.
// Truncation keeps a mark inside its region rather than one sample past.
inline std::int64_t samples_from_ms(spectra::Ms t, std::uint32_t rate) {
    return static_cast<std::int64_t>(t.count()) * static_cast<std::int64_t>(rate) / 1000;
}

inline spectra::Ms ms_from_samples(std::int64_t n, std::uint32_t rate) {
    if (rate == 0) return spectra::Ms{0};
    return spectra::Ms{n * 1000 / static_cast<std::int64_t>(rate)};
}

}   // namespace spectra::host
```

`spectra::Ms` is defined in `core/include/spectra/clock.h:7`, which `spectra-core` propagates as a
PUBLIC include directory.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "sample index*"
```

Expected: 4 test cases pass.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/sample_index.h host/tests/test_sample_index.cpp host/CMakeLists.txt
git commit -m "feat(audio): one rule converts milliseconds to sample indices"
```

---

### Task 2: The AudioSource interface and its fake

**Files:**
- Create: `host/include/spectra_host/audio_source.h`
- Create: `host/tests/fake_audio_source.h`
- Create: `host/tests/test_fake_audio_source.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 1 (`samples_from_ms`).
- Produces: `class AudioSource` with `std::uint32_t rate() const`, `std::size_t channels() const`,
  `std::int64_t length() const` (samples, -1 if unknown), `bool seek(std::int64_t index)`,
  `std::size_t read(std::size_t frames, float* const* out)` returning frames actually produced
  (short read means the source is exhausted). `FakeAudioSource` generates a ramp whose value at
  index `i` is `float(i)`, so any test can assert exactly which samples arrived.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>

#include <vector>

using namespace spectra::host;

TEST_CASE("fake audio source reports each sample as its own index") {
    FakeAudioSource src(/*length=*/100, /*rate=*/48000, /*channels=*/2);
    std::vector<float> l(10), r(10);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(src.read(10, out) == 10);
    REQUIRE(l[0] == 0.0f);
    REQUIRE(l[9] == 9.0f);
    REQUIRE(r[9] == 9.0f);
}

TEST_CASE("fake audio source seeks to an exact index") {
    FakeAudioSource src(100, 48000, 2);
    REQUIRE(src.seek(40));
    std::vector<float> l(5), r(5);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(src.read(5, out) == 5);
    REQUIRE(l[0] == 40.0f);
}

TEST_CASE("fake audio source short reads at the end") {
    FakeAudioSource src(12, 48000, 2);
    std::vector<float> l(10), r(10);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(src.read(10, out) == 10);
    REQUIRE(src.read(10, out) == 2);
    REQUIRE(src.read(10, out) == 0);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Add `tests/test_fake_audio_source.cpp` to `host/CMakeLists.txt`, then build.
Expected: FAIL to compile, `cannot open source file "fake_audio_source.h"`.

- [ ] **Step 3: Write the interface and the fake**

`host/include/spectra_host/audio_source.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>

namespace spectra::host {

// Decoded, resampled audio in mix format, positioned by exact sample index.
// Split from AudioReader so the ring and region logic stay testable without
// linking FFmpeg: the test target links only spectra-core.
class AudioSource {
public:
    virtual ~AudioSource() = default;
    virtual std::uint32_t rate() const = 0;
    virtual std::size_t channels() const = 0;
    virtual std::int64_t length() const = 0;          // samples; -1 when unknown
    virtual bool seek(std::int64_t index) = 0;        // exact, whatever the container
    // Returns frames produced. A short read means the source is exhausted.
    virtual std::size_t read(std::size_t frames, float* const* out) = 0;
};

}   // namespace spectra::host
```

`host/tests/fake_audio_source.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/audio_source.h>

#include <algorithm>

namespace spectra::host {

// Every sample equals its own index, so a test can assert exactly which part of
// the file arrived instead of only that something did.
class FakeAudioSource : public AudioSource {
public:
    FakeAudioSource(std::int64_t length, std::uint32_t rate, std::size_t channels)
        : length_(length), rate_(rate), channels_(channels) {}

    std::uint32_t rate() const override { return rate_; }
    std::size_t channels() const override { return channels_; }
    std::int64_t length() const override { return length_; }

    bool seek(std::int64_t index) override {
        if (index < 0 || index > length_) return false;
        pos_ = index;
        ++seeks;
        return true;
    }

    std::size_t read(std::size_t frames, float* const* out) override {
        std::size_t n = static_cast<std::size_t>(std::min<std::int64_t>(
            static_cast<std::int64_t>(frames), length_ - pos_));
        for (std::size_t ch = 0; ch < channels_; ++ch)
            for (std::size_t i = 0; i < n; ++i)
                out[ch][i] = static_cast<float>(pos_ + static_cast<std::int64_t>(i));
        pos_ += static_cast<std::int64_t>(n);
        return n;
    }

    int seeks{0};        // tests assert the reader did not seek when it should not

private:
    std::int64_t length_{0};
    std::int64_t pos_{0};
    std::uint32_t rate_{48000};
    std::size_t channels_{2};
};

}   // namespace spectra::host
```

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "fake audio source*"
```

Expected: 3 test cases pass.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_source.h host/tests/fake_audio_source.h host/tests/test_fake_audio_source.cpp host/CMakeLists.txt
git commit -m "feat(audio): the decode boundary, and a fake that names its samples"
```

---

### Task 3: AudioReader — exact reads, region, and the loop seam

**Files:**
- Create: `host/include/spectra_host/audio_reader.h`, `host/src/audio_reader.cpp`
- Create: `host/tests/test_audio_reader.cpp`
- Modify: `host/CMakeLists.txt` (add both the source and the test)

**Interfaces:**
- Consumes: Task 1, Task 2.
- Produces: `struct ReaderRegion { std::int64_t in{0}; std::int64_t out{-1}; std::int64_t loop_start{-1}; std::int64_t loop_end{-1}; int loop_count{0}; int play_count{1}; };` and
  `class AudioReader` with `AudioReader(std::unique_ptr<AudioSource>, ReaderRegion)`,
  `enum class ReadState { ok, exhausted, underrun }`,
  `ReadState read(std::size_t frames, float* const* out)` which always fills `frames` (zeros where
  it has no material), `std::int64_t position() const`, `int loops_done() const`,
  `void set_position(std::int64_t)`, `void devamp()`.

This task uses the fake source, so no priming and no ring yet: `read` pulls straight through. The
ring arrives in Task 4.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/audio_reader.h>

#include <memory>
#include <vector>

using namespace spectra::host;

namespace {
struct Buf {
    std::vector<float> l, r;
    float* out[2];
    explicit Buf(std::size_t n) : l(n, -1.0f), r(n, -1.0f) { out[0] = l.data(); out[1] = r.data(); }
};
std::unique_ptr<AudioSource> src(std::int64_t len) {
    return std::make_unique<FakeAudioSource>(len, 48000, 2);
}
}   // namespace

TEST_CASE("reader without a region reads straight through") {
    ReaderRegion rg;
    AudioReader r(src(1000), rg);
    Buf b(10);
    REQUIRE(r.read(10, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE(b.l[9] == 9.0f);
    REQUIRE(r.position() == 10);
}

TEST_CASE("reader starts at the in point") {
    ReaderRegion rg;
    rg.in = 100;
    AudioReader r(src(1000), rg);
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 100.0f);
    REQUIRE(b.l[3] == 103.0f);
}

TEST_CASE("the loop seam falls inside one block with no gap") {
    // Region 100..108 looping forever. A block of 12 must read 100..107 then
    // 100..103 again, all inside the same block.
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 108;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    Buf b(12);
    REQUIRE(r.read(12, b.out) == AudioReader::ReadState::ok);
    const float want[12] = {100, 101, 102, 103, 104, 105, 106, 107, 100, 101, 102, 103};
    for (int i = 0; i < 12; ++i) REQUIRE(b.l[i] == want[i]);
    REQUIRE(r.loops_done() == 1);
}

TEST_CASE("a finite loop count leaves the region and plays to the out point") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 104;
    rg.loop_count = 2;
    rg.out = 110;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    Buf b(16);
    // Corrected in s119: the 16-frame block reaches the out point, so this same
    // call reports the end. The case below fixes that semantics.
    REQUIRE(r.read(16, b.out) == AudioReader::ReadState::exhausted);
    // Two passes of 100..103, then out of the region and on to 104..109.
    const float want[14] = {100, 101, 102, 103, 100, 101, 102, 103,
                            104, 105, 106, 107, 108, 109};
    for (int i = 0; i < 14; ++i) REQUIRE(b.l[i] == want[i]);
    REQUIRE(b.l[14] == 0.0f);   // past the out point: silence, not stale material
}

TEST_CASE("the reader reports exhausted once and fills with silence") {
    ReaderRegion rg;
    rg.out = 4;
    AudioReader r(src(1000), rg);
    Buf b(8);
    REQUIRE(r.read(8, b.out) == AudioReader::ReadState::exhausted);
    REQUIRE(b.l[3] == 3.0f);
    REQUIRE(b.l[4] == 0.0f);
    REQUIRE(b.l[7] == 0.0f);
}

TEST_CASE("devamp leaves the loop at the end of the current pass") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 104;
    rg.out = 108;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    Buf b(2);
    REQUIRE(r.read(2, b.out) == AudioReader::ReadState::ok);   // 100, 101
    r.devamp();
    Buf c(8);
    REQUIRE(c.l.size() == 8);
    r.read(8, c.out);
    // Finishes 102..103 and then continues past the loop end instead of wrapping.
    REQUIRE(c.l[0] == 102.0f);
    REQUIRE(c.l[2] == 104.0f);
    REQUIRE(c.l[5] == 107.0f);
}

TEST_CASE("set position moves the reader without touching the region") {
    ReaderRegion rg;
    rg.in = 100;
    AudioReader r(src(1000), rg);
    r.set_position(500);
    Buf b(3);
    REQUIRE(r.read(3, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 500.0f);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Add `src/audio_reader.cpp` and `tests/test_audio_reader.cpp` to `host/CMakeLists.txt`, then build.
Expected: FAIL to compile, `cannot open source file "spectra_host/audio_reader.h"`.

- [ ] **Step 3: Write the implementation**

`host/include/spectra_host/audio_reader.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>

#include <spectra_host/audio_source.h>

namespace spectra::host {

// All bounds are sample indices into the decoded stream. -1 means "not set":
// out defaults to the end of the source, and the loop handles default to the
// in point and the out point.
struct ReaderRegion {
    std::int64_t in{0};
    std::int64_t out{-1};
    std::int64_t loop_start{-1};
    std::int64_t loop_end{-1};
    int loop_count{0};    // finite region repeats; 0 = infinite
    int play_count{1};    // 0 = infinite
};

class AudioReader {
public:
    enum class ReadState { ok, exhausted, underrun };

    AudioReader(std::unique_ptr<AudioSource> src, ReaderRegion region);

    // Always fills `frames`, zero-padding what it has no material for. The seam
    // is resolved inside the block: a loop wrap is a concatenation, never a
    // partial block.
    ReadState read(std::size_t frames, float* const* out);

    std::int64_t position() const { return pos_; }
    int loops_done() const { return loops_done_; }
    void set_position(std::int64_t index);
    void devamp() { devamped_ = true; }
    bool vamping() const { return looping() && !devamped_; }
    const ReaderRegion& region() const { return region_; }
    AudioSource& source() { return *src_; }

private:
    bool looping() const;
    std::int64_t loop_start() const;
    std::int64_t loop_end() const;
    std::int64_t out_point() const;

    std::unique_ptr<AudioSource> src_;
    ReaderRegion region_;
    std::int64_t pos_{0};
    int loops_done_{0};
    bool devamped_{false};
    bool finished_{false};
};

}   // namespace spectra::host
```

`host/src/audio_reader.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_reader.h>

#include <algorithm>

namespace spectra::host {

AudioReader::AudioReader(std::unique_ptr<AudioSource> src, ReaderRegion region)
    : src_(std::move(src)), region_(region) {
    pos_ = region_.in;
    src_->seek(pos_);
}

std::int64_t AudioReader::out_point() const {
    std::int64_t end = region_.out >= 0 ? region_.out : src_->length();
    if (end < 0) end = std::numeric_limits<std::int64_t>::max();
    return end;
}

std::int64_t AudioReader::loop_start() const {
    return region_.loop_start >= 0 ? region_.loop_start : region_.in;
}

std::int64_t AudioReader::loop_end() const {
    return region_.loop_end >= 0 ? region_.loop_end : out_point();
}

bool AudioReader::looping() const {
    if (devamped_) return false;
    if (region_.play_count != 0) return false;
    if (loop_end() <= loop_start()) return false;
    return region_.loop_count == 0 || loops_done_ < region_.loop_count - 1;
}

void AudioReader::set_position(std::int64_t index) {
    pos_ = index;
    finished_ = false;
    src_->seek(pos_);
}

AudioReader::ReadState AudioReader::read(std::size_t frames, float* const* out) {
    const std::size_t chans = src_->channels();
    std::size_t filled = 0;
    bool hit_end = false;

    while (filled < frames) {
        if (finished_) break;
        const std::int64_t stop = looping() ? loop_end() : out_point();
        std::int64_t room = stop - pos_;
        if (room <= 0) {
            if (looping()) {
                ++loops_done_;
                pos_ = loop_start();
                src_->seek(pos_);
                continue;
            }
            finished_ = true;
            hit_end = true;
            break;
        }
        std::size_t want = static_cast<std::size_t>(
            std::min<std::int64_t>(static_cast<std::int64_t>(frames - filled), room));
        float* dst[8];
        for (std::size_t ch = 0; ch < chans && ch < 8; ++ch) dst[ch] = out[ch] + filled;
        std::size_t got = src_->read(want, dst);
        pos_ += static_cast<std::int64_t>(got);
        filled += got;
        if (got < want) {   // the source ran out before the region did
            finished_ = true;
            hit_end = true;
            break;
        }
    }

    for (std::size_t ch = 0; ch < chans; ++ch)
        std::fill(out[ch] + filled, out[ch] + frames, 0.0f);

    return hit_end ? ReadState::exhausted : ReadState::ok;
}

}   // namespace spectra::host
```

Add `#include <limits>` to the `.cpp` if the compiler asks for it.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*reader*"
```

Expected: 7 test cases pass. If `devamp` fails, check that `looping()` consults `devamped_` before
anything else — a devamp must finish the current pass, not cut it.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_reader.h host/src/audio_reader.cpp host/tests/test_audio_reader.cpp host/CMakeLists.txt
git commit -m "feat(audio): the loop seam becomes a concatenation inside one block"
```

---

### Task 4: The ring — priming, resident mode, and underrun

**Files:**
- Modify: `host/include/spectra_host/audio_reader.h`, `host/src/audio_reader.cpp`
- Modify: `host/tests/test_audio_reader.cpp` (add cases; keep the existing ones passing)

**Interfaces:**
- Consumes: Task 3.
- Produces: on `AudioReader`, `bool prime()` (fills at least one block; false if it cannot),
  `bool primed() const`, `bool resident() const`, `void set_ring_capacity(std::size_t frames)`,
  `void set_region(ReaderRegion)` (re-evaluates residency; the loop handles move while the show
  runs), and `ReadState::underrun` actually returned when the ring runs dry while playing.

- [ ] **Step 1: Retrofit the seven cases from Task 3**

This task moves `read` from pulling the source directly to serving a ring, so **every case written in
Task 3 stops passing until it primes**: an unprimed reader has not started, and reports `underrun`.

In each of the seven cases, insert the two lines after constructing the reader:

```cpp
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
```

Do not weaken the assertions to compensate — if a case now fails for any other reason, that is a
finding about the ring, not about the test.

- [ ] **Step 2: Write the failing tests for the ring**

```cpp
TEST_CASE("a reader is not primed until it holds a block") {
    ReaderRegion rg;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(64);
    REQUIRE_FALSE(r.primed());
    REQUIRE(r.prime());
    REQUIRE(r.primed());
}

TEST_CASE("a short loop region becomes resident and stops reading the source") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 140;      // 40 frames, well under the ring
    rg.play_count = 0;
    auto s = std::make_unique<FakeAudioSource>(1000, 48000, 2);
    FakeAudioSource* raw = s.get();
    AudioReader r(std::move(s), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE(r.resident());
    int seeks_after_prime = raw->seeks;
    Buf b(200);
    for (int i = 0; i < 5; ++i) r.read(200, b.out);
    // Residency means the loop runs off RAM: no further seeking of the source.
    REQUIRE(raw->seeks == seeks_after_prime);
}

TEST_CASE("a region larger than the ring is not resident") {
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 900;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());
}

TEST_CASE("a seek inside the resident window does not reload") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 140;
    rg.play_count = 0;
    auto s = std::make_unique<FakeAudioSource>(1000, 48000, 2);
    FakeAudioSource* raw = s.get();
    AudioReader r(std::move(s), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    int before = raw->seeks;
    r.set_position(120);        // inside the resident region
    REQUIRE(raw->seeks == before);
    Buf b(2);
    REQUIRE(r.read(2, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 120.0f);
}

TEST_CASE("a seek outside the resident window reloads and reports underrun once") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 140;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    r.set_position(700);        // outside: the ring holds nothing for this
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::underrun);
    REQUIRE(b.l[0] == 0.0f);    // silence, not stale material
    REQUIRE(r.prime());
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 700.0f);
}

TEST_CASE("moving a loop handle while playing re-evaluates residency") {
    // The user drags a handle in the inspector mid-show. The spec requires the
    // reader to re-evaluate; without this it keeps looping the old region and
    // the edit appears to do nothing.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 40;
    rg.play_count = 0;
    AudioReader r(src(100000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE(r.resident());

    ReaderRegion wide = rg;
    wide.loop_end = 90000;          // now far larger than the ring
    r.set_region(wide);
    REQUIRE_FALSE(r.resident());
    REQUIRE(r.prime());
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::ok);
}

TEST_CASE("an unprimed reader refuses to pretend it is playing") {
    // The distinction the bench got wrong in s116. An unprimed reader must not
    // answer ok with silence, which would read as a cue playing nothing. It says
    // underrun, and the clock's contract is that it never gets asked: a voice
    // enters the clock only once primed, so underrun in the log always means
    // "ran dry while playing".
    ReaderRegion rg;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(64);
    REQUIRE_FALSE(r.primed());
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::underrun);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE_FALSE(r.primed());
}
```

- [ ] **Step 3: Run to verify it fails**

```
cmake --build host/build --config Debug
```

Expected: FAIL to compile, `class "spectra::host::AudioReader" has no member "prime"`.

- [ ] **Step 4: Implement the ring**

Add to the header:

```cpp
    // Priming is what separates "has not started" from "ran dry while playing".
    // The clock never reads an unprimed reader; a reader that has been primed
    // and then runs out is the only thing an underrun can mean.
    bool prime();
    bool primed() const { return primed_; }
    // A loop region no larger than the ring is held whole and read in a circle,
    // so the seam runs off RAM. Anything longer streams and is consumed.
    bool resident() const { return resident_; }
    void set_ring_capacity(std::size_t frames) { ring_cap_ = frames; }
    std::size_t ring_fill() const { return ring_len_; }
    std::size_t ring_capacity() const { return ring_cap_; }

private:
    std::vector<float> ring_[8];
    std::size_t ring_cap_{2 * 48000};   // 2 s at 48 kHz; ~768 KB stereo
    std::int64_t ring_first_{0};        // source index of ring_[ch][0]
    std::size_t ring_len_{0};
    bool primed_{false};
    bool resident_{false};
```

`prime()`: residency is only possible when the playhead is **inside** the loop region. So:

```
if (pos_ is within [loop_start(), loop_end()) and loop_end() - loop_start() <= ring_cap_):
    seek(loop_start()); fill the whole region; ring_first_ = loop_start(); resident_ = true
else:
    seek(pos_); fill ring_cap_ frames from there; ring_first_ = pos_; resident_ = false
primed_ = (something was read); return primed_
```

The guard matters: without it, a seek to a position outside the region followed by a re-prime would
load the region again and silently ignore where the user asked to go. The case is covered by the
"seek outside the resident window" test.

`read()`: serve from the ring instead of the source. While `resident_`, the sample for index `i` is
`ring_[ch][(i - ring_first_) % region_length]`, so a loop wrap needs no work at all. While
streaming, consume from the front and let `PrefetchPool` refill. When the ring cannot serve the next
sample, fill silence for the rest of the block and return `underrun`. Keep the region, seam and
`devamp` logic from Task 3 unchanged — it now indexes the ring rather than the source.

`set_position(index)`: if `index` is within `[ring_first_, ring_first_ + ring_len_)`, just move
`pos_` and keep everything. Otherwise `ring_len_ = 0; primed_ = false; resident_ = false;` so the
next `read` reports `underrun` and the prefetch thread refills from there.

`set_region(r)`: store it, reset `loops_done_` and `devamped_`, then apply the `set_position` rule to
the current `pos_` against the new bounds. Residency is recomputed by the next `prime()`, which is
why the method drops `resident_` rather than trying to keep a ring that may now hold the wrong span.

`prime()` computes the effective region length; if it is at most `ring_cap_`, it seeks to
`loop_start()` and fills the ring with the whole region, sets `resident_ = true`; otherwise it fills
`ring_cap_` frames from `pos_` and leaves `resident_ = false`. It returns false when the source
produced nothing.

`read()` serves from the ring: while resident it indexes modulo the region; while streaming it
consumes and asks the prefetch owner to refill. When the ring cannot serve the next sample it fills
silence for the rest of the block and returns `underrun`.

`set_position()` keeps the ring when the target lies within `[ring_first_, ring_first_ + ring_len_)`,
and otherwise drops it (`ring_len_ = 0; primed_ = false;`) so the next `read` reports `underrun` and
the prefetch thread refills.

Keep the seam and region logic from Task 3 — it now runs against the ring rather than the source.

- [ ] **Step 5: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*reader*"
```

Expected: all 14 reader cases pass — the seven retrofitted in Step 1 and the seven new ones.

**Three rules the retrofit forced, decided in s119** — each one is a case that fails without it:

- Residency requires an actual loop, not just a region that fits. Without that, the `out = 4` case
  with no loop becomes resident and wraps instead of reporting `exhausted`.
- The resident load runs to the **out point**, not to the loop end. `devamp` walks out of the loop
  and would otherwise fall off the end of the window mid-block.
- The wrap fires on `pos_ == loop_end()`, never on `>=`. With `>=`, the seek to 700 in the reprime
  case rewinds to the loop start instead of reading where it was sent.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/audio_reader.h host/src/audio_reader.cpp host/tests/test_audio_reader.cpp
git commit -m "feat(audio): priming, residency, and an underrun that means what it says"
```

---

### Task 5: The prefetch thread

**Files:**
- Create: `host/include/spectra_host/prefetch_pool.h`, `host/src/prefetch_pool.cpp`
- Create: `host/tests/test_prefetch_pool.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 4.
- Produces: `class PrefetchPool` with `void add(AudioReader*)`, `void remove(AudioReader*)`,
  `AudioReader* pick() const` (the registered reader with the lowest ring fill below half, or
  `nullptr`), `void run_once()` (picks and refills; used by tests without a thread), `void start()`,
  `void stop()`.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/prefetch_pool.h>

using namespace spectra::host;

TEST_CASE("the pool refills the emptiest reader first") {
    ReaderRegion rg;
    AudioReader a(std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    AudioReader b(std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    a.set_ring_capacity(1024);
    b.set_ring_capacity(1024);
    a.prime();
    b.prime();
    PrefetchPool pool;
    pool.add(&a);
    pool.add(&b);
    // Drain a below half; b stays full.
    std::vector<float> l(700), r(700);
    float* out[2] = {l.data(), r.data()};
    a.read(700, out);
    REQUIRE(pool.pick() == &a);
}

TEST_CASE("a removed reader is never picked") {
    ReaderRegion rg;
    AudioReader a(std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    a.set_ring_capacity(1024);
    a.prime();
    PrefetchPool pool;
    pool.add(&a);
    pool.remove(&a);
    REQUIRE(pool.pick() == nullptr);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/prefetch_pool.h"`.

- [ ] **Step 3: Implement**

`PrefetchPool` holds `std::vector<AudioReader*>` guarded by its own mutex — taken by `add`,
`remove` and the prefetch thread, **never** by the clock thread. `pick()` returns the registered
reader with the lowest ring fill ratio that is below half, or `nullptr`. `run_once()` calls `pick()`
and refills it. `start()` launches a thread looping `run_once()` with a short wait when there is
nothing to do; `stop()` joins it.

The comment on the class states why one thread and not one per reader: a disk is one device, and the
pull mixer exists so there is no thread per cue.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*pool*"
```

Expected: 2 test cases pass.

**What this task had to add to the reader, found in s119**: Task 4 left it with no way to be
refilled. Three pieces arrived here — `refill()`, `ring_ahead()` and `needs_refill()` — plus a fix to
the ring itself. The window's storage was anchored at `ring_first_`, so advancing the window would
have moved every sample in it; storage is now anchored at absolute index 0, and dropping the front
costs nothing. `pick()` measures what a reader holds **ahead of its playhead**, not the window
length, which does not shrink as the cue plays. A third test case covers `run_once()`, which the
plan's two cases never exercised.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/prefetch_pool.h host/src/prefetch_pool.cpp host/tests/test_prefetch_pool.cpp host/CMakeLists.txt
git commit -m "feat(audio): one prefetch thread for every reader"
```

---

### Task 6: CueVoice — per-sample gain, envelopes and fades

**Files:**
- Create: `host/include/spectra_host/cue_voice.h`, `host/src/cue_voice.cpp`
- Create: `host/tests/test_cue_voice.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 1, 3, 4. Reuses `spectra_host/envelope.h`, `fade_ramp.h`, `fadeout.h`.
- Produces: `class CueVoice` with `CueVoice(std::unique_ptr<AudioReader>, std::uint32_t rate)`,
  `void set_master(float)`, `void arm_volume_fade(float from, float to, spectra::Curve, spectra::Ms)`,
  `void set_volume_envelope(std::vector<EnvPoint>)`, `void set_pan_envelope(std::vector<EnvPoint>)`,
  `void set_auto_fade_out(spectra::Ms duration, spectra::Curve, std::optional<std::int64_t> anchor)`,
  `AudioReader::ReadState render(std::size_t frames, float* const* out)`, `AudioReader& reader()`.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/cue_voice.h>

using namespace spectra;
using namespace spectra::host;

namespace {
std::unique_ptr<CueVoice> voice(std::int64_t len = 100000) {
    ReaderRegion rg;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(len, 48000, 2), rg);
    rd->set_ring_capacity(4096);
    rd->prime();
    return std::make_unique<CueVoice>(std::move(rd), 48000);
}
struct Buf {
    std::vector<float> l, r;
    float* out[2];
    explicit Buf(std::size_t n) : l(n, -1.0f), r(n, -1.0f) { out[0] = l.data(); out[1] = r.data(); }
};
}   // namespace

TEST_CASE("master gain scales every sample") {
    auto v = voice();
    v->set_master(0.5f);
    Buf b(4);
    v->render(4, b.out);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE(b.l[2] == Catch::Approx(1.0f));   // sample index 2, halved
    REQUIRE(b.l[3] == Catch::Approx(1.5f));
}

TEST_CASE("a volume fade moves within one block instead of once per block") {
    // The point of C1: the ramp is applied per sample, so the first and last
    // sample of a block differ. The old path moved gain once every engine tick.
    auto v = voice();
    v->set_master(1.0f);
    v->arm_volume_fade(0.0f, 1.0f, Curve{}, Ms{1000});
    Buf b(480);   // 10 ms at 48 kHz
    v->render(480, b.out);
    // Source sample i has value i, so gain at i is b.l[i] / i.
    double g_early = b.l[48] / 48.0;
    double g_late = b.l[479] / 479.0;
    REQUIRE(g_late > g_early);
    REQUIRE(g_early == Catch::Approx(0.001).margin(0.002));
    REQUIRE(g_late == Catch::Approx(0.01).margin(0.002));
}

TEST_CASE("a pan envelope attenuates the opposite channel per sample") {
    auto v = voice();
    v->set_master(1.0f);
    // Hard left for the whole file.
    v->set_pan_envelope({{Ms{0}, -1.0}, {Ms{10000}, -1.0}});
    Buf b(8);
    v->render(8, b.out);
    REQUIRE(b.l[4] == Catch::Approx(4.0f));
    REQUIRE(b.r[4] == Catch::Approx(0.0f).margin(0.0001));
}

TEST_CASE("the voice passes the reader state through") {
    ReaderRegion rg;
    rg.out = 4;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(1000, 48000, 2), rg);
    rd->set_ring_capacity(1024);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    Buf b(8);
    REQUIRE(v.render(8, b.out) == AudioReader::ReadState::exhausted);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/cue_voice.h"`.

- [ ] **Step 3: Implement**

`render` reads one block from the reader, then walks the block once. For sample `i` it computes the
file position `pos_before + i`, converts it with `ms_from_samples` for the envelope lookups, and
multiplies: master × fade ramp × volume envelope × auto fade-out, then the pan gains on channels 0
and 1 (`gl = bal > 0 ? 1 - bal : 1`, `gr = bal < 0 ? 1 + bal : 1`, the same shape as
`real_obs_backend.cpp:571-576`, so C1 pans identically to today).

The fade ramp advances by sample, not by engine tick: hold the ramp's own elapsed time in samples
and convert once per block.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*voice*"
```

Expected: 4 test cases pass.

**Two corrections from s119.** `FadeRamp` is **not** reused: it advances on engine time in
milliseconds, and a ramp converted once per block cannot move inside the block, which is exactly what
this task's second case requires. The ramp is counted in samples here, with the same curve function;
`FadeRamp` stays where it is.

And the file position is not `start + i`. A loop wrap inside the block breaks that, so every cue with
automation would read its envelope past the loop end and drift a little further on each pass. The
voice undoes the wrap with the region length. Two cases were added for what the plan's four did not
reach: the seam, and the auto fade-out.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/cue_voice.h host/src/cue_voice.cpp host/tests/test_cue_voice.cpp host/CMakeLists.txt
git commit -m "feat(audio): gain and envelopes move per sample, not per tick"
```

---

### Task 7: The routing table

**Files:**
- Create: `host/include/spectra_host/audio_routing.h`, `host/src/audio_routing.cpp`
- Create: `host/tests/test_audio_routing.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: nothing.
- Produces: `struct RoutedSend { void* bus; float level; };`, `class RoutingTable` with
  `void set_sends(void* voice, std::vector<RoutedSend>)` (dedups by bus, last wins),
  `void remove_voice(void*)`, `void remove_bus(void*)`, `void publish()`,
  `const std::vector<RoutedSend>* sends_for(void* voice) const` (reader side, no locking).

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_routing.h>

using namespace spectra::host;

TEST_CASE("two sends to the same bus keep the last level") {
    // Same rule as audio_cue today: summing both would double the level.
    int busA = 0, voice = 0;
    RoutingTable t;
    t.set_sends(&voice, {{&busA, 0.2f}, {&busA, 0.8f}});
    t.publish();
    const auto* s = t.sends_for(&voice);
    REQUIRE(s != nullptr);
    REQUIRE(s->size() == 1);
    REQUIRE((*s)[0].level == Catch::Approx(0.8f));
}

TEST_CASE("a removed bus drops out of every voice") {
    int busA = 0, busB = 0, v1 = 0, v2 = 0;
    RoutingTable t;
    t.set_sends(&v1, {{&busA, 1.0f}, {&busB, 0.5f}});
    t.set_sends(&v2, {{&busA, 1.0f}});
    t.remove_bus(&busA);
    t.publish();
    REQUIRE(t.sends_for(&v1)->size() == 1);
    REQUIRE(t.sends_for(&v2)->empty());   // no sends left, but the voice lives on
}

TEST_CASE("changes are invisible until published") {
    int bus = 0, v = 0;
    RoutingTable t;
    t.set_sends(&v, {{&bus, 1.0f}});
    REQUIRE(t.sends_for(&v) == nullptr);
    t.publish();
    REQUIRE(t.sends_for(&v) != nullptr);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/audio_routing.h"`.

- [ ] **Step 3: Implement**

Keep two maps: a `pending_` one that the engine side mutates under its own mutex, and a
`std::shared_ptr<const Table> live_` that `publish()` swaps in with
`std::atomic_store_explicit(..., std::memory_order_release)`. `sends_for` loads the live pointer
with `std::memory_order_acquire` and never blocks. That is what lets the clock read the routing
while a bus is being created or destroyed, which is the case today's `bus_mx_` inside the audio
callback does not survive.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*send*" "*bus drops*" "*published*"
```

Expected: 3 test cases pass.

**The name in this task was already taken, found in s119 by a segfault.**
`spectra::host::Send` exists in `audio_params.h` with a `std::string bus` — 40 bytes against this
one's 16. Two definitions of one name in one namespace is an ODR violation the compiler cannot see:
each translation unit builds its own `std::vector<Send>` instantiations, the linker keeps one of
them, and the heap corrupts on the first `push_back`. It built clean and crashed at runtime, and it
reproduced only in the test binary, which is the only place both headers meet. The type is
`RoutedSend` from here on, in this task and in Tasks 8, 14 and 15.

Two cases were added beyond the plan's three: that a snapshot outlives the publish that replaces it,
which is what actually keeps the clock safe, and that removing one voice leaves the others routed.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_routing.h host/src/audio_routing.cpp host/tests/test_audio_routing.cpp host/CMakeLists.txt
git commit -m "feat(audio): routing the clock can read while a bus is born"
```

---

### Task 8: BusSink and the clock

**Files:**
- Create: `host/include/spectra_host/bus_sink.h`
- Create: `host/include/spectra_host/audio_clock.h`, `host/src/audio_clock.cpp`
- Create: `host/tests/fake_bus_sink.h`, `host/tests/test_audio_clock.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 6, 7.
- Produces: `class BusSink { virtual void emit_block(const float* const* data, std::size_t frames, std::uint64_t timestamp_ns) = 0; }`,
  `class AudioClock` with `AudioClock(std::uint32_t rate, std::size_t channels)`,
  `void add_bus(void* key, BusSink*)`, `void remove_bus(void* key)`,
  `void add_voice(void* key, CueVoice*)`, `void remove_voice(void* key)`,
  `void add_foreign(void* key)`, `void remove_foreign(void* key)`,
  `void set_sends(void* source, std::vector<RoutedSend>)`,
  `void push_foreign(void* key, const float* const* data, std::size_t frames)`,
  `void set_anchor(std::uint64_t ns)`,
  `void render_block()` (one block, called by tests directly), `void start()`, `void stop()`,
  `std::uint64_t timestamp_for(std::uint64_t block) const`.

`set_sends` takes a source key, which is either a voice key or a foreign key: both route the same
way, and that is what lets a video cue's audio reach the same buses as an audio cue's.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_clock.h>

using namespace spectra::host;

TEST_CASE("timestamps come from an anchor plus a block number") {
    AudioClock c(48000, 2);
    c.set_anchor(1'000'000'000ull);
    REQUIRE(c.timestamp_for(0) == 1'000'000'000ull);
    // 1024 frames at 48 kHz is 21333333 ns; anchor plus n blocks, no accumulation.
    REQUIRE(c.timestamp_for(1) == 1'000'000'000ull + 21'333'333ull);
    REQUIRE(c.timestamp_for(3) == 1'000'000'000ull + 3ull * 1024ull * 1'000'000'000ull / 48000ull);
}

TEST_CASE("a voice reaches every bus it sends to at that send's level") {
    AudioClock c(48000, 2);
    FakeBusSink a, b;
    c.add_bus(&a, &a);
    c.add_bus(&b, &b);
    ReaderRegion rg;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    rd->set_ring_capacity(4096);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    c.add_voice(&v, &v);
    c.set_sends(&v, {{&a, 1.0f}, {&b, 0.5f}});
    c.render_block();
    REQUIRE(a.blocks.size() == 1);
    REQUIRE(b.blocks.size() == 1);
    REQUIRE(a.blocks[0].left[10] == Catch::Approx(10.0f));
    REQUIRE(b.blocks[0].left[10] == Catch::Approx(5.0f));
}

TEST_CASE("a bus with nothing playing still receives silence") {
    // The clock runs while the app lives, which is what removes the old
    // limitation of a bus going quiet when its clock member leaves.
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    c.render_block();
    REQUIRE(a.blocks.size() == 1);
    REQUIRE(a.blocks[0].left[0] == 0.0f);
}

TEST_CASE("a pushed foreign member is drained one block at a time") {
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    int foreign = 0;
    c.add_foreign(&foreign);
    c.set_sends(&foreign, {{&a, 1.0f}});
    std::vector<float> l(1500, 2.0f), r(1500, 2.0f);
    const float* in[2] = {l.data(), r.data()};
    c.push_foreign(&foreign, in, 1500);
    c.render_block();
    REQUIRE(a.blocks[0].left[0] == Catch::Approx(2.0f));
    c.render_block();
    // Only 476 frames were left: the rest of the block is silence, not stale data.
    REQUIRE(a.blocks[1].left[400] == Catch::Approx(2.0f));
    REQUIRE(a.blocks[1].left[600] == Catch::Approx(0.0f));
}

TEST_CASE("two voices sum without clipping") {
    // Today's mixer has no clamp on this path; C1 must not add one, or a mix
    // change would ride inside an engine change.
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    ReaderRegion rg;
    auto mk = [&] {
        auto rd = std::make_unique<AudioReader>(
            std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
        rd->set_ring_capacity(4096);
        rd->prime();
        return std::make_unique<CueVoice>(std::move(rd), 48000);
    };
    auto v1 = mk(), v2 = mk();
    c.add_voice(v1.get(), v1.get());
    c.add_voice(v2.get(), v2.get());
    c.set_sends(v1.get(), {{&a, 1.0f}});
    c.set_sends(v2.get(), {{&a, 1.0f}});
    c.render_block();
    REQUIRE(a.blocks[0].left[100] == Catch::Approx(200.0f));
}
```

`host/tests/fake_bus_sink.h` records each block:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/bus_sink.h>

#include <vector>

namespace spectra::host {

class FakeBusSink : public BusSink {
public:
    struct Block {
        std::vector<float> left, right;
        std::uint64_t ts{0};
    };
    void emit_block(const float* const* data, std::size_t frames,
                    std::uint64_t timestamp_ns) override {
        Block b;
        b.left.assign(data[0], data[0] + frames);
        b.right.assign(data[1], data[1] + frames);
        b.ts = timestamp_ns;
        blocks.push_back(std::move(b));
    }
    std::vector<Block> blocks;
};

}   // namespace spectra::host
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/audio_clock.h"`.

- [ ] **Step 3: Implement**

`render_block()`:

1. Zero the preallocated per-bus accumulators (reserved in the constructor at 1024 × channels — no
   allocation here).
2. For each registered voice, `render(1024, scratch)` into a preallocated scratch block.
3. For each registered foreign member, drain up to 1024 frames from its ring, zero-filling the rest.
4. For each source, look up `sends_for` and add its block into each bus accumulator scaled by the
   send level, summing in `float` with no clamp.
5. For each bus, call `emit_block(accumulator, 1024, timestamp_for(block_++))`.

`start()` launches the thread; it sets the anchor from the system clock and sleeps to each block
boundary. Use the platform sleep the PoC used (`os_sleepto_ns`) in the plugin build; in the test
build the thread is not started, and `render_block()` is driven directly.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*clock*" "*bus*" "*voices sum*"
```

Expected: 5 test cases pass.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/bus_sink.h host/include/spectra_host/audio_clock.h host/src/audio_clock.cpp host/tests/fake_bus_sink.h host/tests/test_audio_clock.cpp host/CMakeLists.txt
git commit -m "feat(audio): one clock pulls every voice and routes it to its buses"
```

---

### Task 9: No allocation and no locks on the clock thread

**Files:**
- Modify: `host/src/audio_clock.cpp`
- Create: `host/tests/test_audio_clock_rt.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 8.
- Produces: `AudioClock::reserve(std::size_t max_frames)` called from the constructor, and a test
  hook `std::size_t AudioClock::allocations_during_render()` backed by a counting `operator new`
  guard active only in the test build.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_clock.h>

using namespace spectra::host;

TEST_CASE("rendering a block allocates nothing") {
    // The audio callback in the old path allocated per block. This test is the
    // reason the new one cannot regress into it.
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    ReaderRegion rg;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(1000000, 48000, 2), rg);
    rd->set_ring_capacity(8192);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    c.add_voice(&v, &v);
    c.set_sends(&v, {{&a, 1.0f}});
    c.render_block();                       // warm any first-call state
    std::size_t before = c.allocations_during_render();
    for (int i = 0; i < 200; ++i) c.render_block();
    REQUIRE(c.allocations_during_render() == before);
}

TEST_CASE("creating and destroying a bus never blocks the render") {
    AudioClock c(48000, 2);
    FakeBusSink a, b;
    c.add_bus(&a, &a);
    c.render_block();
    c.add_bus(&b, &b);          // publication, not a lock the render waits on
    c.render_block();
    c.remove_bus(&a);
    c.render_block();
    REQUIRE(a.blocks.size() == 2);
    REQUIRE(b.blocks.size() == 2);
}
```

- [ ] **Step 2: Run to verify it fails**

Expected: FAIL — either it does not compile (`allocations_during_render` missing) or the count grows,
because the first implementation still resizes per block.

- [ ] **Step 3: Make the render allocation free**

Move every buffer into members reserved once in the constructor: the per-bus accumulators, the
scratch block, and the `float*` plane arrays. Replace any per-block `std::vector` with an index into
those. Take no mutex: bus and voice registration go through the same publication as the routing
table.

The counter is a static in the test translation unit incremented by an overridden global
`operator new`, exposed through `allocations_during_render()`; keep it behind
`#ifdef SPECTRA_HOST_TESTS` so the plugin build is untouched. Add that definition to the test target
in `host/CMakeLists.txt`.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*allocates nothing*" "*never blocks*"
```

Expected: 2 test cases pass.

**Three corrections from s119.** The plan's case measures the render through `FakeBusSink`, which
copies every block into two fresh vectors: it would have counted the recorder and never passed. The
real-time cases use a sink that keeps nothing. The counter is also read into a local **before** it
reaches `REQUIRE`, because the macro allocates while building its expression.

And the test as written could pass by measuring nothing: a counter that never moves satisfies
`after == before`. Two cases were added to prove the instrument discriminates — the count rises on a
deliberate allocation, and it rises when the render path really does allocate.

The buffers were already members reserved at registration time, so Step 3 changed no code: every
accumulator is filled in `add_bus` on the engine thread. Measured result: **zero allocations across
200 blocks**, and zero across 50 blocks draining a foreign member.

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_clock.cpp host/include/spectra_host/audio_clock.h host/tests/test_audio_clock_rt.cpp host/CMakeLists.txt
git commit -m "fix(audio): the clock thread stops allocating and stops locking"
```

---

### Task 10: FFmpeg in the test target

**Files:**
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: nothing.
- Produces: `AVFORMAT_LIBRARY`, `AVCODEC_LIBRARY`, `AVUTIL_LIBRARY`, `SWRESAMPLE_LIBRARY` and
  `FFMPEG_INCLUDE_DIR` available to both `spectra-host-tests` and `spectra-obs`.

Today only `avformat` is found, and only inside `if(BUILD_SPECTRA_PLUGIN)`
(`host/CMakeLists.txt:213-218`). Task 11 needs the decoder and the resampler, and needs them in the
offline test target.

- [ ] **Step 1: Move the FFmpeg discovery above the plugin block**

Place immediately after `add_subdirectory(${CORE_DIR} ...)`:

```cmake
# FFmpeg from the prebuilt obs-deps: OBS loads the same DLLs in-process, so the
# plugin and the tests must decode with the same libraries the product plays with.
# Not REQUIRED here: the test target has always configured without obs-deps, and
# making it mandatory would break `cmake -S host -B host/build` on a machine that
# only runs the offline suite. Without it, the FFmpeg-backed pieces drop out and
# everything above the decode boundary still builds and runs.
find_path(FFMPEG_INCLUDE_DIR libavformat/avformat.h)
find_library(AVFORMAT_LIBRARY avformat)
find_library(AVCODEC_LIBRARY avcodec)
find_library(AVUTIL_LIBRARY avutil)
find_library(SWRESAMPLE_LIBRARY swresample)
if(FFMPEG_INCLUDE_DIR AND AVFORMAT_LIBRARY AND AVCODEC_LIBRARY AND AVUTIL_LIBRARY AND SWRESAMPLE_LIBRARY)
    set(SPECTRA_HAVE_FFMPEG ON)
    set(SPECTRA_FFMPEG_LIBS ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY})
else()
    set(SPECTRA_HAVE_FFMPEG OFF)
    message(STATUS "spectra: FFmpeg not found; the decode tests are excluded")
endif()
```

- [ ] **Step 2: Link them into both targets**

Add to the test target, after its existing `target_link_libraries`:

```cmake
if(SPECTRA_HAVE_FFMPEG)
    target_sources(spectra-host-tests PRIVATE
        src/ffmpeg_audio_source.cpp
        tests/wav_fixtures.cpp
        tests/test_ffmpeg_audio_source.cpp
        tests/test_peaks_service.cpp
        src/peaks_service.cpp)
    target_include_directories(spectra-host-tests PRIVATE ${FFMPEG_INCLUDE_DIR} src)
    target_link_libraries(spectra-host-tests PRIVATE ${SPECTRA_FFMPEG_LIBS})
    target_compile_definitions(spectra-host-tests PRIVATE SPECTRA_HAVE_FFMPEG=1)
endif()
```

In the plugin block, replace `${AVFORMAT_LIBRARY}` with `${SPECTRA_FFMPEG_LIBS}` and delete the now
duplicated `find_path`/`find_library` lines. The plugin **does** require FFmpeg: add
`if(NOT SPECTRA_HAVE_FFMPEG) message(FATAL_ERROR ...)` inside `if(BUILD_SPECTRA_PLUGIN)`, so the
requirement lands where it is real.

The tasks that add those files to the build (11, 17) add them **inside this guard**, not to the
unconditional list.

- [ ] **Step 3: Configure and build to verify discovery works**

```
cmake -S host -B host/build && cmake --build host/build --config Debug
```

Expected: configures without `Could NOT find`. If it fails, the obs-deps prefix is missing — pass it
with `-DCMAKE_PREFIX_PATH=<obs-deps path>`, the same one `docs/build-notes.md` records for the
plugin build, and record the exact invocation in that file.

- [ ] **Step 4: Run the whole suite to verify nothing regressed**

```
./host/build/Debug/spectra-host-tests.exe
```

Expected: same case count as before this task, all passing.

- [ ] **Step 5: Commit**

```bash
git add host/CMakeLists.txt docs/build-notes.md
git commit -m "build: the tests decode with the same libraries the product plays with"
```

---

### Task 11: FfmpegAudioSource

**Files:**
- Create: `host/src/ffmpeg_audio_source.h`, `host/src/ffmpeg_audio_source.cpp`
- Create: `host/tests/test_ffmpeg_audio_source.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 2, 10.
- Produces: `class FfmpegAudioSource : public AudioSource` with
  `static std::unique_ptr<FfmpegAudioSource> open(const std::string& file, std::uint32_t mix_rate, std::size_t mix_channels)`
  returning `nullptr` when the file cannot be opened.

- [ ] **Step 1: Write the failing test**

The suite needs material. `poc/tools/` holds the eight generated wav files, but `poc/` is ignored, so
these tests write their own into a temporary directory.

Create `host/tests/wav_fixtures.h` first, with two functions the later tasks also use:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <filesystem>

namespace spectra::host {

// Writes a 16-bit PCM wav whose sample i holds (i % 32768)/32768 in every
// channel, so a test can name the exact sample it expects instead of only that
// audio arrived. The modulo is not decoration: a plain ramp leaves int16 range
// at sample 32768, and every assertion above that index would be reading a
// wrapped value while claiming to read the ramp.
std::filesystem::path write_ramp_wav(std::uint32_t rate, std::uint16_t channels,
                                     std::int64_t frames);

// Silence with one full-scale sample at `spike_at`, for asserting that a
// transient lands on the same index in the peaks and in the delivery. Silence
// rather than a ramp so the loudest bin is the spike's and nothing else.
std::filesystem::path write_silence_wav_with_spike(std::uint32_t rate, std::uint16_t channels,
                                                   std::int64_t frames, std::int64_t spike_at);

}   // namespace spectra::host
```

Implement them in `host/tests/wav_fixtures.cpp` writing a plain 44-byte RIFF header followed by
interleaved `int16` samples, into `std::filesystem::temp_directory_path()`. Add both files to
`host/CMakeLists.txt`.

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <ffmpeg_audio_source.h>

#include <filesystem>

using namespace spectra::host;

TEST_CASE("opening a missing file returns null instead of throwing") {
    REQUIRE(FfmpegAudioSource::open("does-not-exist.wav", 48000, 2) == nullptr);
}

TEST_CASE("a 48 kHz file is delivered without resampling") {
    auto path = write_ramp_wav(48000, 2, 48000);   // 1 second
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->rate() == 48000);
    REQUIRE(s->channels() == 2);
    REQUIRE(s->length() == 48000);
    std::vector<float> l(4), r(4);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(4, out) == 4);
    REQUIRE(l[0] == Catch::Approx(0.0f).margin(1e-6));
}

TEST_CASE("a 44.1 kHz file is resampled to the mix rate") {
    auto path = write_ramp_wav(44100, 2, 44100);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->rate() == 48000);
    // One second in, one second out, within a resampler tail.
    REQUIRE(s->length() >= 47900);
    REQUIRE(s->length() <= 48100);
}

TEST_CASE("a mono file arrives on every channel of the mix") {
    auto path = write_ramp_wav(48000, 1, 4800);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->channels() == 2);
    std::vector<float> l(8), r(8);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(8, out) == 8);
    REQUIRE(l[5] == Catch::Approx(r[5]));
}

TEST_CASE("seeking lands on the exact sample even past a packet boundary") {
    // The reason positioning decodes forward from the previous packet: a
    // container seek is packet-granular, and 40001 is not a packet boundary.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    REQUIRE(s->seek(40001));
    std::vector<float> l(2), r(2);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(2, out) == 2);
    // The ramp wraps every 32768 samples, so sample 40001 holds 7233/32768.
    REQUIRE(l[0] == Catch::Approx(7233.0f / 32768.0f).margin(1e-4));
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "ffmpeg_audio_source.h"`.

- [ ] **Step 3: Implement**

`open` runs `avformat_open_input`, `avformat_find_stream_info`, picks the best audio stream, opens
the decoder, and builds a `SwrContext` to the mix rate, mix channel layout and `AV_SAMPLE_FMT_FLTP`.
`swr_convert` handles rate, channel mapping and downmix — do not write a matrix.

`read` pulls packets, decodes frames, honours `AV_PKT_DATA_SKIP_SAMPLES` by discarding the declared
lead-in, feeds the resampler and copies out. `length()` converts the stream duration through
`samples_from_ms` at the mix rate, or `-1` if the container does not declare one.

`seek` calls `av_seek_frame` with `AVSEEK_FLAG_BACKWARD` to the packet before the target, flushes the
decoder and the resampler, then decodes forward and discards until the exact index. Position 0 is the
first sample after the FFmpeg skip: that is the definition the peaks service shares.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*ffmpeg*" "*resampled*" "*mono file*" "*exact sample*"
```

Expected: 5 test cases pass.

- [ ] **Step 5: Commit**

```bash
git add host/src/ffmpeg_audio_source.h host/src/ffmpeg_audio_source.cpp host/tests/test_ffmpeg_audio_source.cpp host/CMakeLists.txt
git commit -m "feat(audio): exact positioning whatever the container grants"
```

---

### Task 11b: Continuous varispeed

**Files:**
- Modify: `host/src/ffmpeg_audio_source.h`, `host/src/ffmpeg_audio_source.cpp`
- Modify: `host/tests/test_ffmpeg_audio_source.cpp`

**Interfaces:**
- Consumes: Task 11.
- Produces: `void FfmpegAudioSource::set_rate(double rate)`, folding the varispeed into the
  resampler ratio. `rate` stays a `double` all the way down: the integer 1..200 clamp of
  `speed_percent` (`real_obs_backend.cpp:60-63`) has no counterpart here.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("double speed consumes twice the file for the same block") {
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    s->set_rate(2.0);
    std::vector<float> l(1024), r(1024);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(1024, out) == 1024);          // the block size never changes
    // Output sample 1000 is file sample 2000, so its value is 2000/32768.
    REQUIRE(l[1000] == Catch::Approx(2000.0f / 32768.0f).margin(1e-3));
}

TEST_CASE("varispeed accepts a rate that is not a whole percent") {
    // 1.37 is not expressible as an integer speed_percent; C1 has no such clamp.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    s->set_rate(1.37);
    std::vector<float> l(1024), r(1024);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(s->read(1024, out) == 1024);
    REQUIRE(l[1000] == Catch::Approx(1370.0f / 32768.0f).margin(2e-3));
}

TEST_CASE("varispeed does not change the reported rate") {
    // The block clock is unaffected: what varies is how much file feeds a block.
    auto path = write_ramp_wav(48000, 2, 96000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    s->set_rate(0.5);
    REQUIRE(s->rate() == 48000);
}
```

- [ ] **Step 2: Run to verify it fails**

Expected: FAIL to compile, `class "FfmpegAudioSource" has no member "set_rate"`.

- [ ] **Step 3: Implement**

`set_rate` rebuilds the `SwrContext` with the input rate divided by `rate` while the output rate
stays the mix rate, then flushes. Guard against non-positive values by clamping to a small epsilon.
Positioning stays in **output** samples: `seek(index)` means the index in what the reader delivers,
so a rate change while playing does not move the playhead.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*speed*" "*varispeed*"
```

Expected: 3 test cases pass.

**Two things this task had to settle, s119.** The ratio goes the other way round from the obvious
reading: to play faster the resampler is told the input is **faster** than it is, so the same block
of output eats more file. And `length()` now reports **delivered** samples, so it shrinks with the
speed — two seconds of file at double speed is one second of delivery, and the engine counts what
the reader hands out. A fourth case covers that; the plan's three did not.

**A limit, stated rather than hidden**: all four cases set the speed at position 0. Changing it
mid-play keeps the decoder where it is but re-anchors the output-index mapping, so a `seek` issued
after a mid-play speed change is only as exact as that new mapping. Nothing exercises it yet.

- [ ] **Step 5: Commit**

```bash
git add host/src/ffmpeg_audio_source.h host/src/ffmpeg_audio_source.cpp host/tests/test_ffmpeg_audio_source.cpp
git commit -m "feat(audio): varispeed stops being an integer percent"
```

---

### Task 12: One derivation of the duration

**Files:**
- Modify: `host/src/real_obs_backend.cpp:161-169` (`probe_duration`)
- Modify: `host/tests/test_ffmpeg_audio_source.cpp` (the new case decodes, so it belongs with the
  other decode cases and inside the `SPECTRA_HAVE_FFMPEG` guard)

**Interfaces:**
- Consumes: Task 11.
- Produces: `probe_duration` answering from `FfmpegAudioSource::open(...)->length()` through
  `ms_from_samples`, so the engine's timing and the reader's material come from one derivation.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("probed duration matches what the reader delivers") {
    auto path = write_ramp_wav(48000, 2, 72000);    // 1.5 s
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    std::int64_t delivered = 0;
    std::vector<float> l(1024), r(1024);
    float* out[2] = {l.data(), r.data()};
    for (;;) {
        std::size_t n = s->read(1024, out);
        delivered += static_cast<std::int64_t>(n);
        if (n < 1024) break;
    }
    REQUIRE(ms_from_samples(delivered, 48000) == spectra::Ms{1500});
}
```

- [ ] **Step 2: Run to verify it fails**

Expected: FAIL if `length()` and the delivered count disagree — which is the discrepancy this task
exists to remove.

- [ ] **Step 3: Rewrite `probe_duration`, and keep the plugin building**

Replace the direct `avformat_open_input` block with a call to `FfmpegAudioSource::open` at the mix
rate and `ms_from_samples(source->length(), mix_rate)`. Keep the early return of `std::nullopt` for a
file that will not open, which is what marks the cue broken.

`real_obs_backend.cpp` belongs to the **plugin** target, and this is the first task that makes it
depend on a file the plugin does not compile yet. Add to the `spectra-obs` source list now:

```cmake
        src/ffmpeg_audio_source.cpp
```

Without it the offline suite stays green and the plugin stops linking — a break that would not show
up until Task 15 tries to build it.

- [ ] **Step 4: Run the whole suite**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe
```

Expected: all green, including the existing `test_audio_cue.cpp` duration cases.

- [ ] **Step 5: Commit**

```bash
git add host/src/real_obs_backend.cpp host/tests/test_ffmpeg_audio_source.cpp
git commit -m "fix(audio): the duration and the material stop being two derivations"
```

---

### Task 13: The playback contract, extracted

**Files:**
- Create: `host/include/spectra_host/playback.h`
- Modify: `host/include/spectra_host/media_playback.h` (make `MediaPlayback` implement it)
- Modify: `host/src/video_cue.cpp` and `host/src/audio_cue.cpp` (type of `mp_` only)
- Modify: `host/tests/test_audio_cue.cpp`, `host/tests/test_video_cue.cpp` if they name the type

**Interfaces:**
- Consumes: nothing.
- Produces: `class Playback` with the fifteen members **`audio_cue`** uses: `create_for_bus`,
  `attach_send`, `set_master`, `apply_in_point`, `arm_volume_fade`, `stop`, `pause`, `resume`,
  `seek`, `devamp`, `vamping`, `loops_done`, `loops_total`, `media_time`, `update`.

`create` — the channel-pool path — is **not** in the contract. Verified: `audio_cue.cpp:22`
constructs `mp_(obs)` with no pool and only ever calls `create_for_bus`, while `video_cue.cpp:25`
constructs `mp_(obs, pool)` and calls `create`. Channel mode is video's, so putting it in the
interface would force `AudioPlayback` to carry a member that can only ever fail.

This task changes no behaviour. It exists so Task 14 can add a second implementation without
touching video.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("media playback satisfies the playback contract") {
    FakeObsBackend obs;
    std::unique_ptr<Playback> p = std::make_unique<MediaPlayback>(obs);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(p->create_for_bus("spectra_audio", s, [] {}));
    REQUIRE(p->media_time().has_value());
    p->stop();
}
```

- [ ] **Step 2: Run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/playback.h"`.

- [ ] **Step 3: Extract the interface**

Write `playback.h` with the pure virtual members, make `MediaPlayback` inherit it and mark those
members `override`. Change no bodies. In `audio_cue.cpp` and `video_cue.cpp`, leave `mp_` as a
concrete `MediaPlayback` for now — only the header relationship changes in this task.

- [ ] **Step 4: Run the whole suite**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe
```

Expected: the same case count as before plus one, all passing. This is a refactor: any behaviour
change here is a bug.

**The contract is eighteen members, not fifteen** (counted in s119 against `audio_cue.cpp`, not
estimated). The three the plan missed are `plays_done`, `region_consumed` and `volume`. Leaving them
out would not have failed here — it would have failed in Task 14, when `AudioPlayback` could not
stand in for what `audio_cue` actually calls.

The contract test went into `test_media_playback.cpp`, where the fake backend and the type already
live, rather than into `test_audio_cue.cpp`.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/playback.h host/include/spectra_host/media_playback.h host/tests/test_audio_cue.cpp
git commit -m "refactor(audio): the contract video and audio share, named"
```

---

### Task 14: AudioPlayback

**Files:**
- Create: `host/include/spectra_host/audio_playback.h`, `host/src/audio_playback.cpp`
- Create: `host/tests/test_audio_playback.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 3-8, 13.
- Produces: `class AudioPlayback : public Playback` built from an `AudioClock&`, a `PrefetchPool&`
  and a factory `std::function<std::unique_ptr<AudioSource>(const std::string&)>` so tests inject
  `FakeAudioSource`.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_playback.h>

using namespace spectra;
using namespace spectra::host;

namespace {
// Returned by pointer: an AudioPlayback registers itself with the clock and the
// pool, so it must not be copied or moved after construction.
std::unique_ptr<AudioPlayback> make(AudioClock& c, PrefetchPool& p) {
    return std::make_unique<AudioPlayback>(
        c, p, [](const std::string&) -> std::unique_ptr<AudioSource> {
            return std::make_unique<FakeAudioSource>(480000, 48000, 2);
        });
}
}   // namespace

TEST_CASE("a started cue reaches its bus") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    c.render_block();
    REQUIRE(bus.blocks.size() == 1);
    REQUIRE(bus.blocks[0].left[10] == Catch::Approx(10.0f));
}

TEST_CASE("the in point is where the first sample comes from") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    s.start_ms = Ms{1000};                  // 48000 samples in
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    pb->apply_in_point();
    c.render_block();
    REQUIRE(bus.blocks[0].left[0] == Catch::Approx(48000.0f));
}

TEST_CASE("a seek does not pause anything") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    // seek is relative to the in point, the same convention as today's
    // MediaPlayback::seek, which seeks to t + start_ms_. Here start_ms is 0.
    pb->seek(Ms{2000});
    pb->update(Ms{0});                      // parameter changes land at a block boundary
    c.render_block();
    REQUIRE(bus.blocks[0].left[0] == Catch::Approx(96000.0f));
}

TEST_CASE("stop takes the voice out of the clock") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto pb = make(c, p);
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [] {}));
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    pb->set_master(1.0f);
    c.render_block();
    pb->stop();
    c.render_block();
    REQUIRE(bus.blocks[1].left[10] == Catch::Approx(0.0f));
}

TEST_CASE("a finished cue reports once through update") {
    AudioClock c(48000, 2);
    PrefetchPool p;
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    int finished = 0;
    auto pb = std::make_unique<AudioPlayback>(
        c, p, [](const std::string&) -> std::unique_ptr<AudioSource> {
            return std::make_unique<FakeAudioSource>(512, 48000, 2);
        });
    MediaSettings s;
    s.file = "x.wav";
    REQUIRE(pb->create_for_bus("spectra_audio", s, [&] { ++finished; }));
    pb->attach_send(SourceHandle{&bus}, 1.0f);
    c.render_block();
    REQUIRE(finished == 0);                 // the clock never calls up
    pb->update(Ms{0});
    REQUIRE(finished == 1);
    pb->update(Ms{5});
    REQUIRE(finished == 1);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/audio_playback.h"`.

- [ ] **Step 3: Implement**

`create_for_bus` builds the source through the factory, converts `MediaSettings` into a
`ReaderRegion` with `samples_from_ms` at the mix rate, constructs the reader, primes it, registers it
with the pool, wraps it in a `CueVoice` and registers that with the clock. It returns false when the
source will not open or priming fails.

`seek`, `set_master`, `arm_volume_fade`, `pause`, `resume`, `devamp` push onto the clock's
block-boundary command queue. `update(engine_now)` drains the counters and events the audio thread
produced and fires `on_finished` exactly once. `media_time()` returns
`ms_from_samples(reader.position() - region.in, mix_rate)`.

`apply_in_point()` becomes a position assignment: no pause, no seek dance.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*cue reaches*" "*in point is*" "*does not pause*" "*out of the clock*" "*reports once*"
```

Expected: 5 test cases pass.

**The block-boundary command queue did not exist, and one command cannot use it** (s119). The queue
is now a fixed ring inside `CueVoice`, drained at the top of `render`, carrying master, devamp,
pause, resume and fade. A fade's curve is owned by four slots in `AudioPlayback`, because a `Curve`
holds a vector and copying one on the clock thread would allocate.

**`seek` is the exception, and the plan's own case is what showed it.** Repositioning outside the
ring leaves the reader unprimed, and priming is I/O: posting a seek to the clock would have it find
an unprimed reader and emit an underrun, so the case asking to hear sample 96000 would have heard
silence. `seek` instead suspends the voice, does the reposition and the prime on the engine thread,
and unsuspends. The suspend waits out a block already in flight, which is bounded by one block.

**Varispeed is not wired here.** `MediaSettings::rate` reaches `AudioPlayback` but the `AudioSource`
interface has no `set_rate` — only `FfmpegAudioSource` does. Task 16 is where the real factory is
built and where that connects.

Three cases were added: that a posted master is the gain the next block carries, that a paused cue
holds its position rather than advancing, and that a loop region declared in milliseconds wraps where
it should.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_playback.h host/src/audio_playback.cpp host/tests/test_audio_playback.cpp host/CMakeLists.txt
git commit -m "feat(audio): a cue that plays without a media source behind it"
```

---

### Task 15: ObsSourceSink, and on_member_audio stops mixing

**Files:**
- Create: `host/src/obs_source_sink.h`, `host/src/obs_source_sink.cpp`
- Modify: `host/src/real_obs_backend.cpp` (`on_member_audio` around `:563-640`, `create_bus` at
  `:365`, `attach_to_bus` at `:455-457`)
- Modify: `host/CMakeLists.txt` (plugin target only)

**Interfaces:**
- Consumes: Task 8.
- Produces: `class ObsSourceSink : public BusSink` holding an `obs_source_t*`, applying bus volume
  and balance and calling `obs_source_output_audio`, plus the bench tap that
  `real_obs_backend.cpp:636` writes today.

This task has no offline test: it is the far side of the `BusSink` boundary. It is verified by the
smoke in Task 19.

- [ ] **Step 1: Write ObsSourceSink**

Move the tail of today's `on_member_audio` — the balance application at `:619-628`, the
`obs_source_audio` fill at `:630-635`, the tap at `:636` and the `obs_source_output_audio` at `:637`
— into `ObsSourceSink::emit_block`, taking the timestamp from the argument instead of
`audio->timestamp`.

- [ ] **Step 2: Gut on_member_audio**

What stays: push the incoming frames into the member's ring with its gain and pan, exactly as
`:585-593` does today. What goes: `is_clock`, the mix accumulation at `:596-615`, the balance, the
tap and the output — all of that now belongs to the clock and the sink.

The function is now only the door foreign audio comes in through.

- [ ] **Step 3: Put the engine inside the plugin**

`add_library(spectra-obs MODULE ...)` lists its sources **explicitly**, and none of the files written
in Tasks 3-17 are in that list. Without this step the plugin builds clean and ships without the
engine it is supposed to run — the kind of failure that looks like a runtime bug.

Add to the `spectra-obs` source list:

```cmake
        src/audio_reader.cpp
        src/prefetch_pool.cpp
        src/cue_voice.cpp
        src/audio_routing.cpp
        src/audio_clock.cpp
        src/audio_faults.cpp
        src/audio_playback.cpp
        src/ffmpeg_audio_source.cpp
        src/obs_source_sink.cpp
        src/peaks_service.cpp
```

`audio_faults.cpp`, `audio_playback.cpp` and `peaks_service.cpp` do not exist yet at this point in
the plan: add each line in the task that creates its file, and use this list as the checklist that
none was forgotten.

- [ ] **Step 4: Build the plugin**

```
cmake -S host -B host/build-plugin -DBUILD_SPECTRA_PLUGIN=ON
cmake --build host/build-plugin --config RelWithDebInfo
```

Expected: builds clean. Follow `docs/build-notes.md` for the obs-deps prefix and the Qt path.

- [ ] **Step 5: Run the offline suite to confirm nothing else moved**

```
./host/build/Debug/spectra-host-tests.exe
```

Expected: unchanged, all green. `real_obs_backend.cpp` is not in the test target, so this only
guards against collateral edits.

**This task and Task 16 contradict each other, and s119 resolved it in favour of 16.** Step 2 here
says to gut the mixing out of `on_member_audio`; Task 16 says that with the tap closed
"`on_member_audio` mixes as before". Both cannot hold. The old path **stays**, and the callback
branches on `c1_enabled()` — which is also the only arrangement that lets Task 19 compare the two
chains and Task 20 retire the old one on evidence rather than on faith.

`c1_tap_from_env` and `c1_enabled` were therefore written here, in `src/c1_tap.{h,cpp}`, because this
task needs them; Task 16 keeps their tests and the cue-side factory.

**Where the clock lives**: in `RealObsBackend`, with the buses it feeds, not in `plugin_main`. The
buses, their sinks and the foreign members all register against it, and all three are owned there.
`plugin_main` gets at it through `audio_clock()` and `prefetch_pool()`.

Foreign members are registered on `attach_to_bus` and dropped on `detach_from_bus` **after** the
capture callback is removed, so the clock is never handed a member whose next push is in flight.

- [ ] **Step 6: Commit**

```bash
git add host/src/obs_source_sink.h host/src/obs_source_sink.cpp host/src/real_obs_backend.cpp host/CMakeLists.txt
git commit -m "refactor(audio): the bus mixer moves out of the capture callback"
```

---

### Task 16: The temporary tap, and audio_cue picks a path

**Files:**
- Modify: `host/src/plugin_main.cpp`, `host/src/audio_cue.cpp`
- Create: `host/tests/test_audio_cue_c1.cpp`
- Modify: `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 13, 14, 15.
- Produces: `bool c1_tap_from_env(const char* value)` (pure, testable), `bool c1_enabled()` reading
  `SPECTRA_C1` through it once into a function-local static, and an `audio_cue` that takes a
  `std::function<std::unique_ptr<Playback>()>` instead of building its playback itself.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("the tap reads the environment once and only opens on an explicit value") {
    // Asserting the parse, not a function against its own argument: the second
    // is a test that cannot fail.
    REQUIRE(c1_tap_from_env(nullptr) == false);
    REQUIRE(c1_tap_from_env("") == false);
    REQUIRE(c1_tap_from_env("0") == false);
    REQUIRE(c1_tap_from_env("1") == true);
    REQUIRE(c1_tap_from_env("on") == true);
}

TEST_CASE("audio cue uses whichever playback its factory returns") {
    // The cue must not know which chain it got: that is what lets the tap decide
    // once at startup instead of per cue.
    FakeObsBackend obs;
    BusManager buses(obs);
    int built = 0;
    auto factory = [&]() -> std::unique_ptr<Playback> {
        ++built;
        return std::make_unique<MediaPlayback>(obs);
    };
    AudioParams p;
    p.file = "x.wav";
    auto cue = make_audio_cue(obs, buses, p, factory);
    REQUIRE(cue->start());
    REQUIRE(built == 1);
}
```

- [ ] **Step 2: Run to verify it fails**

Expected: FAIL to compile, `identifier "c1_tap_from_env" is undefined`.

- [ ] **Step 3: Implement**

`c1_enabled()` reads the environment once into a function-local static. `audio_cue`'s constructor
takes a factory that returns a `std::unique_ptr<Playback>`; `plugin_main` supplies the one matching
the tap, and also starts `AudioClock` and `PrefetchPool` only when C1 is on. With the tap closed,
`AudioClock` never starts and `on_member_audio` mixes as before.

Record the variable and both paths in `docs/build-notes.md`.

- [ ] **Step 4: Run the whole suite**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe
```

Expected: all green.

- [ ] **Step 5: Commit**

```bash
git add host/src/plugin_main.cpp host/src/audio_cue.cpp host/tests/test_audio_cue_c1.cpp host/CMakeLists.txt docs/build-notes.md
git commit -m "feat(audio): one tap selects the chain for the whole session"
```

---

### Task 16b: What the engine hears about defects

**Files:**
- Create: `host/include/spectra_host/audio_faults.h`, `host/src/audio_faults.cpp`
- Create: `host/tests/test_audio_faults.cpp`
- Modify: `host/src/audio_clock.cpp`, `host/src/audio_playback.cpp`, `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 8, 14.
- Produces: `struct UnderrunRun { void* voice; std::uint64_t first_block; std::uint64_t blocks; };`
  and `class FaultCollector` with `void note_underrun(void* voice, std::uint64_t block)` (called on
  the clock thread, allocation free), `std::vector<UnderrunRun> drain()` (called from `update()`).

The spec requires one log entry per contiguous run, not one per block: a sustained underrun is 47
blocks a second, and a defect that floods the log hides the others.

- [ ] **Step 1: Write the failing test**

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_faults.h>

using namespace spectra::host;

TEST_CASE("a sustained underrun is one entry with its length") {
    int voice = 0;
    FaultCollector f;
    for (std::uint64_t b = 100; b < 147; ++b) f.note_underrun(&voice, b);
    auto runs = f.drain();
    REQUIRE(runs.size() == 1);
    REQUIRE(runs[0].first_block == 100);
    REQUIRE(runs[0].blocks == 47);
}

TEST_CASE("a gap starts a new run") {
    int voice = 0;
    FaultCollector f;
    f.note_underrun(&voice, 10);
    f.note_underrun(&voice, 11);
    f.note_underrun(&voice, 40);
    auto runs = f.drain();
    REQUIRE(runs.size() == 2);
    REQUIRE(runs[0].blocks == 2);
    REQUIRE(runs[1].first_block == 40);
}

TEST_CASE("two voices are counted apart") {
    int a = 0, b = 0;
    FaultCollector f;
    f.note_underrun(&a, 10);
    f.note_underrun(&b, 10);
    f.note_underrun(&a, 11);
    auto runs = f.drain();
    REQUIRE(runs.size() == 2);
}

TEST_CASE("draining twice does not report the same run again") {
    int voice = 0;
    FaultCollector f;
    f.note_underrun(&voice, 10);
    REQUIRE(f.drain().size() == 1);
    REQUIRE(f.drain().empty());
}

TEST_CASE("a run still open is reported once it closes") {
    // A run in progress must not be reported half-measured every tick.
    int voice = 0;
    FaultCollector f;
    f.note_underrun(&voice, 10);
    f.drain();
    f.note_underrun(&voice, 11);
    REQUIRE(f.drain().empty());          // same run, already reported open
    f.close_open_runs(12);
    auto runs = f.drain();
    REQUIRE(runs.size() == 1);
    REQUIRE(runs[0].blocks == 2);
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "spectra_host/audio_faults.h"`.

- [ ] **Step 3: Implement**

`note_underrun` writes into a fixed-size array of open runs indexed by voice — reserved when the
voice registers, so the clock thread allocates nothing. A block number that is not the previous one
plus one closes the open run and starts another. `drain()` moves the closed runs out under the same
publication scheme the routing table uses.

Wire it in: `AudioClock::render_block` calls `note_underrun` when a voice's read returns
`ReadState::underrun`, and `AudioPlayback::update` drains and reports through
`ObsBackend::set_error_reporter` and the event log, with the cue id, the first block and the length.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*underrun*" "*run*"
```

Expected: 5 test cases pass.

**One collector serves every cue, so `drain()` alone is not enough** (s119). Two playbacks calling
it would consume each other's runs and the first to tick would swallow the rest; `drain_for(voice)`
was added, with a case for it. The collector lives in `AudioClock`, which is what sees the underrun.

`ObsBackend::set_error_reporter` is not what this goes through: the reporter is a hook on
`AudioPlayback`, and `plugin_main` wires it to `blog` when the tap is open. A seventh case drives the
whole chain — reader dry, voice, clock, collector, playback — and gets **one** report of two blocks
for two dry blocks.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_faults.h host/src/audio_faults.cpp host/src/audio_clock.cpp host/src/audio_playback.cpp host/tests/test_audio_faults.cpp host/CMakeLists.txt
git commit -m "feat(audio): a dry ring is reported once, with its length"
```

---

### Task 16c: Surviving a change of mix format

**Files:**
- Modify: `host/src/real_obs_backend.cpp`, `host/src/audio_clock.cpp`
- Modify: `host/tests/test_audio_clock.cpp`

**Interfaces:**
- Consumes: Task 8.
- Produces: `void AudioClock::reconfigure(std::uint32_t rate, std::size_t channels)`, which stops
  the clock, drops every ring, reopens every source at the new format and restarts.

`mix_rate_` and `mix_channels_` are captured when a bus is created (`real_obs_backend.cpp`,
`create_bus`). Change the audio settings in OBS while running and every ring holds the old format.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("reconfiguring the clock rebuilds at the new format") {
    AudioClock c(48000, 2);
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    c.render_block();
    REQUIRE(bus.blocks[0].left.size() == 1024);
    c.reconfigure(44100, 2);
    c.set_anchor(0);
    c.render_block();
    // The block is still 1024 frames; what changed is how long it lasts.
    REQUIRE(bus.blocks[1].left.size() == 1024);
    REQUIRE(c.timestamp_for(1) == 1024ull * 1'000'000'000ull / 44100ull);
}
```

- [ ] **Step 2: Run to verify it fails**

Expected: FAIL to compile, `class "AudioClock" has no member "reconfigure"`.

- [ ] **Step 3: Implement**

`reconfigure` stops the thread, tells every registered voice to drop and re-prime its reader at the
new rate and channel count, resets the block counter and the anchor, then restarts. Call it from the
OBS audio-reset path in `real_obs_backend.cpp`, next to where `create_bus` reads
`obs_get_audio_info`.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*reconfigur*"
```

Expected: 1 test case passes.

**The clock cannot rebuild a voice on its own** (s119): reopening a source needs the factory, which
lives with the playback. `reconfigure` therefore stops, rebuilds its own buffers and the foreign
rings, and calls a hook each `AudioPlayback` registers; the playback reopens at the new rate and
puts the playhead back.

**And it puts it back in milliseconds, not samples**, because a sample index means nothing across a
rate change. That costs up to a millisecond in each direction: 21 ms of 48000ths comes back as
sample 926 of 44100ths, which reads as 20 ms. A second case covers the playback side and asserts the
tolerance rather than pretending it is exact.

**The reconfigure fires where the format is read**, in `create_bus`, and only when the format
actually differs from the one already in hand.

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_clock.cpp host/include/spectra_host/audio_clock.h host/src/real_obs_backend.cpp host/tests/test_audio_clock.cpp
git commit -m "feat(audio): a mix format change rebuilds instead of rotting"
```

---

### Task 17: Peaks from the host

**Files:**
- Create: `host/src/peaks_service.h`, `host/src/peaks_service.cpp`
- Create: `host/tests/test_peaks_service.cpp`
- Modify: `host/src/bridge_routes.cpp` (add the endpoint), `host/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 1, 11.
- Produces: `struct PeakBin { float min; float max; };` and
  `std::vector<PeakBin> compute_peaks(AudioSource&, std::size_t bins, std::size_t channel)`, served
  at `GET /api/peaks?cue=<id>&bins=<n>`.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("peaks come from the same samples the reader plays") {
    // The invariant: a transient sits in the same index in the drawing and in
    // the delivery. Two decoders cannot promise that; one can.
    auto path = write_silence_wav_with_spike(48000, 2, 48000, /*spike_at=*/24000);
    auto s = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s != nullptr);
    auto bins = compute_peaks(*s, 100, 0);
    REQUIRE(bins.size() == 100);
    // 24000 of 48000 samples over 100 bins is bin 50.
    std::size_t loudest = 0;
    for (std::size_t i = 1; i < bins.size(); ++i)
        if (bins[i].max > bins[loudest].max) loudest = i;
    REQUIRE(loudest == 50);

    auto s2 = FfmpegAudioSource::open(path.string(), 48000, 2);
    REQUIRE(s2->seek(24000));
    std::vector<float> l(1), r(1);
    float* out[2] = {l.data(), r.data()};
    s2->read(1, out);
    REQUIRE(l[0] == Catch::Approx(1.0f).margin(0.01));
}
```

- [ ] **Step 2: Add to the build and run to verify it fails**

Expected: FAIL to compile, `cannot open source file "peaks_service.h"`.

- [ ] **Step 3: Implement**

`compute_peaks` reads the source straight through in blocks, tracking min and max per bin. The
endpoint resolves the cue's file, opens an `FfmpegAudioSource` at the mix rate, computes the bins and
answers JSON `{"rate":48000,"length":48000,"bins":[[min,max],...]}`.

- [ ] **Step 4: Run the tests and verify they pass**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe "*peaks*"
```

Expected: 1 test case passes.

**This task found a defect in Task 11's `length()`** (s119). A case asserting that the last bin is
not left empty came back empty, and the binning was not the reason: the duration went through
milliseconds and truncated, so a file of 10007 samples declared itself as 9984. The reader's default
out point **is** that number, so every cue without an explicit out point stopped up to 48 samples
early — the same class of defect C1 exists to remove. The duration now rescales straight to samples
at the mix rate. Task 12's case did not catch it because 1.5 s is a whole number of milliseconds.

**The endpoint does not decode on the Qt thread.** `api_plugins` scans a few folders there and says
so; decoding a five-minute file would freeze every other request for seconds, next door to the known
defect where a serial write already freezes the bridge. The cue's file is resolved on the engine
thread, the decode runs on a worker, and the answer is written back on the Qt thread.

Two more cases: a silent file gives silent bins, and the route needs its token and its method.

- [ ] **Step 5: Commit**

```bash
git add host/src/peaks_service.h host/src/peaks_service.cpp host/src/bridge_routes.cpp host/tests/test_peaks_service.cpp host/CMakeLists.txt
git commit -m "feat(audio): the host draws the waveform from what it will play"
```

---

### Task 18: The UI stops decoding

**Files:**
- Modify: `host/data/ui/waveform_data.js:29-45`
- Modify or create: `host/data/ui/waveform_data.test.mjs`

**Interfaces:**
- Consumes: Task 17.
- Produces: `requestPeaks(cueId, target, fetchImpl)` — **the existing export name kept**, now
  fetching `/api/peaks` instead of `/api/media` plus `decodeAudioData`, and filling `target` with the
  same field names it fills today.

The module exports `setRedraw` and `requestPeaks` (`waveform_data.js:11`, `:16`), and `waveform.js:6`
imports `requestPeaks` while `app.js:22` imports `setRedraw`. Renaming either would mean editing
those callers; keeping the names means this task touches one file.

- [ ] **Step 1: Write the failing test**

```js
// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert";
import { requestPeaks } from "./waveform_data.js";

test("peaks come from the host endpoint, not from a browser decode", async () => {
  const calls = [];
  const fetchStub = async (url) => {
    calls.push(url);
    return { ok: true, json: async () => ({ rate: 48000, length: 96000, bins: [[-0.5, 0.5]] }) };
  };
  const target = {};
  await requestPeaks("cue-1", target, fetchStub);
  assert.ok(calls[0].startsWith("/api/peaks?cue=cue-1"));
  assert.equal(target.sampleRate, 48000);
  assert.equal(target.duration, 2);
  assert.equal(target.bins.length, 1);
});

test("a failed fetch leaves the target empty instead of throwing", async () => {
  const target = {};
  await requestPeaks("cue-1", target, async () => ({ ok: false }));
  assert.equal(target.sampleRate, 0);
  assert.equal(target.duration, 0);
});
```

- [ ] **Step 2: Run to verify it fails**

```
cd host/data/ui && node --test waveform_data.test.mjs
```

Expected: FAIL — `requestPeaks` still calls `fetch("/api/media...")` and `decodeAudioData`, so the
recorded URL is wrong and `AudioContext` is undefined in Node. Pass the file, not the directory: a
directory argument fails here.

- [ ] **Step 3: Implement**

Replace the `AudioContext` path (`waveform_data.js:29-45`) with a `fetch` of `/api/peaks`, taking
`fetchImpl` as an optional last argument defaulting to the global `fetch`, so the module stays
testable in Node. Keep every field name the drawing code reads. Delete the `audioCtx` global and the
`decodeAudioData` call.

Check `waveform.js` for anything that used `rawChannels` or `mono`: those came from the browser
decode and no longer exist. If it does use them, the endpoint must serve what it needs, and that is a
change to Task 17's response shape — go back and make it there, not with a shim here.

- [ ] **Step 4: Run the UI suite**

```
cd host/data/ui && node --test *.test.mjs
```

Expected: the previous count plus one, all passing.

**The plan's test is written against an API that does not exist** (s119). `requestPeaks(cueId,
target)` takes the **file path** as `target` — it is the cache key — and returns its entry
synchronously; it is not an async call filling an object. The cases were rewritten against the real
shape.

**And Step 3's own warning fired**: `waveform.js` does use `rawChannels` and `mono`, in the three
lines that redraw a zoomed window. So the endpoint grew a range, exactly as the step says it must —
`from`, `to` and `ch` on `/api/peaks`, with a channel below zero meaning the average of every
channel. The zoomed redraw is now a cached fetch instead of a synchronous recompute; while an answer
is in flight the rest of the drawing goes ahead and `setRedraw` brings the wave in.

**`peaks` and `channelPeaks` were computed and never read** — nothing outside `waveform_data.js`
touched them. They are gone with the decode.

**Left standing for Task 20**: `mixdown`, `computePeaks` and `computePeaksRange` in
`waveform_peaks.mjs` now have no caller but their own tests. Deleting them before the smoke has
confirmed the new path would remove the way back.

UI suite: **300 tests**, up from 295, all passing.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform_data.js host/data/ui/waveform_data.test.mjs
git commit -m "feat(ui): one decoder draws and plays"
```

---

### Task 19: The smoke inside OBS, against the acceptance thresholds

**Files:**
- Modify: `docs/archive/poc-resultados.md` (a new section for the product takes)
- Modify: `docs/build-notes.md` if the harness invocation changes

**Interfaces:**
- Consumes: everything above.
- Produces: measured numbers for the seven acceptance criteria in the spec.

This is the first task whose evidence cannot come from the offline suite. Everything before it is
green offline and **has never run inside OBS**.

- [ ] **Step 1: Deploy both sides and confirm each is current**

Build the plugin as in Task 15, copy it as `docs/build-notes.md` records, and **check the deployed
DLL's timestamp against the last C++ change**. Deploying the UI without the DLL is a failure mode
this project has hit before.

By this point Task 18 has changed `waveform_data.js` and Task 17 added the `/api/peaks` endpoint, so
**both sides move together**: a deployed UI asking an old DLL for peaks gets a 404 and draws
nothing, which looks like a waveform bug and is a deploy bug. Check both timestamps, not one.

- [ ] **Step 2: Take the four alternating takes**

Two with the tap closed and two open, relaunching OBS clean for each, with the same material,
the same region (1000-3000 ms) and the same analyzers as the sixth run:
`tools/audio_bench/derived_marks`, `compare_mix`, `seam_transients`.

Note that OBS keeps only ten logs: with more than ten launches the early takes lose theirs, which
cost repeated takes in s117.

- [ ] **Step 3: Read the seven criteria off the takes**

| Criterion | Threshold |
|---|---|
| In and out marks intact | ≥ 98 of 100 ms, both |
| Loop period | 2000,0 ms, no drift within the take |
| Seam transients | 0 |
| `Restarting source audio` | 0 |
| `adding N milliseconds of audio buffering` | 0 |
| Exactness against the expected concatenation | 0 discrepancies |
| N cues mixed on one bus | 0 discrepancies in the window |

Any criterion that misses is a finding, not a rounding: stop and diagnose before continuing.

- [ ] **Step 4: Record the numbers**

Write the section in `docs/archive/poc-resultados.md` with the same shape as the sixth and seventh runs:
what was measured, with what instrument, what the limits of the take are, and every defect found
while measuring.

- [ ] **Step 5: Commit**

```bash
git add docs/archive/poc-resultados.md docs/build-notes.md
git commit -m "docs(poc): C1 measured inside the product"
```

---

### Task 20: Retire the old audio path

**Files:**
- Modify: `host/include/spectra_host/media_playback.h`, `host/src/audio_cue.cpp`,
  `host/src/plugin_main.cpp`, `host/src/real_obs_backend.cpp`
- Modify: `state.md`

**Interfaces:**
- Consumes: Task 19 passing.

Do not start this task until every acceptance criterion in Task 19 is met. The tap is the only way
back.

- [ ] **Step 1: Remove the tap**

Delete `c1_enabled()` and its branch; `audio_cue` builds `AudioPlayback` unconditionally, and the
clock and pool always start.

- [ ] **Step 2: Delete the audio-side loop machinery**

From `media_playback.h`, remove what only the audio path used: `apply_in_point`'s pause/seek/resume
(`:102-104`), `seek()` (`:112-120`), `seek_file()` (`:363-374`), the region logic in `update()`
(`:184-212`). Keep every one of them working for video — if a member is shared, leave it and note in
the comment that it now serves video only.

Remove the `SPECTRA_LOOP_DEBUG` instrumentation. Decide `SPECTRA_DERIVE` explicitly: it is the bench
tap and the smoke uses it, so keep it and say so in the comment, or remove it and say why.

- [ ] **Step 3: Run everything**

```
cmake --build host/build --config Debug && ./host/build/Debug/spectra-host-tests.exe
cd host/data/ui && node --test *.test.mjs
```

Expected: both suites green, host case count above the 518 baseline.

- [ ] **Step 4: Update state.md**

Close in the TODO: the broken product loop, question 3 of round 5, the sink requirement from s114,
and the bus-goes-quiet limitation of `real_obs_backend.cpp:558-562`. Add the History entry for the
sessions this plan spans.

- [ ] **Step 5: Commit**

```bash
git add host/ state.md
git commit -m "refactor(audio): the seek dance leaves with the path that needed it"
```

---

## Notes for the executor

- **Run the tasks in document order.** Three were inserted during the plan's own review and carry
  letters — 11b, 16b, 16c — so the numbers the other tasks cite stay correct. A letter means "after
  the number it follows", nothing else.
- **Tasks 1-14, 16b, 17 and 18 are offline.** Tasks 15, 16, 16c, 19 and 20 touch the plugin target,
  which needs obs-deps and Qt; `docs/build-notes.md` has the invocations and the traps.
- **Steps whose implementation is prose, not code** — Tasks 5, 8, 9, 11, 14, 15, 16, 17 — give the
  exact signatures in their Interfaces block and the exact behaviour in the step. The tests are the
  specification: write them first, and let them tell you when the body is right.
- **Do not move anything out of `poc/` while a measuring run is open** — it breaks comparability.
- **A test that passes offline can still be wrong in the real path.** That is why Task 19 exists and
  why it comes before Task 20, not after.
- The spec is the argument for every decision here. When this plan and the spec disagree, the spec
  is right and the plan has a bug.
