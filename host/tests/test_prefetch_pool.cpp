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

TEST_CASE("a streaming loop crosses its wrap without a gap") {
    // What the smoke in s119 heard: a region larger than the ring played to its
    // first wrap and then fell silent, because the wrap moves the playhead back
    // and refilling only ever moves forward. Bringing the reader back was the
    // pool's job, and it cost a block of silence every turn. The head of the
    // region is now held aside, so the wrap is served from RAM and the window
    // seeks back behind it.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 32768;     // four times the ring
    rg.play_count = 0;
    AudioReader r(std::make_unique<FakeAudioSource>(200000, 48000, 2), rg);
    r.set_ring_capacity(8192);
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());
    REQUIRE(r.loop_head_fill() == 2048);      // a quarter of the ring

    PrefetchPool pool;
    pool.add(&r);
    std::vector<float> l(1024), rr(1024);
    float* out[2] = {l.data(), rr.data()};
    // Thirty-two blocks of 1024 reach the loop end exactly; the next one wraps.
    for (int block = 0; block < 32; ++block) {
        while (pool.run_once() > 0) {}
        REQUIRE(r.read(1024, out) == AudioReader::ReadState::ok);
    }
    REQUIRE(r.position() == 32768);

    // The wrap, with the pool not yet back: served, and not a dry block.
    REQUIRE(r.read(1024, out) == AudioReader::ReadState::ok);
    REQUIRE(r.loops_done() == 1);
    REQUIRE(l[0] == 0.0f);
    REQUIRE(r.primed());

    // And the window comes back behind the playhead, so the join is served too.
    for (int block = 1; block < 8; ++block) {
        while (pool.run_once() > 0) {}
        REQUIRE(r.read(1024, out) == AudioReader::ReadState::ok);
        REQUIRE(l[0] == static_cast<float>(block * 1024));
    }
}
