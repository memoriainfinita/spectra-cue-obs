// SPDX-License-Identifier: GPL-3.0
#include <chrono>
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bus_manager.h>
#include "fake_obs_backend.h"
#include "fake_osc_sender.h"
#include "fake_midi_sender.h"
#include "fake_http_sender.h"
#include <spectra_host/inbound_message.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace spectra;
using namespace spectra::host;

namespace {
class StubType : public CueType {
public:
    explicit StubType(std::string id) : id_(std::move(id)) {}
    std::string id() const override { return id_; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    nlohmann::json default_params() const override {
        return {{"bus", "main"}, {"volume", 1.0}};
    }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
private:
    std::string id_;
};

// A cue-type with a real descriptor, so a mixed selection has something to
// intersect. Params are named by the descriptor it is built with.
class DescType : public CueType {
public:
    DescType(std::string id, std::vector<PropertySpec> props)
        : id_(std::move(id)), props_(std::move(props)) {}
    std::string id() const override { return id_; }
    PropertyDescriptor descriptor() const override {
        PropertyDescriptor d;
        d.properties = props_;
        return d;
    }
    bool validate(const Cue&) const override { return true; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
private:
    std::string id_;
    std::vector<PropertySpec> props_;
};

// A cue-type whose instance stays live (indefinite duration, never finishes),
// so per-cue transport (play/pause/resume/stop) has something to act on.
class HoldInstance : public CueInstance {
public:
    bool start() override { return true; }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const Curve&, Ms) override {}
    std::optional<Ms> duration() const override { return std::nullopt; }
};
class HoldType : public CueType {
public:
    std::string id() const override { return "hold"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return std::make_unique<HoldInstance>();
    }
};

Show hold_cue_show() {
    Show s;
    s.name = "P";
    s.buses.push_back(Bus::main());
    CueList l;
    l.id = "L";
    Cue a = Cue::make("1", "hold"); a.id = "c1";
    Cue b = Cue::make("2", "hold"); b.id = "c2";
    l.cues = {a, b};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}

// Validity depends on target, so relinking can flip broken.
class PathType : public CueType {
public:
    std::string id() const override { return "pathtype"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue& c) const override { return !c.target.empty(); }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
}  // namespace

struct EngineFixture {
    class Clk : public Clock {
    public:
        Ms now() const override { return t; }
        Ms t{0};
    } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
    SessionState session;
    BridgeContext ctx{engine, nullptr, &session};
    EngineFixture() { registry.register_type(std::make_shared<StubType>("audio")); }
};

static Show two_cue_show() {
    Show s;
    s.name = "P";
    s.buses.push_back(Bus::main());
    CueList l;
    l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    Cue b = Cue::make("2", "audio"); b.id = "c2";
    l.cues = {a, b};
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}

TEST_CASE("add/edit/remove osc destination via bridge and sender stays synced", "[osc]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    FakeOscSender osc;
    f.ctx.osc = &osc;

    CommandResult add = apply_command(f.ctx, {{"cmd", "add_osc_destination"},
        {"name", "Lights"}, {"host", "10.0.0.5"}, {"port", 9000}});
    REQUIRE(add.ok);
    std::string id = add.data["destination_id"];
    REQUIRE(f.engine.show().osc_destinations.size() == 1);
    REQUIRE(osc.map.count(id) == 1);                       // synced

    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_osc_destination"},
        {"destination", {{"id", id}, {"name", "Console"}, {"host", "10.0.0.6"}, {"port", 8001}}}}).ok);
    REQUIRE(f.engine.show().find_osc_destination(id)->port == 8001);
    REQUIRE(osc.map[id].host == "10.0.0.6");               // re-synced

    CommandResult bad = apply_command(f.ctx, {{"cmd", "add_osc_destination"},
        {"name", "X"}, {"host", "10.0.0.5"}, {"port", 99999}});
    REQUIRE_FALSE(bad.ok);                                 // port out of range

    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_osc_destination"}, {"destination_id", id}}).ok);
    REQUIRE(f.engine.show().osc_destinations.empty());
    REQUIRE(osc.map.empty());                              // synced
}

TEST_CASE("add/edit/remove http destination via bridge and sender stays synced", "[http]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    FakeHttpSender http;
    f.ctx.http = &http;

    CommandResult add = apply_command(f.ctx, {{"cmd", "add_http_destination"},
        {"name", "Lights"}, {"base_url", "https://api.example.com"},
        {"headers", nlohmann::json::array({{{"name", "Authorization"}, {"value", "Bearer x"}}})}});
    REQUIRE(add.ok);
    std::string id = add.data["destination_id"];
    REQUIRE(f.engine.show().http_destinations.size() == 1);
    REQUIRE(http.map.count(id) == 1);                      // synced
    REQUIRE(http.map[id].headers.size() == 1);

    CommandResult bad = apply_command(f.ctx, {{"cmd", "add_http_destination"},
        {"name", "Bad"}, {"base_url", "ftp://x"}});
    REQUIRE_FALSE(bad.ok);                                 // scheme must be http/https

    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_http_destination"},
        {"destination", {{"id", id}, {"base_url", "https://b"}}}}).ok);
    REQUIRE(f.engine.show().find_http_destination(id)->base_url == "https://b");
    REQUIRE(http.map[id].base_url == "https://b");         // re-synced

    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_http_destination"}, {"destination_id", id}}).ok);
    REQUIRE(f.engine.show().http_destinations.empty());
    REQUIRE(http.map.empty());                             // synced
}

TEST_CASE("select, pause and resume commands reach the engine") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "select"}, {"cue_id", "c2"}}).ok);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == "c2");
    REQUIRE(apply_command(f.ctx, {{"cmd", "pause"}}).ok);
    REQUIRE(f.engine.snapshot().transport_paused);
    REQUIRE(apply_command(f.ctx, {{"cmd", "resume"}}).ok);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);
}

TEST_CASE("play_cue fires a cue directly without stacking duplicates") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    f.engine.load_show(hold_cue_show());   // cues default to retrigger=restart
    REQUIRE(apply_command(f.ctx, {{"cmd", "play_cue"}, {"cue_id", "c1"}}).ok);
    REQUIRE(f.engine.live_count("c1") == 1);
    // A second play restarts in place (retrigger=restart); it never adds a
    // second overlapping copy. Restart marks the old instance done; the
    // engine loop reaps it on the next tick.
    REQUIRE(apply_command(f.ctx, {{"cmd", "play_cue"}, {"cue_id", "c1"}}).ok);
    f.engine.tick();
    REQUIRE(f.engine.live_count("c1") == 1);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "play_cue"}}).ok);   // missing cue_id
}

TEST_CASE("seek_cue accepts cue_id and position_ms") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    f.engine.load_show(hold_cue_show());
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "seek_cue"}}).ok);   // missing cue_id
    REQUIRE(apply_command(f.ctx, {{"cmd", "seek_cue"}, {"cue_id", "c1"}, {"position_ms", 500}}).ok);
}

