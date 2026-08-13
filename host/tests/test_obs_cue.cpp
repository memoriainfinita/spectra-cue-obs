// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_obs_backend.h"
#include <spectra_host/obs_cue.h>
#include <spectra_host/obs_errors.h>
#include <spectra/cue.h>
#include <spectra/cue_type.h>

using namespace spectra::host;

TEST_CASE("fake backend records setter calls and returns the canned environment", "[obs]") {
    FakeObsBackend obs;
    obs.env.scenes = {"Main", "Cam"};
    obs.set_program_scene("Cam", "cue-1");
    REQUIRE(obs.enumerate_environment().scenes == std::vector<std::string>{"Main", "Cam"});
    REQUIRE(obs.obs_calls.size() == 1);
    REQUIRE(obs.obs_calls[0]["op"] == "set_program_scene");
    REQUIRE(obs.obs_calls[0]["scene"] == "Cam");
    REQUIRE(obs.obs_calls[0]["cue"] == "cue-1");
}

// Cue::make mints its own id; these tests pin it, because the id is what a
// failure of the action travels back with.
static constexpr const char* kCueId = "cue-under-test";

static spectra::Cue obs_cue(nlohmann::json params) {
    spectra::Cue c = spectra::Cue::make("1", "obs");
    c.id = kCueId;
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
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_program_scene"}, {"scene", "Cam"}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "show_source"}, {"scene", "Main"}, {"source", "Cam1"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_source_visible"}, {"scene", "Main"},
                            {"source", "Cam1"}, {"visible", true}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "hide_source"}, {"source", "Cam1"}}, fin));  // blank scene = current
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_source_visible"}, {"scene", ""},
                            {"source", "Cam1"}, {"visible", false}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "mute"}, {"source", "Mic"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_muted"}, {"source", "Mic"}, {"muted", true}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "unmute"}, {"source", "Mic"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_muted"}, {"source", "Mic"}, {"muted", false}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "enable_filter"}, {"source", "Cam"}, {"filter", "Blur"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "set_filter_enabled"}, {"source", "Cam"}, {"filter", "Blur"}, {"enabled", true}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "transition"}, {"scene", "Cam"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "trigger_transition"}, {"scene", "Cam"}, {"cue", kCueId}}));

    REQUIRE(run(obs, {{"action", "rec_start"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_recording"}, {"active", true}}));

    REQUIRE(run(obs, {{"action", "stream_stop"}}, fin));
    REQUIRE(obs.obs_calls.back() == nlohmann::json({{"op", "set_streaming"}, {"active", false}}));

    REQUIRE(run(obs, {{"action", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"}}, fin));
    REQUIRE(obs.obs_calls.back() ==
            nlohmann::json({{"op", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"},
                            {"cue", kCueId}}));
}

// The failure of an obs action happens on the OBS UI thread, after start() has
// returned and the instance is gone. The only way back to the panel is the cue
// id the backend was handed, so it has to be the cue's own.
TEST_CASE("every obs action that can fail carries the cue id", "[obs]") {
    FakeObsBackend obs; bool fin = false;
    const std::vector<nlohmann::json> actions = {
        {{"action", "set_scene"}, {"scene", "Cam"}},
        {{"action", "show_source"}, {"scene", "Main"}, {"source", "Cam1"}},
        {{"action", "mute"}, {"source", "Mic"}},
        {{"action", "enable_filter"}, {"source", "Cam"}, {"filter", "Blur"}},
        {{"action", "transition"}, {"scene", "Cam"}},
        {{"action", "trigger_hotkey"}, {"hotkey", "OBSBasic.StartRecording"}},
    };
    for (const auto& params : actions) {
        REQUIRE(run(obs, params, fin));
        REQUIRE(obs.obs_calls.back().contains("cue"));
        REQUIRE(obs.obs_calls.back()["cue"] == kCueId);
    }
    // Recording and streaming cannot fail on a name, so they carry nothing.
    REQUIRE(run(obs, {{"action", "rec_start"}}, fin));
    REQUIRE_FALSE(obs.obs_calls.back().contains("cue"));
}

TEST_CASE("obs failure messages name the thing that was not found", "[obs]") {
    REQUIRE(obs_scene_missing("Cam 2") == "OBS scene not found: \"Cam 2\"");
    REQUIRE(obs_source_missing("Mic") == "OBS source not found: \"Mic\"");
    REQUIRE(obs_filter_missing("Cam", "Blur") ==
            "OBS filter not found: \"Blur\" on \"Cam\"");
    REQUIRE(obs_hotkey_missing("OBSBasic.StartRecording") ==
            "OBS hotkey not found: \"OBSBasic.StartRecording\"");
    REQUIRE(obs_needs_studio_mode() == "OBS transition needs Studio Mode, which is off");
    // The quotes are the point: a trailing space is invisible without them.
    REQUIRE(obs_scene_missing("Cam ") == "OBS scene not found: \"Cam \"");
}
