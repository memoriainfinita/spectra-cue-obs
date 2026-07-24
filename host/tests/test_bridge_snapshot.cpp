// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra_host/audio_cue.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/bridge_snapshot.h>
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
    EventBus bus;
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    BusManager buses{obs, pool, bus, MonitoringType::none};
    Fixture() {
        Show bs; bs.buses.push_back(Bus::main()); buses.reconcile(bs);
        registry.register_type(std::make_shared<AudioCueType>(obs, buses));
    }
    Engine engine{clock, registry, bus};
};
}  // namespace

TEST_CASE("snapshot carries show, playheads, transport and durations") {
    Fixture f;
    f.obs.probe_table["a.wav"] = Ms{2000};
    Show s;
    s.name = "SnapShow";
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    l.cues = {a};
    s.lists = {l};
    s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    f.engine.select("c1");
    f.engine.pause_all();

    auto j = snapshot_json(f.engine);
    REQUIRE(j["show"]["name"] == "SnapShow");
    REQUIRE(j["show"]["lists"][0]["cues"][0]["id"] == "c1");
    REQUIRE(j["playheads"]["L"] == "c1");
    REQUIRE(j["active_list_id"] == "L");
    REQUIRE(j.contains("active_set_id"));
    REQUIRE(j["active_set_id"] == f.engine.show().active_set_id);
    REQUIRE(j["transport_paused"] == true);
    REQUIRE(j["durations"]["c1"] == 2000);
    REQUIRE(j["live"].is_array());
    REQUIRE(j["broken"].is_array());
}

TEST_CASE("snapshot carries the armed offset, null when nothing is armed") {
    Fixture f;
    f.obs.probe_table["a.wav"] = Ms{2000};
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));

    REQUIRE(snapshot_json(f.engine)["armed"].is_null());

    f.engine.select("c1");
    f.engine.seek("c1", Ms{700});            // stopped cue -> Load to Time arms
    auto j = snapshot_json(f.engine);
    REQUIRE(j["armed"]["cue_id"] == "c1");
    REQUIRE(j["armed"]["position_ms"] == 700);
}

TEST_CASE("running instance appears in live with its state") {
    Fixture f;
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    a.params = {{"play_count", 0}};   // loop: stays running
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    f.engine.select("c1");
    f.engine.go();
    auto j = snapshot_json(f.engine);
    bool found = false;
    for (auto& e : j["live"])
        if (e["cue_id"] == "c1" && e["state"] == "running" && e["paused"] == false)
            found = true;
    REQUIRE(found);
}

TEST_CASE("live entry reports vamping for a looping cue with a region") {
    Fixture f;
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    a.params = {{"loop", true}, {"loop_start_ms", 1000}, {"loop_end_ms", 3000}};
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    f.engine.select("c1");
    f.engine.go();
    auto j = snapshot_json(f.engine);
    bool found = false;
    for (auto& e : j["live"])
        if (e["cue_id"] == "c1") { REQUIRE(e["vamping"] == true); found = true; }
    REQUIRE(found);
}

TEST_CASE("live entry reports the loop pass count") {
    Fixture f;
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    a.params = {{"loop", true}, {"loop_start_ms", 1000}, {"loop_end_ms", 3000}, {"loop_count", 3}};
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    f.engine.select("c1");
    f.engine.go();
    auto j = snapshot_json(f.engine);
    bool found = false;
    for (auto& e : j["live"])
        if (e["cue_id"] == "c1") {
            REQUIRE(e["loops_total"] == 3);
            REQUIRE(e["loops_done"] == 0);
            found = true;
        }
    REQUIRE(found);
}

TEST_CASE("snapshot carries modified, undo labels and buses") {
    Fixture f;
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));

    auto j = snapshot_json(f.engine);
    REQUIRE(j["modified"] == false);
    REQUIRE(j["undo_label"].is_null());
    REQUIRE(j["show"]["buses"].size() == 1);   // load_show guarantees the main bus

    f.engine.execute_command(std::make_unique<AddCueCommand>(
        CueLocation{"L", "", 0}, Cue::make("9", "audio")));
    j = snapshot_json(f.engine);
    REQUIRE(j["modified"] == true);
    REQUIRE(j["undo_label"].get<std::string>().rfind("Add cue", 0) == 0);
    REQUIRE(j["redo_label"].is_null());
}

TEST_CASE("descriptors_json lists every registered type") {
    CueTypeRegistry reg;
    FakeObsBackend obs;
    ChannelPool pool(50, 55);
    EventBus events;
    BusManager buses(obs, pool, events, MonitoringType::none);
    reg.register_type(std::make_shared<AudioCueType>(obs, buses));
    auto j = descriptors_json(reg);
    REQUIRE(j.contains("audio"));
    REQUIRE(j["audio"]["schema_version"] == 1);
    REQUIRE(j["audio"]["default_fade_param"] == "volume");
    bool has_sends_kind = false;
    for (auto& p : j["audio"]["properties"])
        if (p["kind"] == "sends") has_sends_kind = true;
    REQUIRE(has_sends_kind);
}

TEST_CASE("snapshot carries natural durations ignoring overrides") {
    Fixture f;
    f.obs.probe_table["a.wav"] = Ms{2000};
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1"; a.target = "a.wav";
    a.duration_override = Ms{800};
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    f.engine.load_show(std::move(s));

    auto j = snapshot_json(f.engine);
    REQUIRE(j["durations"]["c1"] == 800);           // effective = override
    REQUIRE(j["natural_durations"]["c1"] == 2000);  // natural ignores the override
}

namespace {
class DurType : public spectra::CueType {
public:
    std::string id() const override { return "durtype"; }
    spectra::PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const spectra::Cue&) const override { return true; }
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override { return spectra::Ms{4000}; }
    std::unique_ptr<spectra::CueInstance> create_instance(const spectra::Cue&, spectra::CueTypeCallbacks) override { return nullptr; }
};
}  // namespace

TEST_CASE("snapshot reports duration for an owned button cue", "[action-buttons]") {
    Fixture f;
    f.registry.register_type(std::make_shared<DurType>());
    spectra::ButtonSlot own; own.cue = spectra::Cue::make("9", "durtype"); own.cue->id = "own1";
    f.engine.show().active_set()->layout.push_back(own);
    auto j = snapshot_json(f.engine);
    REQUIRE(j["durations"].contains("own1"));
    REQUIRE(j["durations"]["own1"] == 4000);
}

TEST_CASE("obs_environment_json serializes the backend environment") {
    FakeObsBackend obs;
    obs.env.scenes = {"Main", "Cam"};
    obs.env.scene_sources = {{"Main", {"Cam1", "Logo"}}};
    obs.env.audio_sources = {"Mic"};
    obs.env.source_filters = {{"Cam1", {"Blur"}}};
    obs.env.hotkeys = {{"OBSBasic.StartRecording", "Start Recording"}};
    auto j = obs_environment_json(obs);
    REQUIRE(j["scenes"] == nlohmann::json::array({"Main", "Cam"}));
    REQUIRE(j["scene_sources"]["Main"] == nlohmann::json::array({"Cam1", "Logo"}));
    REQUIRE(j["audio_sources"] == nlohmann::json::array({"Mic"}));
    REQUIRE(j["source_filters"]["Cam1"] == nlohmann::json::array({"Blur"}));
    REQUIRE(j["hotkeys"][0]["name"] == "OBSBasic.StartRecording");
    REQUIRE(j["hotkeys"][0]["description"] == "Start Recording");
}