TEST_CASE("pause_cue and resume_cue act on a single live cue") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    f.engine.load_show(hold_cue_show());
    apply_command(f.ctx, {{"cmd", "play_cue"}, {"cue_id", "c1"}});
    REQUIRE(f.engine.live_count("c1") == 1);
    REQUIRE(apply_command(f.ctx, {{"cmd", "pause_cue"}, {"cue_id", "c1"}}).ok);
    REQUIRE(f.engine.is_paused("c1"));
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);   // per-cue, not global
    REQUIRE(apply_command(f.ctx, {{"cmd", "resume_cue"}, {"cue_id", "c1"}}).ok);
    REQUIRE_FALSE(f.engine.is_paused("c1"));
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "pause_cue"}}).ok);    // missing cue_id
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "resume_cue"}}).ok);   // missing cue_id
}

TEST_CASE("devamp_cue reaches the engine and validates the cue_id") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    f.engine.load_show(hold_cue_show());
    apply_command(f.ctx, {{"cmd", "play_cue"}, {"cue_id", "c1"}});
    REQUIRE(apply_command(f.ctx, {{"cmd", "devamp_cue"}, {"cue_id", "c1"}}).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "devamp_cue"}}).ok);   // missing cue_id
}

TEST_CASE("set_corner_pin_live dispatch: ok on a cue, errors on bad input") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json ok = {{"cmd", "set_corner_pin_live"}, {"cue_id", "c1"},
                         {"corners", {{0.1, 0.0}, {0.9, 0.0}, {1.0, 1.0}, {0.0, 1.0}}}};
    REQUIRE(apply_command(f.ctx, ok).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_corner_pin_live"}}).ok);   // missing cue_id
    nlohmann::json bad = {{"cmd", "set_corner_pin_live"}, {"cue_id", "c1"},
                          {"corners", {{0.1, 0.0}, {0.9, 0.0}}}};                // 2 corners
    REQUIRE_FALSE(apply_command(f.ctx, bad).ok);
}

TEST_CASE("preview_corner_pin on a non-visual cue is a no-op success") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());   // c1/c2 are type "audio", not visual
    nlohmann::json body = {{"cmd", "preview_corner_pin"}, {"cue_id", "c1"}, {"on", true}};
    REQUIRE(apply_command(f.ctx, body).ok);
    REQUIRE(f.engine.live_count("c1") == 0);   // no preview started for a non-visual cue
}

TEST_CASE("preview transport commands dispatch; preview_state returns data") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "preview_play"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "preview_pause"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "preview_seek"}, {"position_ms", 500}}).ok);
    CommandResult r = apply_command(f.ctx, {{"cmd", "preview_state"}});
    REQUIRE(r.ok);
    REQUIRE(r.data.value("active", true) == false);   // no preview running in this fixture
}

TEST_CASE("go and panic are accepted") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "select"}, {"cue_id", "c1"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "go"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "panic"}}).ok);
}

TEST_CASE("malformed and unknown commands fail without throwing") {
    EngineFixture f;
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "frobnicate"}}).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"nope", 1}}).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "select"}}).ok);   // missing cue_id
}

TEST_CASE("open_show_on_engine loads and arms the first cue") {
    EngineFixture f;
    auto path = std::filesystem::path(SPECTRA_HOST_DATA_DIR) / "test-show.spectra";
    CommandResult r = open_show_on_engine(f.ctx, path, false, false);
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id ==
            f.engine.show().active_list()->cues.front().id);
    REQUIRE(f.session.show_path == path);
    CommandResult bad = open_show_on_engine(f.ctx, "Z:/no/such.spectra", false, false);
    REQUIRE_FALSE(bad.ok);
    REQUIRE_FALSE(bad.error.empty());
}

TEST_CASE("add_cue creates a cue with defaults, auto number and selection") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    REQUIRE(r.ok);
    std::string id = r.data["cue_id"];
    Cue* c = f.engine.show().find_cue(id);
    REQUIRE(c != nullptr);
    REQUIRE(c->number.str() == "3");                       // max("1","2") + 1
    REQUIRE(c->params["volume"] == 1.0);                   // cue-type defaults
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == id);
    REQUIRE(f.engine.show().active_list()->cues.size() == 3);
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(id) == nullptr);      // undoable
}

TEST_CASE("add_cue accepts an explicit location and a group with mode") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto g = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "group"},
                                   {"mode", "timeline"},
                                   {"location", {{"list_id", "L"}, {"index", 0}}}});
    REQUIRE(g.ok);
    Cue* gc = f.engine.show().find_cue(g.data["cue_id"]);
    REQUIRE(gc->group_mode == GroupMode::timeline);
    auto child = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"},
                                       {"location", {{"list_id", "L"},
                                                     {"parent_id", gc->id}, {"index", 0}}}});
    REQUIRE(child.ok);
    REQUIRE(f.engine.show().find_cue(gc->id)->children.size() == 1);
}

TEST_CASE("add_cue with an unknown type fails") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "nope"}}).ok);
}

TEST_CASE("remove_cue is undoable and clears the playhead off the removed cue") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.select("c1");
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_cue"}, {"cue_id", "c1"}}).ok);
    REQUIRE(f.engine.show().find_cue("c1") == nullptr);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == "c2");
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue("c1") != nullptr);
}

TEST_CASE("edit_cue applies a full cue, rejects duplicates and type changes") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json cue_json = cue_to_json(*f.engine.show().find_cue("c1"));
    cue_json["name"] = "renamed";
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", cue_json}}).ok);
    REQUIRE(f.engine.show().find_cue("c1")->name == "renamed");

    nlohmann::json dup = cue_to_json(*f.engine.show().find_cue("c1"));
    dup["number"] = "2";                                    // c2 already owns "2"
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", dup}}).ok);

    nlohmann::json retype = cue_to_json(*f.engine.show().find_cue("c1"));
    retype["type"] = "video";
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", retype}}).ok);

    nlohmann::json ghost = cue_to_json(*f.engine.show().find_cue("c1"));
    ghost["id"] = "cue-ghost";
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", ghost}}).ok);
}

TEST_CASE("move_cue reorders within the list") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "move_cue"}, {"cue_id", "c1"},
                                  {"location", {{"list_id", "L"}, {"index", 1}}}}).ok);
    REQUIRE(f.engine.show().active_list()->cues[1].id == "c1");
    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == "c1");
}

TEST_CASE("renumber uses the active list by default") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "renumber"}, {"start", 10}, {"step", 10}}).ok);
    REQUIRE(f.engine.show().active_list()->cues[0].number.str() == "10");
    REQUIRE(f.engine.show().active_list()->cues[1].number.str() == "20");
}

TEST_CASE("undo and redo answer the next labels") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    auto u = apply_command(f.ctx, {{"cmd", "undo"}});
    REQUIRE(u.ok);
    REQUIRE(u.data["redo_label"].get<std::string>().rfind("Add cue", 0) == 0);
    REQUIRE(u.data["undo_label"].is_null());
    auto r2 = apply_command(f.ctx, {{"cmd", "redo"}});
    REQUIRE(r2.ok);
    REQUIRE(r2.data["undo_label"].get<std::string>().rfind("Add cue", 0) == 0);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "redo"}}).ok);   // nothing to redo
}

