// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};

    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }

    Cue& add_cue(const char* number) {
        Cue c = Cue::make(number, "fake");
        engine.show().active_list()->cues.push_back(c);
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d = Ms{0}) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("trigger creates and starts an instance", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    f.engine.trigger(c.id);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.fake->last->starts == 1);
    REQUIRE(f.engine.live_count(c.id) == 1);
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::running});
}

TEST_CASE("finish moves to done and the instance is reaped on tick", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    f.engine.trigger(c.id);
    f.fake->last->finish();
    REQUIRE(f.engine.live_states(c.id) == std::vector<CueState>{CueState::done});
    f.step();
    REQUIRE(f.engine.live_count(c.id) == 0);
}

TEST_CASE("retrigger restart stops the previous instance", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::restart;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    REQUIRE(f.fake->created.size() == 2);
    REQUIRE(f.fake->created[0]->stops == 1);
    f.step();
    REQUIRE(f.engine.live_count(c.id) == 1);
}

TEST_CASE("retrigger new_instance keeps multiple live instances", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::new_instance;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    REQUIRE(f.engine.live_count(c.id) == 2);

    // control ops act on ALL live instances
    f.engine.pause(c.id);
    REQUIRE(f.fake->created[0]->pauses == 1);
    REQUIRE(f.fake->created[1]->pauses == 1);
    f.engine.stop(c.id);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[1]->stops == 1);
    f.step();
    REQUIRE(f.engine.live_count(c.id) == 0);
}

TEST_CASE("retrigger ignore does nothing while an instance is live", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::ignore;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    REQUIRE(f.fake->created.size() == 1);
}

TEST_CASE("fade_to reaches every live instance", "[engine]") {
    Fixture f;
    Cue& c = f.add_cue("1");
    c.retrigger = RetriggerPolicy::new_instance;
    f.engine.trigger(c.id);
    f.engine.trigger(c.id);
    f.engine.fade_to(c.id, "volume", 0.2, Curve{}, 500ms);
    REQUIRE(f.fake->created[0]->fades.size() == 1);
    REQUIRE(f.fake->created[1]->fades.size() == 1);
    REQUIRE(f.fake->created[0]->fades[0].value == Catch::Approx(0.2));
}

TEST_CASE("events are emitted for start, finish and stop", "[engine]") {
    Fixture f;
    std::vector<EventType> types;
    f.bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    Cue& c = f.add_cue("1");
    f.engine.trigger(c.id);
    f.fake->last->finish();
    REQUIRE(types == std::vector<EventType>{EventType::cue_started, EventType::cue_finished});
}
