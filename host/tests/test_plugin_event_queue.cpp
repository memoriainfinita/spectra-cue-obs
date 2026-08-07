// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/plugin_event_queue.h>

#include <algorithm>

using namespace spectra::host;

namespace {
nlohmann::json ev(const std::string& ref, int n) {
    return nlohmann::json{{"type", "plugin_event"},
                          {"plugin", "p"},
                          {"capability", "udp"},
                          {"ref", ref},
                          {"payload", {{"n", n}}}};
}
}  // namespace

TEST_CASE("events for one client come out in arrival order in a single batch") {
    PluginEventQueue q;
    q.push("cli1", ev("p#1", 1));
    q.push("cli1", ev("p#1", 2));
    q.push("cli1", ev("p#2", 3));

    auto batches = q.drain();
    REQUIRE(batches.size() == 1);
    REQUIRE(batches[0].client == "cli1");
    REQUIRE(batches[0].events.size() == 3);
    REQUIRE(batches[0].events[0]["payload"]["n"] == 1);
    REQUIRE(batches[0].events[1]["payload"]["n"] == 2);
    REQUIRE(batches[0].events[2]["payload"]["n"] == 3);
}

TEST_CASE("two panels get one batch each and never see each other traffic") {
    PluginEventQueue q;
    q.push("cli1", ev("a#1", 1));
    q.push("cli2", ev("b#1", 2));

    auto batches = q.drain();
    REQUIRE(batches.size() == 2);
    for (const auto& b : batches) {
        REQUIRE(b.events.size() == 1);
        if (b.client == "cli1") REQUIRE(b.events[0]["payload"]["n"] == 1);
        else REQUIRE(b.events[0]["payload"]["n"] == 2);
    }
}

TEST_CASE("draining twice does not hand the same event out again") {
    PluginEventQueue q;
    q.push("cli1", ev("p#1", 1));
    REQUIRE(q.drain().size() == 1);
    REQUIRE(q.drain().empty());
}

TEST_CASE("overflow drops the oldest of that ref and nothing of any other") {
    // Depth is per (client, ref) on purpose: a plugin flooding one socket must
    // not cost another plugin -- or its own second socket -- a single event.
    PluginEventQueue q(3);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));
    q.push("cli1", ev("p#2", 99));

    auto batches = q.drain();
    REQUIRE(batches.size() == 1);
    const auto& evs = batches[0].events;
    // 3 kept for p#1 (the newest three), 1 for p#2, 1 drop notice.
    REQUIRE(evs.size() == 5);
    REQUIRE(evs[0]["payload"]["n"] == 3);
    REQUIRE(evs[1]["payload"]["n"] == 4);
    REQUIRE(evs[2]["payload"]["n"] == 5);
    REQUIRE(evs[3]["payload"]["n"] == 99);
}

TEST_CASE("a drop is reported to the plugin instead of vanishing") {
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));

    auto batches = q.drain();
    const auto& evs = batches[0].events;
    const nlohmann::json& last = evs.back();
    // A plugin_event and NOT a type of its own. onEvent (app.js) routes exactly
    // one type to the plugin host and appendLog's everything else, so a new type
    // would land in the Log with a repaint per event -- which is the flood this
    // whole queue exists to prevent, arriving by the back door.
    REQUIRE(last["type"] == "plugin_event");
    REQUIRE(last["plugin"] == "p");
    REQUIRE(last["capability"] == "udp");
    REQUIRE(last["ref"] == "p#1");
    REQUIRE(last["payload"]["dropped"] == 3);
}

TEST_CASE("the drop notice goes to the ref that overflowed so a plugin can tell which stream lost data") {
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));
    q.push("cli1", ev("p#2", 1));

    auto batches = q.drain();
    const auto& evs = batches[0].events;
    const nlohmann::json& last = evs.back();
    REQUIRE(last["ref"] == "p#1");
    // p#2 never overflowed, so it gets no notice at all.
    REQUIRE(std::count_if(evs.begin(), evs.end(), [](const nlohmann::json& e) {
                return e["payload"].contains("dropped");
            }) == 1);
}

TEST_CASE("the drop counter resets once reported so the next batch is honest") {
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) q.push("cli1", ev("p#1", i));
    q.drain();
    q.push("cli1", ev("p#1", 6));

    auto batches = q.drain();
    REQUIRE(batches[0].events.size() == 1);
    REQUIRE_FALSE(batches[0].events[0]["payload"].contains("dropped"));
}

TEST_CASE("an event with no ref is queued and never dropped") {
    // One-shot replies and lifecycle notices carry no ref; bucketing them
    // together under the empty key must not make them evict each other.
    PluginEventQueue q(2);
    for (int i = 1; i <= 5; ++i) {
        nlohmann::json j = ev("", i);
        j.erase("ref");
        q.push("cli1", j);
    }
    auto batches = q.drain();
    REQUIRE(batches[0].events.size() == 5);
}
