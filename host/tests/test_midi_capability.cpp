// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/midi_capability.h>

#include "fake_midi_sender.h"

using namespace spectra::host;

namespace {
CapabilityCall midi_call(const std::string& method,
                         nlohmann::json args = nlohmann::json::object()) {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "probe-plugin";
    c.capability = "midi";
    c.method = method;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("midi send is queued to the engine thread and not run inline") {
    FakeMidiSender sender;
    std::vector<std::function<void()>> queued;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{"loopMIDI Port"}; },
                       [&queued](std::function<void()> fn) { queued.push_back(std::move(fn)); });

    nlohmann::json args{{"port", "loopMIDI Port"}, {"bytes", nlohmann::json::array({0x90, 0x3C, 0x40})}};
    REQUIRE(args["bytes"].is_array());
    CapabilityResult r = cap.call(midi_call("send", args));
    REQUIRE(r.ok);
    // The seam documents engine-thread-only calls: running it here would race
    // with the engine's own sends through the same open port.
    REQUIRE(sender.raw.empty());
    REQUIRE(queued.size() == 1);

    queued[0]();
    REQUIRE(sender.raw.size() == 1);
    REQUIRE(sender.raw[0]["port"] == "loopMIDI Port");
    REQUIRE(sender.raw[0]["bytes"] == nlohmann::json::array({0x90, 0x3C, 0x40}));
}

TEST_CASE("midi ports lists what the machine has right now") {
    FakeMidiSender sender;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{"A", "B"}; },
                       [](std::function<void()> fn) { fn(); });

    CapabilityResult r = cap.call(midi_call("ports"));
    REQUIRE(r.ok);
    REQUIRE(r.result["ports"].size() == 2);
    REQUIRE(r.result["ports"][1] == "B");
}

TEST_CASE("midi send refuses bytes that are not bytes") {
    FakeMidiSender sender;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); });

    REQUIRE(cap.call(midi_call("send", {{"port", "A"}})).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", "A"}, {"bytes", "90 3C"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", "A"},
                                        {"bytes", nlohmann::json::array({256})}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", "A"},
                                        {"bytes", nlohmann::json::array({-1})}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(midi_call("send", {{"port", 7},
                                        {"bytes", nlohmann::json::array({0x90})}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(sender.raw.empty());
}
