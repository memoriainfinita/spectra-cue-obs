// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

TEST_CASE("engine updates live instances each tick with engine time, and skips per-cue-paused ones") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    Engine engine(clock, registry, bus);

    Show show; CueList list; list.id = "L";
    Cue c = Cue::make("1", "fake"); c.armed = true;
    std::string cid = c.id;
    list.cues.push_back(c); show.lists.push_back(list); show.active_list_id = "L";
    engine.load_show(show);

    engine.trigger(cid);
    auto* inst = fake->last;

    clock.advance(std::chrono::milliseconds{10});
    engine.tick();
    REQUIRE(inst->last_update_ == std::chrono::milliseconds{10});

    // Per-cue pause (not global): engine wall time keeps advancing, but a
    // paused instance must not be updated. This proves the !l->paused guard.
    engine.pause(cid);
    clock.advance(std::chrono::milliseconds{100});
    engine.tick();
    REQUIRE(inst->last_update_ == std::chrono::milliseconds{10});  // frozen while paused

    engine.resume(cid);
    clock.advance(std::chrono::milliseconds{5});
    engine.tick();
    REQUIRE(inst->last_update_ == std::chrono::milliseconds{115});  // updates again
}
