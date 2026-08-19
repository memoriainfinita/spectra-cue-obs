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
    // The 16-frame block reaches the out point, so this same call reports the end.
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
