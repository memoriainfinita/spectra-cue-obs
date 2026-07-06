// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bridge_commands.h>

#include <filesystem>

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
