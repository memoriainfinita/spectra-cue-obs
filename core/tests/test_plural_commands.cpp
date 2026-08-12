// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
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

    // Appends n flat cues numbered 1..n; returns their ids in order.
    std::vector<std::string> build_flat(int n) {
        std::vector<std::string> ids;
        auto* list = engine.show().active_list();
        for (int i = 1; i <= n; ++i) {
            Cue c = Cue::make(std::to_string(i), "fake");
            ids.push_back(c.id);
            list->cues.push_back(c);
        }
        return ids;
    }
    // Not const: Engine::show() has no const overload.
    std::vector<std::string> current_ids() {
        std::vector<std::string> out;
        for (const auto& c : engine.show().active_list()->cues) out.push_back(c.id);
        return out;
    }
};
}  // namespace

TEST_CASE("removing several cues is one undo step") {
    Fixture f;
    auto ids = f.build_flat(4);
    f.engine.execute_command(std::make_unique<RemoveCuesCommand>(
        f.engine.show(), std::vector<std::string>{ids[0], ids[2]}));
    REQUIRE(f.current_ids() == std::vector<std::string>{ids[1], ids[3]});

    REQUIRE(f.engine.undo());
    REQUIRE(f.current_ids() == ids);
}

TEST_CASE("the playhead survives a plural removal given in reverse order") {
    Fixture f;
    auto ids = f.build_flat(4);
    f.engine.select(ids[1]);
    // Reverse order on purpose: stepping one place off cue 2 lands on cue 3,
    // which this very command is removing. Nothing normalises the order for a
    // caller coming through the bridge.
    f.engine.execute_command(std::make_unique<RemoveCuesCommand>(
        f.engine.show(), std::vector<std::string>{ids[2], ids[1]}));
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == ids[3]);
}

TEST_CASE("moving several cues lands them contiguous and in visible order") {
    Fixture f;
    auto ids = f.build_flat(5);          // 1 2 3 4 5
    // Index 3 is read against the tree WITHOUT the moved cues, which is what
    // the panel computes and sends.
    f.engine.execute_command(std::make_unique<MoveCuesCommand>(
        std::vector<std::string>{ids[0], ids[1]},
        CueLocation{f.engine.show().active_list()->id, "", 3}));
    REQUIRE(f.current_ids()
            == std::vector<std::string>{ids[2], ids[3], ids[4], ids[0], ids[1]});

    REQUIRE(f.engine.undo());
    REQUIRE(f.current_ids() == ids);
}

TEST_CASE("editing several cues is one undo step") {
    Fixture f;
    f.build_flat(3);
    std::vector<std::pair<Cue, Cue>> pairs;
    for (auto& c : f.engine.show().active_list()->cues) {
        Cue after = c;
        after.pre_wait = Ms{500};
        pairs.emplace_back(c, after);
    }

    f.engine.execute_command(std::make_unique<EditCuesCommand>(pairs));
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{500});

    REQUIRE(f.engine.undo());
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{0});
}

TEST_CASE("undoing a paste stops the children it brought in") {
    Fixture f;
    Cue g = Cue::make("9", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(Cue::make("9.1", "fake"));
    std::string child_id = g.children[0].id;

    f.engine.execute_command(std::make_unique<AddCuesCommand>(
        CueLocation{f.engine.show().active_list()->id, "", 0}, std::vector<Cue>{g}));
    f.engine.trigger(child_id);
    REQUIRE(f.engine.live_count(child_id) == 1);

    REQUIRE(f.engine.undo());
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("colouring several cues is one undo step") {
    Fixture f;
    auto ids = f.build_flat(3);
    f.engine.execute_command(std::make_unique<ColorCuesCommand>(
        std::vector<std::string>{ids[0], ids[2]}, 0x336699u));
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues[0].color == 0x336699u);
    REQUIRE(cues[1].color == 0u);
    REQUIRE(cues[2].color == 0x336699u);

    REQUIRE(f.engine.undo());
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.color == 0u);
}

// Every inspector edit goes through the plural command from phase 3 on, so a
// one-cue edit must not announce itself in the plural: this label is the title
// of the Undo button (bridge_snapshot.cpp -> app.js).
TEST_CASE("EditCuesCommand labels one cue in the singular") {
    Cue a = Cue::make("1", "fake"); a.id = "c1";
    Cue b = a; b.pre_wait = Ms{500};
    EditCuesCommand one({{a, b}});
    REQUIRE(one.label() == "Edit cue 1");

    Cue c = Cue::make("2", "fake"); c.id = "c2";
    Cue d = c; d.pre_wait = Ms{500};
    EditCuesCommand two({{a, b}, {c, d}});
    REQUIRE(two.label() == "Edit 2 cues");
}
