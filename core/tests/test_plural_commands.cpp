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
