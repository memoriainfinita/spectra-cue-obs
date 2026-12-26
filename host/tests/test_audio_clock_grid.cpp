// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_clock.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace spectra::host;

namespace {

// The same counter both sides of the measurement read. In the product the two
// are os_gettime_ns() and, on Windows, the steady_clock read here, which are
// both QueryPerformanceCounter (libobs/util/platform-windows.c:391-396), so
// reading one clock here keeps the arithmetic the same as the product's.
std::int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// How far ahead of the clock each block is stamped when it leaves, which is
// what ObsSourceSink measures in the product.
class LeadSink : public BusSink {
public:
    explicit LeadSink(std::size_t room) { leads_.resize(room, 0); }
    void emit_block(const float* const*, std::size_t, std::uint64_t timestamp_ns) override {
        const std::size_t i = n_.load(std::memory_order_relaxed);
        if (i < leads_.size()) leads_[i] = static_cast<std::int64_t>(timestamp_ns) - now_ns();
        n_.store(i + 1, std::memory_order_release);
    }
    std::size_t blocks() const { return n_.load(std::memory_order_acquire); }
    std::vector<std::int64_t> taken() const {
        const std::size_t k = std::min(blocks(), leads_.size());
        return {leads_.begin(), leads_.begin() + static_cast<std::ptrdiff_t>(k)};
    }

private:
    std::vector<std::int64_t> leads_;
    std::atomic<std::size_t> n_{0};
};

// Runs the clock's own loop until it has emitted `want` blocks. `back_ms` puts
// the anchor that far in the past, which is what a caller who anchors and only
// then starts the thread leaves behind: the distance between the two readings.
// Injected as arithmetic and not as a sleep because a 50 ms sleep on Windows
// lands anywhere up to 65 -- measured, and it was what made this test flap.
std::vector<std::int64_t> run(std::size_t want, int back_ms) {
    AudioClock c(48000, 2);
    LeadSink s(want);
    c.add_bus(&s, &s);
    c.set_anchor(static_cast<std::uint64_t>(now_ns() - back_ms * 1000000LL));
    c.start();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (s.blocks() < want && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    c.stop();
    return s.taken();
}

// The best block of a run: the one whose scheduler jitter was smallest. It is
// the reading that shows the offset alone, which is why the product logs a
// maximum next to the minimum.
double best_ms(const std::vector<std::int64_t>& v) {
    return static_cast<double>(*std::max_element(v.begin(), v.end())) / 1e6;
}

std::vector<std::int64_t> head(const std::vector<std::int64_t>& v, std::size_t n) {
    return {v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n)};
}
std::vector<std::int64_t> tail(const std::vector<std::int64_t>& v, std::size_t n) {
    return {v.end() - static_cast<std::ptrdiff_t>(n), v.end()};
}

}   // namespace

TEST_CASE("the block grid does not drift away from the wall clock") {
    // `next += period` is an absolute grid, so a late wake-up is paid back on
    // the following turn. Two takes in the product read a maximum of -52 ms,
    // which would need the grid to fall behind and stay there; if that is what
    // happens, the end of a run reads lower than its start.
    const std::vector<std::int64_t> leads = run(160, 0);
    REQUIRE(leads.size() == 160);
    // Halves compared by their best block and not by a median: the scheduler
    // only ever subtracts, so the best block of a half is that half's offset
    // with the jitter taken out. A median carries the jitter and moved 7,8 ms
    // between the halves of one run of this very test.
    const double start = best_ms(head(leads, 50));
    const double end = best_ms(tail(leads, 50));
    // Resolution note: over 160 blocks the only drift in the arithmetic is the
    // truncated period (0,33 ns a block, so 53 ns over the run). A threshold of
    // 5 ms is far above that and far below the 52 ms it is here to rule out --
    // it does not claim the grid is exact, only that it does not fall behind.
    REQUIRE(std::abs(end - start) < 5.0);
}

