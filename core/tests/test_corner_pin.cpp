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

TEST_CASE("selecting a different cue tears the preview down", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.show().active_list()->cues.push_back(Cue::make("2", "fake"));
    auto other = r.engine.show().active_list()->cues[1].id;
    r.engine.preview_corner_pin(id, true);
    r.engine.select(other);
    REQUIRE(r.type->last->stops == 1);
}

TEST_CASE("re-selecting the preview's own cue keeps it alive", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.select(id);                       // e.g. a corner drag re-asserts selection
    REQUIRE(r.type->last->stops == 0);
    REQUIRE(r.engine.preview_state().active);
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

TEST_CASE("preview starts frozen; state reports it", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.type->instance_duration = Ms{5000};
    r.engine.preview_corner_pin(id, true);
    r.type->last->media_pos_v = Ms{1200};
    auto s = r.engine.preview_state();
    REQUIRE(s.active);
    REQUIRE(s.cue_id == id);
    REQUIRE_FALSE(s.playing);              // frozen at the in-point
    REQUIRE(s.position == Ms{1200});
    REQUIRE(s.duration == Ms{5000});
}

TEST_CASE("preview play/pause drive the instance and the playing flag", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    int paused_after_freeze = r.type->last->pauses;   // freeze already paused once
    r.engine.preview_play();
    REQUIRE(r.type->last->resumes == 1);
    REQUIRE(r.engine.preview_state().playing);
    r.engine.preview_pause();
    REQUIRE(r.type->last->pauses == paused_after_freeze + 1);
    REQUIRE_FALSE(r.engine.preview_state().playing);
}

TEST_CASE("preview seek reaches the instance", "[corner_pin]") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.preview_seek(Ms{2500});
    REQUIRE(r.type->last->seeks.size() == 1);
    REQUIRE(r.type->last->seeks[0] == Ms{2500});
}

TEST_CASE("preview transport is inert with no preview active", "[corner_pin]") {
    Rig r;
    r.engine.preview_play();
    r.engine.preview_pause();
    r.engine.preview_seek(Ms{100});
    REQUIRE_FALSE(r.engine.preview_state().active);
}
