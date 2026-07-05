// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/engine_thread.h>
#include <spectra/events.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace spectra;

TEST_CASE("cue-type callbacks route through the marshaler") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();   // id() == "fake"
    registry.register_type(fake);
    Engine engine(clock, registry, bus);

    // Marshaler that defers work instead of running it inline.
    std::vector<std::function<void()>> deferred;
    engine.set_marshaler([&deferred](std::function<void()> w) { deferred.push_back(std::move(w)); });

    // A show with one armed cue whose finish should emit cue_finished.
    Show show;
    CueList list; list.id = "L";
    Cue c = Cue::make("1", "fake"); c.armed = true;
    std::string cid = c.id;
    list.cues.push_back(c);
    show.lists.push_back(list);
    show.active_list_id = "L";
    engine.load_show(show);

    int finished_events = 0;
    bus.subscribe([&](const Event& e) { if (e.type == EventType::cue_finished) ++finished_events; });

    engine.trigger(cid);
    // Fire the media "finished" callback from another thread, as OBS would.
    // FakeInstance::finish() invokes the captured on_finished.
    std::thread([&] { fake->last->finish(); }).join();

    REQUIRE(finished_events == 0);       // marshaled: nothing ran yet
    for (auto& w : deferred) w();        // drain on the engine thread
    engine.tick();
    REQUIRE(finished_events == 1);
}

TEST_CASE("EngineThread marshals an off-thread callback onto its own queue") {
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);

    std::atomic<int> finished_events{0};
    bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_finished) finished_events.fetch_add(1);
    });

    EngineThread thread(registry, bus);

    Show show;
    CueList list; list.id = "L";
    Cue c = Cue::make("1", "fake"); c.armed = true;
    std::string cid = c.id;
    list.cues.push_back(c);
    show.lists.push_back(list);
    show.active_list_id = "L";
    thread.post([show](Engine& e) { e.load_show(show); });

    // Capture the live instance from the engine thread, then fire its finish
    // callback from a foreign thread, as an OBS media source would.
    std::atomic<FakeInstance*> inst{nullptr};
    thread.post([&inst, fake, cid](Engine& e) {
        e.trigger(cid);
        inst.store(fake->last);
    });

    // Wait for the instance to exist.
    for (int i = 0; i < 200 && inst.load() == nullptr; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    REQUIRE(inst.load() != nullptr);

    std::thread([&] { inst.load()->finish(); }).join();

    // The effect only lands once the worker services the marshaled work.
    for (int i = 0; i < 200 && finished_events.load() == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    REQUIRE(finished_events.load() == 1);
}
