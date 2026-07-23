// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_obs_backend.h"
#include <spectra_host/obs_cue.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>

using namespace spectra::host;

TEST_CASE("fake backend records setter calls and returns the canned environment", "[obs]") {
    FakeObsBackend obs;
    obs.env.scenes = {"Main", "Cam"};
    obs.set_program_scene("Cam");
    REQUIRE(obs.enumerate_environment().scenes == std::vector<std::string>{"Main", "Cam"});
    REQUIRE(obs.obs_calls.size() == 1);
    REQUIRE(obs.obs_calls[0]["op"] == "set_program_scene");
    REQUIRE(obs.obs_calls[0]["scene"] == "Cam");
}

static spectra::Cue obs_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "obs");
    c.params = std::move(params);
    return c;
}

TEST_CASE("obs cue-type identity and defaults", "[obs]") {
    FakeObsBackend obs;
    ObsCueType t(obs);
    REQUIRE(t.id() == "obs");
    REQUIRE(t.default_params()["action"] == "set_scene");
    REQUIRE(t.duration_of(obs_cue({{"action", "set_scene"}})) == spectra::Ms{0});  // instant, not indefinite
}

TEST_CASE("obs cue validate is structural and action-dependent", "[obs]") {
    FakeObsBackend obs;
    ObsCueType t(obs);
    REQUIRE(t.validate(obs_cue({{"action", "set_scene"}, {"scene", "Main"}})));
    REQUIRE_FALSE(t.validate(obs_cue({{"action", "set_scene"}})));            // scene missing
    REQUIRE(t.validate(obs_cue({{"action", "rec_start"}})));                  // no target needed
    REQUIRE(t.validate(obs_cue({{"action", "enable_filter"},
                                {"source", "Cam"}, {"filter", "Blur"}})));
    REQUIRE_FALSE(t.validate(obs_cue({{"action", "enable_filter"}, {"source", "Cam"}})));  // filter missing
    REQUIRE_FALSE(t.validate(obs_cue({{"action", "bogus"}})));               // unknown action
}

TEST_CASE("obs cue descriptor exposes action plus obs_* fields with show_when", "[obs]") {
    FakeObsBackend obs;
    auto d = ObsCueType(obs).descriptor();
    bool has_scene = false, has_source = false, has_filter = false, has_hotkey = false;
    for (auto& p : d.properties) {
        if (p.kind == "obs_scene") has_scene = true;
        if (p.kind == "obs_source") { has_source = true; REQUIRE(p.extra["depends_on"] == "scene"); }
        if (p.kind == "obs_filter") { has_filter = true; REQUIRE(p.extra["depends_on"] == "source"); }
        if (p.kind == "obs_hotkey") has_hotkey = true;
    }
    REQUIRE((has_scene && has_source && has_filter && has_hotkey));
}

static bool run(FakeObsBackend& obs, nlohmann::json params, bool& finished) {
    ObsCueType t(obs);
    spectra::CueTypeCallbacks cb;
    cb.on_finished = [&] { finished = true; };
    auto inst = t.create_instance(obs_cue(std::move(params)), std::move(cb));
    REQUIRE(inst);
    REQUIRE(inst->duration() == spectra::Ms{0});
    return inst->start();
}

TEST_CASE("obs instance dispatches each action to the right backend setter", "[obs]") {
    FakeObsBackend obs; bool fin = false;

    REQUIRE(run(obs, {{"action", "set_scene"}, {"scene", "Cam"}}, fin));
    REQUIRE(fin);
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_program_scene"}, {"scene", "Cam"}}));

    REQUIRE(run(obs, {{"action", "show_source"}, {"scene", "Main"}, {"source", "Cam1"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_source_visible"}, {"scene", "Main"},
                            {"source", "Cam1"}, {"visible", true}}));

    REQUIRE(run(obs, {{"action", "hide_source"}, {"source", "Cam1"}}, fin));  // blank scene = current
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_source_visible"}, {"scene", ""},
                            {"source", "Cam1"}, {"visible", false}}));

    REQUIRE(run(obs, {{"action", "mute"}, {"source", "Mic"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_muted"}, {"source", "Mic"}, {"muted", true}}));

    REQUIRE(run(obs, {{"action", "unmute"}, {"source", "Mic"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_muted"}, {"source", "Mic"}, {"muted", false}}));

    REQUIRE(run(obs, {{"action", "enable_filter"}, {"source", "Cam"}, {"filter", "Blur"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_filter_enabled"}, {"source", "Cam"}, {"filter", "Blur"}, {"enabled", true}}));

    REQUIRE(run(obs, {{"action", "transition"}, {"scene", "Cam"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "trigger_transition"}, {"scene", "Cam"}}));

    REQUIRE(run(obs, {{"action", "rec_start"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_recording"}, {"active", true}}));

    REQUIRE(run(obs, {{"action", "stream_stop"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_streaming"}, {"active", false}}));

    REQUIRE(run(obs, {{"action", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"}}));
}
