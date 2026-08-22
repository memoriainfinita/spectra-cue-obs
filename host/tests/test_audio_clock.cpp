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

// [!shouldfail]: the reproduction of a defect nobody has fixed yet, kept green
// by inversion so the suite stays honest -- it goes red the day the splice is
// gone, and that is when this tag comes off. Not exercised by the media source
// OBS decodes with today: nine takes in s129 reported 0 frames spliced.
TEST_CASE("a foreign member's delay does not grow with the jitter of its deliveries",
          "[!shouldfail]") {
    // A media source hands libobs whole decoded packets whenever the decoder
    // has them, so what reaches push_foreign in one block period is 1024 frames
    // only on average. The drain takes min(available, 1024) and pads the rest
    // of the block with silence, so a period that arrived short inserts that
    // silence INSIDE the stream: everything after it comes out later, and the
    // block that arrives long cannot take it back, because the drain is capped
    // at one block. The delay is therefore the running sum of the shortfalls,
    // and it only ever goes up.
    //
    // Deliveries here average exactly 1024 per period -- the source is not
    // slow, only uneven -- and three of them fall short of the backlog by 324,
    // 200 and 200 frames. This is the mechanism under test, not an underrun.
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    int foreign = 0;
    c.add_foreign(&foreign);
    c.set_sends(&foreign, {{&a, 1.0f}});

    const std::vector<std::size_t> deliveries = {
        1024, 1024, 700, 1348, 1024, 500, 1548, 1024, 300, 1748,
        1024, 1024, 900, 1148, 1024, 1024, 600, 1448, 1024, 1024};
    std::size_t total = 0;
    for (std::size_t n : deliveries) total += n;

    // Every frame carries its own ordinal, starting at 1, so silence is the one
    // value the stream never contains and a gap cannot be mistaken for content.
    std::vector<float> l, r;
    float next = 1.0f;
    for (std::size_t n : deliveries) {
        l.assign(n, 0.0f);
        for (std::size_t i = 0; i < n; ++i) l[i] = next++;
        r = l;
        const float* in[2] = {l.data(), r.data()};
        c.push_foreign(&foreign, in, n);
        c.render_block();
    }
    // Enough further blocks to drain whatever is still held.
    for (int i = 0; i < 8; ++i) c.render_block();

    std::vector<float> out;
    for (const auto& b : a.blocks) out.insert(out.end(), b.left.begin(), b.left.end());
    std::size_t first = 0;
    while (first < out.size() && out[first] == 0.0f) ++first;
    std::size_t last = out.size();
    while (last > first && out[last - 1] == 0.0f) --last;

    std::size_t gaps = 0;
    for (std::size_t i = first; i < last; ++i)
        if (out[i] == 0.0f) ++gaps;

    // The instrument first, against an answer the output already holds: what
    // foreign_drain reports has to be the silence actually counted in the
    // stream, or the number the probe reads from the log means nothing.
    const AudioClock::ForeignDrain d = c.foreign_drain(&foreign);
    REQUIRE(d.frames == gaps);
    REQUIRE(d.gaps == 3);

    // 724 frames of silence spliced into a stream that was delivered whole:
    // 15,1 ms the audio of a video cue never gets back.
    REQUIRE(gaps == 0);
    REQUIRE(last - first == total);
    for (std::size_t i = first; i < last; ++i)
        REQUIRE(out[i] == Catch::Approx(static_cast<float>(i - first + 1)));
}

TEST_CASE("a foreign member that delivers ahead stays late without splicing anything") {
    // The other half of the same latency, and the half the splices cannot show.
    // A source that hands over four blocks in one go and one block per period
    // after that never leaves the drain short, so it reports no gap at all --
    // and it is three blocks late from its first period to its last, because
    // the drain never takes more than one block however much is waiting.
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    int foreign = 0;
    c.add_foreign(&foreign);
    c.set_sends(&foreign, {{&a, 1.0f}});

    auto push = [&](std::size_t n) {
        std::vector<float> l(n, 1.0f), r(n, 1.0f);
        const float* in[2] = {l.data(), r.data()};
        c.push_foreign(&foreign, in, n);
    };
    push(4 * AudioClock::kBlockFrames);
    c.render_block();
    for (int i = 0; i < 10; ++i) {
        push(AudioClock::kBlockFrames);
        c.render_block();
    }

    const AudioClock::ForeignDrain d = c.foreign_drain(&foreign);
    REQUIRE(d.frames == 0);
    REQUIRE(d.gaps == 0);
    // 3072 frames still waiting at every period end: 64 ms of standing delay
    // that nothing in this member's behaviour looks like a fault.
    REQUIRE(d.held_max == 3 * AudioClock::kBlockFrames);
    REQUIRE(d.held_last == 3 * AudioClock::kBlockFrames);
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
