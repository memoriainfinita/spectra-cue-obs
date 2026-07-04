// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/timeline.h>
#include "simulated_clock.h"

using namespace std::chrono_literals;
using spectra::Timeline;

TEST_CASE("runs actions when their time arrives, in order", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    std::vector<int> ran;
    tl.schedule_in(100ms, [&] { ran.push_back(1); });
    tl.schedule_in(50ms, [&] { ran.push_back(2); });

    tl.tick();
    REQUIRE(ran.empty());

    clock.advance(60ms);
    tl.tick();
    REQUIRE(ran == std::vector<int>{2});

    clock.advance(40ms);
    tl.tick();
    REQUIRE(ran == std::vector<int>{2, 1});
}

TEST_CASE("same due time runs in scheduling order", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    std::vector<int> ran;
    tl.schedule_in(10ms, [&] { ran.push_back(1); });
    tl.schedule_in(10ms, [&] { ran.push_back(2); });
    clock.advance(10ms);
    tl.tick();
    REQUIRE(ran == std::vector<int>{1, 2});
}

TEST_CASE("cancel prevents execution", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool ran = false;
    auto id = tl.schedule_in(10ms, [&] { ran = true; });
    tl.cancel(id);
    clock.advance(20ms);
    tl.tick();
    REQUIRE_FALSE(ran);
}

TEST_CASE("pause freezes engine time and pending delays", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool ran = false;
    tl.schedule_in(100ms, [&] { ran = true; });

    clock.advance(50ms);
    tl.tick();
    tl.pause();
    clock.advance(500ms);  // wall time passes, engine time does not
    tl.tick();
    REQUIRE_FALSE(ran);
    REQUIRE(tl.now() == 50ms);

    tl.resume();
    clock.advance(49ms);
    tl.tick();
    REQUIRE_FALSE(ran);
    clock.advance(1ms);
    tl.tick();
    REQUIRE(ran);
}

TEST_CASE("action scheduled from inside an action runs relative to now", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool second = false;
    tl.schedule_in(10ms, [&] { tl.schedule_in(10ms, [&] { second = true; }); });
    clock.advance(10ms);
    tl.tick();
    REQUIRE_FALSE(second);
    clock.advance(10ms);
    tl.tick();
    REQUIRE(second);
}

TEST_CASE("suspend freezes only that owner's entries", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool mine = false, other = false;
    tl.schedule_in(100ms, [&] { mine = true; }, /*owner=*/7);
    tl.schedule_in(100ms, [&] { other = true; }, /*owner=*/8);

    clock.advance(60ms);
    tl.tick();
    tl.suspend(7);
    clock.advance(40ms);
    tl.tick();
    REQUIRE_FALSE(mine);   // frozen with 40ms remaining
    REQUIRE(other);        // owner 8 untouched

    tl.resume_owner(7);
    clock.advance(39ms);
    tl.tick();
    REQUIRE_FALSE(mine);
    clock.advance(1ms);
    tl.tick();
    REQUIRE(mine);
}

TEST_CASE("cancel also reaches suspended entries", "[timeline]") {
    SimulatedClock clock;
    Timeline tl(clock);
    bool ran = false;
    auto id = tl.schedule_in(50ms, [&] { ran = true; }, 7);
    tl.suspend(7);
    tl.cancel(id);
    tl.resume_owner(7);
    clock.advance(100ms);
    tl.tick();
    REQUIRE_FALSE(ran);
}
