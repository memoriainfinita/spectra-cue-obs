// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/show.h>

using namespace spectra;

namespace {
Show show_with_bus_cues() {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx;
    fx.id = "bus-fx";
    fx.name = "FX";
    fx.volume = 0.5;
    fx.routing = {{"tracks", 3}};
    s.buses.push_back(fx);
    CueList l;
    l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.params["bus"] = "bus-fx";
    Cue g = Cue::make("2", "group"); g.id = "g1"; g.group_mode = GroupMode::timeline;
    Cue b = Cue::make("2.1", "audio"); b.id = "c2"; b.params["bus"] = "bus-fx";
    Cue c = Cue::make("3", "audio"); c.id = "c3"; c.params["bus"] = "main";
    g.children = {b};
    l.cues = {a, g, c};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}
}  // namespace

TEST_CASE("Bus::main is the fixed default bus") {
    Bus m = Bus::main();
    REQUIRE(m.id == std::string(kMainBusId));
    REQUIRE(m.name == "Main");
    REQUIRE(m.volume == 1.0);
    REQUIRE_FALSE(m.mute);
    REQUIRE(m.routing.is_object());
}

TEST_CASE("find_bus locates by id") {
    Show s = show_with_bus_cues();
    REQUIRE(s.find_bus("bus-fx") != nullptr);
    REQUIRE(s.find_bus("bus-fx")->name == "FX");
    REQUIRE(s.find_bus("nope") == nullptr);
}

TEST_CASE("AddBusCommand is undoable") {
    Show s = show_with_bus_cues();
    UndoStack st;
    Bus nb; nb.id = "bus-new"; nb.name = "New";
    st.execute(std::make_unique<AddBusCommand>(nb), s);
    REQUIRE(s.find_bus("bus-new") != nullptr);
    st.undo(s);
    REQUIRE(s.find_bus("bus-new") == nullptr);
    st.redo(s);
    REQUIRE(s.find_bus("bus-new") != nullptr);
}

TEST_CASE("EditBusCommand swaps full bus state") {
    Show s = show_with_bus_cues();
    UndoStack st;
    Bus before = *s.find_bus("bus-fx");
    Bus after = before;
    after.name = "FX 2";
    after.routing = {{"tracks", 63}};
    st.execute(std::make_unique<EditBusCommand>(before, after), s);
    REQUIRE(s.find_bus("bus-fx")->name == "FX 2");
    st.undo(s);
    REQUIRE(s.find_bus("bus-fx")->name == "FX");
    REQUIRE(s.find_bus("bus-fx")->routing["tracks"] == 3);
}

TEST_CASE("RemoveBusCommand drops sends to the removed bus and restores on undo") {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    a.params["sends"] = {{{"bus", "main"}, {"level", 1.0}}, {{"bus", "bus-fx"}, {"level", 0.5}}};
    Cue b = Cue::make("2", "audio"); b.id = "c2";
    b.params["sends"] = {{{"bus", "bus-fx"}, {"level", 0.3}}};   // only send is the removed bus
    CueList l; l.id = "L"; l.cues = {a, b};
    s.lists = {l}; s.active_list_id = "L";
    std::vector<std::string> affected{"c1", "c2"};
    RemoveBusCommand cmd("bus-fx", affected);
    cmd.apply(s);
    // c1 keeps only the main send; c2 becomes empty (silent, honest).
    REQUIRE(s.find_cue("c1")->params["sends"].size() == 1);
    REQUIRE(s.find_cue("c1")->params["sends"][0]["bus"] == "main");
    REQUIRE(s.find_cue("c2")->params["sends"].size() == 0);
    REQUIRE_FALSE(s.find_bus("bus-fx"));
    cmd.revert(s);
    REQUIRE(s.find_cue("c1")->params["sends"].size() == 2);
    REQUIRE(s.find_cue("c2")->params["sends"].size() == 1);
    REQUIRE(s.find_cue("c2")->params["sends"][0]["level"] == 0.3);
    REQUIRE(s.find_bus("bus-fx"));
}

TEST_CASE("RemoveBusCommand restores the bus at its original index") {
    Show s = show_with_bus_cues();
    UndoStack st;
    Bus third; third.id = "bus-3"; third.name = "Third";
    s.buses.push_back(third);
    st.execute(std::make_unique<RemoveBusCommand>("bus-fx", std::vector<std::string>{}), s);
    st.undo(s);
    REQUIRE(s.buses[1].id == "bus-fx");
}

TEST_CASE("RemoveBusCommand reports the affected cues for the engine to stop") {
    RemoveBusCommand cmd("bus-fx", {"c1", "c2"});
    REQUIRE(cmd.cues_removed_on_apply() == std::vector<std::string>{"c1", "c2"});
}