namespace {
std::filesystem::path scratch_dir() {
    auto d = std::filesystem::temp_directory_path() / "spectra-3b-tests";
    std::filesystem::create_directories(d);
    return d;
}
}  // namespace

TEST_CASE("new_show guards unsaved changes and force overrides") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.session.show_path = "somewhere.spectra";
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});   // dirty now
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "new_show"}}).ok);
    auto r = apply_command(f.ctx, {{"cmd", "new_show"}, {"force", true}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().lists.size() == 1);
    REQUIRE(f.engine.show().lists[0].cues.empty());
    REQUIRE(f.engine.show().find_bus(kMainBusId) != nullptr);
    REQUIRE(f.session.show_path.empty());
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("save_show without any path answers need_path") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "save_show"}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "need_path");
}

TEST_CASE("save_show writes, records the session path and cleans modified") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    auto path = scratch_dir() / "saved.spectra";
    auto r = apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}});
    REQUIRE(r.ok);
    REQUIRE(std::filesystem::exists(path));
    REQUIRE(f.session.show_path == path);
    REQUIRE_FALSE(f.engine.show_modified());
    // Second save reuses the session path.
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}}).ok);
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("save_show persists native bus state through the BusManager") {
    EngineFixture f;
    FakeObsBackend obs;
    ChannelPool pool(50, 55);
    BusManager buses(obs, pool, f.bus, MonitoringType::none);
    buses.set_poster([&f](std::function<void(Engine&)> fn) { fn(f.engine); });
    f.ctx.buses = &buses;
    f.engine.load_show(two_cue_show());
    buses.set_level("main", 0.33, std::nullopt);
    auto path = scratch_dir() / "levels.spectra";
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);
    auto loaded = spectra::load_show(path);
    REQUIRE(loaded.ok);
    REQUIRE(loaded.show.find_bus("main")->volume == Catch::Approx(0.33));
}

TEST_CASE("open_show guards dirty and force overrides") {
    EngineFixture f;
    auto path = scratch_dir() / "reopen.spectra";
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});   // dirty
    auto blocked = open_show_on_engine(f.ctx, path, /*force=*/false, /*from_autosave=*/false);
    REQUIRE_FALSE(blocked.ok);
    REQUIRE(blocked.error == "unsaved_changes");
    REQUIRE(open_show_on_engine(f.ctx, path, true, false).ok);
    REQUIRE(f.session.show_path == path);
    REQUIRE_FALSE(f.engine.show_modified());
}

TEST_CASE("open_show relinks moved media and opens dirty") {
    EngineFixture f;
    auto dir = scratch_dir() / "relink";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "media");
    std::ofstream(dir / "media" / "boom.wav") << "x";

    f.engine.load_show(two_cue_show());
    f.engine.show().active_list()->cues[0].target = (dir / "media" / "boom.wav").string();
    auto path = dir / "show.spectra";
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);

    std::filesystem::create_directories(dir / "moved");
    std::filesystem::rename(dir / "media" / "boom.wav", dir / "moved" / "boom.wav");

    REQUIRE(open_show_on_engine(f.ctx, path, /*force=*/true, /*from_autosave=*/false).ok);
    REQUIRE(std::filesystem::path(f.engine.show().active_list()->cues[0].target)
                .lexically_normal() == (dir / "moved" / "boom.wav").lexically_normal());
    REQUIRE(f.engine.show_modified());   // relinked targets differ from the saved file
}

TEST_CASE("a show restored from autosave opens dirty") {
    EngineFixture f;
    auto path = scratch_dir() / "recover.spectra";
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "save_show"}, {"path", path.string()}}).ok);
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    autosave_on_engine(f.ctx);                                    // writes .autosave
    // Two writes in a row can carry the same time on a file system with a coarse clock.
    std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) -
                                               std::chrono::seconds(1));
    REQUIRE(spectra::has_newer_autosave(path));
    auto r = open_show_on_engine(f.ctx, path, true, /*from_autosave=*/true);
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.size() == 3);    // recovered edit
    REQUIRE(f.engine.show_modified());                            // born dirty
    REQUIRE(f.session.show_path == path);
}

TEST_CASE("autosave_on_engine is a no-op when clean or pathless") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    autosave_on_engine(f.ctx);                       // clean: nothing to check, no crash
    apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"}});
    autosave_on_engine(f.ctx);                       // dirty but no path: no file
    REQUIRE(f.session.show_path.empty());
}

TEST_CASE("bus commands: add, edit, remove; main is protected") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_bus"}, {"name", "FX"}});
    REQUIRE(r.ok);
    std::string id = r.data["bus_id"];
    REQUIRE(f.engine.show().find_bus(id) != nullptr);

    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_bus"},
                                  {"bus", {{"id", id}, {"name", "FX 2"},
                                           {"routing", {{"tracks", 5}}}}}}).ok);
    REQUIRE(f.engine.show().find_bus(id)->name == "FX 2");
    REQUIRE(f.engine.show().find_bus(id)->routing["tracks"] == 5);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", "main"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", id}}).ok);
    REQUIRE(f.engine.show().find_bus(id) == nullptr);
    f.engine.undo();
    REQUIRE(f.engine.show().find_bus(id) != nullptr);
}

TEST_CASE("remove_bus drops sends and stops their instances") {
    EngineFixture f;
    Show s = two_cue_show();
    Bus fx; fx.id = "bus-fx"; fx.name = "FX";
    s.buses.push_back(fx);
    s.lists[0].cues[0].params["sends"] = {{{"bus", "bus-fx"}, {"level", 1.0}}};
    f.engine.load_show(std::move(s));
    f.engine.trigger("c1");                                   // playing through the bus
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", "bus-fx"}}).ok);
    f.engine.tick();                                          // reap the stopped instance
    REQUIRE(f.engine.live_count("c1") == 0);                  // stopped first
    REQUIRE(f.engine.show().find_cue("c1")->params["sends"].empty());
}

TEST_CASE("set_bus_level goes through the BusManager and is not undoable") {
    EngineFixture f;
    FakeObsBackend obs;
    ChannelPool pool(50, 55);
    BusManager buses(obs, pool, f.bus, MonitoringType::none);
    buses.set_poster([&f](std::function<void(Engine&)> fn) { fn(f.engine); });
    f.ctx.buses = &buses;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd", "set_bus_level"}, {"bus_id", "main"},
                                  {"volume", 0.5}}).ok);
    REQUIRE(obs.rec(buses.resolve("main"))->volume == Catch::Approx(0.5f));
    REQUIRE_FALSE(f.engine.undo_stack().can_undo());          // live control, no history
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_bus_level"},
                                        {"bus_id", "ghost"}, {"volume", 1.0}}).ok);
}

