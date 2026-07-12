// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/sequence.h>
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
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }
    Cue& add_cue(const char* number) {
        engine.show().active_list()->cues.push_back(Cue::make(number, "fake"));
        return engine.show().active_list()->cues.back();
    }
};
}  // namespace

TEST_CASE("next_in_sequence walks siblings and out of groups", "[go]") {
    CueList list;
    list.cues.push_back(Cue::make("1", "fake"));
    Cue g = Cue::make("2", "group");
    g.group_mode = GroupMode::playlist;
    g.children.push_back(Cue::make("2.1", "fake"));
    g.children.push_back(Cue::make("2.2", "fake"));
    list.cues.push_back(g);
    list.cues.push_back(Cue::make("3", "fake"));

    REQUIRE(next_in_sequence(list, list.cues[0].id) == list.cues[1].id);
    REQUIRE(next_in_sequence(list, list.cues[1].id) == list.cues[2].id);          // group -> sibling
    REQUIRE(next_in_sequence(list, list.cues[1].children[0].id) == list.cues[1].children[1].id);
    REQUIRE(next_in_sequence(list, list.cues[1].children[1].id) == list.cues[2].id);  // walks up
    REQUIRE(next_in_sequence(list, list.cues[2].id).empty());
}

TEST_CASE("GO fires the playhead cue and advances the playhead", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    f.engine.select(a.id);

    f.engine.go();
    REQUIRE(f.engine.live_count(a.id) == 1);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);

    f.engine.go();
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id.empty());  // end of list

    f.engine.go();  // no playhead: no-op, no crash
    REQUIRE(f.fake->created.size() == 2);
}

TEST_CASE("select_next and select_prev walk the flattened tree and clamp", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue g = Cue::make("2", "group");
    g.group_mode = GroupMode::playlist;
    g.children.push_back(Cue::make("2.1", "fake"));
    g.children.push_back(Cue::make("2.2", "fake"));
    f.engine.show().active_list()->cues.push_back(g);
    Cue& last = f.add_cue("3");
    auto playhead = [&] { return f.engine.show().active_list()->playhead_cue_id; };
    const Cue& gg = f.engine.show().active_list()->cues[1];

    f.engine.select(a.id);
    f.engine.select_next();
    REQUIRE(playhead() == gg.id);                 // into the group header
    f.engine.select_next();
    REQUIRE(playhead() == gg.children[0].id);     // then its children
    f.engine.select_next();
    REQUIRE(playhead() == gg.children[1].id);
    f.engine.select_next();
    REQUIRE(playhead() == last.id);               // out of the group
    f.engine.select_next();
    REQUIRE(playhead() == last.id);               // clamps at the end

    f.engine.select_prev();
    REQUIRE(playhead() == gg.children[1].id);
    f.engine.select_prev();
    f.engine.select_prev();
    f.engine.select_prev();
    REQUIRE(playhead() == a.id);
    f.engine.select_prev();
    REQUIRE(playhead() == a.id);                  // clamps at the start
}

TEST_CASE("select_next with no playhead selects the first cue", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    f.add_cue("2");
    REQUIRE(f.engine.show().active_list()->playhead_cue_id.empty());
    f.engine.select_next();
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == a.id);
}

TEST_CASE("select moves the playhead and emits playhead_moved", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    Cue& b = f.add_cue("2");
    std::vector<std::string> moved;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::playhead_moved) moved.push_back(e.cue_id);
    });
    f.engine.select(b.id);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == b.id);
    REQUIRE(moved == std::vector<std::string>{b.id});
    (void)a;
}

TEST_CASE("GO operates on the active list only", "[go]") {
    Fixture f;
    Cue& a = f.add_cue("1");
    CueList second;
    second.id = new_id();
    second.name = "B";
    Cue b = Cue::make("1", "fake");
    second.cues.push_back(b);
    second.playhead_cue_id = b.id;
    f.engine.show().lists.push_back(second);

    f.engine.select(a.id);
    f.engine.set_active_list(second.id);
    f.engine.go();
    REQUIRE(f.engine.live_count(b.id) == 1);
    REQUIRE(f.engine.live_count(a.id) == 0);
}
