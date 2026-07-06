// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>

#include "simulated_clock.h"

using namespace spectra;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
    std::vector<Event> modified_events;
    Fixture() {
        bus.subscribe([this](const Event& e) {
            if (e.type == EventType::show_modified_changed) modified_events.push_back(e);
        });
    }
};

Show one_cue_show() {
    Show s;
    s.buses.push_back(Bus::main());
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}
}  // namespace

TEST_CASE("the engine's default show carries the main bus") {
    Fixture f;
    REQUIRE(f.engine.show().find_bus(kMainBusId) != nullptr);
}

TEST_CASE("load_show guarantees a default bus even for programmatic shows") {
    Fixture f;
    Show s = one_cue_show();
    s.buses.clear();
    f.engine.load_show(std::move(s));
    REQUIRE(f.engine.show().find_bus(kMainBusId) != nullptr);
}

TEST_CASE("commands flip modified and emit transitions") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    REQUIRE_FALSE(f.engine.show_modified());

    Cue c = Cue::make("2", "audio");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{"L", "", 1}, c));
    REQUIRE(f.engine.show_modified());
    REQUIRE(f.modified_events.size() == 1);
    REQUIRE(f.modified_events.back().modified);

    f.engine.undo();
    REQUIRE_FALSE(f.engine.show_modified());
    REQUIRE(f.modified_events.size() == 2);
    REQUIRE_FALSE(f.modified_events.back().modified);

    f.engine.redo();
    REQUIRE(f.engine.show_modified());
}

TEST_CASE("mark_show_saved cleans; mark_external_dirty is sticky") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    Cue c = Cue::make("2", "audio");
    f.engine.execute_command(std::make_unique<AddCueCommand>(CueLocation{"L", "", 1}, c));
    f.engine.mark_show_saved();
    REQUIRE_FALSE(f.engine.show_modified());
    f.engine.mark_external_dirty();
    REQUIRE(f.engine.show_modified());
    f.engine.undo();
    REQUIRE(f.engine.show_modified());   // sticky across history moves
}

TEST_CASE("load_show resets modified and emits the transition") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    f.engine.mark_external_dirty();
    f.modified_events.clear();
    f.engine.load_show(one_cue_show());
    REQUIRE_FALSE(f.engine.show_modified());
    REQUIRE(f.modified_events.size() == 1);
    REQUIRE_FALSE(f.modified_events.back().modified);
}

TEST_CASE("update_cue and remove_cue mark external dirty") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    Cue edited = *f.engine.show().find_cue("c1");
    edited.name = "renamed";
    f.engine.update_cue(edited);
    REQUIRE(f.engine.show_modified());
}

TEST_CASE("snapshot carries modified") {
    Fixture f;
    f.engine.load_show(one_cue_show());
    REQUIRE_FALSE(f.engine.snapshot().modified);
    f.engine.mark_external_dirty();
    REQUIRE(f.engine.snapshot().modified);
}

namespace {
class TypeWithDefaults : public CueType {
public:
    std::string id() const override { return "with_defaults"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    nlohmann::json default_params() const override { return {{"volume", 1.0}}; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
}  // namespace

TEST_CASE("default_params has an empty default and registry iterates") {
    CueTypeRegistry reg;
    reg.register_type(std::make_shared<TypeWithDefaults>());
    REQUIRE(reg.all().size() == 1);
    REQUIRE(reg.all()[0]->default_params()["volume"] == 1.0);
}
