// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/obs_capability.h>

#include "fake_obs_backend.h"

using namespace spectra::host;

namespace {
CapabilityCall obs_call(const std::string& method,
                        nlohmann::json args = nlohmann::json::object()) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "obs";
    c.method = method;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("obs capability reaches the same backend the obs cue-type uses") {
    FakeObsBackend backend;
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("set_scene", {{"scene", "Main"}})).ok);
    REQUIRE(cap.call(obs_call("set_source_visible",
                              {{"scene", "Main"}, {"source", "Cam"}, {"visible", false}})).ok);
    REQUIRE(cap.call(obs_call("set_muted", {{"source", "Mic"}, {"muted", true}})).ok);
    REQUIRE(cap.call(obs_call("set_recording", {{"active", true}})).ok);
    REQUIRE(cap.call(obs_call("trigger_hotkey", {{"hotkey", "OBSBasic.StartRecording"}})).ok);

    REQUIRE(backend.obs_calls.size() == 5);
    REQUIRE(backend.obs_calls[0]["op"] == "set_program_scene");
    REQUIRE(backend.obs_calls[0]["scene"] == "Main");
    REQUIRE(backend.obs_calls[1]["op"] == "set_source_visible");
    REQUIRE(backend.obs_calls[1]["visible"] == false);
    REQUIRE(backend.obs_calls[2]["muted"] == true);
    REQUIRE(backend.obs_calls[3]["active"] == true);
    REQUIRE(backend.obs_calls[4]["hotkey"] == "OBSBasic.StartRecording");
    // A plugin is not a cue: its failures must not mark somebody else's row.
    REQUIRE(backend.obs_calls[0]["cue"] == "");
    REQUIRE(backend.obs_calls[4]["cue"] == "");
}

TEST_CASE("obs enumerate hands the plugin the same lists the inspector shows") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main", "Interval"};
    backend.env.audio_sources = {"Mic"};
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call("enumerate"));
    REQUIRE(r.ok);
    REQUIRE(r.result["scenes"].is_array());
    REQUIRE(r.result["scenes"].size() == 2);
    REQUIRE(r.result["scenes"][1] == "Interval");
    REQUIRE(r.result["audio_sources"][0] == "Mic");
}

TEST_CASE("obs refuses a missing or wrongly typed argument instead of guessing") {
    FakeObsBackend backend;
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("set_scene")).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("set_scene", {{"scene", 3}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("set_muted", {{"source", "Mic"}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("explode")).error == std::string(kErrUnknownMethod));
    // An empty scene IS valid for set_source_visible: it means the live program
    // scene, resolved at fire time, exactly like the cue-type (obs_backend.h).
    REQUIRE(cap.call(obs_call("set_source_visible",
                              {{"scene", ""}, {"source", "Cam"}, {"visible", true}})).ok);
    REQUIRE(backend.obs_calls.size() == 1);
}