TEST_CASE("edit_cue revalidates the cue so relinking clears broken") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<PathType>());
    Show s;
    s.name = "P";
    s.buses.push_back(Bus::main());
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "pathtype"); a.id = "c1";   // empty target -> broken
    l.cues = {a};
    s.lists = {l};
    s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    REQUIRE(f.engine.is_broken("c1"));

    nlohmann::json cue = cue_to_json(*f.engine.show().find_cue("c1"));
    cue["target"] = "some/file.wav";
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", cue}}).ok);
    REQUIRE_FALSE(f.engine.is_broken("c1"));
}

TEST_CASE("set_button_grid updates show dims", "[action-buttons]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "set_button_grid"}, {"rows", 3}, {"cols", 9}, {"pages", 2}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_set()->rows == 3);
    REQUIRE(f.engine.show().active_set()->cols == 9);
    REQUIRE(f.engine.show().active_set()->pages == 2);
}

TEST_CASE("set_button assign_ref places a reference button", "[action-buttons]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string cue_id = f.engine.show().active_list()->cues.front().id;
    auto r = apply_command(f.ctx, {{"cmd", "set_button"}, {"action", "assign_ref"},
                                   {"page", 0}, {"row", 1}, {"col", 2}, {"cue_id", cue_id}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_set()->layout.size() == 1);
    REQUIRE(f.engine.show().active_set()->layout[0].cue_ref == cue_id);
    REQUIRE(f.engine.show().active_set()->layout[0].col == 2);
}

TEST_CASE("set_button create owns a detached cue findable by id", "[action-buttons]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "set_button"}, {"action", "create"},
                                   {"page", 0}, {"row", 0}, {"col", 0}, {"type", "audio"}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_set()->layout.size() == 1);
    auto& slot = f.engine.show().active_set()->layout[0];
    REQUIRE(slot.cue.has_value());
    REQUIRE(f.engine.show().find_cue(slot.cue->id) != nullptr);
}

TEST_CASE("set_button set_key clears a conflicting key elsewhere", "[action-buttons]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd", "set_button"}, {"action", "create"}, {"page",0},{"row",0},{"col",0},{"type","audio"}});
    apply_command(f.ctx, {{"cmd", "set_button"}, {"action", "create"}, {"page",0},{"row",0},{"col",1},{"type","audio"}});
    apply_command(f.ctx, {{"cmd","set_button"},{"action","set_key"},{"page",0},{"row",0},{"col",0},{"key","q"}});
    apply_command(f.ctx, {{"cmd","set_button"},{"action","set_key"},{"page",0},{"row",0},{"col",1},{"key","q"}});
    auto& L = f.engine.show().active_set()->layout;
    auto keyAt = [&](int r,int c){ for (auto& s:L) if (s.row==r&&s.col==c) return s.key; return std::string(); };
    REQUIRE(keyAt(0,1) == "q");
    REQUIRE(keyAt(0,0).empty());   // first assignment was released
}

TEST_CASE("set_button move swaps into an occupied cell", "[action-buttons]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd","set_button"},{"action","create"},{"page",0},{"row",0},{"col",0},{"type","audio"}});
    apply_command(f.ctx, {{"cmd","set_button"},{"action","create"},{"page",0},{"row",0},{"col",1},{"type","audio"}});
    std::string idA, idB;
    for (auto& s : f.engine.show().active_set()->layout) { if (s.col==0) idA=s.cue->id; else idB=s.cue->id; }
    apply_command(f.ctx, {{"cmd","set_button"},{"action","move"},{"page",0},{"row",0},{"col",0},
                          {"to_page",0},{"to_row",0},{"to_col",1}});
    auto& L = f.engine.show().active_set()->layout;
    auto idAt = [&](int c){ for (auto& s:L) if (s.col==c) return s.cue->id; return std::string(); };
    REQUIRE(idAt(1) == idA);
    REQUIRE(idAt(0) == idB);
}

// Guards H1: remove_bus must stop a live owned button cue on the removed bus.
TEST_CASE("remove_bus stops a live owned button cue on the removed bus", "[action-buttons]") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<HoldType>());
    Show s = two_cue_show();
    Bus fx; fx.id = "bus-fx"; fx.name = "FX"; s.buses.push_back(fx);
    ButtonSlot own; own.cue = Cue::make("9", "hold"); own.cue->id = "own1";
    own.cue->params["sends"] = {{{"bus", "bus-fx"}, {"level", 1.0}}};
    spectra::ButtonSet bs; bs.id = "S1"; bs.layout = {own};
    s.button_sets = {bs}; s.active_set_id = "S1";
    f.engine.load_show(std::move(s));
    f.engine.trigger("own1", TriggerMode::direct);
    REQUIRE(f.engine.live_count("own1") == 1);
    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_bus"}, {"bus_id", "bus-fx"}}).ok);
    f.engine.tick();                                  // reap the stopped instance
    REQUIRE(f.engine.live_count("own1") == 0);        // fails until the walk covers owned cues
}

TEST_CASE("add_list creates an active list with a unique auto name") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_list"}});
    REQUIRE(r.ok);
    std::string id = r.data.value("list_id", std::string());
    REQUIRE_FALSE(id.empty());
    REQUIRE(f.engine.show().find_list(id) != nullptr);
    REQUIRE(f.engine.show().active_list_id == id);
    // The seeded list has an empty name, so the first auto name is "Cue List 1".
    REQUIRE(r.data.value("name", std::string()) == "Cue List 1");
}

TEST_CASE("rename_list changes the name; set_active_list switches; reorder_list moves") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string first = f.engine.show().active_list_id;   // "L"
    auto added = apply_command(f.ctx, {{"cmd", "add_list"}});
    std::string second = added.data.value("list_id", std::string());

    REQUIRE(apply_command(f.ctx, {{"cmd", "rename_list"}, {"list_id", second}, {"name", "Effects"}}).ok);
    REQUIRE(f.engine.show().find_list(second)->name == "Effects");

    REQUIRE(apply_command(f.ctx, {{"cmd", "set_active_list"}, {"list_id", first}}).ok);
    REQUIRE(f.engine.show().active_list_id == first);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_active_list"}, {"list_id", "ghost"}}).ok);

    REQUIRE(apply_command(f.ctx, {{"cmd", "reorder_list"}, {"list_id", second}, {"index", 0}}).ok);
    REQUIRE(f.engine.show().lists[0].id == second);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "rename_list"}, {"list_id", "ghost"}, {"name", "X"}}).ok);
}

TEST_CASE("remove_list rejects the last list and removes an extra one") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string only = f.engine.show().active_list_id;
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_list"}, {"list_id", only}}).ok);

    auto added = apply_command(f.ctx, {{"cmd", "add_list"}});
    std::string second = added.data.value("list_id", std::string());
    REQUIRE(f.engine.show().lists.size() == 2);

    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_list"}, {"list_id", second}}).ok);
    REQUIRE(f.engine.show().find_list(second) == nullptr);
    REQUIRE(f.engine.show().lists.size() == 1);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_list"}, {"list_id", "ghost"}}).ok);
}

