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

    // Appends cues "1" and "2"; returns their ids.
    std::vector<std::string> build_two() {
        std::vector<std::string> ids;
        auto* list = engine.show().active_list();
        for (int i = 1; i <= 2; ++i) {
            Cue c = Cue::make(std::to_string(i), "fake");
            ids.push_back(c.id);
            list->cues.push_back(c);
        }
        return ids;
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

TEST_CASE("the playhead lands on a surviving cue after a group is removed") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("1.1", "fake"));
    g.children.push_back(Cue::make("1.2", "fake"));
    auto* list = f.engine.show().active_list();
    list->cues.push_back(g);
    list->cues.push_back(Cue::make("2", "fake"));

    std::string first_child = list->cues[0].children[0].id;
    std::string survivor = list->cues[1].id;
    f.engine.select(first_child);

    f.engine.execute_command(
        std::make_unique<RemoveCueCommand>(f.engine.show(), list->cues[0].id));

    // Stepping one place lands on 1.2, which is being removed as well; the
    // engine only recovers because collect_subtree_ids yields document order,
    // so 1.2 comes later in the same loop and gets stepped over in turn. This
    // test does NOT cover an out-of-order id list -- nothing can produce one
    // yet. It guards the document-order assumption the recovery leans on.
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == survivor);
    REQUIRE(f.engine.show().find_cue(
        f.engine.show().active_list()->playhead_cue_id) != nullptr);
}

TEST_CASE("select and advance report different playhead causes") {
    Fixture f;
    std::vector<Event> seen;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::playhead_moved) seen.push_back(e);
    });
    auto ids = f.build_two();

    f.engine.select(ids[0]);
    REQUIRE_FALSE(seen.empty());
    REQUIRE(seen.back().cause == PlayheadCause::select);

    f.engine.go();
    REQUIRE(seen.back().cause == PlayheadCause::advance);
}
