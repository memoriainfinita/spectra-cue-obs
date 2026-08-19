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

TEST_CASE("a snapshot outlives the publish that replaces it") {
    // What keeps the clock safe: it holds the table it is reading for the whole
    // block, so a bus created or destroyed mid-block cannot free it underneath.
    int bus = 0, v = 0;
    RoutingTable t;
    t.set_sends(&v, {{&bus, 1.0f}});
    t.publish();
    auto held = t.snapshot();
    t.remove_voice(&v);
    t.publish();
    REQUIRE(t.sends_for(&v) == nullptr);
    REQUIRE(held->count(&v) == 1);   // the held table still answers
}

TEST_CASE("a removed voice keeps every other voice routed") {
    int bus = 0, v1 = 0, v2 = 0;
    RoutingTable t;
    t.set_sends(&v1, {{&bus, 1.0f}});
    t.set_sends(&v2, {{&bus, 0.25f}});
    t.remove_voice(&v1);
    t.publish();
    REQUIRE(t.sends_for(&v1) == nullptr);
    REQUIRE((*t.sends_for(&v2))[0].level == Catch::Approx(0.25f));
}

