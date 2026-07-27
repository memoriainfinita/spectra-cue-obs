// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/envelope.h>

using spectra::Ms;
using spectra::host::EnvPoint;
using spectra::host::envelope_gain;

TEST_CASE("envelope_gain: empty is unity", "[envelope]") {
    REQUIRE(envelope_gain({}, Ms{0}) == Catch::Approx(1.0));
    REQUIRE(envelope_gain({}, Ms{5000}) == Catch::Approx(1.0));
}

TEST_CASE("envelope_gain: one point is constant everywhere", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{500}, 0.4}};
    REQUIRE(envelope_gain(p, Ms{0}) == Catch::Approx(0.4));
    REQUIRE(envelope_gain(p, Ms{500}) == Catch::Approx(0.4));
    REQUIRE(envelope_gain(p, Ms{9000}) == Catch::Approx(0.4));
}

TEST_CASE("envelope_gain: holds before first and after last", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{1000}, 0.2}, {Ms{2000}, 0.8}};
    REQUIRE(envelope_gain(p, Ms{0}) == Catch::Approx(0.2));      // before first
    REQUIRE(envelope_gain(p, Ms{5000}) == Catch::Approx(0.8));   // after last
}

TEST_CASE("envelope_gain: linear interpolation at the midpoint", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{0}, 1.0}, {Ms{1000}, 0.0}};
    REQUIRE(envelope_gain(p, Ms{500}) == Catch::Approx(0.5));
    REQUIRE(envelope_gain(p, Ms{250}) == Catch::Approx(0.75));
}

TEST_CASE("envelope_gain: coincident positions, later wins", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{1000}, 0.9}, {Ms{1000}, 0.1}, {Ms{2000}, 0.1}};
    REQUIRE(envelope_gain(p, Ms{1000}) == Catch::Approx(0.9));   // exact hit -> first at pos
    REQUIRE(envelope_gain(p, Ms{1500}) == Catch::Approx(0.1));   // segment uses later
}

TEST_CASE("envelope_gain: clamps values outside [0,1]", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{0}, 2.0}, {Ms{1000}, -1.0}};
    REQUIRE(envelope_gain(p, Ms{0}) == Catch::Approx(1.0));
    REQUIRE(envelope_gain(p, Ms{1000}) == Catch::Approx(0.0));
}

TEST_CASE("envelope_interp: no clamp, holds ends, linear middle", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{0}, -1.0}, {Ms{1000}, 1.0}};
    REQUIRE(spectra::host::envelope_interp(p, Ms{-10}) == Catch::Approx(-1.0));  // before first
    REQUIRE(spectra::host::envelope_interp(p, Ms{2000}) == Catch::Approx(1.0));  // after last
    REQUIRE(spectra::host::envelope_interp(p, Ms{500}) == Catch::Approx(0.0));   // midpoint, no clamp
}

TEST_CASE("envelope_interp: coincident points, later wins for the following segment", "[envelope]") {
    std::vector<EnvPoint> p{{Ms{1000}, 0.9}, {Ms{1000}, 0.1}, {Ms{2000}, 0.5}};
    REQUIRE(spectra::host::envelope_interp(p, Ms{1500}) == Catch::Approx(0.3));  // 0.1 -> 0.5
}
