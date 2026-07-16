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

TEST_CASE("AddSetCommand appends an empty set and activates it, undoable", "[sets]") {
    Show s;
    ButtonSet a; a.id = "S1"; a.name = "One"; s.button_sets = {a}; s.active_set_id = "S1";
    UndoStack st;
    st.execute(std::make_unique<AddSetCommand>("Sx", "Two"), s);
    REQUIRE(s.button_sets.size() == 2);
    REQUIRE(s.find_set("Sx") != nullptr);
    REQUIRE(s.find_set("Sx")->layout.empty());
    REQUIRE(s.active_set_id == "Sx");
    st.undo(s);
    REQUIRE(s.find_set("Sx") == nullptr);
    REQUIRE(s.active_set_id == "S1");
    st.redo(s);
    REQUIRE(s.active_set_id == "Sx");
}

TEST_CASE("RenameSetCommand swaps the name, undoable", "[sets]") {
    Show s;
    ButtonSet a; a.id = "S1"; a.name = "One"; s.button_sets = {a}; s.active_set_id = "S1";
    UndoStack st;
    st.execute(std::make_unique<RenameSetCommand>("S1", "One", "Renamed"), s);
    REQUIRE(s.find_set("S1")->name == "Renamed");
    st.undo(s);
    REQUIRE(s.find_set("S1")->name == "One");
}

TEST_CASE("ReorderSetCommand moves a set and restores order on undo", "[sets]") {
    Show s;
    ButtonSet a; a.id = "A"; ButtonSet b; b.id = "B"; ButtonSet c; c.id = "C";
    s.button_sets = {a, b, c}; s.active_set_id = "A";
    UndoStack st;
    st.execute(std::make_unique<ReorderSetCommand>("C", 0), s);
    REQUIRE(s.button_sets[0].id == "C");
    REQUIRE(s.active_set_id == "A");
    st.undo(s);
    REQUIRE(s.button_sets[0].id == "A");
    REQUIRE(s.button_sets[2].id == "C");
}

TEST_CASE("RemoveSetCommand removes an active set, reactivates neighbour, undoable", "[sets]") {
    Show s;
    ButtonSet a; a.id = "A"; ButtonSet b; b.id = "B";
    ButtonSlot slot; slot.cue = Cue::make("1", "audio"); slot.cue->id = "own1"; b.layout = {slot};
    ButtonSet d; d.id = "D";
    s.button_sets = {a, b, d}; s.active_set_id = "B";
    UndoStack st;
    st.execute(std::make_unique<RemoveSetCommand>("B", std::vector<std::string>{"own1"}), s);
    REQUIRE(s.find_set("B") == nullptr);
    REQUIRE(s.active_set_id == "A");
    st.undo(s);
    REQUIRE(s.find_set("B") != nullptr);
    REQUIRE(s.button_sets[1].id == "B");
    REQUIRE(s.active_set_id == "B");
}

TEST_CASE("RemoveSetCommand reports removed owned cue ids", "[sets]") {
    RemoveSetCommand cmd("B", {"own1", "own2"});
    REQUIRE(cmd.cues_removed_on_apply() == std::vector<std::string>{"own1", "own2"});
}