TEST_CASE("add_set appends a uniquely-named set and activates it", "[sets]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto r = apply_command(f.ctx, {{"cmd", "add_set"}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().button_sets.size() == 2);   // seeded default + new
    REQUIRE(r.data.value("name", std::string()) == "Set 2");
    REQUIRE(f.engine.show().active_set_id == r.data.value("set_id", std::string()));
}

TEST_CASE("rename_set changes the name; set_active_set switches; reorder_set moves", "[sets]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string first = f.engine.show().active_set_id;
    auto added = apply_command(f.ctx, {{"cmd", "add_set"}});
    std::string second = added.data.value("set_id", std::string());

    REQUIRE(apply_command(f.ctx, {{"cmd", "rename_set"}, {"set_id", second}, {"name", "FX"}}).ok);
    REQUIRE(f.engine.show().find_set(second)->name == "FX");

    REQUIRE(apply_command(f.ctx, {{"cmd", "set_active_set"}, {"set_id", first}}).ok);
    REQUIRE(f.engine.show().active_set_id == first);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_active_set"}, {"set_id", "ghost"}}).ok);

    REQUIRE(apply_command(f.ctx, {{"cmd", "reorder_set"}, {"set_id", second}, {"index", 0}}).ok);
    REQUIRE(f.engine.show().button_sets[0].id == second);
}

TEST_CASE("remove_set rejects the last set and removes an extra one", "[sets]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    std::string only = f.engine.show().active_set_id;
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_set"}, {"set_id", only}}).ok);
    REQUIRE(f.engine.show().button_sets.size() == 1);

    auto added = apply_command(f.ctx, {{"cmd", "add_set"}});
    std::string second = added.data.value("set_id", std::string());
    REQUIRE(f.engine.show().button_sets.size() == 2);

    REQUIRE(apply_command(f.ctx, {{"cmd", "remove_set"}, {"set_id", second}}).ok);
    REQUIRE(f.engine.show().find_set(second) == nullptr);
    REQUIRE(f.engine.show().button_sets.size() == 1);

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "remove_set"}, {"set_id", "ghost"}}).ok);
}

TEST_CASE("set_button targets a named set", "[sets]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    apply_command(f.ctx, {{"cmd", "add_set"}});   // now active
    std::string s2 = f.engine.show().active_set_id;
    auto r = apply_command(f.ctx, {{"cmd", "set_button"}, {"action", "create"},
        {"type", "audio"}, {"page", 0}, {"row", 0}, {"col", 0}, {"set_id", s2}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().find_set(s2)->layout.size() == 1);
}

TEST_CASE("press_button triggers the slot's cue in the active set", "[bridge][trigger]") {
    EngineFixture f;
    Show s = two_cue_show();
    ButtonSet set; set.id = "S"; set.name = "Set";
    s.button_sets = {set};
    s.active_set_id = "S";
    f.engine.load_show(s);
    REQUIRE(apply_command(f.ctx, {{"cmd","set_button"},{"action","assign_ref"},
        {"page",0},{"row",0},{"col",0},{"cue_id","c1"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd","press_button"},{"page",0},{"row",0},{"col",0}}).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd","press_button"},{"page",9},{"row",9},{"col",9}}).ok);
}

TEST_CASE("next and prev move the playhead", "[bridge][trigger]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.ctx, {{"cmd","next"}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd","prev"}}).ok);
}

TEST_CASE("add/edit/remove trigger via bridge with undo", "[bridge][trigger]") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult add = apply_command(f.ctx, {{"cmd","add_trigger"},
        {"source", {{"kind","midi_note"},{"channel",1},{"number",60}}},
        {"action", {{"kind","transport"},{"params",{{"op","go"}}}}}});
    REQUIRE(add.ok);
    std::string id = add.data["trigger_id"];
    REQUIRE(f.engine.show().triggers.size() == 1);

    REQUIRE(apply_command(f.ctx, {{"cmd","edit_trigger"},
        {"trigger", {{"id",id},{"enabled",false},
                     {"source", {{"kind","midi_note"},{"channel",1},{"number",62}}},
                     {"action", {{"kind","transport"},{"params",{{"op","panic"}}}}}}}}).ok);
    REQUIRE(f.engine.show().find_trigger(id)->source.number == 62);
    REQUIRE_FALSE(f.engine.show().find_trigger(id)->enabled);

    REQUIRE(apply_command(f.ctx, {{"cmd","remove_trigger"},{"trigger_id",id}}).ok);
    REQUIRE(f.engine.show().triggers.empty());
    REQUIRE(apply_command(f.ctx, {{"cmd","undo"}}).ok);
    REQUIRE(f.engine.show().triggers.size() == 1);   // remove undone
}

TEST_CASE("learn start/poll/stop cycle", "[bridge][trigger]") {
    EngineFixture f;
    REQUIRE(apply_command(f.ctx, {{"cmd","learn_start"}}).ok);
    REQUIRE(f.session.learning);
    CommandResult empty = apply_command(f.ctx, {{"cmd","learn_poll"}});
    REQUIRE(empty.ok);
    REQUIRE(empty.data.value("captured", true) == false);   // nothing yet
    f.session.last_captured = InboundMessage{spectra::TriggerSource{"midi_note",1,64,""}, 90, true};
    CommandResult got = apply_command(f.ctx, {{"cmd","learn_poll"}});
    REQUIRE(got.data["captured"] == true);
    REQUIRE(got.data["learning"] == true);
    REQUIRE(got.data["source"]["number"] == 64);
    REQUIRE(apply_command(f.ctx, {{"cmd","learn_stop"}}).ok);
    REQUIRE_FALSE(f.session.learning);
    REQUIRE(apply_command(f.ctx, {{"cmd","learn_poll"}}).data["learning"] == false);
}

TEST_CASE("add/edit/remove_midi_destination mutate the show and sync the sender", "[cmd][midi]") {
    EngineFixture f;
    FakeMidiSender midi;
    f.ctx.midi = &midi;

    auto add = apply_command(f.ctx, {{"cmd","add_midi_destination"},{"name","Pad"},{"port_name","Port A"}});
    REQUIRE(add.ok);
    std::string id = add.data.value("destination_id", std::string());
    REQUIRE(f.engine.show().find_midi_destination(id) != nullptr);
    REQUIRE(midi.map.count(id) == 1);              // sync ran

    auto edit = apply_command(f.ctx, {{"cmd","edit_midi_destination"},
        {"destination", {{"id",id},{"name","Pad2"},{"port_name","Port B"}}}});
    REQUIRE(edit.ok);
    REQUIRE(f.engine.show().find_midi_destination(id)->port_name == "Port B");
    REQUIRE(midi.map[id].port_name == "Port B");

    auto rem = apply_command(f.ctx, {{"cmd","remove_midi_destination"},{"destination_id",id}});
    REQUIRE(rem.ok);
    REQUIRE(f.engine.show().find_midi_destination(id) == nullptr);
    REQUIRE(midi.map.count(id) == 0);
}

