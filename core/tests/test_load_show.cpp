// SPDX-License-Identifier: GPL-3.0
#include <algorithm>

#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

TEST_CASE("load_show stops the old show, validates and resets undo", "[load_show]") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    Engine engine{clock, registry, bus};

    // old show playing, with an edit in the history
    Cue old_cue = Cue::make("1", "fake");
    engine.execute_command(std::make_unique<AddCueCommand>(
        CueLocation{engine.show().active_list_id, "", 0}, old_cue));
    engine.trigger(old_cue.id);
    REQUIRE(engine.undo_stack().can_undo());

    // incoming show: one valid cue, one of an unknown type, bad active list id
    Show incoming;
    CueList l;
    l.id = "l1";
    l.cues.push_back(Cue::make("1", "fake"));
    Cue alien = Cue::make("2", "no-such-type");
    l.cues.push_back(alien);
    incoming.lists.push_back(l);
    incoming.active_list_id = "does-not-exist";

    std::vector<EventType> types;
    bus.subscribe([&](const Event& e) { types.push_back(e.type); });
    engine.load_show(std::move(incoming));

    REQUIRE(fake->created[0]->stops == 1);                 // old instance cut
    REQUIRE(engine.show().active_list_id == "l1");         // fallback to first list
    REQUIRE(engine.show().find_cue(old_cue.id) == nullptr);
    REQUIRE(engine.is_broken(alien.id));                   // validated on load
    REQUIRE_FALSE(engine.undo_stack().can_undo());         // history reset
    REQUIRE(std::count(types.begin(), types.end(), EventType::show_loaded) == 1);
    engine.tick();
    REQUIRE(engine.live_count(old_cue.id) == 0);           // opens cold
}
