// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/prefetch_pool.h>

#include <memory>
#include <vector>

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

TEST_CASE("run once refills the reader it picked") {
    ReaderRegion rg;
    AudioReader a(std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    a.set_ring_capacity(1024);
    a.prime();
    PrefetchPool pool;
    pool.add(&a);
    std::vector<float> l(700), r(700);
    float* out[2] = {l.data(), r.data()};
    a.read(700, out);
    REQUIRE(a.ring_ahead() == 324);
    REQUIRE(pool.run_once());
    REQUIRE(a.ring_ahead() == 1024);
    REQUIRE(pool.pick() == nullptr);   // nothing is below half any more
    // The window moved instead of growing, and it still serves the playhead.
    std::vector<float> l2(4), r2(4);
    float* out2[2] = {l2.data(), r2.data()};
    REQUIRE(a.read(4, out2) == AudioReader::ReadState::ok);
    REQUIRE(l2[0] == 700.0f);
}

TEST_CASE("a streaming loop comes back after its wrap") {
    // What the smoke in s119 heard: a region larger than the ring played to its
    // first wrap and then fell silent, because the wrap moves the playhead back
    // and refilling only ever moves forward. The wrap drops the window, and the
    // pool is what brings the reader back.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 8192;      // four times the ring
    rg.play_count = 0;
    AudioReader r(std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    r.set_ring_capacity(2048);
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());

    PrefetchPool pool;
    pool.add(&r);
    std::vector<float> l(1024), rr(1024);
    float* out[2] = {l.data(), rr.data()};
    // Eight blocks of 1024 reach the loop end exactly; the ninth is the one
    // that wraps.
    for (int block = 0; block < 9; ++block) {
        while (pool.run_once() > 0) {}
        r.read(1024, out);
    }
    REQUIRE(r.loops_done() == 1);
    REQUIRE(r.position() == 0);
    // The wrap dropped a window that could not serve the new position.
    REQUIRE_FALSE(r.primed());
    while (pool.run_once() > 0) {}
    REQUIRE(r.primed());
    REQUIRE(r.read(4, out) == AudioReader::ReadState::ok);
    REQUIRE(l[0] == 0.0f);       // the second pass really starts at the top
    REQUIRE(l[3] == 3.0f);
}
