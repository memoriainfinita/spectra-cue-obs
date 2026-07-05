// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fade_ramp.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("fade ramp interpolates linearly and deactivates at the end") {
    FadeRamp r;
    r.arm(1.0, 0.0, Curve{}, std::chrono::milliseconds{100});
    REQUIRE(r.active());
    REQUIRE(r.advance(std::chrono::milliseconds{0}) == Catch::Approx(1.0));
    REQUIRE(r.advance(std::chrono::milliseconds{50}) == Catch::Approx(0.5).margin(0.01));
    REQUIRE(r.advance(std::chrono::milliseconds{100}) == Catch::Approx(0.0).margin(0.01));
    REQUIRE_FALSE(r.active());
}

TEST_CASE("fade ramp reseat drops the paused gap") {
    FadeRamp r;
    r.arm(0.0, 1.0, Curve{}, std::chrono::milliseconds{100});
    r.advance(std::chrono::milliseconds{0});
    REQUIRE(r.advance(std::chrono::milliseconds{50}) == Catch::Approx(0.5).margin(0.01));
    // Pause: no advance calls between 50 and 130. On resume, reseat so the gap
    // is not counted; the next tick advances from where it left off.
    r.reseat();
    REQUIRE(r.advance(std::chrono::milliseconds{130}) == Catch::Approx(0.5).margin(0.01));
    REQUIRE(r.advance(std::chrono::milliseconds{180}) == Catch::Approx(1.0).margin(0.01));
}
