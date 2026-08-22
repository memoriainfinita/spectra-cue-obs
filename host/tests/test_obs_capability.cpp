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

TEST_CASE("obs creates a source in a scene and the enumeration shows it") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    backend.env.scene_sources["Main"] = {"Cam"};
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call(
        "create_source", {{"scene", "Main"},
                          {"name", "spectra-tone"},
                          {"kind", "ffmpeg_source"},
                          {"settings", {{"local_file", "C:/tmp/tone.wav"}, {"looping", false}}}}));
    REQUIRE(r.ok);

    ObsEnvironment env = backend.enumerate_environment();
    REQUIRE(env.scene_sources["Main"].size() == 2);
    REQUIRE(env.scene_sources["Main"][1] == "spectra-tone");
    // The settings object crosses the seam as JSON text, verbatim: the backend
    // hands it to obs_data_create_from_json, so a lost key is a silent wrong source.
    REQUIRE(backend.created_settings["spectra-tone"] ==
            nlohmann::json({{"local_file", "C:/tmp/tone.wav"}, {"looping", false}}).dump());
    REQUIRE(backend.created_kinds["spectra-tone"] == "ffmpeg_source");
}

TEST_CASE("obs refuses to create a second source under a name already in the collection") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    backend.env.scene_sources["Main"] = {"Cam"};
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call("create_source", {{"scene", "Main"},
                                                             {"name", "Cam"},
                                                             {"kind", "ffmpeg_source"},
                                                             {"settings", nlohmann::json::object()}}));
    REQUIRE(r.error == std::string(kErrBusy));
    REQUIRE(backend.env.scene_sources["Main"].size() == 1);
}

TEST_CASE("obs create reports a missing scene and an unregistered kind apart") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("create_source", {{"scene", "Interval"},
                                                {"name", "tone"},
                                                {"kind", "ffmpeg_source"},
                                                {"settings", nlohmann::json::object()}}))
                .error == std::string(kErrNotFound));
    REQUIRE(cap.call(obs_call("create_source", {{"scene", "Main"},
                                                {"name", "tone"},
                                                {"kind", "no_such_kind"},
                                                {"settings", nlohmann::json::object()}}))
                .error == std::string(kErrBadArgs));
}

TEST_CASE("obs removes a source and the second removal says it is not there") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    backend.env.scene_sources["Main"] = {"Cam"};
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("remove_source", {{"name", "Cam"}})).ok);
    REQUIRE(backend.enumerate_environment().scene_sources["Main"].empty());
    REQUIRE(cap.call(obs_call("remove_source", {{"name", "Cam"}})).error ==
            std::string(kErrNotFound));
}

TEST_CASE("obs writes settings onto a source that already exists") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    backend.env.scene_sources["Main"] = {"Loopback"};
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("set_source_settings",
                              {{"name", "Loopback"}, {"settings", {{"device_id", "default"}}}}))
                .ok);
    REQUIRE(backend.created_settings["Loopback"] ==
            nlohmann::json({{"device_id", "default"}}).dump());
    REQUIRE(cap.call(obs_call("set_source_settings",
                              {{"name", "Ghost"}, {"settings", nlohmann::json::object()}}))
                .error == std::string(kErrNotFound));
}

TEST_CASE("obs sets the three monitoring types by name and refuses a fourth word") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    backend.env.scene_sources["Main"] = {"Loopback"};
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("set_source_monitoring",
                              {{"source", "Loopback"}, {"monitoring", "monitor_only"}}))
                .ok);
    REQUIRE(backend.named_monitoring["Loopback"] == MonitoringType::monitor_only);
    REQUIRE(cap.call(obs_call("set_source_monitoring",
                              {{"source", "Loopback"}, {"monitoring", "monitor_and_output"}}))
                .ok);
    REQUIRE(backend.named_monitoring["Loopback"] == MonitoringType::monitor_and_output);
    REQUIRE(cap.call(obs_call("set_source_monitoring",
                              {{"source", "Loopback"}, {"monitoring", "none"}}))
                .ok);
    REQUIRE(backend.named_monitoring["Loopback"] == MonitoringType::none);

    REQUIRE(cap.call(obs_call("set_source_monitoring",
                              {{"source", "Loopback"}, {"monitoring", "loud"}}))
                .error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("set_source_monitoring",
                              {{"source", "Ghost"}, {"monitoring", "none"}}))
                .error == std::string(kErrNotFound));
}

TEST_CASE("obs restarts the media of a source by name") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    backend.env.scene_sources["Main"] = {"tone"};
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("restart_media", {{"source", "tone"}})).ok);
    REQUIRE(backend.obs_calls.back()["op"] == "restart_media");
    REQUIRE(backend.obs_calls.back()["source"] == "tone");
    REQUIRE(cap.call(obs_call("restart_media", {{"source", "Ghost"}})).error ==
            std::string(kErrNotFound));
}

TEST_CASE("obs lists the source kinds this OBS registers") {
    FakeObsBackend backend;
    backend.kinds = {"ffmpeg_source", "wasapi_output_capture"};
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call("source_kinds"));
    REQUIRE(r.ok);
    REQUIRE(r.result["kinds"].size() == 2);
    REQUIRE(r.result["kinds"][1] == "wasapi_output_capture");
}

TEST_CASE("obs create refuses settings that are not an object and a non-boolean visible") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main"};
    ObsCapability cap(backend);

    REQUIRE(cap.call(obs_call("create_source", {{"scene", "Main"},
                                                {"name", "tone"},
                                                {"kind", "ffmpeg_source"},
                                                {"settings", "local_file=x"}}))
                .error == std::string(kErrBadArgs));
    REQUIRE(cap.call(obs_call("create_source", {{"scene", "Main"},
                                                {"name", "tone"},
                                                {"kind", "ffmpeg_source"},
                                                {"settings", nlohmann::json::object()},
                                                {"visible", "yes"}}))
                .error == std::string(kErrBadArgs));
    // visible is the one optional argument: absent means the item is shown.
    REQUIRE(cap.call(obs_call("create_source", {{"scene", "Main"},
                                                {"name", "tone"},
                                                {"kind", "ffmpeg_source"},
                                                {"settings", nlohmann::json::object()}}))
                .ok);
    REQUIRE(backend.created_visible["tone"]);
}

TEST_CASE("obs enumerate names which scene is on program") {
    FakeObsBackend backend;
    backend.env.scenes = {"Main", "Interval"};
    backend.env.program_scene = "Interval";
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call("enumerate"));
    REQUIRE(r.ok);
    REQUIRE(r.result["program_scene"] == "Interval");
}

TEST_CASE("obs hands back the path OBS wrote the last recording to") {
    FakeObsBackend backend;
    backend.last_recording_path = "C:/Users/mykl/Videos/2026-08-22.mkv";
    ObsCapability cap(backend);

    CapabilityResult r = cap.call(obs_call("last_recording"));
    REQUIRE(r.ok);
    REQUIRE(r.result["path"] == "C:/Users/mykl/Videos/2026-08-22.mkv");
    // Nothing recorded yet is an empty path, not an error: the caller polls it
    // after stopping, and OBS finishes the file after the stop returns.
    backend.last_recording_path.clear();
    REQUIRE(cap.call(obs_call("last_recording")).result["path"] == "");
}
