// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/events.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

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

    // Group "1" holding child "1.1"; returns the child id.
    std::string build_group_with_child() {
        Cue g = Cue::make("1", "group");
        g.group_mode = GroupMode::timeline;
        g.children.push_back(Cue::make("1.1", "fake"));
        std::string child_id = g.children[0].id;
        engine.show().active_list()->cues.push_back(g);
        return child_id;
    }
};
}  // namespace

TEST_CASE("removing a group stops its live children") {
    Fixture f;
    std::string child_id = f.build_group_with_child();
    f.engine.trigger(child_id);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.engine.live_count(child_id) == 1);

    std::string group_id = f.engine.show().active_list()->cues[0].id;
    f.engine.execute_command(
        std::make_unique<RemoveCueCommand>(f.engine.show(), group_id));

    // stops counts the engine actually telling the instance to stop, not merely
    // the cue disappearing from the show.
    REQUIRE(f.fake->created[0]->stops == 1);
    f.engine.tick();   // stopped instances leave live_ on the next reap
    REQUIRE(f.engine.live_count(child_id) == 0);
}
