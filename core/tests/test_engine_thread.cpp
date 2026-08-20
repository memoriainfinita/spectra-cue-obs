// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine_thread.h>

#include <atomic>
#include <chrono>
#include <future>
#include <thread>

#include "fake_cue_type.h"

using namespace spectra;
using namespace std::chrono_literals;

TEST_CASE("commands run FIFO on the engine thread", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    EngineThread et(registry, bus);

    std::vector<int> order;
    std::promise<void> done;
    for (int i = 0; i < 5; ++i)
        et.post([&order, i](Engine&) { order.push_back(i); });
    et.post([&done](Engine&) { done.set_value(); });
    REQUIRE(done.get_future().wait_for(2s) == std::future_status::ready);
    REQUIRE(order == std::vector<int>{0, 1, 2, 3, 4});
}

TEST_CASE("timed sequencing works with the real clock", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    EngineThread et(registry, bus);

    std::promise<void> chained;
    std::string b_id;
    et.post([&](Engine& e) {
        Cue a = Cue::make("1", "fake");
        a.post_wait = Ms{30};
        a.next_action = NextAction::trigger_after_postwait;
        Cue b = Cue::make("2", "fake");
        b_id = b.id;
        auto* list = e.show().active_list();
        list->cues.push_back(a);
        list->cues.push_back(b);
        e.trigger(a.id);
    });
    bus.subscribe([&](const Event& ev) {
        if (ev.type == EventType::cue_started && ev.cue_id == b_id) chained.set_value();
    });
    REQUIRE(chained.get_future().wait_for(2s) == std::future_status::ready);
}

// s105: a live media cue reports progress every tick, that callback marshals
// back onto this queue, and a non-empty queue used to end the wait immediately
// -- so every tick bought the next one and the loop never slept. Measured in
// the real plugin at ~200 ticks per millisecond and one whole core per playing
// cue. The bound below is loose on purpose: 5 ms per tick is ~40 in 200 ms, and
// a loaded machine can only produce FEWER. Anything near four figures is a spin.
TEST_CASE("a cue reporting progress every tick does not spin the loop", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    fake->progress_on_update = true;
    fake->instance_duration = std::nullopt;   // never reaches its own end
    registry.register_type(fake);
    EngineThread et(registry, bus);

    std::promise<void> started;
    et.post([&](Engine& e) {
        Cue a = Cue::make("1", "fake");
        e.show().active_list()->cues.push_back(a);
        e.trigger(a.id);
        started.set_value();
    });
    REQUIRE(started.get_future().wait_for(2s) == std::future_status::ready);
    REQUIRE(fake->last != nullptr);

    int before = fake->last->updates.load();
    std::this_thread::sleep_for(200ms);
    int ticks = fake->last->updates.load() - before;
    INFO("ticks in 200 ms: " << ticks);
    REQUIRE(ticks > 0);        // the cue is actually live and being ticked
    REQUIRE(ticks < 200);      // 5x the ~40 a 5 ms cadence produces
}

TEST_CASE("stop is idempotent and the destructor joins cleanly", "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    auto et = std::make_unique<EngineThread>(registry, bus);
    et->stop();
    et->stop();
    REQUIRE_NOTHROW(et.reset());
}

// The host needs one moment per pass where a burst of cue starts is over: N
// cues fired by one GO are started inside a single command, and whatever they
// registered has to be released together or they reach the output one after
// the other. Only this loop knows where a pass ends.
TEST_CASE("the after-pass hook runs after the commands of that pass",
          "[engine_thread]") {
    CueTypeRegistry registry;
    EventBus bus;
    EngineThread et(registry, bus);

    std::atomic<int> passes{0};
    std::atomic<int> at_command{-1};
    et.set_after_pass([&passes] { ++passes; });

    std::promise<void> done;
    et.post([&](Engine&) { at_command = passes.load(); });
    et.post([&done](Engine&) { done.set_value(); });
    REQUIRE(done.get_future().wait_for(2s) == std::future_status::ready);
    REQUIRE(at_command >= 0);          // the hook was installed, not ignored
    std::this_thread::sleep_for(50ms);
    // A hook that only ever ran before the command would be no release point
    // at all.
    REQUIRE(passes.load() > at_command.load());
}
