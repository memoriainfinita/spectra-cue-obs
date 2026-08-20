// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <fake_bus_sink.h>
#include <spectra_host/audio_clock.h>

#include <cstdlib>
#include <memory>
#include <new>

using namespace spectra::host;

// Counts every heap allocation in the process. Replacing the global operator
// new is the only way to see an allocation the render did not mean to make.
void* operator new(std::size_t n) {
    detail::alloc_counter().fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {
// FakeBusSink copies each block into two fresh vectors, so measuring the render
// through it would count the recorder, not the clock. This one keeps nothing.
class SilentBusSink : public BusSink {
public:
    void emit_block(const float* const* data, std::size_t frames,
                    std::uint64_t timestamp_ns) override {
        first = data[0][0];
        this->frames = frames;
        ts = timestamp_ns;
        ++blocks;
    }
    float first{0.0f};
    std::size_t frames{0};
    std::uint64_t ts{0};
    int blocks{0};
};
}   // namespace

TEST_CASE("rendering a block allocates nothing") {
    // The audio callback in the old path allocated per block. This test is the
    // reason the new one cannot regress into it.
    AudioClock c(48000, 2);
    SilentBusSink a;
    c.add_bus(&a, &a);
    ReaderRegion rg;
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(1000000, 48000, 2), rg);
    rd->set_ring_capacity(8192);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    c.add_voice(&v, &v);
    c.set_sends(&v, {{&a, 1.0f}});
    c.release_pending();
    c.render_block();                       // warm any first-call state
    const std::size_t before = c.allocations_during_render();
    for (int i = 0; i < 200; ++i) c.render_block();
    // Read the counter before handing it to REQUIRE: the macro itself allocates
    // while it builds its expression, and would be counted otherwise.
    const std::size_t after = c.allocations_during_render();
    REQUIRE(after == before);
    REQUIRE(a.blocks == 201);
}

TEST_CASE("draining a foreign member allocates nothing either") {
    AudioClock c(48000, 2);
    SilentBusSink a;
    c.add_bus(&a, &a);
    int foreign = 0;
    c.add_foreign(&foreign);
    c.set_sends(&foreign, {{&a, 1.0f}});
    std::vector<float> l(1024, 1.0f), r(1024, 1.0f);
    const float* in[2] = {l.data(), r.data()};
    c.push_foreign(&foreign, in, 1024);
    c.render_block();
    const std::size_t before = c.allocations_during_render();
    for (int i = 0; i < 50; ++i) {
        c.push_foreign(&foreign, in, 1024);
        c.render_block();
    }
    const std::size_t after = c.allocations_during_render();
    REQUIRE(after == before);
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

TEST_CASE("the allocation counter is actually counting") {
    // Without this, a counter that never moved would make every test above pass
    // by measuring nothing at all.
    AudioClock c(48000, 2);
    const std::size_t before = c.allocations_during_render();
    auto* leak = new int[64];
    const std::size_t after = c.allocations_during_render();
    delete[] leak;
    REQUIRE(after > before);
}

TEST_CASE("a recording sink is what an allocating render would look like") {
    // The counterpart: FakeBusSink copies each block into fresh vectors, so the
    // count climbs. That is what the two cases above would report if the render
    // regressed into allocating.
    AudioClock c(48000, 2);
    FakeBusSink a;
    c.add_bus(&a, &a);
    c.render_block();
    const std::size_t before = c.allocations_during_render();
    for (int i = 0; i < 20; ++i) c.render_block();
    const std::size_t after = c.allocations_during_render();
    REQUIRE(after > before);
}
