// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_clock.h>

#include <memory>
#include <vector>

using namespace spectra::host;

TEST_CASE("timestamps come from an anchor plus a block number") {
    AudioClock c(48000, 2);
    c.set_anchor(1000000000ull);
    REQUIRE(c.timestamp_for(0) == 1000000000ull);
    // 1024 frames at 48 kHz is 21333333 ns; anchor plus n blocks, no accumulation.
    REQUIRE(c.timestamp_for(1) == 1000000000ull + 21333333ull);
    REQUIRE(c.timestamp_for(3) == 1000000000ull + 3ull * 1024ull * 1000000000ull / 48000ull);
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
    c.release_pending();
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
    c.release_pending();
    c.render_block();
    REQUIRE(a.blocks[0].left[100] == Catch::Approx(200.0f));
}

TEST_CASE("every bus in one block carries the same timestamp") {
    // Two buses fed by the same block are the same instant. Stamping them from
    // separate counters is how two outputs drift apart with nothing to show it.
    AudioClock c(48000, 2);
    FakeBusSink a, b;
    c.add_bus(&a, &a);
    c.add_bus(&b, &b);
    c.set_anchor(5000000000ull);
    c.render_block();
    c.render_block();
    REQUIRE(a.blocks[0].ts == b.blocks[0].ts);
    REQUIRE(a.blocks[1].ts == b.blocks[1].ts);
    REQUIRE(a.blocks[1].ts - a.blocks[0].ts == 21333333ull);
}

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
    REQUIRE(c.timestamp_for(1) == 1024ull * 1000000000ull / 44100ull);
}

TEST_CASE("a voice is silent until it is released") {
    // Registering makes a voice known, not audible. Preparing a cue costs a
    // file open and a prime, and a voice that went live at the end of its own
    // preparation started whenever that finished: measured in the product at
    // 0, +2048 and +3072 samples for three children of one timeline group,
    // which are supposed to start together.
    AudioClock c(48000, 2);
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    ReaderRegion rg;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
    rd->set_ring_capacity(4096);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    c.add_voice(&v, &v);
    c.set_sends(&v, {{&bus, 1.0f}});

    c.render_block();
    REQUIRE(bus.blocks[0].left[10] == 0.0f);

    c.release_pending();
    c.render_block();
    // Sample values are their own file index, so this is file position 10:
    // the voice starts where it was primed and nothing was consumed while it
    // waited.
    REQUIRE(bus.blocks[1].left[10] == Catch::Approx(10.0f));
}

TEST_CASE("voices released together start on the same block") {
    AudioClock c(48000, 2);
    FakeBusSink bus;
    c.add_bus(&bus, &bus);
    auto mk = [] {
        ReaderRegion rg;
        auto rd = std::make_unique<AudioReader>(
            std::make_unique<FakeAudioSource>(100000, 48000, 2), rg);
        rd->set_ring_capacity(4096);
        rd->prime();
        return std::make_unique<CueVoice>(std::move(rd), 48000);
    };
    auto first = mk();
    c.add_voice(first.get(), first.get());
    c.set_sends(first.get(), {{&bus, 1.0f}});
    // Blocks pass while the rest of the group is still being prepared.
    c.render_block();
    c.render_block();
    auto second = mk();
    c.add_voice(second.get(), second.get());
    c.set_sends(second.get(), {{&bus, 1.0f}});

    c.release_pending();
    c.render_block();
    // Both are at their own file position 10, so the sum is 20 and not the
    // 1034 + 10 of a first voice that had been running for two blocks.
    REQUIRE(bus.blocks[2].left[10] == Catch::Approx(20.0f));
}
