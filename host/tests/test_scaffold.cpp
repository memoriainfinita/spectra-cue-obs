// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_obs_backend.h"

using namespace spectra::host;

TEST_CASE("fake backend records a source on a channel") {
    FakeObsBackend obs;
    auto h = obs.create_media_source("s", MediaSettings{}, [] {});
    obs.set_output_channel(50, h);
    REQUIRE(obs.channels[50] == h);
    REQUIRE(obs.rec(h)->released == false);
}
