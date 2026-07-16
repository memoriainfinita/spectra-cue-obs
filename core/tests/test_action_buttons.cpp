// SPDX-License-Identifier: GPL-3.0
#include <algorithm>

#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/cue_number.h>
#include <spectra/engine.h>
#include <spectra/show.h>

#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

namespace {
Show show_with_owned() {
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a}; s.lists = {l}; s.active_list_id = "L";
    ButtonSlot own; own.page = 0; own.row = 0; own.col = 0;
    own.cue = Cue::make("2", "audio"); own.cue->id = "own1";
    ButtonSet bs; bs.id = "S1"; bs.layout = {own};
    s.button_sets = {bs}; s.active_set_id = "S1";
    return s;
}
}  // namespace

TEST_CASE("for_each_cue visits list and owned cues", "[action-buttons]") {
    Show s = show_with_owned();
    std::vector<std::string> ids;
    s.for_each_cue([&](const Cue& c) { ids.push_back(c.id); });
    REQUIRE(std::find(ids.begin(), ids.end(), "c1") != ids.end());
    REQUIRE(std::find(ids.begin(), ids.end(), "own1") != ids.end());
}

TEST_CASE("find_cue resolves an owned button cue", "[action-buttons]") {
    Show s = show_with_owned();
    REQUIRE(s.find_cue("own1") != nullptr);
    REQUIRE(s.find_cue("own1")->number.str() == "2");
}

TEST_CASE("duplicate_numbers spans owned button cues", "[action-buttons]") {
    Show s = show_with_owned();
    s.button_sets[0].layout[0].cue->number = *CueNumber::parse("1");  // collide with c1
    auto dups = s.duplicate_numbers();
    REQUIRE(std::find(dups.begin(), dups.end(), "c1") != dups.end());
    REQUIRE(std::find(dups.begin(), dups.end(), "own1") != dups.end());
}

TEST_CASE("SetButtonGridCommand sets and reverts grid dims", "[action-buttons]") {
    Show s;
    ButtonSet bs; bs.id = "S1"; s.button_sets = {bs}; s.active_set_id = "S1";
    UndoStack st;
    st.execute(std::make_unique<SetButtonGridCommand>("S1", 3, 10, 4), s);
    REQUIRE(s.find_set("S1")->rows == 3);
    REQUIRE(s.find_set("S1")->cols == 10);
    REQUIRE(s.find_set("S1")->pages == 4);
    st.undo(s);
    REQUIRE(s.find_set("S1")->rows == 4);
    REQUIRE(s.find_set("S1")->cols == 6);
    REQUIRE(s.find_set("S1")->pages == 1);
}

TEST_CASE("SetButtonCommand replaces layout and undoes", "[action-buttons]") {
    Show s;
    ButtonSet bs; bs.id = "S1"; s.button_sets = {bs}; s.active_set_id = "S1";
    UndoStack st;
    std::vector<ButtonSlot> after(1);
    after[0].page = 0; after[0].row = 0; after[0].col = 0; after[0].cue_ref = "c1";
    st.execute(std::make_unique<SetButtonCommand>("S1", "Assign button",
                                                  std::vector<ButtonSlot>{}, after), s);
    REQUIRE(s.find_set("S1")->layout.size() == 1);
    REQUIRE(s.find_set("S1")->layout[0].cue_ref == "c1");
    st.undo(s);
    REQUIRE(s.find_set("S1")->layout.empty());
}

TEST_CASE("SetButtonCommand reports owned cues removed on apply", "[action-buttons]") {
    ButtonSlot own; own.cue = Cue::make("9", "audio"); own.cue->id = "own1";
    std::vector<ButtonSlot> before = {own};
    std::vector<ButtonSlot> after;  // button removed
    SetButtonCommand cmd("S1", "Remove button", before, after);
    REQUIRE(cmd.cues_removed_on_apply() == std::vector<std::string>{"own1"});
    // Reverting the removal re-adds own1, so nothing is removed on revert.
    REQUIRE(cmd.cues_removed_on_revert().empty());
}

TEST_CASE("removing an owned button stops its live instance", "[action-buttons]") {
    SimulatedClock clock; CueTypeRegistry registry; EventBus bus;
    auto fake = std::make_shared<FakeCueType>();
    registry.register_type(fake);
    fake->instance_duration = Ms{100000};
    Engine engine{clock, registry, bus};
    ButtonSlot own; own.cue = Cue::make("9", "fake"); own.cue->id = "own1";
    engine.show().active_set()->layout.push_back(own);
    engine.trigger("own1", TriggerMode::direct);
    REQUIRE(engine.live_count("own1") == 1);
    std::vector<ButtonSlot> before = engine.show().active_set()->layout;
    std::vector<ButtonSlot> after;  // button removed
    engine.execute_command(
        std::make_unique<SetButtonCommand>(engine.show().active_set_id,
                                           "Remove button", before, after));
    clock.advance(Ms{1}); engine.tick();  // reap the stopped instance
    REQUIRE(engine.live_count("own1") == 0);
}

namespace {
class PathValType : public CueType {
public:
    std::string id() const override { return "pathval"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue& c) const override { return !c.target.empty(); }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
}  // namespace

TEST_CASE("validate_all marks a broken owned button cue", "[action-buttons]") {
    SimulatedClock clock; CueTypeRegistry registry; EventBus bus;
    registry.register_type(std::make_shared<PathValType>());
    Engine engine{clock, registry, bus};
    ButtonSlot own; own.cue = Cue::make("9", "pathval"); own.cue->id = "own1";
    own.cue->target = "";  // invalid
    engine.show().active_set()->layout.push_back(own);
    engine.validate_all();
    REQUIRE(engine.is_broken("own1"));
}

TEST_CASE("RemoveBusCommand drops a send from an owned audio button cue", "[action-buttons]") {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    ButtonSlot own; own.cue = Cue::make("9", "audio"); own.cue->id = "own1";
    own.cue->params["sends"] = {{{"bus", "bus-fx"}, {"level", 1.0}}};
    ButtonSet bs; bs.id = "S1"; bs.layout = {own};
    s.button_sets = {bs}; s.active_set_id = "S1";
    UndoStack st;
    st.execute(std::make_unique<RemoveBusCommand>("bus-fx", std::vector<std::string>{}), s);
    REQUIRE(s.find_cue("own1")->params["sends"].size() == 0);
    st.undo(s);
    REQUIRE(s.find_cue("own1")->params["sends"].size() == 1);
    REQUIRE(s.find_cue("own1")->params["sends"][0]["bus"] == "bus-fx");
}
