// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>
#include <spectra/commands.h>

using namespace spectra;

TEST_CASE("osc destinations round-trip through show json", "[osc_dest]") {
    Show s;
    OscDestination d;
    d.id = "d1"; d.name = "Lights"; d.host = "192.168.1.50"; d.port = 8000;
    s.osc_destinations.push_back(d);

    nlohmann::json j = show_to_json(s);
    REQUIRE(j["osc_destinations"].size() == 1);
    REQUIRE(j["osc_destinations"][0]["host"] == "192.168.1.50");
    REQUIRE(j["osc_destinations"][0]["port"] == 8000);

    // show_from_json returns ShowParseResult{ok, show, error} and migrates forward.
    ShowParseResult r = show_from_json(j);
    REQUIRE(r.ok);
    Show back = r.show;
    REQUIRE(back.osc_destinations.size() == 1);
    OscDestination* f = back.find_osc_destination("d1");
    REQUIRE(f != nullptr);
    REQUIRE(f->name == "Lights");
    REQUIRE(f->host == "192.168.1.50");
    REQUIRE(f->port == 8000);
    REQUIRE(back.find_osc_destination("nope") == nullptr);
}

TEST_CASE("a show with no osc_destinations key loads as empty", "[osc_dest]") {
    ShowParseResult r = show_from_json(nlohmann::json{{"format_version", 1}});
    REQUIRE(r.ok);
    REQUIRE(r.show.osc_destinations.empty());
}

TEST_CASE("add/edit/remove osc destination commands with undo", "[osc_dest]") {
    Show s;
    OscDestination d; d.id = "d1"; d.name = "Lights"; d.host = "10.0.0.5"; d.port = 9000;

    AddOscDestinationCommand add(d);
    add.apply(s);
    REQUIRE(s.osc_destinations.size() == 1);

    OscDestination after = d; after.name = "Console"; after.port = 8001;
    EditOscDestinationCommand edit(d, after);
    edit.apply(s);
    REQUIRE(s.find_osc_destination("d1")->name == "Console");
    REQUIRE(s.find_osc_destination("d1")->port == 8001);
    edit.revert(s);
    REQUIRE(s.find_osc_destination("d1")->name == "Lights");

    RemoveOscDestinationCommand rm("d1");
    rm.apply(s);
    REQUIRE(s.find_osc_destination("d1") == nullptr);
    rm.revert(s);
    REQUIRE(s.find_osc_destination("d1") != nullptr);
    REQUIRE(s.find_osc_destination("d1")->name == "Lights");
}
