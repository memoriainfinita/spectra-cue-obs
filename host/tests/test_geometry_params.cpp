// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/geometry_params.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("geometry defaults when the cue carries no geometry section") {
    Cue c = Cue::make("1", "video");
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.x == Catch::Approx(0.0));
    REQUIRE(g.y == Catch::Approx(0.0));
    REQUIRE(g.scale == Catch::Approx(1.0));
    REQUIRE(g.rotation == Catch::Approx(0.0));
    REQUIRE(g.opacity == Catch::Approx(1.0));
    REQUIRE(g.anchor == Anchor::center);
    REQUIRE(g.fill == FillMode::fit);
}

TEST_CASE("geometry parses explicit values including anchor and fill strings") {
    Cue c = Cue::make("1", "video");
    c.params = {{"x", 120.0}, {"y", -40.0}, {"scale", 0.5}, {"rotation", 15.0},
                {"opacity", 0.6}, {"anchor", "top_left"}, {"fill", "stretch"}};
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.x == Catch::Approx(120.0));
    REQUIRE(g.y == Catch::Approx(-40.0));
    REQUIRE(g.scale == Catch::Approx(0.5));
    REQUIRE(g.rotation == Catch::Approx(15.0));
    REQUIRE(g.opacity == Catch::Approx(0.6));
    REQUIRE(g.anchor == Anchor::top_left);
    REQUIRE(g.fill == FillMode::stretch);
}

TEST_CASE("geometry falls back to defaults on unknown enum strings") {
    Cue c = Cue::make("1", "image");
    c.params = {{"anchor", "nonsense"}, {"fill", "nope"}};
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.anchor == Anchor::center);
    REQUIRE(g.fill == FillMode::fit);
}
