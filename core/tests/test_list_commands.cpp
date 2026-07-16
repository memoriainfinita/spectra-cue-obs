// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show.h>
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct EngineFixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    // Engine's constructor seeds one default list "Main" (engine.cpp:15-19).
    Engine engine{clock, registry, bus};
    EngineFixture() {
        CueList l2; l2.id = "L2"; l2.name = "Second";
        engine.show().lists.push_back(l2);
    }
};
}  // namespace

TEST_CASE("set_active_list emits active_list_changed for an existing list", "[lists]") {
    EngineFixture f;
    std::vector<Event> seen;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_list_changed) seen.push_back(e);
    });
    f.engine.set_active_list("L2");
    REQUIRE(seen.size() == 1);
    REQUIRE(seen[0].list_id == "L2");
    REQUIRE(f.engine.show().active_list_id == "L2");
}

TEST_CASE("set_active_list on an unknown list emits nothing", "[lists]") {
    EngineFixture f;
    std::string before = f.engine.show().active_list_id;
    int count = 0;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::active_list_changed) ++count;
    });
    f.engine.set_active_list("nope");
    REQUIRE(count == 0);
    REQUIRE(f.engine.show().active_list_id == before);
}
