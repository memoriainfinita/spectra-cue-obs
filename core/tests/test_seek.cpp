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
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("seek repositions a live leaf cue", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");                 // FakeCueType duration = 1000ms
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 400ms);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[0]->seeks[0] == 400ms);
}

TEST_CASE("seek clamps to [0, total]", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 5000ms);             // beyond 1000ms total
    REQUIRE(f.fake->created[0]->seeks.back() == 1000ms);
    f.engine.seek(a.id, Ms{-100});
    REQUIRE(f.fake->created[0]->seeks.back() == 0ms);
}

TEST_CASE("seek with indefinite duration is a no-op", "[seek]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;
    Cue& a = f.add_cue("1");
    f.engine.trigger(a.id);
    f.engine.seek(a.id, 400ms);
    REQUIRE(f.fake->created[0]->seeks.empty());
}

TEST_CASE("seek hits every live instance of the cue", "[seek]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    a.retrigger = RetriggerPolicy::new_instance;    // stack, don't restart in place
    f.engine.trigger(a.id, TriggerMode::direct);
    f.engine.trigger(a.id, TriggerMode::direct);
    REQUIRE(f.fake->created.size() == 2);
    f.engine.seek(a.id, 200ms);
    REQUIRE(f.fake->created[0]->seeks.size() == 1);
    REQUIRE(f.fake->created[1]->seeks.size() == 1);
}
