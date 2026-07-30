// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/events.h>

#include "simulated_clock.h"

using namespace spectra;

TEST_CASE("http_destination round-trips through show_io") {
    Show s;
    HttpDestination d;
    d.id = "http-1";
    d.name = "Lights";
    d.base_url = "https://api.example.com:8443";
    d.headers = {{"Authorization", "Bearer xyz"}, {"Content-Type", "application/json"}};
    s.http_destinations.push_back(d);

    nlohmann::json j = show_to_json(s);            // returns json, not a string
    ShowParseResult parsed = show_from_json(j);    // takes json, not a string
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.http_destinations.size() == 1);
    const HttpDestination& r = parsed.show.http_destinations[0];
    CHECK(r.id == "http-1");
    CHECK(r.name == "Lights");
    CHECK(r.base_url == "https://api.example.com:8443");
    REQUIRE(r.headers.size() == 2);
    CHECK(r.headers[0].name == "Authorization");
    CHECK(r.headers[0].value == "Bearer xyz");
}

TEST_CASE("find_http_destination returns matching entry or null") {
    Show s;
    s.http_destinations.push_back({"a", "A", "http://x", {}});
    CHECK(s.find_http_destination("a") != nullptr);
    CHECK(s.find_http_destination("missing") == nullptr);
}

TEST_CASE("remove http destination undo restores it with same id") {
    Show s;
    s.http_destinations.push_back({"h1", "One", "http://a", {}});
    s.http_destinations.push_back({"h2", "Two", "http://b", {}});

    RemoveHttpDestinationCommand cmd("h1");
    cmd.apply(s);
    CHECK(s.http_destinations.size() == 1);
    CHECK(s.find_http_destination("h1") == nullptr);

    cmd.revert(s);
    REQUIRE(s.http_destinations.size() == 2);
    HttpDestination* back = s.find_http_destination("h1");
    REQUIRE(back != nullptr);
    CHECK(back->name == "One");
    CHECK(s.http_destinations[0].id == "h1");  // restored at original index
}

TEST_CASE("edit http destination applies and reverts") {
    Show s;
    s.http_destinations.push_back({"h1", "One", "http://a", {}});
    HttpDestination before = s.http_destinations[0];
    HttpDestination after = before;
    after.base_url = "https://b";
    EditHttpDestinationCommand cmd(before, after);
    cmd.apply(s);
    CHECK(s.find_http_destination("h1")->base_url == "https://b");
    cmd.revert(s);
    CHECK(s.find_http_destination("h1")->base_url == "http://a");
}

TEST_CASE("Engine::report_error emits cue_error without marking broken") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    Engine engine{clock, registry, bus};

    std::vector<Event> seen;
    bus.subscribe([&](const Event& e) { seen.push_back(e); });

    engine.report_error("cue-9", "http POST http://x -> 500");

    REQUIRE(seen.size() == 1);
    CHECK(seen[0].type == EventType::cue_error);
    CHECK(seen[0].cue_id == "cue-9");
    CHECK(seen[0].message == "http POST http://x -> 500");
    for (const Event& e : seen) CHECK(e.type != EventType::cue_broken);
}
