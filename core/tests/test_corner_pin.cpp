// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>

#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct Rig {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> type = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Rig() {
        registry.register_type(type);
        engine.show().active_list()->cues.push_back(Cue::make("1", "fake"));
    }
    std::string cue_id() { return engine.show().active_list()->cues[0].id; }
};
}  // namespace

TEST_CASE("preview_corner_pin starts an isolated frozen instance", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    REQUIRE(r.type->last->starts == 1);
    REQUIRE(r.type->last->pauses == 1);              // frozen
    REQUIRE(r.engine.live_count(id) == 0);           // NOT in live_
    REQUIRE(r.engine.snapshot().live.empty());       // NOT in the snapshot
}

TEST_CASE("preview off tears the preview down", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.preview_corner_pin(id, false);
    REQUIRE(r.type->last->stops == 1);
}

TEST_CASE("selecting another cue tears the preview down", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.select(id);
    REQUIRE(r.type->last->stops == 1);
}

TEST_CASE("set_corner_pin reaches the preview instance", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.set_corner_pin(id, {0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    REQUIRE(r.type->last->corner_pins.size() == 1);
    REQUIRE(r.type->last->corner_pins[0][2] == Catch::Approx(0.9));
}

TEST_CASE("set_corner_pin reaches a live instance when playing", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.trigger(id, TriggerMode::direct);
    r.engine.set_corner_pin(id, {0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    REQUIRE(r.type->last->corner_pins.size() == 1);
}

TEST_CASE("preview is skipped when the cue is already live", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.trigger(id, TriggerMode::direct);
    int starts_before = r.type->last->starts;
    r.engine.preview_corner_pin(id, true);
    REQUIRE(r.type->last->starts == starts_before);   // no new preview instance
}
