// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/events.h>

#include <atomic>
#include <thread>

using spectra::Event;
using spectra::EventBus;
using spectra::EventType;

TEST_CASE("delivers events to all subscribers in order", "[events]") {
    EventBus bus;
    std::vector<std::string> got;
    bus.subscribe([&](const Event& e) { got.push_back("a:" + e.cue_id); });
    bus.subscribe([&](const Event& e) { got.push_back("b:" + e.cue_id); });

    Event e;
    e.type = EventType::cue_started;
    e.cue_id = "c1";
    bus.emit(e);

    REQUIRE(got == std::vector<std::string>{"a:c1", "b:c1"});
}

TEST_CASE("unsubscribe stops delivery", "[events]") {
    EventBus bus;
    int count = 0;
    auto id = bus.subscribe([&](const Event&) { ++count; });
    bus.emit(Event{});
    bus.unsubscribe(id);
    bus.emit(Event{});
    REQUIRE(count == 1);
}

TEST_CASE("a throwing listener does not break the others", "[events]") {
    EventBus bus;
    bool second_ran = false;
    bus.subscribe([](const Event&) { throw std::runtime_error("boom"); });
    bus.subscribe([&](const Event&) { second_ran = true; });
    REQUIRE_NOTHROW(bus.emit(Event{}));
    REQUIRE(second_ran);
}

TEST_CASE("subscribing from inside a listener neither deadlocks nor crashes", "[events]") {
    EventBus bus;
    int late = 0;
    bus.subscribe([&](const Event&) {
        bus.subscribe([&](const Event&) { ++late; });
    });
    REQUIRE_NOTHROW(bus.emit(Event{}));  // late listener sees the NEXT emit
    bus.emit(Event{});
    REQUIRE(late >= 1);
}

TEST_CASE("concurrent subscribe while emitting does not crash", "[events]") {
    EventBus bus;
    std::atomic<bool> stop{false};
    std::thread subscriber([&] {
        while (!stop) {
            auto id = bus.subscribe([](const Event&) {});
            bus.unsubscribe(id);
        }
    });
    for (int i = 0; i < 1000; ++i) bus.emit(Event{});
    stop = true;
    subscriber.join();
    SUCCEED();
}
