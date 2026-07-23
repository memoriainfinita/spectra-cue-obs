// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include "fake_obs_backend.h"

using namespace spectra::host;

TEST_CASE("fake backend records setter calls and returns the canned environment", "[obs]") {
    FakeObsBackend obs;
    obs.env.scenes = {"Main", "Cam"};
    obs.set_program_scene("Cam");
    REQUIRE(obs.enumerate_environment().scenes == std::vector<std::string>{"Main", "Cam"});
    REQUIRE(obs.obs_calls.size() == 1);
    REQUIRE(obs.obs_calls[0]["op"] == "set_program_scene");
    REQUIRE(obs.obs_calls[0]["scene"] == "Cam");
}
