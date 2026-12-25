// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra_host/bus_manager.h>

#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

namespace {
struct Fixture {
    class Clk : public Clock {
    public:
        Ms now() const override { return t; }
        Ms t{0};
    } clock;
    CueTypeRegistry registry;
    EventBus events;
    Engine engine{clock, registry, events};
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    BusManager buses{obs, pool, events, MonitoringType::monitor_and_output};
    std::vector<Event> bus_events;
    std::vector<std::string> warnings;

    Fixture() {
        buses.set_poster([this](std::function<void(Engine&)> fn) { fn(engine); });
        buses.set_warn([this](const std::string& w) { warnings.push_back(w); });
        events.subscribe([this](const Event& e) {
            if (e.type == EventType::bus_level) bus_events.push_back(e);
        });
    }

    FakeObsBackend::SourceRec* bus_rec(const std::string& id) {
        return obs.rec(buses.resolve(id));
    }
};

Show show_with_fx_bus() {
    Show s;
    s.buses.push_back(Bus::main());
    Bus fx;
    fx.id = "bus-fx"; fx.name = "FX"; fx.volume = 0.5; fx.mute = true;
    fx.routing = {{"tracks", 3}, {"monitoring", "monitor_only"}};
    s.buses.push_back(fx);
    CueList l; l.id = "L"; s.lists = {l}; s.active_list_id = "L";
    return s;
}
}  // namespace

TEST_CASE("show_loaded creates one source-bus per show bus with persisted state") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    auto* main_rec = f.bus_rec("main");
    auto* fx_rec = f.bus_rec("bus-fx");
    REQUIRE(main_rec != nullptr);
    REQUIRE(fx_rec != nullptr);
    REQUIRE(main_rec->is_bus);
    REQUIRE(main_rec->channel_assigned);
    // Main gets the routing defaults: tracks 1-6 + app default monitoring.
    REQUIRE(main_rec->track_mask == 0x3F);
    REQUIRE(main_rec->monitoring == MonitoringType::monitor_and_output);
    // FX gets its persisted state.
    REQUIRE(fx_rec->volume == Catch::Approx(0.5f));
    REQUIRE(fx_rec->muted);
    REQUIRE(fx_rec->track_mask == 3);
    REQUIRE(fx_rec->monitoring == MonitoringType::monitor_only);
}

TEST_CASE("a new default monitoring reaches live buses that name none") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.buses.set_default_monitoring(MonitoringType::none);
    REQUIRE(f.bus_rec("main")->monitoring == MonitoringType::none);
    REQUIRE(f.bus_rec("bus-fx")->monitoring == MonitoringType::monitor_only);
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("applying persisted state at load does not dirty the show") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    REQUIRE_FALSE(f.engine.show_modified());
    REQUIRE(f.bus_events.empty());
}

TEST_CASE("bus commands create and destroy source-buses through reconcile") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    Bus nb; nb.id = "bus-n"; nb.name = "N";
    f.engine.execute_command(std::make_unique<AddBusCommand>(nb));
    REQUIRE(f.buses.resolve("bus-n"));
    SourceHandle h = f.buses.resolve("bus-n");
    f.engine.undo();
    REQUIRE(f.obs.rec(h)->destroyed);
    REQUIRE(f.buses.resolve("bus-n") == f.buses.resolve("main"));  // fallback now
}

TEST_CASE("pool exhaustion leaves the bus without source and warns") {
    Fixture f;
    ChannelPool tiny(60, 60);   // one channel
    BusManager bm(f.obs, tiny, f.events, MonitoringType::none);
    std::vector<std::string> warns;
    bm.set_warn([&](const std::string& w) { warns.push_back(w); });
    bm.set_poster([&f](std::function<void(Engine&)> fn) { fn(f.engine); });
    Show s = show_with_fx_bus();
    bm.reconcile(s);
    REQUIRE_FALSE(warns.empty());
    // main got the only channel; fx has no source -> resolve falls back to main
    REQUIRE(bm.resolve("bus-fx") == bm.resolve("main"));
}

TEST_CASE("resolve falls back to main with a warning") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.warnings.clear();
    REQUIRE(f.buses.resolve("bus-ghost") == f.buses.resolve("main"));
    REQUIRE_FALSE(f.warnings.empty());
}