TEST_CASE("add/edit/remove_feedback mutate the show", "[cmd][feedback]") {
    EngineFixture f;
    auto add = apply_command(f.ctx, {{"cmd","add_feedback"},
        {"state", {{"kind","cue"},{"params",{{"cue_id","c9"}}}}},
        {"output", {{"destination","m1"},{"type","note_on"},{"channel",1},
                    {"number",40},{"on_value",127},{"off_value",0}}}});
    REQUIRE(add.ok);
    std::string id = add.data.value("feedback_id", std::string());
    REQUIRE(f.engine.show().find_feedback(id) != nullptr);

    auto edit = apply_command(f.ctx, {{"cmd","edit_feedback"},
        {"feedback", {{"id",id},{"enabled",false},
            {"state",{{"kind","cue"},{"params",{{"cue_id","c9"}}}}},
            {"output",{{"destination","m1"},{"type","note_on"},{"channel",1},
                       {"number",41},{"on_value",127},{"off_value",0}}}}}});
    REQUIRE(edit.ok);
    REQUIRE(f.engine.show().find_feedback(id)->output.number == 41);
    REQUIRE_FALSE(f.engine.show().find_feedback(id)->enabled);

    auto rem = apply_command(f.ctx, {{"cmd","remove_feedback"},{"feedback_id",id}});
    REQUIRE(rem.ok);
    REQUIRE(f.engine.show().find_feedback(id) == nullptr);
}

TEST_CASE("color_cue colours the cue and its children in one undo step") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto g = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "group"},
                                   {"mode", "timeline"},
                                   {"location", {{"list_id", "L"}, {"index", 0}}}});
    REQUIRE(g.ok);
    const std::string gid = g.data["cue_id"];
    auto child = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"},
                                       {"location", {{"list_id", "L"},
                                                     {"parent_id", gid}, {"index", 0}}}});
    REQUIRE(child.ok);
    const std::string cid = child.data["cue_id"];

    REQUIRE(apply_command(f.ctx, {{"cmd", "color_cue"},
                                  {"cue_id", gid}, {"color", 0xd1495b}}).ok);
    REQUIRE(f.engine.show().find_cue(gid)->color == 0xd1495bu);
    REQUIRE(f.engine.show().find_cue(cid)->color == 0xd1495bu);
    REQUIRE(f.engine.show().find_cue("c1")->color == 0u);   // outside the subtree

    REQUIRE(f.engine.undo());
    REQUIRE(f.engine.show().find_cue(gid)->color == 0u);
    REQUIRE(f.engine.show().find_cue(cid)->color == 0u);
}

TEST_CASE("color_cue on an unknown cue reports an error") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "color_cue"},
                                            {"cue_id", "nope"}, {"color", 1}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "no such cue");
}

TEST_CASE("remove_cues removes every id it is given") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "remove_cues"},
                                            {"cue_ids", {"c1", "c2"}}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.empty());
}

TEST_CASE("remove_cues rejects an unknown id without touching the show") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "remove_cues"},
                                            {"cue_ids", {"c1", "nope"}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);
}

TEST_CASE("remove_cues copes with a child listed next to its own group") {
    EngineFixture f;
    Show s = two_cue_show();
    Cue g = Cue::make("3", "group");
    g.id = "g1";
    g.group_mode = GroupMode::timeline;
    Cue child = Cue::make("3.1", "audio");
    child.id = "c3";
    g.children.push_back(child);
    s.lists[0].cues.push_back(g);
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "remove_cues"},
                                            {"cue_ids", {"g1", "c3"}}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);   // c1 and c2 left
    REQUIRE(f.engine.show().find_cue("c3") == nullptr);
}

TEST_CASE("move_cues lands the block contiguous at the target") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "move_cues"},
        {"cue_ids", {"c1"}},
        {"location", {{"list_id", "L"}, {"parent_id", ""}, {"index", 1}}}});
    REQUIRE(r.ok);
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues[0].id == "c2");
    REQUIRE(cues[1].id == "c1");
}

TEST_CASE("color_cue accepts a list of cues") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "color_cue"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"color", 0x336699}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().find_cue("c1")->color == 0x336699u);
    REQUIRE(f.engine.show().find_cue("c2")->color == 0x336699u);
}

TEST_CASE("colouring a group together with its own child still undoes cleanly") {
    EngineFixture f;
    Show s = two_cue_show();
    Cue g = Cue::make("3", "group");
    g.id = "g1";
    g.group_mode = GroupMode::timeline;
    Cue child = Cue::make("3.1", "audio");
    child.id = "c3";
    g.children.push_back(child);
    s.lists[0].cues.push_back(g);
    f.engine.load_show(s);

    // Without pruning, the child is recorded twice: the second capture stores
    // the colour the first pass had already written, so undo restores that.
    CommandResult r = apply_command(f.ctx, {{"cmd", "color_cue"},
                                            {"cue_ids", {"g1", "c3"}},
                                            {"color", 0x336699}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().find_cue("c3")->color == 0x336699u);

    REQUIRE(f.engine.undo());
    REQUIRE(f.engine.show().find_cue("c3")->color == 0u);
}

TEST_CASE("edit_cues applies the same patch to every cue") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"patch", {{"pre_wait_ms", 500}}}});
    REQUIRE(r.ok);
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{500});

    REQUIRE(f.engine.undo());   // one entry, not two
    for (auto& c : f.engine.show().active_list()->cues) REQUIRE(c.pre_wait == Ms{0});
}

TEST_CASE("edit_cues unset clears the duration override") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.show().find_cue("c1")->duration_override = Ms{4000};

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1"}},
                                            {"patch", nlohmann::json::object()},
                                            {"unset", {"duration_ms"}}});
    REQUIRE(r.ok);
    REQUIRE_FALSE(f.engine.show().find_cue("c1")->duration_override.has_value());
}

TEST_CASE("edit_cues refuses a params patch across different cue types") {
    EngineFixture f;
    Show s = two_cue_show();
    s.lists[0].cues[1].type = "group";
    s.lists[0].cues[1].group_mode = GroupMode::timeline;
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"patch", {{"params", {{"whatever", 1}}}}}});
    REQUIRE_FALSE(r.ok);
    // Not just "rejected": rejected for this reason. An unknown command would
    // also come back ok == false.
    REQUIRE(r.error == "params patch across mixed cue types");
}

TEST_CASE("edit_cues refuses to change the cue number") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"patch", {{"number", "7"}}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue number is per-cue");
    REQUIRE(f.engine.show().find_cue("c1")->number.str() == "1");
}

