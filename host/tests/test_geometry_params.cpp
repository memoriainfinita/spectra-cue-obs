// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/geometry_params.h>
#include <spectra_host/corner_pin.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

TEST_CASE("geometry reads corner-pin corners from params") {
    Cue c = Cue::make("1", "video");
    c.params["corners"] = {{0.1, 0.0}, {0.9, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.corners.tl.x == Catch::Approx(0.1));
    REQUIRE(g.corners.tr.x == Catch::Approx(0.9));
    REQUIRE(g.corners.br.y == Catch::Approx(1.0));
    REQUIRE(g.corners.bl.x == Catch::Approx(0.0));
}

TEST_CASE("geometry corners default to identity when absent") {
    Cue c = Cue::make("1", "video");
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(corner_pin_is_identity(g.corners));
}

TEST_CASE("resolve_position: center anchor with no offset centers on the canvas") {
    CanvasPos p = resolve_position(Anchor::center, 0.0, 0.0, 1920.0, 1080.0);
    REQUIRE(p.x == Catch::Approx(960.0));
    REQUIRE(p.y == Catch::Approx(540.0));
}

TEST_CASE("resolve_position: offset is relative to the anchor point") {
    CanvasPos p = resolve_position(Anchor::center, 100.0, -50.0, 1920.0, 1080.0);
    REQUIRE(p.x == Catch::Approx(1060.0));
    REQUIRE(p.y == Catch::Approx(490.0));
}

TEST_CASE("resolve_position: corner anchors reference the matching canvas corner") {
    REQUIRE(resolve_position(Anchor::top_left, 0.0, 0.0, 1920.0, 1080.0).x == Catch::Approx(0.0));
    REQUIRE(resolve_position(Anchor::top_left, 0.0, 0.0, 1920.0, 1080.0).y == Catch::Approx(0.0));
    CanvasPos br = resolve_position(Anchor::bottom_right, 0.0, 0.0, 1920.0, 1080.0);
    REQUIRE(br.x == Catch::Approx(1920.0));
    REQUIRE(br.y == Catch::Approx(1080.0));
    CanvasPos tc = resolve_position(Anchor::top_center, 0.0, 0.0, 1920.0, 1080.0);
    REQUIRE(tc.x == Catch::Approx(960.0));
    REQUIRE(tc.y == Catch::Approx(0.0));
}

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

TEST_CASE("fake backend records geometry/opacity and flags channel-before-geometry") {
    FakeObsBackend obs;
    SourceHandle img = obs.create_image_source("spectra_image", "still.png");
    REQUIRE(obs.rec(img)->is_image);

    GeometryParams g; g.opacity = 0.6; g.rotation = 15.0;
    obs.set_geometry(img, g);
    obs.set_output_channel(50, img);
    REQUIRE(obs.rec(img)->geometry_set);
    REQUIRE(obs.rec(img)->geometry.rotation == Catch::Approx(15.0));
    REQUIRE(obs.rec(img)->opacity == Catch::Approx(0.6));
    REQUIRE_FALSE(obs.bad_geometry_order);          // geometry preceded channel

    obs.set_opacity(img, 0.2);
    REQUIRE(obs.rec(img)->opacity == Catch::Approx(0.2));

    // Wrong order on a second source trips the flag.
    SourceHandle bad = obs.create_image_source("x", "x.png");
    obs.set_output_channel(51, bad);
    obs.set_geometry(bad, g);
    REQUIRE(obs.bad_geometry_order);
}