TEST_CASE("set_level writes native state; the mirror emits bus_level and dirties") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    REQUIRE(f.buses.set_level("bus-fx", 0.8, false));
    REQUIRE(f.bus_rec("bus-fx")->volume == Catch::Approx(0.8f));
    REQUIRE_FALSE(f.bus_rec("bus-fx")->muted);
    REQUIRE_FALSE(f.bus_events.empty());
    REQUIRE(f.bus_events.back().bus_id == "bus-fx");
    REQUIRE(f.bus_events.back().volume == Catch::Approx(0.8));
    REQUIRE(f.engine.show_modified());   // external dirty via the mirror
    REQUIRE_FALSE(f.buses.set_level("bus-ghost", 1.0, std::nullopt));
}

TEST_CASE("sync_native_to_show reads back the native state") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.buses.set_level("bus-fx", 0.9, false);
    Show& s = f.engine.show();
    f.buses.sync_native_to_show(s);
    REQUIRE(s.find_bus("bus-fx")->volume == Catch::Approx(0.9));
    REQUIRE_FALSE(s.find_bus("bus-fx")->mute);
    REQUIRE(s.find_bus("bus-fx")->routing["tracks"] == 3);
    REQUIRE(s.find_bus("bus-fx")->routing["monitoring"] == "monitor_only");
}

TEST_CASE("editing a bus's routing re-applies it to the live source") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    Bus before = *f.engine.show().find_bus("bus-fx");
    Bus after = before;
    after.routing = {{"tracks", 63}, {"monitoring", "none"}};
    f.engine.execute_command(std::make_unique<EditBusCommand>(before, after));
    REQUIRE(f.bus_rec("bus-fx")->track_mask == 63);
    REQUIRE(f.bus_rec("bus-fx")->monitoring == MonitoringType::none);
}

TEST_CASE("renaming a bus renames its source (mixer entry)") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    Bus before = *f.engine.show().find_bus("bus-fx");
    Bus after = before;
    after.name = "FX 2";
    f.engine.execute_command(std::make_unique<EditBusCommand>(before, after));
    REQUIRE(f.bus_rec("bus-fx")->name == "Spectra Bus: FX 2");
}

TEST_CASE("balance: applied at load, set via set_level, read back at save") {
    Fixture f;
    Show s = show_with_fx_bus();
    s.find_bus("bus-fx")->balance = 0.5;
    f.engine.load_show(s);
    REQUIRE(f.bus_rec("bus-fx")->balance == Catch::Approx(0.5f));   // create applies it
    REQUIRE_FALSE(f.engine.show_modified());                        // load is not an edit

    REQUIRE(f.buses.set_level("bus-fx", std::nullopt, std::nullopt, -0.25));
    REQUIRE(f.bus_rec("bus-fx")->balance == Catch::Approx(-0.25f));
    REQUIRE(f.engine.show_modified());   // balance edits persist at save

    auto j = f.buses.live_levels();
    REQUIRE(j["bus-fx"]["balance"] == Catch::Approx(-0.25));

    Show& cur = f.engine.show();
    f.buses.sync_native_to_show(cur);
    REQUIRE(cur.find_bus("bus-fx")->balance == Catch::Approx(-0.25));
}

TEST_CASE("live_levels reads current native volume and mute per bus") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    f.buses.set_level("bus-fx", 0.7, true);
    auto j = f.buses.live_levels();
    REQUIRE(j["bus-fx"]["volume"] == Catch::Approx(0.7));
    REQUIRE(j["bus-fx"]["mute"] == true);
    REQUIRE(j.contains("main"));
}

TEST_CASE("suspend releases every bus and resume brings them back with their levels") {
    Fixture f;
    f.engine.load_show(show_with_fx_bus());
    auto* before = f.bus_rec("bus-fx");
    before->volume = 0.25f;                       // moved in the OBS mixer, not saved
    f.buses.suspend(f.engine.show());
    REQUIRE(before->destroyed);
    REQUIRE(f.buses.live_levels().empty());

    f.engine.load_show(f.engine.show());          // an edit meanwhile creates nothing
    REQUIRE(f.buses.live_levels().empty());

    f.buses.resume(f.engine.show());
    auto* after = f.bus_rec("bus-fx");
    REQUIRE(after != nullptr);
    REQUIRE(after->channel_assigned);
    REQUIRE(after->volume == Catch::Approx(0.25f));
    REQUIRE(after->muted);
    REQUIRE(after->track_mask == 3);
    REQUIRE(f.buses.live_levels().size() == 2);
    REQUIRE(f.warnings.empty());                  // the pool channels came back too
}

TEST_CASE("suspending without buses does not make resume create them") {
    Fixture f;
    f.buses.suspend(f.engine.show());
    f.buses.resume(f.engine.show());
    REQUIRE(f.buses.live_levels().empty());
}