TEST_CASE("edit_cues params_patch keeps the keys it does not name") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.show().find_cue("c1")->params = {{"file", "a.wav"}, {"volume", 0.5}};
    f.engine.show().find_cue("c2")->params = {{"file", "b.wav"}, {"volume", 0.9}};

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"volume", 0.25}}}});
    REQUIRE(r.ok);
    // The point of the whole change: the per-cue key survives a shared edit.
    REQUIRE(f.engine.show().find_cue("c1")->params["file"] == "a.wav");
    REQUIRE(f.engine.show().find_cue("c2")->params["file"] == "b.wav");
    REQUIRE(f.engine.show().find_cue("c1")->params["volume"] == 0.25);
    REQUIRE(f.engine.show().find_cue("c2")->params["volume"] == 0.25);

    REQUIRE(f.engine.undo());   // one entry for the pair
    REQUIRE(f.engine.show().find_cue("c2")->params["volume"] == 0.9);
}

TEST_CASE("edit_cues params_unset removes one key and leaves the rest") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.show().find_cue("c1")->params = {{"file", "a.wav"}, {"rate", 2.0}};

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1"}},
                                            {"params_unset", {"rate"}}});
    REQUIRE(r.ok);
    REQUIRE_FALSE(f.engine.show().find_cue("c1")->params.contains("rate"));
    REQUIRE(f.engine.show().find_cue("c1")->params["file"] == "a.wav");
}

TEST_CASE("edit_cues refuses params and params_patch in the same body") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1"}},
                                            {"patch", {{"params", {{"file", "x.wav"}}}}},
                                            {"params_patch", {{"volume", 0.1}}}});
    REQUIRE_FALSE(r.ok);
    // Rejected for this reason: an unknown command also answers ok == false.
    REQUIRE(r.error == "params and params_patch are exclusive");
}

TEST_CASE("edit_cues refuses a params_patch across different cue types") {
    EngineFixture f;
    Show s = two_cue_show();
    s.lists[0].cues[1].type = "group";
    s.lists[0].cues[1].group_mode = GroupMode::timeline;
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"volume", 0.1}}}});
    REQUIRE_FALSE(r.ok);
    // group has no descriptor at all: it shares no key with anything.
    REQUIRE(r.error == "params key not shared by the selected cue types");
}

TEST_CASE("edit_cues allows a params_patch on a key both cue types declare") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<DescType>("sound", std::vector<PropertySpec>{
        {"volume", "Volume", "fader", nlohmann::json::object()},
        {"file", "Audio file", "file", {{"filters", "*.wav"}}}}));
    f.registry.register_type(std::make_shared<DescType>("clip", std::vector<PropertySpec>{
        {"volume", "Volume", "fader", nlohmann::json::object()},
        {"file", "Video file", "file", {{"filters", "*.mp4"}}},
        {"x", "X (px)", "number", nlohmann::json::object()}}));
    Show s = two_cue_show();
    s.lists[0].cues[0].type = "sound";
    s.lists[0].cues[1].type = "clip";
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"volume", 0.25}}}});
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().find_cue("c1")->params["volume"] == 0.25);
    REQUIRE(f.engine.show().find_cue("c2")->params["volume"] == 0.25);
}

TEST_CASE("edit_cues refuses a params key only one of the cue types declares") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<DescType>("sound", std::vector<PropertySpec>{
        {"volume", "Volume", "fader", nlohmann::json::object()}}));
    f.registry.register_type(std::make_shared<DescType>("clip", std::vector<PropertySpec>{
        {"volume", "Volume", "fader", nlohmann::json::object()},
        {"x", "X (px)", "number", nlohmann::json::object()}}));
    Show s = two_cue_show();
    s.lists[0].cues[0].type = "sound";
    s.lists[0].cues[1].type = "clip";
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"x", 100}}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "params key not shared by the selected cue types");
    REQUIRE_FALSE(f.engine.show().find_cue("c2")->params.contains("x"));
}

TEST_CASE("edit_cues refuses a shared key whose constraints differ per type") {
    EngineFixture f;
    // Same key, same kind, different filters: one picker for both would feed a
    // sound cue a video file.
    f.registry.register_type(std::make_shared<DescType>("sound", std::vector<PropertySpec>{
        {"file", "Audio file", "file", {{"filters", "*.wav"}}}}));
    f.registry.register_type(std::make_shared<DescType>("clip", std::vector<PropertySpec>{
        {"file", "Video file", "file", {{"filters", "*.mp4"}}}}));
    Show s = two_cue_show();
    s.lists[0].cues[0].type = "sound";
    s.lists[0].cues[1].type = "clip";
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"file", "x.mp4"}}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "params key not shared by the selected cue types");
}

TEST_CASE("edit_cues params_unset goes through the same shared-key check") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<DescType>("sound", std::vector<PropertySpec>{
        {"volume", "Volume", "fader", nlohmann::json::object()}}));
    f.registry.register_type(std::make_shared<DescType>("clip", std::vector<PropertySpec>{
        {"volume", "Volume", "fader", nlohmann::json::object()},
        {"x", "X (px)", "number", nlohmann::json::object()}}));
    Show s = two_cue_show();
    s.lists[0].cues[0].type = "sound";
    s.lists[0].cues[1].type = "clip";
    f.engine.load_show(s);
    f.engine.show().find_cue("c1")->params = {{"volume", 0.5}};
    f.engine.show().find_cue("c2")->params = {{"volume", 0.5}, {"x", 10}};

    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cues"},
                                        {"cue_ids", {"c1", "c2"}},
                                        {"params_unset", {"x"}}}).ok);
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cues"},
                                  {"cue_ids", {"c1", "c2"}},
                                  {"params_unset", {"volume"}}}).ok);
    REQUIRE_FALSE(f.engine.show().find_cue("c1")->params.contains("volume"));
    REQUIRE(f.engine.show().find_cue("c2")->params["x"] == 10);
}

TEST_CASE("add_cues refuses a number already in the show") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    Cue a = Cue::make("1", "audio"); a.id = "new1";   // "1" is c1's number
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"},
                                            {"cues", {cue_to_json(a)}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue number missing or already in the show");
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);   // nothing inserted
}

TEST_CASE("add_cues refuses a duplicate number among the children it carries") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    Cue child = Cue::make("2", "audio"); child.id = "k1";   // clashes with c2
    Cue grp = Cue::make("9", "group"); grp.id = "gnew";
    grp.group_mode = GroupMode::timeline;
    grp.children.push_back(child);
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"},
                                            {"cues", {cue_to_json(grp)}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue number missing or already in the show");
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);
}

TEST_CASE("add_cues refuses two cues in the same body sharing a number") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    Cue a = Cue::make("7", "audio"); a.id = "n1";
    Cue b = Cue::make("7", "audio"); b.id = "n2";
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"},
                                            {"cues", {cue_to_json(a), cue_to_json(b)}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue number missing or already in the show");
}

TEST_CASE("add_cues marks a pasted control cue broken when its target is gone") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    Cue c = Cue::make("9", "control"); c.id = "ctl"; c.target = "nothing-here";
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"},
                                            {"cues", {cue_to_json(c)}}});
    REQUIRE(r.ok);
    // Without the revalidate call this stays unflagged until the next edit.
    // broken is a vector, not a set: there is no count().
    const auto broken = f.engine.snapshot().broken;
    REQUIRE(std::find(broken.begin(), broken.end(), "ctl") != broken.end());
}