TEST_CASE("whatever separates the anchor from the thread is carried for good") {
    // The anchor 50 ms in the past, which is what a caller leaves behind when
    // it anchors and only then starts the thread. If the loop recovered, the
    // end of the run would read like a run with no gap at all.
    const std::vector<std::int64_t> leads = run(160, 50);
    REQUIRE(leads.size() == 160);

    // A one-sided bound, because the only other thing in this offset is the
    // thread start-up, and that can only make it worse: creating the thread was
    // seen costing anywhere from 2 to 66 ms on this machine, which is why the
    // two-run comparison this replaced flapped -- and is itself the size of the
    // hole the product used to leave open.
    REQUIRE(best_ms(leads) < -45.0);

    // The permanence, read inside the one run so no start-up noise reaches it:
    // the block that left first and the best block of the last fifty are the
    // same distance behind the clock.
    const double first = static_cast<double>(leads[0]) / 1e6;
    REQUIRE(std::abs(best_ms(tail(leads, 50)) - first) < 5.0);
}

TEST_CASE("no block is ever stamped ahead of the clock") {
    // The stamp is the anchor plus a block number and the block leaves after
    // its own render, so the lead has no positive term. This is the shape of
    // the product's reading -- between -0,3 and -106,7 ms over 44 takes -- and
    // it holds with nothing at all between the anchor and the thread.
    const std::vector<std::int64_t> leads = run(60, 0);
    REQUIRE(best_ms(leads) <= 0.0);
}

TEST_CASE("the clock anchors itself, so the start-up is not in the offset") {
    // Nobody sets the anchor here: whatever the caller does between building
    // the clock and starting it -- in the product, prefetch_.start() and the
    // thread creation -- happens before the thread takes its reference, so it
    // cannot end up in the stamps.
    AudioClock c(48000, 2);
    LeadSink s(60);
    c.add_bus(&s, &s);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    c.start();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (s.blocks() < 60 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    c.stop();
    const std::vector<std::int64_t> leads = s.taken();
    REQUIRE(leads.size() == 60);
    // -5 ms and not 0: the block still leaves after its own render, which the
    // run with nothing in front of it measured at -0,49 ms.
    REQUIRE(best_ms(leads) > -5.0);
    REQUIRE(best_ms(tail(leads, 20)) > -5.0);
}

TEST_CASE("time the consumer's clock does not count is not rendered") {
    // A suspended Mac: steady_clock keeps counting and os_gettime_ns() does
    // not, so on waking the first is ahead of the second by the length of the
    // suspension. Played here by a time source that stands still for 600 ms. A
    // loop that slept on steady_clock went on rendering through it, and the
    // blocks reached libobs that far in the future: after a real suspension it
    // queued 21 s of audio in OBS, and every cue came out that late for good.
    std::atomic<std::int64_t> frozen_at{0};
    std::atomic<std::int64_t> lost{0};
    const auto source = [&]() -> std::int64_t {
        const std::int64_t held = frozen_at.load();
        return held ? held : now_ns() - lost.load();
    };

    class SourceLead : public BusSink {
    public:
        explicit SourceLead(std::function<std::int64_t()> now) : now_(std::move(now)) {}
        void emit_block(const float* const*, std::size_t, std::uint64_t ts) override {
            const std::int64_t lead = static_cast<std::int64_t>(ts) - now_();
            if (lead > worst.load()) worst.store(lead);
            blocks.fetch_add(1);
        }
        std::atomic<std::int64_t> worst{INT64_MIN};
        std::atomic<std::size_t> blocks{0};

    private:
        std::function<std::int64_t()> now_;
    };

    AudioClock c(48000, 2);
    SourceLead s(source);
    c.add_bus(&s, &s);
    c.set_time_source([&] { return static_cast<std::uint64_t>(source()); });
    c.start();
    const auto wait_for = [&](std::size_t want) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (s.blocks.load() < want && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return s.blocks.load() >= want;
    };
    const bool before = wait_for(10);

    const std::int64_t from = now_ns();
    frozen_at.store(from);
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    lost.store(now_ns() - from);
    frozen_at.store(0);

    // And it goes on rendering afterwards, at the pace of the source.
    const bool after = wait_for(s.blocks.load() + 10);
    c.stop();
    REQUIRE(before);
    REQUIRE(after);
    // One block of room: the source is frozen a moment after `from` is read, so
    // a block may leave stamped inside that gap.
    REQUIRE(static_cast<double>(s.worst.load()) / 1e6 < 22.0);
}
