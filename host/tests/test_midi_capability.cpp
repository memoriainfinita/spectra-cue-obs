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
                       [&queued](std::function<void()> fn) { queued.push_back(std::move(fn)); },
                       [](const std::string&, const nlohmann::json&) {});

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
                       [](std::function<void()> fn) { fn(); },
                       [](const std::string&, const nlohmann::json&) {});

    CapabilityResult r = cap.call(midi_call("ports"));
    REQUIRE(r.ok);
    REQUIRE(r.result["ports"].size() == 2);
    REQUIRE(r.result["ports"][1] == "B");
}

TEST_CASE("midi send refuses bytes that are not bytes") {
    FakeMidiSender sender;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [](const std::string&, const nlohmann::json&) {});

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

TEST_CASE("midi send names a port the machine does not have") {
    FakeMidiSender sender;
    std::vector<std::function<void()>> queued;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{"loopMIDI Port 1"}; },
                       [&queued](std::function<void()> fn) { queued.push_back(std::move(fn)); },
                       [](const std::string&, const nlohmann::json&) {});

    nlohmann::json bytes = nlohmann::json::array({0x90, 0x3C, 0x40});
    // The spelling trap this exists for: the input side of the same device is
    // "loopMIDI Port 0" and sending to that name reaches nothing.
    CapabilityResult r = cap.call(midi_call("send", {{"port", "loopMIDI Port 0"},
                                                     {"bytes", bytes}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
    // Refused before it was queued: an accepted call that quietly does nothing
    // is the whole defect.
    REQUIRE(queued.empty());

    REQUIRE(cap.call(midi_call("send", {{"port", "loopMIDI Port 1"}, {"bytes", bytes}})).ok);
    REQUIRE(queued.size() == 1);
}

TEST_CASE("midi listen delivers only to the client that opened it") {
    FakeMidiSender sender;
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&pushed](const std::string& client, const nlohmann::json& p) {
                           pushed.push_back({client, p});
                       });

    auto listen = midi_call("listen");
    listen.ref = "probe-plugin#1";
    REQUIRE(cap.call(listen).ok);

    auto other = midi_call("listen");
    other.client = "cli2";
    other.ref = "probe-plugin#1";       // same ref, different panel: different resource
    other.args = {{"port", "Only This One"}};
    REQUIRE(cap.call(other).ok);

    cap.on_raw_midi("loopMIDI Port", {std::byte{0x90}, std::byte{0x3C}, std::byte{0x40}});
    REQUIRE(pushed.size() == 1);        // cli2 filtered by port, cli1 listens to all
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["type"] == "plugin_event");
    REQUIRE(pushed[0].second["capability"] == "midi");
    REQUIRE(pushed[0].second["plugin"] == "probe-plugin");
    REQUIRE(pushed[0].second["ref"] == "probe-plugin#1");
    REQUIRE(pushed[0].second["payload"]["port"] == "loopMIDI Port");
    REQUIRE(pushed[0].second["payload"]["bytes"] == nlohmann::json::array({0x90, 0x3C, 0x40}));

    // Both get this one: cli2 because the port matches, cli1 because it asked
    // for every port. Sysex included, which is the whole point of the raw tap.
    cap.on_raw_midi("Only This One", {std::byte{0xF0}, std::byte{0xF7}});
    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[1].first == "cli1");
    REQUIRE(pushed[2].first == "cli2");
    REQUIRE(pushed[2].second["payload"]["bytes"] == nlohmann::json::array({0xF0, 0xF7}));
}

TEST_CASE("closing one listener leaves the others alone") {
    FakeMidiSender sender;
    std::vector<std::string> clients;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&clients](const std::string& client, const nlohmann::json&) {
                           clients.push_back(client);
                       });

    for (const char* cli : {"cli1", "cli2"}) {
        auto l = midi_call("listen");
        l.client = cli;
        l.ref = "probe-plugin#1";
        REQUIRE(cap.call(l).ok);
    }

    cap.close_ref("cli1", "probe-plugin", "probe-plugin#1");
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(clients.size() == 1);
    REQUIRE(clients[0] == "cli2");      // disabling from one panel must not deafen the other
}

TEST_CASE("release closes by client and by plugin, and a listen with no ref is refused") {
    FakeMidiSender sender;
    int pushes = 0;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });

    auto l = midi_call("listen");
    l.ref = "probe-plugin#1";
    REQUIRE(cap.call(l).ok);
    auto other_plugin = midi_call("listen");
    other_plugin.plugin = "shot-log";
    other_plugin.ref = "shot-log#1";
    REQUIRE(cap.call(other_plugin).ok);

    // A listener with no ref could never be closed.
    auto no_ref = midi_call("listen");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));

    cap.release("", "shot-log");        // that plugin disabled machine-wide
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(pushes == 1);

    cap.release("cli1", "");            // that panel closed
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(pushes == 1);
}

TEST_CASE("listening twice on the same ref is not two listeners") {
    FakeMidiSender sender;
    int pushes = 0;
    MidiCapability cap(&sender, []() { return std::vector<std::string>{}; },
                       [](std::function<void()> fn) { fn(); },
                       [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });

    for (int i = 0; i < 2; ++i) {
        auto l = midi_call("listen");
        l.ref = "probe-plugin#1";
        REQUIRE(cap.call(l).ok);
    }
    cap.on_raw_midi("any", {std::byte{0x90}});
    REQUIRE(pushes == 1);
}
