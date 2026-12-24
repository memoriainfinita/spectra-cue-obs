// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/control_cue.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("control cue type exposes metadata for the UI") {
    ControlCueType t;
    REQUIRE(t.id() == "control");

    auto d = t.descriptor();
    std::vector<std::string> keys;
    for (const auto& p : d.properties) keys.push_back(p.key);
    REQUIRE(keys == std::vector<std::string>{
        "target_cue", "action", "fade_time", "param", "to", "curve", "stop_target"});
    // target_cue is the cue-picker convention (inspector commits cue.target);
    // fade_time edits the cue's duration override
    REQUIRE(d.properties[0].kind == "cue");
    REQUIRE(d.properties[1].extra["values"].size() == 6);   // fade/start/stop/pause/resume/devamp
    REQUIRE(d.properties[2].kind == "duration");
    // fade settings hide behind action == fade; fade_time and curve also show
    // for start (they shape the forced fade-in)
    REQUIRE(d.properties[2].extra["show_when"]["action"]
            == nlohmann::json({"fade", "start"}));
    REQUIRE(d.properties[3].kind == "enum");
    REQUIRE(d.properties[3].extra["values"] == nlohmann::json({"", "volume", "opacity"}));
    REQUIRE(d.properties[3].extra["show_when"]["action"] == "fade");
    REQUIRE(d.properties[4].extra["show_when"]["action"] == "fade");
    REQUIRE(d.properties[5].extra["show_when"]["action"]
            == nlohmann::json({"fade", "start"}));
    REQUIRE(d.properties[6].extra["show_when"]["action"] == "fade");

    auto p = t.default_params();
    REQUIRE(p["action"] == "fade");
    REQUIRE(p["to"] == 0.0);
    REQUIRE(p["stop_target"] == true);
    REQUIRE(p["curve"] == "linear");
}

TEST_CASE("control cue type validates only that a target is set") {
    ControlCueType t;
    Cue c = Cue::make("1", "control");
    REQUIRE_FALSE(t.validate(c));
    c.target = "some-cue-id";
    REQUIRE(t.validate(c));
}
