// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

using namespace spectra;

TEST_CASE("format version is 3") {
    REQUIRE(kShowFormatVersion == 3);
}

TEST_CASE("buses round-trip through show json") {
    Show s;
    s.name = "B";
    s.buses.push_back(Bus::main());
    Bus fx;
    fx.id = "bus-fx"; fx.name = "FX"; fx.volume = 0.25; fx.mute = true;
    fx.balance = -0.4;
    fx.routing = {{"tracks", 5}, {"monitoring", "monitor_only"}};
    s.buses.push_back(fx);
    CueList l; l.id = "L"; s.lists = {l}; s.active_list_id = "L";

    auto j = show_to_json(s);
    REQUIRE(j["format_version"] == 3);
    REQUIRE(j["buses"].size() == 2);

    auto parsed = show_from_json(j);
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.buses.size() == 2);
    REQUIRE(parsed.show.buses[1].id == "bus-fx");
    REQUIRE(parsed.show.buses[1].volume == 0.25);
    REQUIRE(parsed.show.buses[1].mute);
    REQUIRE(parsed.show.buses[1].balance == -0.4);
    REQUIRE(parsed.show.buses[1].routing["tracks"] == 5);
    REQUIRE(parsed.show.buses[0].balance == 0.0);   // default centered
}

TEST_CASE("a v1 show migrates: version bumped, main bus added, params untouched") {
    nlohmann::json v1 = {
        {"format_version", 1},
        {"name", "Old"},
        {"active_list_id", "L"},
        {"lists", {{
            {"id", "L"}, {"name", "Main"},
            {"cues", {{
                {"id", "c1"}, {"number", "1"}, {"type", "audio"},
                {"target", "audio/loop.wav"},
                {"params", {{"levels", {{0.0, 0.0}}}, {"monitoring", "monitor_and_output"}}}
            }}}
        }}}
    };
    auto parsed = show_from_json(v1);
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.format_version == 3);
    REQUIRE(parsed.show.buses.size() == 1);
    REQUIRE(parsed.show.buses[0].id == std::string(kMainBusId));
    // Legacy params flow through verbatim; the cue-type parser migrates them lazily.
    REQUIRE(parsed.show.lists[0].cues[0].params.contains("levels"));
    REQUIRE(parsed.show.lists[0].cues[0].params.contains("monitoring"));
}

TEST_CASE("a parsed show never has zero buses") {
    nlohmann::json j = {{"format_version", 2}, {"name", "X"},
                        {"buses", nlohmann::json::array()},
                        {"lists", nlohmann::json::array()}};
    auto parsed = show_from_json(j);
    REQUIRE(parsed.ok);
    REQUIRE(parsed.show.buses.size() == 1);
    REQUIRE(parsed.show.buses[0].id == std::string(kMainBusId));
}

TEST_CASE("a newer version is still rejected") {
    nlohmann::json j = {{"format_version", 99}};
    auto parsed = show_from_json(j);
    REQUIRE_FALSE(parsed.ok);
}

TEST_CASE("cue converters are public and round-trip") {
    Cue c = Cue::make("7", "audio");
    c.params = {{"bus", "main"}, {"volume", 0.8}};
    Cue back = cue_from_json(cue_to_json(c));
    REQUIRE(back.id == c.id);
    REQUIRE(back.params["volume"] == 0.8);
}
