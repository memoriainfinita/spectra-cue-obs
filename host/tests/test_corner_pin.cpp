// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/corner_pin.h>

#include <cmath>

#include "fake_obs_backend.h"

using namespace spectra::host;

namespace {
// Apply a row-major 3x3 to (x,y,1) and perspective-divide.
std::pair<double, double> apply(const std::array<float, 9>& m, double x, double y) {
    double u = m[0] * x + m[1] * y + m[2];
    double v = m[3] * x + m[4] * y + m[5];
    double w = m[6] * x + m[7] * y + m[8];
    return {u / w, v / w};
}
}  // namespace

TEST_CASE("corner_pin identity maps every dest uv to itself") {
    CornerPin id{};
    REQUIRE(corner_pin_is_identity(id));
    auto m = corner_pin_sample_matrix(id);
    auto [x, y] = apply(m, 0.3, 0.7);
    REQUIRE(x == Catch::Approx(0.3));
    REQUIRE(y == Catch::Approx(0.7));
}

TEST_CASE("corner_pin sample matrix maps each dest quad corner to a source square corner") {
    // Top edge pulled inward (symmetric keystone).
    CornerPin c{{0.25, 0.0}, {0.75, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    REQUIRE_FALSE(corner_pin_is_identity(c));
    auto m = corner_pin_sample_matrix(c);
    auto tl = apply(m, c.tl.x, c.tl.y);
    auto tr = apply(m, c.tr.x, c.tr.y);
    auto br = apply(m, c.br.x, c.br.y);
    auto bl = apply(m, c.bl.x, c.bl.y);
    REQUIRE(tl.first == Catch::Approx(0.0)); REQUIRE(tl.second == Catch::Approx(0.0));
    REQUIRE(tr.first == Catch::Approx(1.0)); REQUIRE(tr.second == Catch::Approx(0.0));
    REQUIRE(br.first == Catch::Approx(1.0)); REQUIRE(br.second == Catch::Approx(1.0));
    REQUIRE(bl.first == Catch::Approx(0.0)); REQUIRE(bl.second == Catch::Approx(1.0));
}

TEST_CASE("corner_pin degenerate quad does not crash and stays finite") {
    CornerPin c{{0.5, 0.5}, {0.5, 0.5}, {0.5, 0.5}, {0.5, 0.5}};
    auto m = corner_pin_sample_matrix(c);
    for (float v : m) REQUIRE(std::isfinite(v));
}

TEST_CASE("fake backend records corner-pin per source") {
    FakeObsBackend obs;
    SourceHandle h = obs.create_image_source("img", "f.png");
    CornerPin c{{0.2, 0.0}, {0.8, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    obs.set_corner_pin(h, c);
    REQUIRE(obs.rec(h)->corner_pin_set);
    REQUIRE(obs.rec(h)->corner_pin.tr.x == Catch::Approx(0.8));
}
