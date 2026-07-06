// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bridge_commands.h>

#include <filesystem>

using namespace spectra;
using namespace spectra::host;

// Engine with an empty registry: unknown cue-types produce no media and finish
// immediately, which is enough to observe transport state transitions.
struct EngineFixture {
    class Clk : public Clock {
    public:
        Ms now() const override { return t; }
        Ms t{0};
    } clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};
};

static Show two_cue_show() {
    Show s;
    s.name = "P";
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
    REQUIRE(apply_command(f.engine, {{"cmd", "select"}, {"cue_id", "c2"}}).ok);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == "c2");
    REQUIRE(apply_command(f.engine, {{"cmd", "pause"}}).ok);
    REQUIRE(f.engine.snapshot().transport_paused);
    REQUIRE(apply_command(f.engine, {{"cmd", "resume"}}).ok);
    REQUIRE_FALSE(f.engine.snapshot().transport_paused);
}

TEST_CASE("go and panic are accepted") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    REQUIRE(apply_command(f.engine, {{"cmd", "select"}, {"cue_id", "c1"}}).ok);
    REQUIRE(apply_command(f.engine, {{"cmd", "go"}}).ok);
    REQUIRE(apply_command(f.engine, {{"cmd", "panic"}}).ok);
}

TEST_CASE("malformed and unknown commands fail without throwing") {
    EngineFixture f;
    REQUIRE_FALSE(apply_command(f.engine, {{"cmd", "frobnicate"}}).ok);
    REQUIRE_FALSE(apply_command(f.engine, {{"nope", 1}}).ok);
    REQUIRE_FALSE(apply_command(f.engine, {{"cmd", "select"}}).ok);   // missing cue_id
    REQUIRE_FALSE(apply_command(f.engine, {{"cmd", "open_show"}}).ok); // transport-only
}

TEST_CASE("open_show_on_engine loads and arms the first cue") {
    EngineFixture f;
    auto path = std::filesystem::path(SPECTRA_HOST_DATA_DIR) / "test-show.spectra";
    CommandResult r = open_show_on_engine(f.engine, path);
    REQUIRE(r.ok);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id ==
            f.engine.show().active_list()->cues.front().id);
    CommandResult bad = open_show_on_engine(f.engine, "Z:/no/such.spectra");
    REQUIRE_FALSE(bad.ok);
    REQUIRE_FALSE(bad.error.empty());
}
