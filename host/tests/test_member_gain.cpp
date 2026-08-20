// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <member_gain.h>

using spectra::host::member_channel_gain;

TEST_CASE("centred balance leaves both channels at the plain gain") {
    REQUIRE(member_channel_gain(0.5f, 0.5f, 0) == Catch::Approx(0.5f));
    REQUIRE(member_channel_gain(0.5f, 0.5f, 1) == Catch::Approx(0.5f));
}

TEST_CASE("full left silences the right channel and leaves the left alone") {
    REQUIRE(member_channel_gain(1.0f, 0.0f, 0) == Catch::Approx(1.0f));
    REQUIRE(member_channel_gain(1.0f, 0.0f, 1) == Catch::Approx(0.0f));
}

TEST_CASE("full right silences the left channel") {
    REQUIRE(member_channel_gain(1.0f, 1.0f, 0) == Catch::Approx(0.0f));
    REQUIRE(member_channel_gain(1.0f, 1.0f, 1) == Catch::Approx(1.0f));
}

TEST_CASE("half left attenuates the right side by half") {
    REQUIRE(member_channel_gain(1.0f, 0.25f, 0) == Catch::Approx(1.0f));
    REQUIRE(member_channel_gain(1.0f, 0.25f, 1) == Catch::Approx(0.5f));
}

// Channels past the stereo pair carry no balance: attenuating a centre or an
// LFE channel by a stereo control would move audio nobody panned.
TEST_CASE("channels beyond the stereo pair take the gain untouched") {
    REQUIRE(member_channel_gain(0.75f, 0.0f, 2) == Catch::Approx(0.75f));
}
