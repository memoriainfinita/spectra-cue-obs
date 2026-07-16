// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show.h>

#include "simulated_clock.h"

using namespace spectra;

namespace {
struct SetFixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};   // seeds one default set "Set 1"
    SetFixture() {
        ButtonSet s2; s2.id = "S2"; s2.name = "Second";
        engine.show().button_sets.push_back(s2);
    }
};
}  // namespace

TEST_CASE("engine seeds one default button set", "[sets]") {
    SetFixture f;
    REQUIRE(f.engine.show().button_sets.size() == 2);   // default + S2
    REQUIRE(f.engine.show().active_set()->name == "Set 1");
    REQUIRE(!f.engine.show().active_set_id.empty());
}

TEST_CASE("set_active_set emits active_set_changed for an existing set", "[sets]") {
    SetFixture f;
    std::vector<Event> seen;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_set_changed) seen.push_back(e);
    });
    f.engine.set_active_set("S2");
    REQUIRE(seen.size() == 1);
    REQUIRE(seen[0].set_id == "S2");
    REQUIRE(f.engine.show().active_set_id == "S2");
}

TEST_CASE("set_active_set on an unknown set emits nothing", "[sets]") {
    SetFixture f;
    std::string before = f.engine.show().active_set_id;
    int count = 0;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_set_changed) ++count;
    });
    f.engine.set_active_set("nope");
    REQUIRE(count == 0);
    REQUIRE(f.engine.show().active_set_id == before);
}

TEST_CASE("snapshot exposes active_set_id", "[sets]") {
    SetFixture f;
    f.engine.set_active_set("S2");
    REQUIRE(f.engine.snapshot().active_set_id == "S2");
}