TEST_CASE("add_cues inserts the block and returns its ids") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json cues = nlohmann::json::array();
    Cue a = Cue::make("7", "audio"); a.id = "n1";
    Cue b = Cue::make("8", "audio"); b.id = "n2";
    cues.push_back(cue_to_json(a));
    cues.push_back(cue_to_json(b));

    CommandResult r = apply_command(f.ctx, {
        {"cmd", "add_cues"},
        {"location", {{"list_id", "L"}, {"parent_id", ""}, {"index", 0}}},
        {"cues", cues}});
    REQUIRE(r.ok);
    REQUIRE(r.data["cue_ids"] == nlohmann::json::array({"n1", "n2"}));
    auto& list = f.engine.show().active_list()->cues;
    REQUIRE(list.size() == 4);
    REQUIRE(list[0].id == "n1");
    REQUIRE(list[1].id == "n2");
}

TEST_CASE("add_cues refuses an id the show already has") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json cues = nlohmann::json::array();
    Cue clash = Cue::make("7", "audio"); clash.id = "c1";
    cues.push_back(cue_to_json(clash));

    CommandResult r = apply_command(f.ctx, {
        {"cmd", "add_cues"},
        {"location", {{"list_id", "L"}, {"parent_id", ""}, {"index", 0}}},
        {"cues", cues}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue id missing or already in the show");
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);
}

TEST_CASE("a failed result carries its data so an error can say what it needs") {
    // A refusal that asks the caller for something has to hand back what the
    // caller needs to answer: open_show returns the path it already resolved so
    // the retry does not reopen the file dialog.
    CommandResult r{false, "autosave_newer"};
    r.data = {{"path", "C:/shows/x.spectra"}};
    nlohmann::json j = result_json(r);
    REQUIRE_FALSE(j["ok"].get<bool>());
    REQUIRE(j["error"].get<std::string>() == "autosave_newer");
    REQUIRE(j["data"]["path"].get<std::string>() == "C:/shows/x.spectra");
    // Nothing to say: no empty key on the wire.
    REQUIRE_FALSE(result_json({false, "cancelled"}).contains("data"));
}

// On a media cue the duration is the length of its window: it lands in
// params.media_out_ms, a position in the file, through the cue's own in-point
// and speed.
namespace {
Show media_show() {
    Show s = two_cue_show();
    Cue& a = s.lists[0].cues[0];
    a.type = "audio";
    a.params = {{"media_in_ms", 1000}};
    Cue& b = s.lists[0].cues[1];
    b.type = "audio";
    b.params = {{"media_in_ms", 0}, {"rate", 2.0}};
    return s;
}
int out_of(Engine& e, const char* id) {
    return e.show().find_cue(id)->params.value("media_out_ms", -1);
}
}  // namespace

TEST_CASE("edit_cue: every duration edit of a media cue moves its out-point") {
    EngineFixture f;
    f.engine.load_show(media_show());
    for (int dur : {5000, 3000, 4000}) {
        nlohmann::json cue = cue_to_json(*f.engine.show().find_cue("c1"));
        cue["duration_ms"] = dur;
        REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", cue}}).ok);
        REQUIRE(out_of(f.engine, "c1") == 1000 + dur);
        // An override would also schedule a hard stop and cut a looping cue.
        REQUIRE_FALSE(f.engine.show().find_cue("c1")->duration_override.has_value());
    }
    REQUIRE(f.engine.undo());
    REQUIRE(out_of(f.engine, "c1") == 4000);
}

TEST_CASE("edit_cues: one duration for several media cues, each with its in and speed") {
    EngineFixture f;
    f.engine.load_show(media_show());
    for (int dur : {5000, 3000}) {
        REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cues"}, {"cue_ids", {"c1", "c2"}},
                                      {"patch", {{"duration_ms", dur}}}}).ok);
        REQUIRE(out_of(f.engine, "c1") == 1000 + dur);
        REQUIRE(out_of(f.engine, "c2") == 2 * dur);
    }
}

TEST_CASE("edit_cues: unset duration_ms drops the out-point of a media cue") {
    EngineFixture f;
    Show s = media_show();
    s.lists[0].cues[0].params["media_out_ms"] = 4000;
    f.engine.load_show(s);
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cues"}, {"cue_ids", {"c1"}},
                                  {"unset", {"duration_ms"}}}).ok);
    REQUIRE_FALSE(f.engine.show().find_cue("c1")->params.contains("media_out_ms"));
    REQUIRE(f.engine.show().find_cue("c1")->params.value("media_in_ms", 0) == 1000);
    REQUIRE(f.engine.undo());
    REQUIRE(out_of(f.engine, "c1") == 4000);
}

TEST_CASE("a media cue refuses a duration that leaves nothing to play") {
    EngineFixture f;
    f.engine.load_show(media_show());
    nlohmann::json cue = cue_to_json(*f.engine.show().find_cue("c1"));
    cue["duration_ms"] = 0;
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", cue}}).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "edit_cues"}, {"cue_ids", {"c1"}},
                                        {"patch", {{"duration_ms", 0}}}}).ok);
    REQUIRE(out_of(f.engine, "c1") == -1);
}

TEST_CASE("add_cues: a media cue that carries a duration gets its out-point") {
    EngineFixture f;
    f.engine.load_show(media_show());
    Cue g = Cue::make("90", "group");
    g.group_mode = GroupMode::timeline;
    Cue a = Cue::make("91", "audio");
    a.params = {{"media_in_ms", 500}, {"rate", 2.0}};
    a.duration_override = Ms{1000};
    g.children.push_back(a);
    REQUIRE(apply_command(f.ctx, {{"cmd", "add_cues"},
                                  {"cues", nlohmann::json::array({cue_to_json(g)})}}).ok);
    REQUIRE(out_of(f.engine, a.id.c_str()) == 2500);
    REQUIRE_FALSE(f.engine.show().find_cue(a.id)->duration_override.has_value());
}

TEST_CASE("edit_cues: the out-point is shared wherever the in-point is") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<DescType>("clip", std::vector<PropertySpec>{
        {"media_in_ms", "In", "number", {{"min", 0}}}, {"pan", "Pan", "number", {}}}));
    f.registry.register_type(std::make_shared<DescType>("video", std::vector<PropertySpec>{
        {"media_in_ms", "In", "number", {{"min", 0}}}}));
    Show s = media_show();
    s.lists[0].cues[0].type = "clip";
    s.lists[0].cues[1].type = "video";
    f.engine.load_show(s);
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cues"}, {"cue_ids", {"c1", "c2"}},
                                  {"params_patch", {{"media_out_ms", 7000}}}}).ok);
    REQUIRE(out_of(f.engine, "c1") == 7000);
    REQUIRE(out_of(f.engine, "c2") == 7000);
}
