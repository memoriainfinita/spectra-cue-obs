// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fadeout.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("fadeout_gain is 1.0 before the window and 0.0 at the anchor") {
    Curve lin{};
    REQUIRE(fadeout_gain(1000, 500, lin) == Catch::Approx(1.0));   // remaining > window
    REQUIRE(fadeout_gain(500, 500, lin) == Catch::Approx(1.0));    // exactly at window start
    REQUIRE(fadeout_gain(0, 500, lin) == Catch::Approx(0.0));      // at the anchor
    REQUIRE(fadeout_gain(-50, 500, lin) == Catch::Approx(0.0));    // past the anchor
}

TEST_CASE("fadeout_gain ramps linearly across the window") {
    Curve lin{};
    REQUIRE(fadeout_gain(250, 500, lin) == Catch::Approx(0.5));    // halfway
    REQUIRE(fadeout_gain(125, 500, lin) == Catch::Approx(0.25));
}

TEST_CASE("fadeout_gain with a zero or negative window is 1.0 (no fade)") {
    Curve lin{};
    REQUIRE(fadeout_gain(100, 0, lin) == Catch::Approx(1.0));
    REQUIRE(fadeout_gain(100, -10, lin) == Catch::Approx(1.0));
}

TEST_CASE("fadeout_gain applies the curve like a FadeRamp from 1 to 0") {
    Curve ease; ease.shape = Curve::Shape::ease_in;
    // At t = 0.5 the factor is 1 - curve_value(ease, 0.5); remaining = window/2.
    double expected = 1.0 - spectra::curve_value(ease, 0.5);
    REQUIRE(fadeout_gain(250, 500, ease) == Catch::Approx(expected));
}
