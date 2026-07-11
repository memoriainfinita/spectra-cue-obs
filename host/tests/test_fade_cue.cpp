// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fade_cue.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("fade cue type exposes metadata for the UI") {
    FadeCueType t;
    REQUIRE(t.id() == "fade");

    auto d = t.descriptor();
    std::vector<std::string> keys;
    for (const auto& p : d.properties) keys.push_back(p.key);
    REQUIRE(keys == std::vector<std::string>{
        "target_cue", "param", "to", "curve", "stop_target"});
    // target_cue is the cue-picker convention (inspector commits cue.target)
    REQUIRE(d.properties[0].kind == "cue");
    REQUIRE(d.properties[3].extra["values"].size() == 4);

    auto p = t.default_params();
    REQUIRE(p["to"] == 0.0);
    REQUIRE(p["stop_target"] == true);
    REQUIRE(p["curve"] == "linear");
}

TEST_CASE("fade cue type validates only that a target is set") {
    FadeCueType t;
    Cue c = Cue::make("1", "fade");
    REQUIRE_FALSE(t.validate(c));
    c.target = "some-cue-id";
    REQUIRE(t.validate(c));
}
