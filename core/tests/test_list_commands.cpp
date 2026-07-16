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

TEST_CASE("AddListCommand appends an empty list and activates it, undoable", "[lists]") {
    Show s;
    CueList l1; l1.id = "L1"; l1.name = "One"; s.lists = {l1}; s.active_list_id = "L1";
    UndoStack st;
    st.execute(std::make_unique<AddListCommand>("Lx", "Two"), s);
    REQUIRE(s.lists.size() == 2);
    REQUIRE(s.find_list("Lx") != nullptr);
    REQUIRE(s.find_list("Lx")->cues.empty());
    REQUIRE(s.active_list_id == "Lx");
    st.undo(s);
    REQUIRE(s.find_list("Lx") == nullptr);
    REQUIRE(s.active_list_id == "L1");
    st.redo(s);
    REQUIRE(s.find_list("Lx") != nullptr);
    REQUIRE(s.active_list_id == "Lx");
}

TEST_CASE("RenameListCommand swaps the name, undoable", "[lists]") {
    Show s;
    CueList l1; l1.id = "L1"; l1.name = "One"; s.lists = {l1}; s.active_list_id = "L1";
    UndoStack st;
    st.execute(std::make_unique<RenameListCommand>("L1", "One", "Renamed"), s);
    REQUIRE(s.find_list("L1")->name == "Renamed");
    st.undo(s);
    REQUIRE(s.find_list("L1")->name == "One");
}

TEST_CASE("ReorderListCommand moves a list and restores order on undo", "[lists]") {
    Show s;
    CueList a; a.id = "A"; CueList b; b.id = "B"; CueList c; c.id = "C";
    s.lists = {a, b, c}; s.active_list_id = "A";
    UndoStack st;
    st.execute(std::make_unique<ReorderListCommand>("C", 0), s);   // C to front
    REQUIRE(s.lists[0].id == "C");
    REQUIRE(s.lists[1].id == "A");
    REQUIRE(s.lists[2].id == "B");
    REQUIRE(s.active_list_id == "A");   // active unaffected
    st.undo(s);
    REQUIRE(s.lists[0].id == "A");
    REQUIRE(s.lists[1].id == "B");
    REQUIRE(s.lists[2].id == "C");
}
