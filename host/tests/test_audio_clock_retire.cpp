// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/audio_clock.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <thread>

using namespace spectra::host;

namespace {

// Holds a block open inside the sink, which is where the render is when it is
// slowest: that is the window a removal must not free anything in.
class GateSink : public BusSink {
public:
    void emit_block(const float* const*, std::size_t, std::uint64_t) override {
        inside = true;
        while (!open) std::this_thread::yield();
        inside = false;
    }
    std::atomic<bool> inside{false};
    std::atomic<bool> open{false};
};

// Runs `retire` while a block is in flight. True when it returned before the
// block ended, which is when its caller would free what the block is reading.
bool returns_during_block(AudioClock& c, GateSink& gate, const std::function<void()>& retire) {
    std::thread render([&] { c.render_block(); });
    while (!gate.inside) std::this_thread::yield();

    std::atomic<bool> returned{false};
    std::thread engine([&] {
        retire();
        returned = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool early = returned;

    gate.open = true;
    render.join();
    engine.join();
    return early;
}

}   // namespace

TEST_CASE("removing a bus waits for the block that is using it") {
    AudioClock c(48000, 2);
    GateSink gate;
    c.add_bus(&gate, &gate);
    REQUIRE_FALSE(returns_during_block(c, gate, [&] { c.remove_bus(&gate); }));
}

TEST_CASE("removing a voice waits for the block that is using it") {
    AudioClock c(48000, 2);
    GateSink gate;
    c.add_bus(&gate, &gate);
    auto rd = std::make_unique<AudioReader>(
        std::make_unique<FakeAudioSource>(100000, 48000, 2), ReaderRegion{});
    rd->set_ring_capacity(8192);
    rd->prime();
    CueVoice v(std::move(rd), 48000);
    c.add_voice(&v, &v);
    c.release_pending();
    REQUIRE_FALSE(returns_during_block(c, gate, [&] { c.remove_voice(&v); }));
}

TEST_CASE("removing a foreign member waits for the block that is using it") {
    AudioClock c(48000, 2);
    GateSink gate;
    c.add_bus(&gate, &gate);
    int foreign = 0;
    c.add_foreign(&foreign);
    REQUIRE_FALSE(returns_during_block(c, gate, [&] { c.remove_foreign(&foreign); }));
}

TEST_CASE("a removal with no block in flight does not wait") {
    AudioClock c(48000, 2);
    GateSink gate;
    gate.open = true;
    c.add_bus(&gate, &gate);
    c.render_block();
    c.remove_bus(&gate);       // would hang here if it waited for a next block
    SUCCEED();
}
